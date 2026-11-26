#include "VerilogToCircuit.h"
#include "CircuitValidation.h"
#include "CircuitLimits.h"
#include "ComponentRegistry.h"
#include "AiCircuitExecutor.h"
#include <algorithm>
#include <cctype>
#include <functional>
#include <memory>
#include <queue>
#include <set>
#include <stdexcept>

namespace
{
struct Token { std::string text; unsigned source = 0; int line = 1; };
struct Failure { Token token; wxString message; };
[[noreturn]] void Fail(const Token& token, const wxString& message) { throw Failure{token, message}; }
bool Identifier(const std::string& text)
{
    if (text.empty() || !(std::isalpha(static_cast<unsigned char>(text[0])) || text[0] == '_')) return false;
    return std::all_of(text.begin(), text.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '_' || ch == '$'; });
}
bool Reserved(const std::string& text)
{
    static const std::set<std::string> words{"module","endmodule","input","output","inout","wire","reg","logic","assign","always","always_comb","always_ff","always_latch","initial","generate","endgenerate","parameter","localparam","and","or","not","nand","nor","xor","xnor","buf","begin","end","if","else","case","casex","casez","endcase","for","while","repeat","forever","function","endfunction","task","endtask","integer","real","time","posedge","negedge","default","genvar","signed","unsigned","tri","supply0","supply1","event","automatic","return","package","endpackage","interface","endinterface","logic","bit","int","longint","shortint","byte","typedef","struct","union","enum","import","export","const","do","fork","join","wait","force","release","disable","deassign","primitive","endprimitive","table","endtable","specify","endspecify","specparam","defparam"};
    return words.contains(text);
}
std::vector<Token> Lex(const VerilogWorkspace::Source& source)
{
    const auto buffer = source.code.ToUTF8(); const std::string code(buffer.data(), buffer.length());
    std::vector<Token> tokens; int line = 1; std::size_t pos = 0;
    const auto emit = [&](std::size_t start, int row) { tokens.push_back({code.substr(start, pos - start), source.id, row}); };
    while (pos < code.size())
    {
        if (tokens.size() >= 50000) Fail({{}, source.id, line}, wxS("画布转换一次最多支持 50000 个语法标记，请缩小设计规模。"));
        const auto ch = static_cast<unsigned char>(code[pos]);
        if (std::isspace(ch)) { if (ch == '\n') ++line; ++pos; continue; }
        const auto start = pos; const int row = line;
        if (code.compare(pos, 2, "//") == 0) { while (pos < code.size() && code[pos] != '\n') ++pos; continue; }
        if (code.compare(pos, 2, "/*") == 0)
        {
            pos += 2;
            while (pos + 1 < code.size() && code.compare(pos, 2, "*/") != 0) { if (code[pos++] == '\n') ++line; }
            if (pos + 1 >= code.size()) Fail({{}, source.id, row}, wxS("块注释没有结束。"));
            pos += 2; continue;
        }
        if (ch == '`')
        {
            ++pos; while (pos < code.size() && (std::isalnum(static_cast<unsigned char>(code[pos])) || code[pos] == '_')) ++pos;
            const auto directive = code.substr(start, pos - start);
            if (directive == "`timescale" || directive == "`default_nettype")
            { while (pos < code.size() && code[pos] != '\n') ++pos; continue; }
            emit(start, row); continue;
        }
        if (ch == '"')
        {
            ++pos; bool closed = false;
            while (pos < code.size())
            {
                if (code[pos] == '\\' && pos + 1 < code.size()) { pos += 2; continue; }
                if (code[pos] == '\n') ++line;
                if (code[pos++] == '"') { closed = true; break; }
            }
            if (!closed) Fail({{}, source.id, row}, wxS("字符串没有结束。"));
            emit(start, row); continue;
        }
        if (std::isalnum(ch) || ch == '_' || ch == '$' || ch == '\'')
        {
            ++pos;
            while (pos < code.size())
            {
                const auto next = static_cast<unsigned char>(code[pos]);
                if (!(std::isalnum(next) || next == '_' || next == '$' || next == '\'')) break;
                ++pos;
            }
            emit(start, row); continue;
        }
        bool pair = false;
        for (const auto* op : {"===", "!==", "&&", "||", "==", "!=", "<=", ">=", "~^", "^~", "<<", ">>", "**"})
            if (code.compare(pos, std::char_traits<char>::length(op), op) == 0)
            { pos += std::char_traits<char>::length(op); pair = true; break; }
        if (!pair) ++pos;
        emit(start, row);
    }
    return tokens;
}
using Tokens = std::vector<Token>;
using Index = std::map<std::string, Tokens>;
Index ReadIndex(const std::vector<VerilogWorkspace::Source>& sources)
{
    if (sources.empty() || sources.size() > 32) Fail({}, wxS("请选择 1 至 32 个代码文件。"));
    Index result; std::size_t bytes = 0, count = 0;
    for (const auto& source : sources)
    {
        bytes += source.code.ToUTF8().length();
        if (bytes > 1024 * 1024) Fail({{}, source.id, 1}, wxS("画布转换一次最多支持 1 MB 代码。"));
        auto tokens = Lex(source); count += tokens.size();
        if (count > 50000) Fail({{}, source.id, 1}, wxS("画布转换的代码总量超过 50000 个语法标记。"));
        for (std::size_t pos = 0; pos < tokens.size();)
        {
            const auto first = pos;
            if (tokens[pos].text != "module") Fail(tokens[pos], wxS("画布转换仅支持 module；宏、include、package 和接口暂不支持。"));
            if (++pos >= tokens.size() || !Identifier(tokens[pos].text)) Fail(tokens[first], wxS("缺少模块名称。"));
            const auto name = tokens[pos++].text;
            while (pos < tokens.size() && tokens[pos].text != "endmodule")
            { if (tokens[pos].text == "module") Fail(tokens[pos], wxS("模块没有用 endmodule 结束。")); ++pos; }
            if (pos == tokens.size()) Fail(tokens[first], wxS("模块没有用 endmodule 结束。"));
            if (result.size() >= 128) Fail(tokens[first], wxS("一次最多转换 128 个模块定义。"));
            if (!result.emplace(name, Tokens(tokens.begin() + first, tokens.begin() + ++pos)).second)
                Fail(tokens[first], wxS("模块名称重复：") + wxString::FromUTF8(name));
        }
    }
    if (result.empty()) Fail({}, wxS("没有找到 module 定义。"));
    return result;
}
struct Expr
{
    Token token;
    std::string op; // net, 0, 1, or a scalar operator.
    std::vector<std::shared_ptr<Expr>> args;
    int height = 1;
    bool unsized = false;
};
using E = std::shared_ptr<Expr>;
E Node(const Token& token, const std::string& op, std::vector<E> args = {})
{
    int height = 1; for (const auto& arg : args) height = std::max(height, arg->height + 1);
    if (height > 96) Fail(token, wxS("表达式嵌套过深，请拆分为多个 wire 和 assign。"));
    if (std::any_of(args.begin(), args.end(), [](const auto& arg) { return arg->unsized; }))
        Fail(token, wxS("复合表达式中的常量请写为 1'b0 或 1'b1，避免 Verilog 的 32 位无尺寸常量改变结果。"));
    return std::make_shared<Expr>(Expr{token, op, std::move(args), height, (op == "0" || op == "1") && (token.text == "0" || token.text == "1")});
}
struct Instance { Token type, name; std::vector<E> positional; std::map<std::string, E> named; bool byName = false; };
struct Parsed
{
    Token name;
    std::vector<std::string> ports;
    std::map<std::string, std::string> nets;
    std::map<std::string, E> drivers;
    std::vector<Instance> instances;
};
class Parser
{
    const Tokens& m_tokens; std::size_t m_pos = 0;
    Parsed m_result;
    const Token& Peek() const { return m_tokens[std::min(m_pos, m_tokens.size() - 1)]; }
    Token Take() { if (m_pos >= m_tokens.size()) Fail(m_tokens.back(), wxS("代码意外结束。")); return m_tokens[m_pos++]; }
    bool Match(const std::string& text) { if (Peek().text != text) return false; Take(); return true; }
    void Need(const std::string& text) { if (!Match(text)) Fail(Peek(), wxS("此处需要 ") + wxString::FromUTF8(text)); }
    Token Name() { auto token = Take(); if (!Identifier(token.text) || Reserved(token.text)) Fail(token, wxS("需要有效的单比特标识符；总线、位选择和拼接暂不支持。")); return token; }
    void Qualifiers()
    { while (Peek().text == "wire" || Peek().text == "reg" || Peek().text == "logic") Take(); }
    static int Precedence(const std::string& op)
    {
        if (op == "||") return 1; if (op == "&&") return 2; if (op == "|") return 3;
        if (op == "^" || op == "~^" || op == "^~") return 4; if (op == "&") return 5;
        if (op == "==" || op == "!=") return 6;
        if (op == "<" || op == ">" || op == "<=" || op == ">=") return 7;
        return -1;
    }
    E Expression(int minimum = 0, int depth = 0)
    {
        if (depth >= 96) Fail(Peek(), wxS("表达式嵌套过深。"));
        auto token = Take(); E value;
        if (token.text == "~" || token.text == "!") value = Node(token, token.text, {Expression(8, depth + 1)});
        else if (token.text == "(") { value = Expression(0, depth + 1); Need(")"); }
        else if (Identifier(token.text)) value = Node(token, "net");
        else
        {
            auto literal = token.text; literal.erase(std::remove(literal.begin(), literal.end(), '_'), literal.end());
            std::transform(literal.begin(), literal.end(), literal.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            if (literal == "0" || literal == "'0" || literal == "1'b0" || literal == "1'd0" || literal == "1'h0" || literal == "1'o0") value = Node(token, "0");
            else if (literal == "1" || literal == "'1" || literal == "1'b1" || literal == "1'd1" || literal == "1'h1" || literal == "1'o1") value = Node(token, "1");
            else Fail(token, wxS("仅支持单比特组合逻辑和 0/1 常量；不支持总线、X/Z、算术、延时及过程语句。"));
        }
        while (Precedence(Peek().text) >= minimum && Precedence(Peek().text) >= 0)
        {
            const auto op = Take(); auto right = Expression(Precedence(op.text) + 1, depth + 1);
            value = Node(op, op.text, {value, right});
        }
        if (minimum == 0 && Match("?"))
        { auto yes = Expression(0, depth + 1); Need(":"); value = Node(token, "?:", {value, yes, Expression(0, depth + 1)}); }
        return value;
    }
    void Declare(const Token& name, const std::string& kind)
    {
        auto [entry, inserted] = m_result.nets.emplace(name.text, kind);
        if (!inserted)
        {
            if (entry->second == "port") entry->second = kind;
            else if (kind == "wire" && (entry->second == "input" || entry->second == "output")) return;
            else Fail(name, wxS("信号重复声明：") + wxString::FromUTF8(name.text));
        }
    }
    void Drive(const Token& target, E expression)
    {
        if (!m_result.drivers.emplace(target.text, std::move(expression)).second)
            Fail(target, wxS("同一信号不能有多个驱动：") + wxString::FromUTF8(target.text));
    }
    void Declaration()
    {
        const auto kind = Take().text; Qualifiers();
        do { const auto name = Name(); Declare(name, kind == "reg" || kind == "logic" ? "wire" : kind);
            if (Match("=")) { if (kind != "wire") Fail(name, wxS("画布转换不支持变量初始值；请使用 assign 或常量连线。")); Drive(name, Expression()); }
        } while (Match(","));
        Need(";");
    }
    void Primitive()
    {
        const auto type = Take();
        do
        {
            if (Peek().text != "(") Name(); Need("("); const auto target = Name(); Need(",");
            std::vector<E> args; do { args.push_back(Expression()); } while (Match(",")); Need(")");
            const bool unary = type.text == "buf" || type.text == "not";
            if ((unary && args.size() != 1) || (!unary && (args.size() < 2 || args.size() > 16)))
                Fail(type, wxS("buf/not 需要一个输入，其它门需要 2 至 16 个输入。"));
            E expression;
            if (unary) expression = type.text == "buf" ? args[0] : Node(type, "~", args);
            else
            {
                const auto op = type.text == "and" || type.text == "nand" ? "&" : type.text == "or" || type.text == "nor" ? "|" : "^";
                expression = Node(type, op, args);
                if (type.text == "nand" || type.text == "nor" || type.text == "xnor") expression = Node(type, "~", {expression});
            }
            Drive(target, expression);
        } while (Match(","));
        Need(";");
    }
    void ModuleInstance()
    {
        const auto type = Name();
        do
        {
            Instance instance; instance.type = type; instance.name = Name(); Need("(");
            instance.byName = Peek().text == ".";
            if (!Match(")"))
            {
                do
                {
                    if (instance.byName)
                    {
                        Need("."); const auto port = Name(); Need("("); auto value = Expression(); Need(")");
                        if (!instance.named.emplace(port.text, value).second) Fail(port, wxS("实例端口重复连接。"));
                    }
                    else instance.positional.push_back(Expression());
                } while (Match(","));
                Need(")");
            }
            m_result.instances.push_back(std::move(instance));
        } while (Match(","));
        Need(";");
    }
public:
    explicit Parser(const Tokens& tokens) : m_tokens(tokens) {}
    Parsed Parse()
    {
        Need("module"); m_result.name = Name();
        if (Match("("))
        {
            std::string direction;
            if (!Match(")"))
            {
                do
                {
                    if (Peek().text == "input" || Peek().text == "output") { direction = Take().text; Qualifiers(); }
                    const auto name = Name();
                    if (std::find(m_result.ports.begin(), m_result.ports.end(), name.text) != m_result.ports.end()) Fail(name, wxS("端口名称重复。"));
                    m_result.ports.push_back(name.text); Declare(name, direction.empty() ? "port" : direction);
                } while (Match(","));
                Need(")");
            }
        }
        Need(";");
        while (Peek().text != "endmodule")
        {
            const auto text = Peek().text;
            if (text == "input" || text == "output" || text == "wire" || text == "reg" || text == "logic") Declaration();
            else if (Match("assign"))
            { do { const auto target = Name(); Need("="); Drive(target, Expression()); } while (Match(",")); Need(";"); }
            else if (text == "and" || text == "or" || text == "not" || text == "nand" || text == "nor" || text == "xor" || text == "xnor" || text == "buf") Primitive();
            else if (text == "always" || text == "always_comb" || text == "always_ff" || text == "initial" || text == "generate" || text == "parameter" || text == "localparam" || text == "inout" || text == "function" || text == "task")
                Fail(Peek(), wxS("画布转换暂不支持过程块、时序逻辑、参数、generate、inout 和函数；请选组合逻辑设计模块，不要选 Testbench。"));
            else if (Match(";")) continue;
            else ModuleInstance();
        }
        Need("endmodule");
        for (const auto& port : m_result.ports)
            if (m_result.nets.at(port) != "input" && m_result.nets.at(port) != "output")
                Fail(m_result.name, wxS("每个端口都必须声明为 input/output：") + wxString::FromUTF8(port));
        for (const auto& [name, kind] : m_result.nets)
        {
            if (kind == "port") Fail(m_result.name, wxS("端口未声明 input/output：") + wxString::FromUTF8(name));
            if ((kind == "input" || kind == "output") && std::find(m_result.ports.begin(), m_result.ports.end(), name) == m_result.ports.end())
                Fail(m_result.name, wxS("输入输出必须列在模块端口中：") + wxString::FromUTF8(name));
        }
        return std::move(m_result);
    }
};
struct Signal { int id = 0, pin = 0; bool operator==(const Signal&) const = default; };
class Builder
{
    const Index& m_index; const CircuitDocument& m_baseline; const VerilogImport::Link& m_previous;
    std::map<std::string, Parsed> m_parsed;
    std::map<std::string, Token> m_nets;
    std::map<std::string, E> m_drivers;
    std::map<std::string, Signal> m_signals;
    std::set<std::string> m_active, m_modules;
    std::set<int> m_used, m_reserved;
    std::map<int, CircuitComponentData> m_old;
    std::map<int, std::size_t> m_positions;
    std::map<std::string, Signal> m_comparators;
    std::vector<std::pair<std::string, std::string>> m_outputs;
    std::map<int, std::string> m_portLabels;
    std::set<int> m_preserved;
    int m_next = 1, m_scopes = 0, m_steps = 0;
    VerilogImport::Result m_result;
    Parsed& Module(const std::string& name, const Token& where)
    {
        auto found = m_parsed.find(name); if (found != m_parsed.end()) return found->second;
        const auto source = m_index.find(name); if (source == m_index.end()) Fail(where, wxS("未找到模块定义：") + wxString::FromUTF8(name));
        return m_parsed.emplace(name, Parser(source->second).Parse()).first->second;
    }
    E Qualified(const E& value, const std::string& prefix, const Parsed& module, int depth = 0)
    {
        if (depth > 128) Fail(value->token, wxS("表达式过深。"));
        auto copy = Node(value->token, value->op);
        if (value->op == "net")
        {
            if (!module.nets.contains(value->token.text)) Fail(value->token, wxS("信号未声明：") + wxString::FromUTF8(value->token.text));
            copy->token.text = prefix + value->token.text;
        }
        for (const auto& arg : value->args) copy->args.push_back(Qualified(arg, prefix, module, depth + 1));
        return copy;
    }
    void Drive(const std::string& net, E expression, const Token& where)
    { if (!m_drivers.emplace(net, std::move(expression)).second) Fail(where, wxS("信号有多个驱动：") + wxString::FromUTF8(net)); }
    int Hint(const std::string& name, const std::string& prefix, const std::string& suffix = {}) const
    {
        if (!m_previous.exportedNames || !name.starts_with(prefix) || (!suffix.empty() && !name.ends_with(suffix))) return 0;
        auto digits = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
        if (digits.empty() || digits.size() > 10 || !std::all_of(digits.begin(), digits.end(), [](unsigned char ch) { return std::isdigit(ch); })) return 0;
        try { const auto id = std::stoll(digits); return id > 0 && id <= 2147483647 ? static_cast<int>(id) : 0; } catch (...) { return 0; }
    }
    Signal Add(const std::string& key, const std::string& type, int inputs, int hint, bool high = false)
    {
        if (m_result.document.components.size() >= CircuitLimits::MaxComponents) Fail({}, wxS("转换结果超过 1000 个元件。"));
        int id = 0;
        if (const auto old = m_previous.identities.find(key); old != m_previous.identities.end()) id = old->second;
        if ((!id || !m_old.contains(id) || m_used.contains(id)) && hint && m_old.contains(hint) && !m_used.contains(hint)) id = hint;
        if (!id || !m_old.contains(id) || m_used.contains(id))
        { while (m_used.contains(m_next) || m_reserved.contains(m_next)) ++m_next; id = m_next++; }
        CircuitComponentData part; part.id = id; part.type = type; part.inputCount = inputs; part.high = high;
        if (m_old.contains(id))
        {
            const auto& old = m_old.at(id); part.x = old.x; part.y = old.y; part.rotation = old.rotation; m_preserved.insert(id);
            if (type == old.type && (type == "INPUT" || type == "BUTTON")) { part.high = old.high; part.waveform = old.waveform; }
            if (type == "PROBE") part.probeLabel = old.probeLabel;
        }
        m_used.insert(id); m_positions[id] = m_result.document.components.size(); m_result.document.components.push_back(part);
        m_result.link.identities[key] = id; return {id, 0};
    }
    void Wire(Signal from, int id, int pin)
    {
        if (m_result.document.wires.size() >= CircuitLimits::MaxWires) Fail({}, wxS("转换结果超过 4000 条连线。"));
        m_result.document.wires.push_back({from.id, from.pin, id, pin, {}});
    }
    void Elaborate(const std::string& name, const std::string& prefix, const std::map<std::string, E>& inputs, int depth)
    {
        if (depth > 32 || ++m_scopes > 128) Fail({}, wxS("模块层级过深或实例超过 128 个。"));
        auto& module = Module(name, {});
        if (!m_modules.insert(name).second) Fail(module.name, wxS("不允许递归模块实例。"));
        for (const auto& [net, kind] : module.nets) m_nets.emplace(prefix + net, Token{prefix + net, module.name.source, module.name.line});
        for (const auto& port : module.ports)
        {
            const auto& kind = module.nets.at(port); const auto net = prefix + port;
            if (kind == "input")
            {
                if (depth == 0)
                {
                    const int hint = Hint(port, "in_c"); std::string type = "INPUT";
                    if (m_old.contains(hint) && m_old.at(hint).type == "BUTTON") type = "BUTTON";
                    auto signal = Add("input:" + port, type, 0, hint); m_signals[net] = signal; m_portLabels[signal.id] = port;
                }
                else { if (!inputs.contains(port)) Fail(module.name, wxS("实例输入未连接：") + wxString::FromUTF8(port)); Drive(net, inputs.at(port), module.name); }
            }
            else if (depth == 0) m_outputs.push_back({port, net});
        }
        for (const auto& [net, expression] : module.drivers)
        {
            if (!module.nets.contains(net)) Fail(expression->token, wxS("assign 目标未声明：") + wxString::FromUTF8(net));
            if (module.nets.at(net) == "input") Fail(expression->token, wxS("不能给 input 再添加驱动。"));
            Drive(prefix + net, Qualified(expression, prefix, module), expression->token);
        }
        std::set<std::string> instances;
        for (const auto& instance : module.instances)
        {
            if (!instances.insert(instance.name.text).second || module.nets.contains(instance.name.text)) Fail(instance.name, wxS("实例名称重复或与信号名冲突。"));
            auto& child = Module(instance.type.text, instance.type);
            if ((instance.byName && instance.named.size() != child.ports.size()) || (!instance.byName && instance.positional.size() != child.ports.size()))
                Fail(instance.name, wxS("实例必须显式连接全部端口，且端口数量必须匹配。"));
            std::map<std::string, E> childInputs;
            const auto childPrefix = prefix + instance.name.text + ".";
            for (std::size_t i = 0; i < child.ports.size(); ++i)
            {
                const auto& port = child.ports[i];
                if (instance.byName && !instance.named.contains(port)) Fail(instance.name, wxS("实例端口名不匹配：") + wxString::FromUTF8(port));
                const auto expression = instance.byName ? instance.named.at(port) : instance.positional[i];
                const auto connected = Qualified(expression, prefix, module);
                if (child.nets.at(port) == "input") childInputs.emplace(port, connected);
                else
                {
                    if (expression->op != "net" || module.nets.at(expression->token.text) == "input") Fail(expression->token, wxS("实例输出必须连接到已声明的 wire/output 信号。"));
                    auto output = Node(instance.name, "net"); output->token.text = childPrefix + port;
                    Drive(connected->token.text, output, instance.name);
                }
            }
            Elaborate(instance.type.text, childPrefix, childInputs, depth + 1);
        }
        m_modules.erase(name);
    }
    Signal Net(const std::string& name, const Token& where, int depth)
    {
        if (++m_steps > 20000 || depth > 256) Fail(where, wxS("逻辑依赖过深或转换规模过大。"));
        if (const auto found = m_signals.find(name); found != m_signals.end()) return found->second;
        if (!m_active.insert(name).second) Fail(where, wxS("检测到组合逻辑反馈环路：") + wxString::FromUTF8(name));
        if (!m_nets.contains(name) || !m_drivers.contains(name)) Fail(where, wxS("信号没有驱动，无法在二态画布上表示：") + wxString::FromUTF8(name));
        const auto result = Expression(m_drivers.at(name), "net:" + name, Hint(name, "n_c", "_o0"), depth + 1);
        m_active.erase(name); m_signals[name] = result; m_result.link.identities["net:" + name] = result.id; return result;
    }
    void Flatten(const E& expression, const std::string& op, std::vector<E>& operands)
    {
        if (operands.size() > 1000) Fail(expression->token, wxS("表达式太长。"));
        if (expression->op == op) for (const auto& arg : expression->args) Flatten(arg, op, operands); else operands.push_back(expression);
    }
    Signal Gate(const E& expression, const std::string& key, const std::string& type, const std::vector<E>& args, int hint, int depth)
    {
        std::vector<Signal> signals;
        for (std::size_t i = 0; i < args.size(); ++i) signals.push_back(Expression(args[i], key + "/" + std::to_string(i), 0, depth + 1));
        auto signal = Add(key, type, static_cast<int>(signals.size()), hint);
        for (std::size_t i = 0; i < signals.size(); ++i) Wire(signals[i], signal.id, static_cast<int>(i));
        return signal;
    }
    Signal Expression(const E& expression, const std::string& key, int hint, int depth)
    {
        if (++m_steps > 20000 || depth > 256) Fail(expression->token, wxS("表达式过深或电路规模过大。"));
        const auto& op = expression->op;
        if (op == "net") return Net(expression->token.text, expression->token, depth + 1);
        if (op == "0" || op == "1") return Add(key, "CONSTANT", 0, hint, op == "1");
        const bool negated = op == "~" || op == "!";
        const auto core = negated ? expression->args[0] : expression;
        if (core->op == "&" || core->op == "|" || core->op == "^" || core->op == "&&" || core->op == "||")
        {
            std::vector<E> args; Flatten(core, core->op, args);
            if (args.size() >= 2 && args.size() <= 16)
            {
                const bool andGate = core->op == "&" || core->op == "&&", xorGate = core->op == "^";
                if (!negated || !xorGate) return Gate(expression, key, andGate ? (negated ? "NAND" : "AND") : xorGate ? "XOR" : (negated ? "NOR" : "OR"), args, hint, depth);
            }
        }
        if (negated) return Gate(expression, key, "NOT", expression->args, hint, depth);
        if (op == "&" || op == "|" || op == "^" || op == "&&" || op == "||")
            return Gate(expression, key, op == "&" || op == "&&" ? "AND" : op == "^" ? "XOR" : "OR", expression->args, hint, depth);
        if (op == "~^" || op == "^~") return Expression(Node(expression->token, "~", {Node(expression->token, "^", expression->args)}), key, hint, depth + 1);
        if (op == "?:") return Gate(expression, key, "MUX", {expression->args[2], expression->args[1], expression->args[0]}, hint, depth);
        if (op == "==" || op == "!=" || op == ">" || op == "<" || op == ">=" || op == "<=")
        {
            const auto a = Expression(expression->args[0], key + "/0", 0, depth + 1), b = Expression(expression->args[1], key + "/1", 0, depth + 1);
            const auto compareKey = std::to_string(a.id) + ":" + std::to_string(a.pin) + "," + std::to_string(b.id) + ":" + std::to_string(b.pin);
            Signal compare;
            if (m_comparators.contains(compareKey)) compare = m_comparators.at(compareKey);
            else { compare = Add(key + "/compare", "COMPARATOR", 2, hint); Wire(a, compare.id, 0); Wire(b, compare.id, 1); m_comparators[compareKey] = compare; }
            compare.pin = op == ">" || op == "<=" ? 0 : op == "<" || op == ">=" ? 2 : 1;
            if (op == "!=" || op == ">=" || op == "<=") { const auto output = Add(key, "NOT", 1, 0); Wire(compare, output.id, 0); return output; }
            m_result.link.identities[key] = compare.id; return compare;
        }
        Fail(expression->token, wxS("不支持此表达式。"));
    }
    void Layout(const wxSize& available)
    {
        std::map<int, int> incoming, depths;
        std::map<int, std::vector<int>> next;
        for (const auto& part : m_result.document.components) incoming[part.id] = 0;
        for (const auto& wire : m_result.document.wires) { ++incoming[wire.targetId]; next[wire.sourceId].push_back(wire.targetId); }
        std::queue<int> ready; for (const auto& [id, count] : incoming) if (!count) ready.push(id);
        while (!ready.empty()) { const auto id = ready.front(); ready.pop(); for (const auto to : next[id]) { depths[to] = std::max(depths[to], depths[id] + 1); if (!--incoming[to]) ready.push(to); } }
        std::vector<wxRect> occupied;
        for (const auto& part : m_result.document.components) if (m_preserved.contains(part.id)) occupied.push_back(AiCircuitExecutor::ComponentBounds(part).Inflate(12));
        for (const auto& text : m_result.document.texts) occupied.push_back(text.rect);
        const int width = available.x > 0 ? available.x : 1400, height = available.y > 0 ? available.y : 900;
        const int columns = std::max(1, (width - 100) / 180), rows = std::max(1, (height - 100) / 110);
        for (auto& part : m_result.document.components)
        {
            if (m_preserved.contains(part.id)) continue;
            bool placed = false;
            for (int columnOffset = 0; columnOffset < columns && !placed; ++columnOffset)
                for (int row = 0; row < rows && !placed; ++row)
                {
                    part.x = 40 + ((depths[part.id] + columnOffset) % columns) * 180; part.y = 45 + row * 110;
                    const auto box = AiCircuitExecutor::ComponentBounds(part).Inflate(12);
                    if (!wxRect(0, 0, width, height).Contains(box)) continue;
                    if (std::any_of(occupied.begin(), occupied.end(), [&](const auto& old) { return old.Intersects(box); })) continue;
                    occupied.push_back(box); placed = true;
                }
            if (!placed) Fail({}, wxS("当前绘图区放不下转换后的电路，请放大主窗口或减少元件。"));
        }
        for (const auto& [id, name] : m_portLabels)
        {
            if (m_previous.exportedNames && (Hint(name, "in_c") || Hint(name, "out_c"))) continue;
            const auto& part = m_result.document.components[m_positions.at(id)];
            const auto box = AiCircuitExecutor::ComponentBounds(part);
            const auto label = wxString::FromUTF8(name);
            if (std::any_of(m_result.document.texts.begin(), m_result.document.texts.end(), [&](const auto& text) { return text.text == label && text.rect.Intersects(wxRect(box).Inflate(100)); })) continue;
            CircuitTextData text{wxRect(std::max(0, box.x - 10), std::min(height - 30, box.GetBottom() + 5), 130, 26), 10, label};
            m_result.document.texts.push_back(text); m_result.link.labels.push_back(text);
        }
        // Retain manual paths only when the endpoints' models and placements
        // stayed identical; all changed connections use ordinary auto routing.
        for (auto& wire : m_result.document.wires)
        {
            if (!m_old.contains(wire.sourceId) || !m_old.contains(wire.targetId)) continue;
            const auto unchanged = [&](int id) { const auto& a = m_old.at(id); const auto& b = m_result.document.components[m_positions.at(id)];
                return a.type == b.type && a.inputCount == b.inputCount && a.x == b.x && a.y == b.y && a.rotation == b.rotation; };
            if (!unchanged(wire.sourceId) || !unchanged(wire.targetId)) continue;
            for (const auto& old : m_baseline.wires)
                if (old.sourceId == wire.sourceId && old.sourcePin == wire.sourcePin && old.targetId == wire.targetId && old.targetPin == wire.targetPin) { wire.route = old.route; break; }
        }
    }
public:
    Builder(const Index& index, const CircuitDocument& baseline, const VerilogImport::Link& previous)
        : m_index(index), m_baseline(baseline), m_previous(previous)
    {
        m_result.document.formatVersion = 3; m_result.document.simulation = baseline.simulation;
        m_result.link.linked = true; m_result.link.exportedNames = previous.exportedNames;
        if (previous.linked)
        {
            for (const auto& part : baseline.components) { m_old.emplace(part.id, part); m_reserved.insert(part.id); }
            m_result.document.texts = baseline.texts;
            for (const auto& label : previous.labels)
                std::erase_if(m_result.document.texts, [&](const auto& text) { return text.rect == label.rect && text.pointSize == label.pointSize && text.text == label.text; });
        }
    }
    VerilogImport::Result Build(const std::string& top, const wxSize& available)
    {
        Elaborate(top, "", {}, 0);
        for (const auto& [name, expression] : m_drivers) Net(name, expression->token, 0);
        for (const auto& [port, net] : m_outputs)
        {
            const auto source = Net(net, {}, 0); const int hint = Hint(port, "out_c"); std::string type = "OUTPUT";
            if (m_old.contains(hint) && (m_old.at(hint).type == "PROBE" || m_old.at(hint).type == "LED")) type = m_old.at(hint).type;
            auto output = Add("output:" + port, type, 1, hint); Wire(source, output.id, 0); m_portLabels[output.id] = port;
        }
        wxString error;
        if (m_result.document.components.empty()) Fail({}, wxS("所选模块没有可放到画布上的逻辑或端口。"));
        if (!CircuitValidation::Validate(m_result.document, error)) Fail({}, error);
        Layout(available);
        if (!CircuitValidation::Validate(m_result.document, error)) Fail({}, error);
        m_result.top = wxString::FromUTF8(top); return std::move(m_result);
    }
};
void Error(const Failure& failure, wxString& error, VerilogWorkspace::Diagnostic* diagnostic)
{
    error = failure.message;
    if (failure.token.source) { if (diagnostic) *diagnostic = {failure.token.source, failure.token.line, failure.message}; error = wxString::Format(wxS("第 %d 行："), failure.token.line) + error; }
}
}

bool VerilogImport::ListModules(const std::vector<VerilogWorkspace::Source>& sources, std::vector<Module>& modules,
    wxString& error, VerilogWorkspace::Diagnostic* diagnostic)
{
    try { const auto index = ReadIndex(sources); std::vector<Module> result;
        for (const auto& [name, tokens] : index) result.push_back({wxString::FromUTF8(name), tokens[0].source});
        modules = std::move(result); error.clear(); return true; }
    catch (const Failure& failure) { Error(failure, error, diagnostic); return false; }
    catch (const std::exception& exception) { error = wxString::FromUTF8(exception.what()); return false; }
}
bool VerilogImport::Convert(const std::vector<VerilogWorkspace::Source>& sources, const wxString& top,
    const CircuitDocument& baseline, const Link& previous, const wxSize& available,
    Result& result, wxString& error, VerilogWorkspace::Diagnostic* diagnostic)
{
    try
    {
        const auto index = ReadIndex(sources);
        const auto selected = top.empty() && index.size() == 1 ? index.begin()->first : top.ToStdString(wxConvUTF8);
        if (!index.contains(selected)) Fail({}, wxS("请选择要转换的设计模块。"));
        if (!CircuitValidation::Validate(baseline, error)) return false;
        auto converted = Builder(index, baseline, previous).Build(selected, available);
        result = std::move(converted); error.clear(); return true;
    }
    catch (const Failure& failure) { Error(failure, error, diagnostic); return false; }
    catch (const std::exception& exception) { error = wxString::FromUTF8(exception.what()); return false; }
}
