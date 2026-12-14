#include "ComponentRegistry.h"
#include "AndGate.h"
#include "OrGate.h"
#include "NotGate.h"
#include "NandGate.h"
#include "NorGate.h"
#include "XorGate.h"
#include "IOComponent.h"
#include "TimingComponents.h"
#include "CounterComponent.h"
#include "MuxComponent.h"
#include "ComparatorComponent.h"

namespace
{
    class Splitter final : public Component
    {
    public:
        Splitter() : Component("SPLITTER")
        {
            inputs.emplace_back("IN", PinType::Input);
            outputs.emplace_back("Y0", PinType::Output);
            outputs.emplace_back("Y1", PinType::Output);
        }
        void Evaluate() override { outputs[0].value = outputs[1].value = inputs[0].value; }
    };

    class Demux final : public Component
    {
    public:
        Demux() : Component("DEMUX")
        {
            inputs.emplace_back("IN", PinType::Input);
            inputs.emplace_back("S", PinType::Input);
            outputs.emplace_back("Y0", PinType::Output);
            outputs.emplace_back("Y1", PinType::Output);
        }
        void Evaluate() override
        {
            const bool select = inputs[1].value == LogicValue::High;
            outputs[0].value = select ? LogicValue::Low : inputs[0].value;
            outputs[1].value = select ? inputs[0].value : LogicValue::Low;
        }
    };

    // A disconnected carry/borrow input reads zero, giving a half adder/subtractor.
    template<bool Subtract>
    class ArithmeticBit final : public Component
    {
    public:
        ArithmeticBit() : Component(Subtract ? "SUBTRACTOR" : "ADDER")
        {
            inputs.emplace_back("A", PinType::Input);
            inputs.emplace_back("B", PinType::Input);
            inputs.emplace_back(Subtract ? "BIN" : "CIN", PinType::Input);
            outputs.emplace_back(Subtract ? "DIFF" : "SUM", PinType::Output);
            outputs.emplace_back(Subtract ? "BOUT" : "COUT", PinType::Output);
        }
        void Evaluate() override
        {
            const bool a = inputs[0].value == LogicValue::High;
            const bool b = inputs[1].value == LogicValue::High;
            const bool c = inputs[2].value == LogicValue::High;
            const bool overflow = Subtract ? ((!a && b) || (a == b && c)) : ((a && b) || (a != b && c));
            outputs[0].value = (a ^ b ^ c) ? LogicValue::High : LogicValue::Low;
            outputs[1].value = overflow ? LogicValue::High : LogicValue::Low;
        }
    };

    class RegisterBit final : public Component
    {
    public:
        RegisterBit() : Component("REGISTER")
        {
            inputs.emplace_back("D", PinType::Input);
            inputs.emplace_back("CLK", PinType::Input);
            outputs.emplace_back("Q", PinType::Output);
        }
        // DigitalSimulator samples D and commits all registers simultaneously.
        void Evaluate() override {}
        bool HasCombinationalPath(std::size_t, std::size_t) const override { return false; }
    };

    template<class T>
    std::unique_ptr<Component> FixedComponent(int)
    {
        return std::make_unique<T>();
    }

    template<class T>
    std::unique_ptr<Component> VariableComponent(int count)
    {
        return std::make_unique<T>(count);
    }
}

const std::vector<ComponentDefinition>& ComponentRegistry::All()
{
    static const std::vector<ComponentDefinition> definitions{
        {"INPUT", "输入引脚", "输入 / 输出", "input", 0, 0, 0, 1, FixedComponent<InputComponent>},
        {"OUTPUT", "输出引脚", "输入 / 输出", "output", 1, 1, 1, 0, FixedComponent<OutputComponent>},
        {"BUTTON", "按钮", "输入 / 输出", "button", 0, 0, 0, 1, FixedComponent<ButtonComponent>},
        {"LED", "数字指示灯", "输入 / 输出", "led", 1, 1, 1, 0, FixedComponent<LedComponent>},
        {"AND", "与门", "逻辑门", "and", 2, MultiInputGate::MinInputCount, MultiInputGate::MaxInputCount, 1, VariableComponent<AndGate>},
        {"OR", "或门", "逻辑门", "or", 2, MultiInputGate::MinInputCount, MultiInputGate::MaxInputCount, 1, VariableComponent<OrGate>},
        {"NOT", "非门", "逻辑门", "not", 1, 1, 1, 1, FixedComponent<NotGate>},
        {"NAND", "与非门", "逻辑门", "nand", 2, MultiInputGate::MinInputCount, MultiInputGate::MaxInputCount, 1, VariableComponent<NandGate>},
        {"NOR", "或非门", "逻辑门", "nor", 2, MultiInputGate::MinInputCount, MultiInputGate::MaxInputCount, 1, VariableComponent<NorGate>},
        {"XOR", "异或门", "逻辑门", "xor", 2, MultiInputGate::MinInputCount, MultiInputGate::MaxInputCount, 1, VariableComponent<XorGate>},
        {"SPLITTER", "分线器", "线路", "splitter", 1, 1, 1, 2, FixedComponent<Splitter>},
        {"PROBE", "探针", "线路", "probe", 1, 1, 1, 0, FixedComponent<ProbeComponent>},
        {"CLOCK", "时钟", "线路", "clock", 0, 0, 0, 1, FixedComponent<ClockComponent>},
        {"CONSTANT", "常量", "存储", "constant", 0, 0, 0, 1, FixedComponent<ConstantComponent>},
        {"MUX", "数据选择器", "复用器", "mux", 3, 3, 3, 1, FixedComponent<MuxComponent>},
        {"DEMUX", "解复用器", "复用器", "demux", 2, 2, 2, 2, FixedComponent<Demux>},
        {"ADDER", "加法器", "运算器", "adder", 3, 3, 3, 2, FixedComponent<ArithmeticBit<false>>},
        {"SUBTRACTOR", "减法器", "运算器", "subtractor", 3, 3, 3, 2, FixedComponent<ArithmeticBit<true>>},
        {"COMPARATOR", "比较器", "运算器", "comparator", 2, 2, 2, 3, FixedComponent<ComparatorComponent>},
        {"DFF", "D 触发器", "存储", "dff", 2, 2, 4, 2, VariableComponent<DffComponent>},
        {"REGISTER", "寄存器", "存储", "register", 2, 2, 2, 1, FixedComponent<RegisterBit>},
        {"COUNTER", "计数器", "存储", "counter", 9, 9, 9, 5, FixedComponent<CounterComponent>}
    };
    return definitions;
}

const ComponentDefinition* ComponentRegistry::Find(std::string_view type)
{
    for (const auto& definition : All())
        if (definition.type == type) return &definition;
    return nullptr;
}

std::unique_ptr<Component> ComponentRegistry::Create(std::string_view type, int inputCount, bool high)
{
    const auto* definition = Find(type);
    if (!definition || !definition->IsAvailable() || (high && !SupportsInitialLevel(type))) return nullptr;
    if (inputCount == -1) inputCount = definition->defaultInputCount;
    if (!definition->AcceptsInputCount(inputCount)) return nullptr;
    auto component = definition->factory(inputCount);
    if (SupportsInitialLevel(type))
        component->outputs[0].value = high ? LogicValue::High : LogicValue::Low;
    if (type == "DFF" && component->outputs.size() == 2)
        component->outputs[1].value = high ? LogicValue::Low : LogicValue::High;
    return component;
}

bool ComponentRegistry::SupportsInitialLevel(std::string_view type)
{
    return type == "INPUT" || type == "BUTTON" || type == "CONSTANT" || type == "CLOCK" || IsDataStorage(type);
}
