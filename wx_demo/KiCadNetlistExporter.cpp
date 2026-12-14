#include "KiCadNetlistExporter.h"

#include "Connectivity.h"
#include "CircuitValidation.h"
#include "KiCadPcbImporter.h"
#include "KiCadSExpr.h"
#include <wx/config.h>
#include <wx/utils.h>
#include "ComponentRegistry.h"
#include <cmath>
#include <locale>
#include <wx/log.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <wx/file.h>
#include <wx/filename.h>

namespace
{
    struct GateMapping
    {
        std::string reference;
        int inputA = 0;
        int inputB = 0;
        int output = 0;
        std::string value;
        std::string library;
        std::string description;
        std::string footprint;
    };

    std::string EscapeSExpr(const std::string& value)
    {
        std::string result;
        result.reserve(value.size());
        for (char ch : value)
        {
            if (ch == '\\' || ch == '"') result.push_back('\\');
            if (ch == '\n') result += "\\n";
            else if (ch == '\r') result += "\\r";
            else result.push_back(ch);
        }
        return result;
    }

    std::string MakeUuid(int id, int salt)
    {
        // 生成稳定且符合 UUID 外观的标识；同一元件重复导出时保持一致。
        const unsigned int a = 0x6a09e667u ^ static_cast<unsigned int>(id * 2654435761u);
        const unsigned int b = 0xbb67ae85u ^ static_cast<unsigned int>(salt * 2246822519u);
        const unsigned int c = 0x3c6ef372u ^ static_cast<unsigned int>((id + salt) * 3266489917u);
        const unsigned int d = 0xa54ff53au ^ static_cast<unsigned int>((id * 31 + salt) * 668265263u);
        char buffer[37] = {};
        std::snprintf(buffer, sizeof(buffer), "%08x-%04x-%04x-%04x-%08x%04x",
            a, (b >> 16) & 0xffff, b & 0xffff, (c >> 16) & 0xffff,
            c & 0xffffffffu, d & 0xffff);
        return buffer;
    }

    bool WriteDocumentAsKiCadNetlist(
        const CircuitDocument& document,
        const std::string& filename,
        std::string& error)
    {
        std::vector<const CircuitComponentData*> inputs;
        std::vector<const CircuitComponentData*> outputs;
        std::vector<const CircuitComponentData*> xors;
        std::vector<const CircuitComponentData*> ands;
        std::vector<const CircuitComponentData*> ors;

        for (const auto& component : document.components)
        {
            if (component.type == "INPUT") inputs.push_back(&component);
            else if (component.type == "OUTPUT") outputs.push_back(&component);
            else if (component.type == "XOR") xors.push_back(&component);
            else if (component.type == "AND") ands.push_back(&component);
            else if (component.type == "OR") ors.push_back(&component);
            else
            {
                error = "KiCad 网表目前只支持全加器所需的 INPUT、OUTPUT、XOR、AND、OR 元件；发现不支持的元件：" + component.type;
                return false;
            }
        }

        auto sortById = [](auto& items)
        {
            std::sort(items.begin(), items.end(), [](const auto* a, const auto* b)
            {
                return a->id < b->id;
            });
        };
        sortById(inputs);
        sortById(outputs);
        sortById(xors);
        sortById(ands);
        sortById(ors);

        if (inputs.size() != 3 || outputs.size() != 2 ||
            xors.size() != 2 || ands.size() != 2 || ors.size() != 1)
        {
            error = "当前自定义 KiCad 网表导出针对一位全加器：需要 3 个输入、2 个输出、2 个 XOR、2 个 AND 和 1 个 OR。";
            return false;
        }

        // 逻辑门映射到 74 系列芯片的物理引脚。
        std::map<int, GateMapping> mapping;
        mapping[xors[0]->id] = { "U1", 1, 2, 3, "74LS86", "74xx", "Quad 2-input XOR", "Package_DIP:DIP-14_W7.62mm" };
        mapping[xors[1]->id] = { "U1", 4, 5, 6, "74LS86", "74xx", "Quad 2-input XOR", "Package_DIP:DIP-14_W7.62mm" };
        mapping[ands[0]->id] = { "U2", 1, 2, 3, "74LS09", "74xx", "Quad 2-input AND Open Collector", "Package_DIP:DIP-14_W7.62mm" };
        mapping[ands[1]->id] = { "U2", 4, 5, 6, "74LS09", "74xx", "Quad 2-input AND Open Collector", "Package_DIP:DIP-14_W7.62mm" };
        mapping[ors[0]->id] = { "U3", 1, 2, 3, "74LS32", "74xx", "Quad 2-input OR", "Package_DIP:DIP-14_W7.62mm" };

        std::vector<NetPin> pins;
        std::vector<NetLink> links;
        std::vector<ElectricalNet> nets;

        for (const auto& component : document.components)
        {
            if (component.type == "INPUT")
                pins.push_back({ component.id, PinType::Output, 0 });
            else if (component.type == "OUTPUT")
                pins.push_back({ component.id, PinType::Input, 0 });
            else
            {
                pins.push_back({ component.id, PinType::Input, 0 });
                pins.push_back({ component.id, PinType::Input, 1 });
                pins.push_back({ component.id, PinType::Output, 0 });
            }
        }

        for (const auto& wire : document.wires)
        {
            if (wire.sourcePin < 0 || wire.targetPin < 0)
            {
                error = "连线包含无效的引脚编号。";
                return false;
            }
            links.push_back({
                { wire.sourceId, PinType::Output, static_cast<std::size_t>(wire.sourcePin) },
                { wire.targetId, PinType::Input, static_cast<std::size_t>(wire.targetPin) }
            });
        }

        if (!ConnectivityBuilder::Build(pins, links, nets, error))
            return false;

        std::map<int, std::string> portNames;
        portNames[inputs[0]->id] = "inputA";
        portNames[inputs[1]->id] = "inputB";
        portNames[inputs[2]->id] = "Cin";
        portNames[outputs[0]->id] = "Sum";
        portNames[outputs[1]->id] = "Cout";

        std::ostringstream out;
        out << "(export\n";
        out << "  (version \"E\")\n";
        out << "  (design\n";
        out << "    (source \"DigitalCircuitEditor\")\n";
        out << "    (date \"\")\n";
        out << "    (tool \"DigitalCircuitEditor\")\n";
        out << "  )\n";
        out << "  (components\n";

        const struct Chip { const char* ref; const char* value; const char* description; } chips[] = {
            { "U1", "74LS86", "Quad 2-input XOR" },
            { "U2", "74LS09", "Quad 2-input AND Open Collector" },
            { "U3", "74LS32", "Quad 2-input OR" }
        };

        for (int i = 0; i < 3; ++i)
        {
            const std::string uuid = MakeUuid(i + 1, 0);
            out << "    (comp\n";
            out << "      (ref \"" << chips[i].ref << "\")\n";
            out << "      (value \"" << chips[i].value << "\")\n";
            out << "      (footprint \"Package_DIP:DIP-14_W7.62mm\")\n";
            out << "      (datasheet \"\")\n";
            out << "      (description \"" << chips[i].description << "\")\n";
            out << "      (fields\n";
            out << "        (field (name \"Footprint\") \"Package_DIP:DIP-14_W7.62mm\")\n";
            out << "      )\n";
            out << "      (libsource (lib \"74xx\") (part \"" << chips[i].value << "\") (description \"" << chips[i].description << "\"))\n";
            out << "      (property (name \"Sheetname\") (value \"/\"))\n";
            out << "      (property (name \"Sheetfile\") (value \"DigitalCircuitEditor.kicad_sch\"))\n";
            out << "      (sheetpath (names \"/\") (tstamps \"/\"))\n";
            out << "      (tstamps \"" << uuid << "\")\n";
            out << "    )\n";
        }

        out << "  )\n";

        // 为每种芯片提供完整的 14 引脚库定义。PCB Editor 需要用它将
        // DIP-14 封装焊盘编号与逻辑符号引脚编号对应起来。
        struct LibraryPin
        {
            const char* number;
            const char* name;
            const char* type;
        };
        const LibraryPin commonPins[] = {
            { "1", "1A", "input" },
            { "2", "1B", "input" },
            { "3", "1Y", "output" },
            { "4", "2A", "input" },
            { "5", "2B", "input" },
            { "6", "2Y", "output" },
            { "7", "GND", "power_in" },
            { "8", "3Y", "output" },
            { "9", "3A", "input" },
            { "10", "3B", "input" },
            { "11", "4Y", "output" },
            { "12", "4A", "input" },
            { "13", "4B", "input" },
            { "14", "VCC", "power_in" }
        };

        out << "  (libparts\n";
        for (const char* part : { "74LS86", "74LS09", "74LS32" })
        {
            const char* description =
                (std::string(part) == "74LS86") ? "Quad 2-input XOR" :
                (std::string(part) == "74LS09") ? "Quad 2-input AND Open Collector" :
                "Quad 2-input OR";
            out << "    (libpart (lib \"74xx\") (part \"" << part << "\")\n";
            out << "      (description \"" << description << "\")\n";
            out << "      (footprints (fp \"DIP*\"))\n";
            out << "      (fields (field (name \"Reference\") \"U\")"
                   " (field (name \"Value\") \"" << part << "\"))\n";
            out << "      (pins\n";
            for (const auto& pin : commonPins)
            {
                const char* type = pin.type;
                if (std::string(part) == "74LS09" &&
                    (std::string(pin.number) == "3" || std::string(pin.number) == "6" ||
                     std::string(pin.number) == "8" || std::string(pin.number) == "11"))
                    type = "open_collector";
                out << "        (pin (num \"" << pin.number << "\") (name \""
                    << pin.name << "\") (type " << type << "))\n";
            }
            out << "      )\n";
            out << "    )\n";
        }
        out << "  )\n";
        out << "  (nets\n";
        int netCode = 1;
        for (const auto& net : nets)
        {
            std::vector<std::string> nodes;
            std::string netName;

            for (const auto& pin : net.pins)
            {
                auto port = portNames.find(pin.componentId);
                if (port != portNames.end())
                {
                    if (port->second == "inputA" || port->second == "inputB" || port->second == "Cin" ||
                        port->second == "Sum" || port->second == "Cout")
                        netName = port->second;
                    continue;
                }

                auto gate = mapping.find(pin.componentId);
                if (gate == mapping.end()) continue;

                int physicalPin = 0;
                std::string pinType;
                if (pin.type == PinType::Input)
                {
                    if (pin.index == 0) physicalPin = gate->second.inputA;
                    else if (pin.index == 1) physicalPin = gate->second.inputB;
                    else { error = "逻辑门输入引脚索引无效。"; return false; }
                    pinType = "input";
                }
                else
                {
                    if (pin.index != 0) { error = "逻辑门输出引脚索引无效。"; return false; }
                    physicalPin = gate->second.output;
                    pinType = (gate->second.value == "74LS09") ? "open_collector" : "output";
                }
                nodes.push_back("(node (ref \"" + gate->second.reference + "\") (pin \"" +
                    std::to_string(physicalPin) + "\") (pintype \"" + pinType + "\"))");
            }

            if (nodes.empty()) continue;
            std::sort(nodes.begin(), nodes.end());
            if (netName.empty())
            {
                const auto first = nodes.front();
                const auto refStart = first.find("(ref \"");
                const auto refEnd = first.find("\"", refStart + 6);
                const auto pinStart = first.find("(pin \"");
                const auto pinEnd = first.find("\"", pinStart + 6);
                const std::string ref = first.substr(refStart + 6, refEnd - (refStart + 6));
                const std::string pin = first.substr(pinStart + 6, pinEnd - (pinStart + 6));
                netName = "Net-(" + ref + "-Pad" + pin + ")";
            }

            out << "    (net (code \"" << netCode++ << "\") (name \"/" << EscapeSExpr(netName) << "\") (class \"Default\")\n";
            for (const auto& node : nodes)
                out << "      " << node << "\n";
            out << "    )\n";
        }
        out << "  )\n";
        out << ")\n";

        const std::string contents = out.str();
        const wxString wxPath = wxString::FromUTF8(filename.c_str());
        if (wxPath.IsEmpty())
        {
            error = "网表保存路径不是有效的 UTF-8 路径。";
            return false;
        }

        wxFile file;
        if (!file.Create(wxPath, true) && !file.Open(wxPath, wxFile::write))
        {
            error = "无法创建 KiCad 网表文件，请检查目录权限。";
            return false;
        }
        const wxFileOffset written = file.Write(contents.data(), contents.size());
        const bool ok = written == static_cast<wxFileOffset>(contents.size()) && file.Flush();
        file.Close();
        if (!ok)
        {
            error = "写入 KiCad 网表文件失败。";
            return false;
        }
        return true;
    }
}

bool KiCadNetlistExporter::ExportFullAdder(
    const CircuitDocument& document,
    const std::string& filename,
    std::string& error)
{
    error.clear();
    wxString validationError;
    if (!CircuitValidation::Validate(document, validationError))
    {
        error = validationError.ToStdString(wxConvUTF8);
        return false;
    }
    return WriteDocumentAsKiCadNetlist(document, filename, error);
}

namespace
{
// Pin numbers are one-based. Unused logic inputs are tied to ground and
// unused outputs stay open. HC02 has its outputs on different pins to HC00.
struct BoardPart
{
    std::string ref, value;
    std::vector<int> pads;
    int used = 0;
};

// Use the installed KiCad library's silkscreen, courtyard and fabrication
// outlines when present. Electrical pad numbering always comes from the
// verified HC pin tables above, never from an arbitrary library expression.
std::string FootprintDrawing(const std::string& id)
{
    const auto colon = id.find(':');
    const auto relative = wxString::FromUTF8(id.substr(0, colon) + ".pretty/" + id.substr(colon + 1) + ".kicad_mod");
    wxArrayString roots;
    wxString path;
    if (auto* config = wxConfigBase::Get(false); config && config->Read("KiCad/PcbnewPath", &path))
        roots.Add(wxFileName(path).GetPath() + "/../share/kicad/footprints");
    wxString programs;
    wxGetEnv("ProgramFiles", &programs);
    for (const int version : {10, 9, 8})
    {
        if (wxGetEnv(wxString::Format("KICAD%d_FOOTPRINT_DIR", version), &path)) roots.Add(path);
        if (!programs.empty()) roots.Add(programs + wxString::Format("/KiCad/%d.0/share/kicad/footprints", version));
    }
    roots.Add("D:/KiCad/share/kicad/footprints");
    for (const auto& root : roots)
    {
        const auto filename = root + "/" + relative;
        if (!wxFileExists(filename)) continue;
        wxLogNull quiet;
        wxFile file(filename);
        if (!file.IsOpened() || file.Length() <= 0 || file.Length() > 1024 * 1024) continue;
        std::string bytes(static_cast<std::size_t>(file.Length()), '\0'), error;
        KiCadSExpr footprint;
        if (file.Read(bytes.data(), bytes.size()) != static_cast<ssize_t>(bytes.size()) ||
            !KiCadSExprParser::Parse(bytes, footprint, error) || footprint.Head() != "footprint") continue;
        std::string drawing;
        for (std::size_t i = 0; i < footprint.children.size(); ++i)
        {
            const auto& item = footprint.children[i];
            const auto kind = item.Head();
            if (kind != "fp_line" && kind != "fp_rect" && kind != "fp_arc" &&
                kind != "fp_circle" && kind != "fp_poly") continue;
            const auto* layer = item.Find("layer");
            if (!layer || layer->children.size() != 2) continue;
            const auto& name = layer->children[1].value;
            if (name != "F.SilkS" && name != "F.CrtYd" && name != "F.Fab") continue;
            const auto next = i + 1 < footprint.children.size() ?
                footprint.children[i + 1].offset : bytes.rfind(')');
            const auto end = bytes.rfind(')', next - 1);
            if (end == std::string::npos || end <= item.offset) return {};
            drawing.append(bytes, item.offset, end - item.offset + 1);
            drawing += '\n';
        }
        if (!drawing.empty()) return drawing;
    }
    return {};
}

struct BoardLayout
{
    static constexpr int Ground = 1, Supply = 2;
    std::vector<std::string> nets{"", "GND", "VCC"};
    std::vector<BoardPart> parts{{"J1", "VCC_GND", {Supply, Ground}}};
    std::map<std::string, std::size_t> packages;
    int chips = 0, ports = 1;

    int Net()
    {
        const int id = static_cast<int>(nets.size());
        nets.push_back("N" + std::to_string(id));
        return id;
    }

    int Gate(const std::string& code, int a, int b = 0, int out = 0)
    {
        static constexpr int normal[][3] = {{1,2,3},{4,5,6},{9,10,8},{12,13,11}};
        static constexpr int nor[][3] = {{2,3,1},{5,6,4},{8,9,10},{11,12,13}};
        static constexpr int inv[][3] = {{1,0,2},{3,0,4},{5,0,6},{9,0,8},{11,0,10},{13,0,12}};
        const auto pins = code == "04" ? inv : code == "02" ? nor : normal;
        const int capacity = code == "04" ? 6 : 4;
        auto& index = packages[code];
        if (!index || parts[index].used == capacity)
        {
            index = parts.size();
            parts.push_back({"U" + std::to_string(++chips), "74HC" + code, std::vector<int>(14)});
            auto& pads = parts.back().pads;
            pads[6] = Ground;
            pads[13] = Supply;
            for (int i = 0; i < capacity; ++i)
            {
                pads[pins[i][0] - 1] = Ground;
                if (pins[i][1]) pads[pins[i][1] - 1] = Ground;
            }
        }
        auto& chip = parts[index];
        const auto p = pins[chip.used++];
        chip.pads[p[0] - 1] = a;
        if (p[1]) chip.pads[p[1] - 1] = b;
        if (!out) out = Net();
        chip.pads[p[2] - 1] = out;
        return out;
    }

    bool Populate(const CircuitDocument& document, wxString& error)
    {
        std::map<std::pair<int, int>, int> outputs, inputs;
        for (const auto& c : document.components)
        {
            if (ComponentRegistry::HasClockEdge(c.type))
            {
                error = wxString::Format(wxS("元件 #%d（%s）没有可用的时序芯片映射。请导出组合电路。"),
                    c.id, wxString::FromUTF8(c.type));
                return false;
            }
            const auto* definition = ComponentRegistry::Find(c.type);
            for (int i = 0; i < definition->outputCount; ++i)
                outputs[{c.id, i}] = c.type == "CONSTANT" ? (c.high ? Supply : Ground) : Net();
        }
        for (const auto& wire : document.wires)
            inputs[{wire.targetId, wire.targetPin}] = outputs.at({wire.sourceId, wire.sourcePin});
        for (const auto& c : document.components)
        {
            const auto& type = c.type;
            const auto input = [&](int pin) {
                const auto it = inputs.find({c.id, pin});
                return it == inputs.end() ? Ground : it->second;
            };
            const auto output = [&](int pin) { return outputs.at({c.id, pin}); };
            const int a = input(0), b = input(1), d = input(2);
            if (type == "CONSTANT") continue;
            if (type == "INPUT" || type == "BUTTON" || type == "CLOCK" ||
                type == "OUTPUT" || type == "LED" || type == "PROBE")
            {
                parts.push_back({"J" + std::to_string(++ports), type + "_" + std::to_string(c.id),
                    {c.inputCount ? a : output(0)}});
            }
            else if (type == "NOT") Gate("04", a, 0, output(0));
            else if (type == "AND" || type == "NAND" || type == "OR" || type == "NOR" || type == "XOR")
            {
                const char* code = type == "AND" || type == "NAND" ? "08" : type == "XOR" ? "86" : "32";
                int partial = a;
                for (int i = 1; i < c.inputCount - 1; ++i)
                    partial = Gate(code, partial, input(i));
                Gate(type == "NAND" ? "00" : type == "NOR" ? "02" : code,
                    partial, input(c.inputCount - 1), output(0));
            }
            else if (type == "SPLITTER")
            {
                for (int i = 0; i < 2; ++i) Gate("08", a, Supply, output(i));
            }
            else if (type == "DEMUX")
            {
                Gate("08", a, Gate("04", b), output(0));
                Gate("08", a, b, output(1));
            }
            else if (type == "MUX")
            {
                const int zero = Gate("08", a, Gate("04", d));
                Gate("32", zero, Gate("08", b, d), output(0));
            }
            else if (type == "COMPARATOR")
            {
                Gate("08", a, Gate("04", b), output(0));
                Gate("04", Gate("86", a, b), 0, output(1));
                Gate("08", Gate("04", a), b, output(2));
            }
            else if (type == "ADDER" || type == "SUBTRACTOR")
            {
                const int ab = Gate("86", a, b);
                Gate("86", ab, d, output(0));
                const bool sub = type == "SUBTRACTOR";
                const int first = Gate("08", sub ? Gate("04", a) : a, b);
                const int second = Gate("08", sub ? Gate("04", ab) : ab, d);
                Gate("32", first, second, output(1));
            }
            else { error = wxS("缺少芯片映射：") + wxString::FromUTF8(type); return false; }
        }
        if (parts.size() == 1) { error = wxS("画布中没有可导出的器件。"); return false; }
        return true;
    }

    std::string Serialize() const
    {
        std::ostringstream board;
        board.imbue(std::locale::classic());
        board << R"pcb((kicad_pcb (version 20240108) (generator "wx_demo")
  (general (thickness 1.6))
  (paper "A4")
  (layers (0 "F.Cu" signal) (31 "B.Cu" signal)
    (36 "B.SilkS" user "b.silkscreen") (37 "F.SilkS" user "f.silkscreen")
    (38 "B.Mask" user) (39 "F.Mask" user) (44 "Edge.Cuts" user)
    (47 "F.CrtYd" user "F.Courtyard") (49 "F.Fab" user))
  (setup (pad_to_mask_clearance 0))
)pcb";
        for (std::size_t i = 0; i < nets.size(); ++i)
            board << "  (net " << i << " \"" << nets[i] << "\")\n";
        const int cols = static_cast<int>(std::ceil(std::sqrt(parts.size() * 1.35)));
        const int rows = (static_cast<int>(parts.size()) + cols - 1) / cols;
        std::map<std::string, std::string> drawings;
        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            const auto& part = parts[i];
            const bool chip = part.pads.size() == 14;
            const auto lib = chip ? "Package_DIP:DIP-14_W7.62mm" : part.pads.size() == 1 ?
                "Connector_PinHeader_2.54mm:PinHeader_1x01_P2.54mm_Vertical" :
                "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical";
            board << "  (footprint \"" << lib << "\" (layer \"F.Cu\") (at "
                << 30 + i % cols * 20 + (chip ? 6 : 10) << " " << 30 + i / cols * 26 + (chip ? 5 : 11) << ")\n";
            const auto label = [&](const char* key, const std::string& value, double y) {
                board << "    (property \"" << key << "\" \"" << value << "\" (at " << (chip ? 3.81 : 0)
                    << " " << y << ") (layer \"F.SilkS\") (effects (font (size 1 1) (thickness 0.15))))\n";
            };
            label("Reference", part.ref, -2.5);
            label("Value", part.value, chip ? 17.75 : part.pads.size() == 1 ? 2.5 : 5.1);
            if (!drawings.contains(lib)) drawings.emplace(lib, FootprintDrawing(lib));
            if (!drawings.at(lib).empty()) board << drawings.at(lib);
            else if (chip)
                board << "    (fp_rect (start 1.25 -1.15) (end 6.37 16.39) (stroke (width 0.2) (type solid)) (fill none) (layer \"F.SilkS\"))\n";
            board << "    (attr through_hole)\n";
            for (std::size_t k = 0; k < part.pads.size(); ++k)
            {
                const int net = part.pads[k];
                board << "    (pad \"" << k + 1 << "\" thru_hole " << (k ? "circle" : chip ? "roundrect" : "rect") << " (at "
                    << (k < 7 ? 0 : 7.62) << " " << (k < 7 ? k : 13 - k) * 2.54
                    << (chip ? ") (size 1.6 1.6) (drill 0.8)" : ") (size 1.7 1.7) (drill 1)")
                    << " (layers \"*.Cu\" \"*.Mask\")";
                if (chip && !k) board << " (roundrect_rratio 0.15625)";
                if (net) board << " (net " << net << " \"" << nets[net] << "\")";
                board << ")\n";
            }
            board << "  )\n";
        }
        board << "  (gr_rect (start 30 30) (end " << 30 + cols * 20 << " " << 30 + rows * 26
            << ") (stroke (width 0.1) (type solid)) (fill none) (layer \"Edge.Cuts\"))\n)\n";
        return board.str();
    }
};
}

bool KiCadNetlistExporter::ExportBoard(const CircuitDocument& document, const wxString& path, wxString& error)
{
    error.clear();
    BoardLayout layout;
    if (!CircuitValidation::Validate(document, error) || !layout.Populate(document, error)) return false;
    const auto source = layout.Serialize();
    PcbDocument check;
    if (!KiCadPcbImporter::Parse(source, check, error)) return false;
    wxLogNull quiet;
    wxTempFile file;
    if (!file.Open(path) || !file.Write(source.data(), source.size()) || !file.Commit())
    {
        error = wxS("PCB 保存失败，请检查路径和写入权限。");
        return false;
    }
    return true;
}
