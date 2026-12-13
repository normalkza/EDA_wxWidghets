#include <wx/wx.h>
#include <wx/dcbuffer.h>
#include <wx/timer.h>
#include <wx/scrolwin.h>
#include <wx/spinctrl.h>
#include <wx/clipbrd.h>
#include <array>
#include <functional>
#include <memory>
#include <algorithm>
#include <utility>
#include <iostream>
#include <fstream>
#include <cstdlib>
#include <stdexcept>
#include <optional>
#include "Component.h"
#include "Canvas.h"
#include "PropertyPanel.h"
#include "AndGate.h"
#include "OrGate.h"
#include "NotGate.h"
#include "NandGate.h"
#include "NorGate.h"
#include "XorGate.h"
#include "SelectionState.h"
#include "IOComponent.h"
#include "registry_regression.h"
#include "toolbox_regression.h"
#include "topology_regression.h"
#include "snapshot_regression.h"
#include "canvas_structure_regression.h"
#include "timing_regression.h"
#include "canvas_timing_regression.h"
#include "simulation_ui_regression.h"
#include "waveform_regression.h"
#include "counter_regression.h"
#include "pcb_import_regression.h"
#include "pcb_workspace_regression.h"
#include "pcb_view_regression.h"
#include "PcbAutoRouter.h"
#include "tutorial_merge_regression.h"
#include "theme_regression.h"
#include "rotation_button_regression.h"

class TestApp : public wxApp
{
public:
    bool OnInit() override { return true; }
};
wxIMPLEMENT_APP_NO_MAIN(TestApp);

void Check(bool value, const std::string& message)
{
    if (!value) throw std::runtime_error(message);
}

std::unique_ptr<Component> Gate(const std::string& type, int count)
{
    if (type == "AND") return std::make_unique<AndGate>(count);
    if (type == "OR") return std::make_unique<OrGate>(count);
    if (type == "NAND") return std::make_unique<NandGate>(count);
    if (type == "NOR") return std::make_unique<NorGate>(count);
    if (type == "XOR") return std::make_unique<XorGate>(count);
    return std::make_unique<NotGate>();
}

// 使用内存剪贴板验证复制粘贴，不读写用户的系统剪贴板。
class MemoryClipboard : public wxClipboard
{
    bool opened = false;
    std::unique_ptr<wxDataObject> stored;
public:
    bool Open() override { opened = true; return true; }
    void Close() override { opened = false; }
    bool IsOpened() const override { return opened; }
    bool SetData(wxDataObject* data) override { stored.reset(data); return true; }
    bool AddData(wxDataObject* data) override { return SetData(data); }
    void Clear() override { stored.reset(); }
    bool Flush() override { return true; }
    bool IsSupported(const wxDataFormat& format) override
    {
        return stored && stored->IsSupported(format, wxDataObject::Get);
    }
    bool GetData(wxDataObject& data) override
    {
        const auto format = data.GetPreferredFormat(wxDataObject::Set);
        if (!IsSupported(format)) return false;
        std::vector<unsigned char> bytes(stored->GetDataSize(format));
        return stored->GetDataHere(format, bytes.data()) &&
            data.SetData(format, bytes.size(), bytes.data());
    }
};

void TestLogic()
{
    auto mux = ComponentRegistry::Create("MUX");
    Check(mux != nullptr, "MUX is available");
    for (unsigned mask = 0; mask < 8; ++mask)
    {
        for (unsigned i = 0; i < 3; ++i)
            mux->inputs[i].value = (mask & (1u << i)) ? LogicValue::High : LogicValue::Low;
        mux->Evaluate();
        const bool expected = (mask & 4u) ? (mask & 2u) != 0 : (mask & 1u) != 0;
        Check((mux->outputs[0].value == LogicValue::High) == expected, "MUX truth table");
    }
    Circuit circuit;
    InputComponent a, b, select;
    OutputComponent result;
    std::vector<Component*> nodes{ &result, mux.get(), &select, &b, &a };
    for (const auto& [source, input] : { std::pair<Component*, std::size_t>{ &a, 0 },
        { &b, 1 }, { &select, 2 } })
        Check(circuit.Connect({ source, PinType::Output, 0 }, { mux.get(), PinType::Input, input }) ==
            ConnectionResult::Added, "connect MUX input");
    Check(circuit.Connect({ mux.get(), PinType::Output, 0 }, { &result, PinType::Input, 0 }) ==
        ConnectionResult::Added, "connect MUX output");
    for (unsigned mask = 0; mask < 8; ++mask)
    {
        a.outputs[0].value = (mask & 1u) ? LogicValue::High : LogicValue::Low;
        b.outputs[0].value = (mask & 2u) ? LogicValue::High : LogicValue::Low;
        select.outputs[0].value = (mask & 4u) ? LogicValue::High : LogicValue::Low;
        Check(circuit.Evaluate(nodes), "MUX circuit evaluates");
        const auto expected = (mask & 4u) ? b.outputs[0].value : a.outputs[0].value;
        Check(result.inputs[0].value == expected, "MUX connected output");
    }
    auto comparator = ComponentRegistry::Create("COMPARATOR");
    Check(comparator != nullptr, "comparator is available");
    for (unsigned mask = 0; mask < 4; ++mask)
    {
        comparator->inputs[0].value = (mask & 1u) ? LogicValue::High : LogicValue::Low;
        comparator->inputs[1].value = (mask & 2u) ? LogicValue::High : LogicValue::Low;
        comparator->Evaluate();
        Check((comparator->outputs[0].value == LogicValue::High) == (mask == 1), "comparator greater output");
        Check((comparator->outputs[1].value == LogicValue::High) == (mask == 0 || mask == 3), "comparator equal output");
        Check((comparator->outputs[2].value == LogicValue::High) == (mask == 2), "comparator less output");
    }
    for (const auto& type : { "AND", "OR", "NAND", "NOR", "XOR" })
    {
        for (int count : { 2, 3, 5, 16 })
        {
            auto gate = Gate(type, count);
            const unsigned combinations = 1u << count;
            for (unsigned mask = 0; mask < combinations; ++mask)
            {
                int high = 0;
                for (int i = 0; i < count; ++i)
                {
                    const bool bit = (mask & (1u << i)) != 0;
                    gate->inputs[i].value = bit ? LogicValue::High : LogicValue::Low;
                    high += bit;
                }
                const std::string name(type);
                const bool expected = name == "AND" ? high == count : name == "OR" ? high > 0 :
                    name == "NAND" ? high != count : name == "NOR" ? high == 0 : high % 2 == 1;
                gate->Evaluate();
                Check((gate->outputs[0].value == LogicValue::High) == expected, name + " truth table");
            }
            gate->inputs[0].value = LogicValue::High;
            Check(gate->SetInputCount(2), "shrink inputs");
            Check(gate->SetInputCount(16), "grow inputs");
            Check(gate->inputs[0].value == LogicValue::High, "keep existing signal");
            Check(gate->inputs[15].value == LogicValue::Low, "new pin defaults low");
            Check(!gate->SetInputCount(1) && !gate->SetInputCount(17), "reject invalid input count");
            Check(gate->inputs.size() == 16, "invalid count keeps component intact");
        }
    }
    NotGate single;
    Check(!single.SupportsVariableInputs() && !single.SetInputCount(5) && single.inputs.size() == 1,
        "NOT always has one input");
}

void TestCircuit()
{
    for (const auto& type : { "AND", "OR", "NOT", "NAND", "NOR", "XOR" })
    {
        for (int count : { 2, 3, 5, 16 })
        {
            auto gate = Gate(type, count);
            const int pins = static_cast<int>(gate->inputs.size());
            Circuit circuit;
            OutputComponent result, branch;
            NotGate inverse;
            std::vector<std::unique_ptr<InputComponent>> sources;
            // 故意将终点放在节点列表前面，验证计算不依赖元件放置顺序。
            std::vector<Component*> nodes{ &result, &branch, &inverse, gate.get() };
            for (int i = 0; i < pins; ++i)
            {
                sources.push_back(std::make_unique<InputComponent>());
                nodes.push_back(sources.back().get());
                Check(circuit.Connect({ gate.get(), PinType::Input, static_cast<size_t>(i) },
                    { sources.back().get(), PinType::Output, 0 }) == ConnectionResult::Added, "reverse connection order");
            }
            Check(circuit.Connect({ gate.get(), PinType::Output, 0 }, { &result, PinType::Input, 0 }) ==
                ConnectionResult::Added, "connect gate output");
            Check(circuit.Connect({ gate.get(), PinType::Output, 0 }, { &inverse, PinType::Input, 0 }) ==
                ConnectionResult::Added, "output fanout");
            Check(circuit.Connect({ &inverse, PinType::Output, 0 }, { &branch, PinType::Input, 0 }) ==
                ConnectionResult::Added, "multi stage propagation");
            for (unsigned mask : { 0u, 1u, (1u << pins) - 1, 1u << (pins - 1), 0x5555u & ((1u << pins) - 1) })
            {
                int high = 0;
                for (int i = 0; i < pins; ++i)
                {
                    const bool bit = (mask & (1u << i)) != 0;
                    sources[i]->outputs[0].value = bit ? LogicValue::High : LogicValue::Low;
                    high += bit;
                }
                const std::string name(type);
                const bool expected = name == "AND" ? high == pins : name == "OR" ? high > 0 :
                    name == "NOT" ? high == 0 : name == "NAND" ? high != pins : name == "NOR" ? high == 0 : high % 2 == 1;
                Check(circuit.Evaluate(nodes), "acyclic evaluation");
                Check((result.inputs[0].value == LogicValue::High) == expected, name + " network result");
                Check((branch.inputs[0].value == LogicValue::High) != expected, "branch downstream inversion");
                for (int i = 0; i < pins; ++i)
                    Check(gate->inputs[i].value == sources[i]->outputs[0].value, "every pin receives value");
            }
            Check(circuit.Connect({ gate.get(), PinType::Output, 0 }, { &result, PinType::Input, 0 }) ==
                ConnectionResult::Duplicate, "duplicate connection ignored");
            Check(circuit.Connect({ &inverse, PinType::Output, 0 }, { &result, PinType::Input, 0 }) ==
                ConnectionResult::InputOccupied, "reject two drivers");
            Check(circuit.Connect({ gate.get(), PinType::Output, 0 }, { &inverse, PinType::Output, 0 }) ==
                ConnectionResult::SameDirection, "reject output to output");
            Check(circuit.Connect({ gate.get(), PinType::Input, 100 }, { &inverse, PinType::Output, 0 }) ==
                ConnectionResult::InvalidPin, "reject missing pin");
            circuit.RemoveComponent(gate.get());
            Check(circuit.Evaluate(nodes) && result.inputs[0].value == LogicValue::Low, "disconnect clears stale output value");
        }
    }
    Circuit loop;
    NotGate a, b, c;
    Check(loop.Connect({ &a, PinType::Output, 0 }, { &b, PinType::Input, 0 }) == ConnectionResult::Added, "loop setup");
    Check(loop.Connect({ &b, PinType::Output, 0 }, { &a, PinType::Input, 0 }) == ConnectionResult::Cycle, "reject feedback");
    Check(loop.Connect({ &c, PinType::Output, 0 }, { &c, PinType::Input, 0 }) == ConnectionResult::Cycle, "reject self loop");
    Circuit resize;
    InputComponent source;
    AndGate gate(5);
    Check(resize.Connect({ &source, PinType::Output, 0 }, { &gate, PinType::Input, 4 }) == ConnectionResult::Added,
        "connect last configurable input");
    gate.SetInputCount(2);
    resize.PruneInvalidConnections();
    Check(resize.GetConnections().empty(), "removed pin clears attached wire");
}

struct CanvasRegressionAccess
{
static wxBitmap Render(Canvas& canvas)
{
    const wxSize size = canvas.GetClientSize();
    wxBitmap bitmap(size.x, size.y);
    wxMemoryDC dc(bitmap);
    canvas.DrawCanvas(dc, wxRect(wxPoint(0, 0), size));
    dc.SelectObject(wxNullBitmap);
    return bitmap;
}

static void Compare(const wxBitmap& actual, const wxBitmap& expected, const std::string& message)
{
    const wxImage a = actual.ConvertToImage(), b = expected.ConvertToImage();
    Check(a.GetSize() == b.GetSize(), message + " size");
    const size_t bytes = static_cast<size_t>(a.GetWidth()) * a.GetHeight() * 3;
    Check(std::equal(a.GetData(), a.GetData() + bytes, b.GetData()), message);
}

static void RepaintRegion(Canvas& canvas, wxBitmap& bitmap, wxRect dirty)
{
    dirty.Inflate(3);
    wxMemoryDC dc(bitmap);
    wxDCClipper clip(dc, dirty);
    canvas.DrawCanvas(dc, dirty);
}

static void TestCanvas(Canvas& canvas)
{
    for (const auto& type : { "AND", "OR", "NOT", "NAND", "NOR", "XOR" })
    {
        for (int count : { 2, 5, 16 })
        {
            auto gate = Gate(type, count);
            struct BorrowedCleanup
            {
                Canvas& canvas;
                ~BorrowedCleanup() { canvas.m_components.clear(); canvas.m_selectedIndex = canvas.m_pressedIndex = -1; }
            } cleanup{ canvas };
            canvas.m_components = { { gate.get(), 200, 140 } };
            canvas.m_selectedIndex = 0;
            const auto& pc = canvas.m_components[0];
            const wxRect bounds = canvas.GetComponentRect(pc);
            const auto geometry = canvas.GetGateGeometry(*gate);
            Check(geometry.inputs.size() == gate->inputs.size(), "rendered input count");
            Check(bounds.Contains(pc.x + geometry.outputX, pc.y + geometry.height / 2), "output hit range");
            for (const auto& pin : geometry.inputs)
            {
                Check(pin.x % 20 == 0 && pin.y % 20 == 0, "pin grid alignment");
                Check(canvas.HitTest(pc.x + pin.x, pc.y + pin.y) == 0, "all input pins selectable");
            }
            Check(canvas.HitTest(pc.x + 30, pc.y + geometry.height - 1) == 0, "bottom of gate selectable");
            wxBitmap isolated(800, 700);
            {
                wxMemoryDC dc(isolated);
                dc.SetBackground(*wxWHITE_BRUSH);
                dc.Clear();
                canvas.DrawGate(dc, pc);
            }
            const wxImage image = isolated.ConvertToImage();
            int bluePins = 0;
            for (int y = 0; y < image.GetHeight(); ++y)
            {
                bool blueOnRow = false;
                for (int x = 0; x < image.GetWidth(); ++x)
                {
                    const bool ink = image.GetRed(x, y) != 255 || image.GetGreen(x, y) != 255 ||
                        image.GetBlue(x, y) != 255;
                    Check(!ink || bounds.Contains(x, y), std::string(type) + " ink outside hit/refresh range");
                    if (image.GetBlue(x, y) > 150 && image.GetBlue(x, y) > image.GetRed(x, y) + 60 && image.GetBlue(x, y) > image.GetGreen(x, y) + 60)
                        blueOnRow = true;
                }
                // 每个蓝点的中心行相隔至少一格，只在已知引脚中心行计数。
                if (blueOnRow && std::any_of(geometry.inputs.begin(), geometry.inputs.end(),
                    [&](const wxPoint& p) { return pc.y + p.y == y; })) ++bluePins;
            }
            Check(bluePins == gate->inputs.size(), "actual blue pin count");
            auto previous = Render(canvas);
            canvas.m_pressedIndex = 0;
            canvas.m_dragOffset = wxPoint(0, 0);
            canvas.MoveDraggedComponent(wxPoint(350, 220), false);
            RepaintRegion(canvas, previous, bounds.Union(canvas.GetComponentRect(canvas.m_components[0])));
            Compare(previous, Render(canvas), std::string(type) + " drag leaves stale pixels");
            if (gate->SupportsVariableInputs())
            {
                previous = Render(canvas);
                const wxRect old = canvas.GetComponentRect(canvas.m_components[0]);
                canvas.SetGateInputCount(count == 16 ? 2 : 16);
                RepaintRegion(canvas, previous, old.Union(canvas.GetComponentRect(canvas.m_components[0])));
                Compare(previous, Render(canvas), std::string(type) + " resize leaves stale pixels");
            }
            Check(canvas.CopySelection() && canvas.PasteSelection(), "parameterized copy/paste");
            Component* copy = canvas.m_components.back().comp;
            Check(copy->inputs.size() == gate->inputs.size() && copy->outputs.size() == gate->outputs.size(),
                "copy preserves pin counts");
            for (size_t i = 0; i < gate->inputs.size(); ++i)
                Check(copy->inputs[i].value == gate->inputs[i].value, "copy preserves signals");
            delete copy;
            canvas.m_components.clear();
            canvas.m_selectedIndex = canvas.m_pressedIndex = -1;
        }
    }
}

static void TestPorts(Canvas& canvas)
{
    struct Cleanup
    {
        Canvas& canvas;
        ~Cleanup()
        {
            canvas.m_circuit = Circuit{};
            for (const auto& pc : canvas.m_components) delete pc.comp;
            canvas.m_components.clear();
            canvas.m_pendingWire.reset();
            canvas.m_selectedIndex = canvas.m_pressedIndex = canvas.m_selectedWireIndex = -1;
            g_selectedType.Clear();
        }
    } cleanup{ canvas };
    auto* input = new InputComponent();
    auto* output = new OutputComponent();
    canvas.m_components = { { input, 100, 100 }, { output, 400, 180 } };
    const PinReference source{ input, PinType::Output, 0 }, sink{ output, PinType::Input, 0 };
    Check(canvas.GetPinPosition(source) == wxPoint(140, 120), "input node sits on right box edge");
    Check(canvas.GetPinPosition(sink) == wxPoint(400, 200), "output node sits on left box edge");
    for (const auto& pc : canvas.m_components)
    {
        const PinReference pin = pc.comp == input ? source : sink;
        for (const wxPoint offset : { wxPoint(20, 20), wxPoint(1, 1), wxPoint(39, 1),
            wxPoint(1, 39), wxPoint(39, 39) })
            Check(canvas.HitTestPin(wxPoint(pc.x, pc.y) + offset) == pin, "entire port box connects");
        Check(!canvas.HitTestPin(wxPoint(pc.x + 60, pc.y + 20)), "old protruding port endpoint removed");
        Check(canvas.HitTest(pc.x + 60, pc.y + 20) == -1, "old protruding port body hit removed");
        for (const LogicValue value : { LogicValue::Low, LogicValue::High })
        {
            wxBitmap isolated(800, 700);
            {
                wxMemoryDC dc(isolated);
                dc.SetBackground(*wxWHITE_BRUSH);
                dc.Clear();
                if (pc.comp == input) canvas.DrawInput(dc, pc.x, pc.y, value);
                else canvas.DrawOutput(dc, pc.x, pc.y, value);
            }
            const wxImage image = isolated.ConvertToImage();
            const wxRect bounds = canvas.GetComponentRect(pc);
            for (int y = 0; y < image.GetHeight(); ++y)
                for (int x = 0; x < image.GetWidth(); ++x)
                {
                    const bool ink = image.GetRed(x, y) != 255 || image.GetGreen(x, y) != 255 || image.GetBlue(x, y) != 255;
                    Check(!ink || bounds.Contains(x, y), "port ink stays within hit and refresh bounds");
                    if (x > pc.x + 44)
                        Check(!ink, "port renders no protruding lead");
                }
        }
    }
    g_selectedType = "WIRE";
    canvas.HandleWireClick(wxPoint(120, 120));
    Check(canvas.m_pendingWire == source && canvas.m_wirePreview == wxPoint(140, 120),
        "box center starts preview at box edge");
    canvas.HandleWireClick(wxPoint(420, 200));
    Check(!canvas.m_pendingWire && canvas.m_circuit.GetConnections().size() == 1,
        "output box center completes connection");
    canvas.m_selectedIndex = 0;
    Check(canvas.ToggleSelectedInput(), "edit the input design stimulus");
    Check(output->inputs[0].value == LogicValue::High, "box connection propagates signal");
    g_selectedType.Clear();
    canvas.m_selectedWireIndex = -1;
    for (const int index : { 0, 1 })
    {
        canvas.m_selectedIndex = canvas.m_pressedIndex = index;
        canvas.m_dragOffset = wxPoint();
        const wxRect before = canvas.GetComponentUpdateRect(canvas.m_components[index]);
        auto partial = Render(canvas);
        canvas.MoveDraggedComponent(index == 0 ? wxPoint(160, 260) : wxPoint(520, 340), false);
        RepaintRegion(canvas, partial, before.Union(canvas.GetComponentUpdateRect(canvas.m_components[index])));
        Compare(partial, Render(canvas), "dragging port leaves no box or wire residue");
        const auto path = canvas.GetWirePath(canvas.m_circuit.GetConnections()[0]);
        Check(path.front() == wxPoint(canvas.m_components[0].x + 40, canvas.m_components[0].y + 20) &&
            path.back() == wxPoint(canvas.m_components[1].x, canvas.m_components[1].y + 20),
            "dragged connection stays on both box edges");
    }
}

static void TestWiring(Canvas& canvas)
{
    struct Cleanup
    {
        Canvas& canvas;
        ~Cleanup()
        {
            canvas.m_circuit = Circuit{};
            for (const auto& pc : canvas.m_components) delete pc.comp;
            canvas.m_components.clear();
            canvas.m_pendingWire.reset();
            canvas.m_selectedIndex = canvas.m_pressedIndex = canvas.m_selectedWireIndex = -1;
        }
    } cleanup{ canvas };
    auto* a = new InputComponent();
    auto* b = new InputComponent();
    auto* gate = new AndGate(5);
    auto* output = new OutputComponent();
    canvas.m_components = { { a, 40, 80 }, { b, 40, 200 }, { gate, 300, 120 }, { output, 600, 160 } };
    g_selectedType = "WIRE";
    const auto connect = [&](PinReference first, PinReference second) {
        const wxPoint firstPoint = canvas.GetPinPosition(first), secondPoint = canvas.GetPinPosition(second);
        Check(canvas.HitTestPin(firstPoint) == first && canvas.HitTestPin(secondPoint) == second,
            "pin hit test resolves real endpoints");
        canvas.HandleWireClick(firstPoint);
        Check(canvas.m_pendingWire.has_value(), "wire starts at pin");
        canvas.HandleWireClick(secondPoint);
        Check(!canvas.m_pendingWire, "wire completes at pin");
    };
    connect({ a, PinType::Output, 0 }, { gate, PinType::Input, 4 });
    connect({ b, PinType::Output, 0 }, { gate, PinType::Input, 0 });
    for (size_t i : { 1u, 2u, 3u }) connect({ gate, PinType::Input, i }, { a, PinType::Output, 0 });
    connect({ gate, PinType::Output, 0 }, { output, PinType::Input, 0 });
    Check(canvas.m_circuit.GetConnections().size() == 6, "all configurable input pins connect");
    canvas.m_selectedIndex = 0;
    Check(canvas.ToggleSelectedInput(), "edit source A design stimulus");
    canvas.m_selectedIndex = 1;
    Check(canvas.ToggleSelectedInput(), "edit source B design stimulus");
    Check(output->inputs[0].value == LogicValue::High, "canvas receives propagated result");
    g_selectedType.Clear();
    // 走实际鼠标释放处理，验证点击输入端口触发重算而非只更新其标签。
    canvas.m_pressedIndex = 0;
    canvas.m_togglePending = true;
    canvas.m_pressPosition = wxPoint(60, 100);
    wxMouseEvent release(wxEVT_LEFT_UP);
    release.SetPosition(canvas.m_pressPosition);
    canvas.OnLeftUp(release);
    Check(a->outputs[0].value == LogicValue::Low && output->inputs[0].value == LogicValue::Low,
        "input click updates downstream result");
    const auto sourcePath = canvas.GetWirePath(canvas.m_circuit.GetConnections()[0]);
    const wxPoint onWire((sourcePath[0].x + sourcePath[1].x) / 2,
        (sourcePath[0].y + sourcePath[1].y) / 2);
    Check(canvas.HitTestWire(onWire) >= 0, "wire selectable");
    Check(Wire::HitTest(sourcePath, sourcePath[1]), "wire bend selectable");
    for (const auto& connection : canvas.m_circuit.GetConnections())
    {
        const auto path = canvas.GetWirePath(connection);
        Check(path.front() == canvas.GetPinPosition(connection.output) &&
            path.back() == canvas.GetPinPosition(connection.input), "wire follows exact pin positions");
        for (size_t i = 1; i < path.size(); ++i)
            Check(path[i].x == path[i - 1].x || path[i].y == path[i - 1].y, "orthogonal wire path");
    }
    canvas.m_selectedIndex = canvas.m_pressedIndex = 2;
    canvas.m_selectedWireIndex = -1;
    canvas.m_dragOffset = wxPoint(0, 0);
    const wxRect before = canvas.GetComponentUpdateRect(canvas.m_components[2]);
    wxBitmap partial = Render(canvas);
    canvas.MoveDraggedComponent(wxPoint(400, 300), false);
    RepaintRegion(canvas, partial, before.Union(canvas.GetComponentUpdateRect(canvas.m_components[2])));
    Compare(partial, Render(canvas), "dragging wired gate leaves residual wire pixels");
    canvas.SelectWire(1);
    Check(canvas.DeleteSelection(), "Delete removes selected wire");
    Check(canvas.m_circuit.GetConnections().size() == 5 && gate->inputs[0].value == LogicValue::Low,
        "wire deletion disconnects and clears input");
    canvas.m_selectedIndex = 2;
    canvas.SetGateInputCount(2);
    Check(canvas.m_circuit.GetConnections().size() == 2, "pin count reduction cleans deleted connections");
    canvas.DeleteItem(2, -1);
    Check(canvas.m_circuit.GetConnections().empty() && output->inputs[0].value == LogicValue::Low,
        "component deletion removes all attached wires and stale values");
    canvas.m_pendingWire = PinReference{ a, PinType::Output, 0 };
    wxKeyEvent escape(wxEVT_CHAR_HOOK);
    escape.m_keyCode = WXK_ESCAPE;
    canvas.OnKeyDown(escape);
    Check(!canvas.m_pendingWire, "Esc cancels unfinished wire");
}

static void TestRotations(Canvas& canvas)
{
    for (const auto& type : { "AND", "OR", "NOT", "NAND", "NOR", "XOR", "INPUT", "OUTPUT" })
    {
        canvas.ClearDocument();
        Component* component = std::string(type) == "INPUT" ? static_cast<Component*>(new InputComponent()) :
            std::string(type) == "OUTPUT" ? static_cast<Component*>(new OutputComponent()) : Gate(type, 5).release();
        canvas.m_components.push_back({ component, 300, 140, 1 });
        canvas.m_selectedIndex = 0;
        const auto initial = Render(canvas);
        const wxPoint center = wxPoint(300, 140) + canvas.GetComponentCenter(canvas.m_components[0]);
        const auto checkPins = [&](const wxImage& image, PinType direction) {
            const auto& pins = direction == PinType::Input ? component->inputs : component->outputs;
            for (size_t i = 0; i < pins.size(); ++i)
            {
                const PinReference pin{ component, direction, i };
                const wxPoint point = canvas.GetPinPosition(pin);
                Check(canvas.HitTestPin(point) == pin, "rotated pin is connectable");
                Check(canvas.GetComponentRect(canvas.m_components[0]).Contains(point), "rotated pin within component bounds");
                const int r = image.GetRed(point.x, point.y), g = image.GetGreen(point.x, point.y), b = image.GetBlue(point.x, point.y);
                Check(direction == PinType::Input ? (b > 150 && b > r + 60 && b > g + 40) :
                    (r > 160 && r > g + 60 && r > b + 60), "drawn terminal agrees with rotated hit position");
            }
        };
        for (const int angle : { 90, 180, 270, 0 })
        {
            Check(canvas.RotateSelection(90) && canvas.GetSelectedRotation() == angle, "all components rotate through four directions");
            const auto& pc = canvas.m_components[0];
            Check(wxPoint(pc.x, pc.y) + canvas.GetComponentCenter(pc) == center, "rotation keeps component center");
            wxBitmap isolated(800, 700);
            {
                wxMemoryDC dc(isolated);
                dc.SetBackground(*wxWHITE_BRUSH);
                dc.Clear();
                canvas.DrawPlacedComponent(dc, pc);
            }
            const auto image = isolated.ConvertToImage();
            checkPins(image, PinType::Input);
            checkPins(image, PinType::Output);
            const auto bounds = canvas.GetComponentRect(pc);
            for (int y = 0; y < image.GetHeight(); ++y)
                for (int x = 0; x < image.GetWidth(); ++x)
                {
                    const bool ink = image.GetRed(x, y) != 255 || image.GetGreen(x, y) != 255 || image.GetBlue(x, y) != 255;
                    Check(!ink || bounds.Contains(x, y), "rotated ink stays in hit and refresh bounds");
                }
        }
        Compare(Render(canvas), initial, "four rotations return exact component pixels");
        Check(canvas.RotateSelection(-90) && canvas.GetSelectedRotation() == 270, "counterclockwise rotation");
        canvas.m_pressedIndex = 0;
        canvas.m_dragOffset = wxPoint();
        const auto before = canvas.GetComponentUpdateRect(canvas.m_components[0]);
        auto partial = Render(canvas);
        canvas.MoveDraggedComponent(wxPoint(320, 160), false);
        RepaintRegion(canvas, partial, before.Union(canvas.GetComponentUpdateRect(canvas.m_components[0])));
        Compare(partial, Render(canvas), "rotated component drag leaves no stale pixels");
        canvas.CancelMouseInteraction();
        Check(canvas.CopySelection() && canvas.PasteSelection(), "rotated component copy paste");
        Check(canvas.m_components.back().rotation == 270 && canvas.m_components.back().comp->name == type,
            "clipboard preserves angle and component type");
        Check(canvas.Undo() && canvas.m_components.size() == 1 && canvas.m_components[0].rotation == 270,
            "undo paste preserves original rotation");
        canvas.m_selectedIndex = 0;
        Check(canvas.RotateSelection(90) && canvas.Undo() && canvas.m_components[0].rotation == 270,
            "undo rotation restores angle");
    }
    canvas.ClearDocument();
    auto* tall = new NorGate(16);
    canvas.m_components.push_back({ tall, 300, 140, 1, 90 });
    canvas.m_selectedIndex = 0;
    const auto geometry = canvas.GetGateGeometry(*tall);
    const auto bounds = canvas.GetComponentRect(canvas.m_components[0]);
    Check(bounds.width == geometry.height + 11 && bounds.height == geometry.outputX - geometry.left + 11,
        "tall rotated gate swaps selection dimensions");
    Check(!canvas.RotateSelection(45), "only quarter turn rotation accepted");
    canvas.ClearDocument();
}

static void TestWireGeometry()
{
    const std::array<wxPoint, 4> directions = { wxPoint(1, 0), wxPoint(0, 1), wxPoint(-1, 0), wxPoint(0, -1) };
    const auto checkPath = [](const Wire::Path& path, wxPoint source, wxPoint target, wxPoint out, wxPoint in) {
        Check(path.size() >= 2 && path.front() == source && path.back() == target, "routed endpoints exist for every orientation");
        for (size_t i = 1; i < path.size(); ++i)
            Check(path[i] != path[i-1] && (path[i].x == path[i-1].x || path[i].y == path[i-1].y),
                "routing orientation matrix stays orthogonal");
        const wxPoint first = path[1] - path.front(), last = path[path.size()-2] - path.back();
        Check(first.x * out.y == first.y * out.x && first.x * out.x + first.y * out.y > 0,
            "route leaves output in rotated pin direction");
        Check(last.x * in.y == last.y * in.x && last.x * in.x + last.y * in.y > 0,
            "route enters input in rotated pin direction");
    };
    for (const auto out : directions)
        for (const auto in : directions)
            for (const auto target : { wxPoint(500, 360), wxPoint(100, 80), wxPoint(200, 200), wxPoint(200, 400), wxPoint(400, 200) })
            {
                const auto path = Wire::Route(wxPoint(200, 200), target, 20, out, in);
                checkPath(path, wxPoint(200, 200), target, out, in);
                const auto moved = Wire::Reanchor(path, wxPoint(220, 240), target + wxPoint(20, 40), 20, out, in);
                checkPath(moved, wxPoint(220, 240), target + wxPoint(20, 40), out, in);
            }
    const Wire::Path manual = { {100, 100}, {120, 100}, {120, 200}, {480, 200}, {480, 100}, {500, 100} };
    for (size_t segment : { size_t(0), size_t(2), manual.size() - 2 })
    {
        const auto shifted = Wire::MoveSegment(manual, segment, wxPoint(0, 60));
        checkPath(shifted, manual.front(), manual.back(), wxPoint(1, 0), wxPoint(-1, 0));
        Check(shifted != manual, "first, middle and last wire segments can all be moved");
    }
    const auto moved = Wire::Reanchor(manual, wxPoint(100, 140), wxPoint(500, 160));
    checkPath(moved, wxPoint(100, 140), wxPoint(500, 160), wxPoint(1, 0), wxPoint(-1, 0));
    Check(Wire::HitTest(moved, wxPoint(300, 200), 0), "moving endpoints preserves manual middle line position");
    const wxRect obstacle(270, 170, 80, 60);
    const auto avoided = Wire::RouteAround({200, 200}, {500, 200}, {obstacle});
    checkPath(avoided, {200, 200}, {500, 200}, {1, 0}, {-1, 0});
    for (std::size_t i = 1; i < avoided.size(); ++i)
    {
        const auto a = avoided[i - 1], b = avoided[i];
        Check(!(a.y == b.y && a.y >= obstacle.GetTop() && a.y <= obstacle.GetBottom() &&
            std::max(a.x, b.x) >= obstacle.GetLeft() && std::min(a.x, b.x) <= obstacle.GetRight()) &&
            !(a.x == b.x && a.x >= obstacle.GetLeft() && a.x <= obstacle.GetRight() &&
            std::max(a.y, b.y) >= obstacle.GetTop() && std::min(a.y, b.y) <= obstacle.GetBottom()),
            "automatic schematic wire avoids component body");
    }
}

static void TestPcbAutoRoute()
{
    wxFileName fixture(wxFileName(wxString::FromUTF8(__FILE__)).GetPath() + wxFILE_SEP_PATH + wxT("..") +
        wxFILE_SEP_PATH + wxT("examples") + wxFILE_SEP_PATH + wxT("autoroute_validation.kicad_pcb"));
    fixture.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE);
    PcbDocument actual;
    wxString actualError;
    Check(KiCadPcbImporter::Load(fixture.GetFullPath(), actual, actualError),
        "KiCad-generated autoroute fixture imports");
    Check(actual.footprints.size() == 3 && actual.tracks.empty(),
        "autoroute fixture has three pads and no pre-existing tracks");
    int signalNet = 0;
    for (const auto& [id, name] : actual.nets) if (name == "AUTO_ROUTE") signalNet = id;
    Check(signalNet > 0, "autoroute fixture signal is listed as a network");
    PcbRouteProposal actualRoute;
    std::string actualReason;
    Check(PcbAutoRouter::Propose(actual, signalNet, actualRoute, actualReason),
        "KiCad-generated fixture produces a route proposal");
    std::string actualCopy;
    Check(PcbAutoRouter::AddToCopy(actual, actualRoute, actualCopy, actualReason),
        "KiCad-generated fixture serializes route");
    PcbDocument actualReloaded;
    Check(KiCadPcbImporter::Parse(actualCopy, actualReloaded, actualError) &&
        actualReloaded.tracks.size() == actualRoute.path.size() - 1,
        "routed KiCad-generated fixture reimports");

    wxFileName multiFixture(wxFileName(wxString::FromUTF8(__FILE__)).GetPath() + wxFILE_SEP_PATH + wxT("..") +
        wxFILE_SEP_PATH + wxT("examples") + wxFILE_SEP_PATH + wxT("autoroute_multi_validation.kicad_pcb"));
    multiFixture.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE);
    PcbDocument multiActual;
    Check(KiCadPcbImporter::Load(multiFixture.GetFullPath(), multiActual, actualError) &&
        multiActual.footprints.size() == 6 && multiActual.tracks.empty(),
        "KiCad-generated multi-network fixture imports");
    PcbRouteBatch actualBatch;
    Check(PcbAutoRouter::ProposeAll(multiActual, actualBatch, actualReason) &&
        actualBatch.routes.size() == 3 && actualBatch.skipped.empty(),
        "KiCad-generated board routes three pads and a second network");
    Check(PcbAutoRouter::AddToCopy(multiActual, actualBatch.routes, actualCopy, actualReason) &&
        KiCadPcbImporter::Parse(actualCopy, actualReloaded, actualError),
        "KiCad-generated multi-network result reimports");
    std::size_t actualSegments = 0;
    for (const auto& route : actualBatch.routes) actualSegments += route.path.size() - 1;
    Check(actualReloaded.tracks.size() == actualSegments,
        "all proposed multi-network copper segments survive export");

    wxFileName classFixture(wxFileName(wxString::FromUTF8(__FILE__)).GetPath() + wxFILE_SEP_PATH + wxT("..") +
        wxFILE_SEP_PATH + wxT("examples") + wxFILE_SEP_PATH + wxT("autoroute_class_demo.kicad_pcb"));
    classFixture.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE);
    PcbDocument classBoard;
    Check(KiCadPcbImporter::Load(classFixture.GetFullPath(), classBoard, actualError),
        "KiCad classroom board imports");
    Check(classBoard.footprints.size() == 29 && classBoard.tracks.empty(),
        "classroom board contains five nets and obstacle pads");
    PcbRouteBatch classBatch;
    Check(PcbAutoRouter::ProposeAll(classBoard, classBatch, actualReason),
        "classroom board produces batch routes");
    Check(classBatch.routes.size() == 11 && classBatch.skipped.empty(),
        "all five classroom nets connect every pad");
    std::string classCopy;
    Check(PcbAutoRouter::AddToCopy(classBoard, classBatch.routes, classCopy, actualReason),
        "classroom routed board serializes");
    PcbDocument classReloaded;
    Check(KiCadPcbImporter::Parse(classCopy, classReloaded, actualError),
        "classroom routed board reimports");
    if (const char* exportPath = std::getenv("WX_DEMO_CLASS_ROUTE_EXPORT"))
    {
        std::ofstream output(exportPath, std::ios::binary);
        output.write(classCopy.data(), static_cast<std::streamsize>(classCopy.size()));
        Check(output.good(), "write classroom route for KiCad DRC");
    }
    if (const char* exportPath = std::getenv("WX_DEMO_ROUTE_EXPORT"))
    {
        std::ofstream output(exportPath, std::ios::binary);
        output.write(actualCopy.data(), static_cast<std::streamsize>(actualCopy.size()));
        Check(output.good(), "write optional routed board for KiCad DRC");
    }

    PcbDocument board;
    board.version = 20211014;
    board.nets = {{0, ""}, {1, "SIGNAL"}, {2, "BLOCK"}, {3, "SECOND"}};
    board.originalSource = "(kicad_pcb (version 20211014) (generator wx_demo_test) "
        "(general (thickness 1.6)) (paper \"A4\") "
        "(layers (0 \"F.Cu\" signal) (31 \"B.Cu\" signal) (44 \"Edge.Cuts\" user)) "
        "(setup (pad_to_mask_clearance 0)) (net 0 \"\") (net 1 \"SIGNAL\") (net 2 \"BLOCK\") (net 3 \"SECOND\") "
        "(gr_rect (start 0 0) (end 20 20) (stroke (width 0.1) (type solid)) (fill no) (layer \"Edge.Cuts\")))";
    PcbGraphic edge; edge.kind = PcbGraphicKind::Rect; edge.layer = "Edge.Cuts";
    edge.points = {{0, 0}, {20, 20}}; board.graphics.push_back(edge);
    auto addPad = [&](int net, double x, double y) {
        PcbFootprint footprint;
        PcbPad pad; pad.net = net; pad.position = {x, y}; pad.size = {1, 1}; pad.layers = {"F.Cu"};
        footprint.pads.push_back(pad); board.footprints.push_back(footprint);
    };
    addPad(1, 3, 10); addPad(1, 17, 10); addPad(2, 10, 10);
    PcbRouteProposal proposal; std::string error;
    Check(PcbAutoRouter::Propose(board, 1, proposal, error), "two-pad PCB net routes around foreign pad");
    Check(proposal.path.front() == PcbPoint{3, 10} && proposal.path.back() == PcbPoint{17, 10} &&
        proposal.path.size() > 2, "PCB route connects pads and detours around obstacle");
    std::string source;
    Check(PcbAutoRouter::AddToCopy(board, proposal, source, error), "PCB route serializes to copy");
    PcbDocument parsed; wxString parseError;
    Check(KiCadPcbImporter::Parse(source, parsed, parseError) &&
        parsed.tracks.size() == proposal.path.size() - 1, "routed PCB copy reimports with all segments");
    board.footprints[0].pads[0].layers.push_back("B.Cu");
    board.footprints[1].pads[0].layers.push_back("B.Cu");
    PcbZone frontZone; frontZone.layers = {"F.Cu"}; board.zones.push_back(frontZone);
    Check(PcbAutoRouter::Propose(board, 1, proposal, error) && proposal.layer == "B.Cu",
        "router retries another common copper layer when front copper is unavailable");
    board.zones.clear();
    board.footprints[0].pads[0].layers = {"F.Cu"};
    board.footprints[1].pads[0].layers = {"F.Cu"};

    addPad(1, 3, 15);
    addPad(3, 3, 3); addPad(3, 17, 3);
    std::vector<PcbRouteProposal> multi;
    Check(PcbAutoRouter::ProposeNet(board, 1, multi, error) && multi.size() == 2,
        "three-pad net creates two connected paths");
    Check(PcbAutoRouter::AddToCopy(board, multi, source, error) &&
        KiCadPcbImporter::Parse(source, parsed, parseError), "multi-pad net exports and reimports");
    PcbDocument sequential = board;
    for (const auto& route : multi)
        for (std::size_t i = 1; i < route.path.size(); ++i)
            sequential.tracks.push_back({route.path[i - 1], route.path[i], std::nullopt,
                route.width, route.layer, route.net});
    std::vector<PcbRouteProposal> secondNet;
    Check(PcbAutoRouter::ProposeNet(sequential, 3, secondNet, error) && secondNet.size() == 1,
        "next selected network routes around the first network's new copper");
    PcbRouteBatch batch;
    Check(PcbAutoRouter::ProposeAll(board, batch, error) && batch.routes.size() == 3 &&
        batch.skipped.empty(), "batch routes a three-pad net and a second network");
    Check(PcbAutoRouter::AddToCopy(board, batch.routes, source, error) &&
        KiCadPcbImporter::Parse(source, parsed, parseError), "multi-network board exports and reimports");
    std::size_t expectedSegments = 0;
    for (const auto& route : batch.routes) expectedSegments += route.path.size() - 1;
    Check(parsed.tracks.size() == expectedSegments, "every batch route segment survives KiCad import");
    board.nets[4] = "NO_COMMON_LAYER";
    addPad(4, 5, 18); addPad(4, 15, 18);
    board.footprints.back().pads[0].layers = {"B.Cu"};
    Check(PcbAutoRouter::ProposeAll(board, batch, error) && batch.routes.size() == 3 &&
        batch.skipped.size() == 1 && batch.skipped[0].first == 4,
        "batch keeps successful networks and reports an unsupported one");
}

static void TestWireEditing(Canvas& canvas)
{
    canvas.ClearDocument();
    g_selectedType.Clear();
    CircuitDocument document;
    document.components = { {1, "INPUT", 100, 100, 0, true}, {2, "OUTPUT", 500, 100, 1, false} };
    document.wires = { {1, 0, 2, 0} };
    wxString error;
    Check(canvas.ImportDocument(document, error), "wire edit fixture imports");
    const auto begin = [&](wxPoint point) {
        wxMouseEvent down(wxEVT_LEFT_DOWN);
        down.SetPosition(point);
        canvas.OnLeftDown(down);
        Check(canvas.IsDraggingWire(), "selection click starts editable line segment");
    };
    const auto finish = [&](wxPoint point) {
        wxMouseEvent up(wxEVT_LEFT_UP);
        up.SetPosition(point);
        canvas.OnLeftUp(up);
        Check(!canvas.IsDraggingWire(), "mouse release finishes wire drag");
    };
    begin(wxPoint(300, 120));
    canvas.UpdateWireDrag(wxPoint(300, 200));
    finish(wxPoint(300, 200));
    Check(canvas.IsModified() && canvas.CanResetWireRoute(), "line drag is persistent and resettable");
    auto path = canvas.GetWirePath(canvas.m_circuit.GetConnections()[0]);
    Check(path.front() == wxPoint(140, 120) && path.back() == wxPoint(500, 120), "drag retains both terminal nodes");
    Check(Wire::HitTest(path, wxPoint(300, 200), 0), "straight connection can move to another row");
    const auto edited = canvas.ExportDocument();
    Check(!edited.wires[0].route.empty(), "custom routing exported");
    Check(canvas.Undo() && !canvas.IsModified() && canvas.ExportDocument().wires[0].route.empty(),
        "one undo restores automatic route and saved state");
    Check(!canvas.CanUndo(), "wire drag produces exactly one undo entry");
    Check(canvas.ImportDocument(edited, error), "manual route roundtrip");
    canvas.SelectWire(0);
    begin(wxPoint(300, 200));
    canvas.UpdateWireDrag(wxPoint(300, 280));
    wxKeyEvent escape(wxEVT_CHAR_HOOK);
    escape.m_keyCode = WXK_ESCAPE;
    canvas.OnKeyDown(escape);
    Check(!canvas.IsDraggingWire() && !canvas.IsModified() && canvas.ExportDocument().wires[0].route == edited.wires[0].route,
        "Esc cancels line drag without changing saved route");
    canvas.m_selectedIndex = 0;
    canvas.m_selectedWireIndex = -1;
    Check(canvas.RotateSelection(90), "wired source rotation");
    path = canvas.GetWirePath(canvas.m_circuit.GetConnections()[0]);
    Check(path.front() == wxPoint(120, 140) && path.back() == wxPoint(500, 120), "wire follows rotated terminal");
    for (size_t i = 1; i < path.size(); ++i)
        Check(path[i].x == path[i-1].x || path[i].y == path[i-1].y, "rotated manual route remains orthogonal");
    Check(canvas.m_components[1].comp->inputs[0].value == LogicValue::High, "rotating routed source retains logic signal");
    canvas.SelectWire(0);
    Check(canvas.ResetSelectedWireRoute() && canvas.m_circuit.GetConnections()[0].route.empty(), "reset returns automatic routing");
    Check(canvas.Undo() && !canvas.m_circuit.GetConnections()[0].route.empty(), "reset custom route can be undone");
    Check(canvas.ImportDocument(document, error), "free wire placement fixture");
    canvas.SetSnapEnabled(false);
    begin(wxPoint(300, 120));
    canvas.UpdateWireDrag(wxPoint(300, 157));
    finish(wxPoint(300, 157));
    Check(Wire::HitTest(canvas.GetWirePath(canvas.m_circuit.GetConnections()[0]), wxPoint(300, 157), 0),
        "disabling snapping allows pixel-level wire placement");
    canvas.SetSnapEnabled(true);
    canvas.ClearDocument();
    canvas.SetGridVisible(false);
    auto plain = Render(canvas).ConvertToImage();
    Check(plain.GetRed(20, 30) == plain.GetRed(21, 30) && plain.GetBlue(20, 30) == plain.GetBlue(21, 30),
        "hidden grid removes line pixels");
    canvas.SetGridVisible(true);
    auto grid = Render(canvas).ConvertToImage();
    Check(grid.GetRed(20, 30) != grid.GetRed(21, 30), "grid toggle regenerates cached lines");
    canvas.SetSnapEnabled(false);
    Check(canvas.SnapToGrid(37) == 37, "free placement disables snapping");
    canvas.SetSnapEnabled(true);
    Check(canvas.SnapToGrid(37) == 20, "grid snapping can be restored");
}

static void TestProperties(Canvas& canvas, PropertyPanel& properties)
{
    canvas.SetSelectionCallback([&](const Component* component, int x, int y) {
        if (component) properties.ShowComponent(component, x, y);
        else properties.ShowTool(g_selectedType, canvas.GetTextFontSize(), canvas.GetGateInputCount());
    });
    properties.SetGateInputCountCallback([&](int count) { canvas.SetGateInputCount(count); });
    g_selectedType = "AND";
    properties.ShowTool("AND", 14, 2);
    Check(properties.m_gateSettings->IsShown(), "tool parameter visible");
    wxCommandEvent edit(wxEVT_TEXT, properties.m_gateInputCount->GetId());
    edit.SetString("5");
    properties.m_gateInputCount->GetEventHandler()->ProcessEvent(edit);
    Check(canvas.GetGateInputCount() == 5 && properties.m_gateInputCount->GetValue() == 5,
        "editable default parameter and preview");
    auto gate = Gate("AND", 2);
    canvas.m_components = { { gate.get(), 200, 100 } };
    canvas.m_selectedIndex = 0;
    properties.ShowComponent(gate.get(), 200, 100);
    edit.SetString("16");
    properties.m_gateInputCount->GetEventHandler()->ProcessEvent(edit);
    Check(gate->inputs.size() == 16 && properties.m_gateInputCount->GetValue() == 16,
        "selected gate parameter");
    NotGate single;
    properties.ShowComponent(&single, 0, 0);
    Check(!properties.m_gateSettings->IsShown(), "NOT parameter hidden");
    properties.ShowTextBox(wxRect(0, 0, 100, 60), 14);
    Check(properties.m_textSettings->IsShown() && !properties.m_gateSettings->IsShown(),
        "text controls remain independent");
    canvas.m_components.clear();
    canvas.m_selectedIndex = -1;
    canvas.SetSelectionCallback({});
}

};

int main(int argc, char** argv)
{
    if (!wxEntryStart(argc, argv) || !wxTheApp->CallOnInit()) return 2;
    int result = 0;
    try
    {
        if (argc > 1 && std::string(argv[1]) == "--routing-only")
        {
            CanvasRegressionAccess::TestWireGeometry();
            CanvasRegressionAccess::TestPcbAutoRoute();
            std::cout << "PASS: schematic obstacle avoidance and PCB route/export round trip\n";
            wxTheApp->OnExit(); wxEntryCleanup();
            return 0;
        }
        TestComponentRegistry();
        TestRegistryToolbox();
        RunTopologyRegression();
        SnapshotRegression::Run();
        TimingRegression::Run();
        TestLogic();
        TestCircuit();
        SimulationUiRegressionAccess::Run();
        RotationButtonRegressionAccess::Run();
        TestInputWaveform();
        CounterRegression::Run();
        ThemeRegression::Run();
        PcbImportRegression::Run();
        PcbWorkspaceRegressionAccess::Run();
        PcbViewRegressionAccess::Run();
        CanvasRegressionAccess::TestPcbAutoRoute();
        auto frame = std::make_unique<wxFrame>(nullptr, wxID_ANY, "Regression", wxDefaultPosition, wxSize(1200, 800));
        MemoryClipboard clipboard;
        auto* canvas = new Canvas(frame.get(), &clipboard);
        canvas->SetSize(800, 700);
        CanvasStructureRegressionAccess::Run(*canvas);
        CanvasTimingRegressionAccess::Run(*canvas);
        auto* properties = new PropertyPanel(frame.get());
        CanvasRegressionAccess::TestCanvas(*canvas);
        CanvasRegressionAccess::TestPorts(*canvas);
        CanvasRegressionAccess::TestWiring(*canvas);
        CanvasRegressionAccess::TestRotations(*canvas);
        CanvasRegressionAccess::TestWireGeometry();
        CanvasRegressionAccess::TestWireEditing(*canvas);
        CanvasRegressionAccess::TestProperties(*canvas, *properties);
        RunTutorialMergeRegression(*canvas);
        std::cout << "PASS: native KiCad PCB parsing/view/workspace, async import, saved-file refresh, exact snapshot copy; "
            "digital timing engine, DFF chains/divider/reset, simultaneous sampling, resource rollback, CSV/VCD; "
            "timing canvas/controller integration and shipped examples; registry, curated toolbox tree, undirected nets, shared topology and atomic bulk import, "
            "custom input waveforms with unit-aware editing, persistence and scheduled replay; "
            "4-bit up/down counters with load, clear, carry, wrap and cascaded clocks; "
            "light/dark theme palettes, semantic colours and mode persistence; "
            "toolbar clockwise/counter-clockwise rotation buttons wired to the canvas; "
            "independent snapshots, runtime/design separation and revision rejection; "
            "truth tables, pin resizing, hit bounds, drag/resize pixels, rotated pins and pixels, rotation clipboard/undo, "
            "editable wire segments and undo, view options, properties, fanout, propagation, disconnection and cycle rejection\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        result = 1;
    }
    wxTheApp->OnExit();
    wxEntryCleanup();
    return result;
}
