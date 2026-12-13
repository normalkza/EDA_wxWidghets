#pragma once
#include "VerilogToCircuit.h"
#include "DigitalSimulator.h"
#include "CircuitValidation.h"
#include <functional>
#include <sstream>

namespace verilog_import_regression
{
inline void Check(bool ok, const char* what) { if (!ok) throw std::runtime_error(std::string("Verilog import: ") + what); }
inline const CircuitComponentData& Part(const CircuitDocument& doc, int id)
{ for (const auto& part : doc.components) if (part.id == id) return part; throw std::runtime_error("missing component"); }
inline bool Value(const VerilogImport::Result& result, const std::map<std::string, bool>& inputs, const std::string& output)
{
    auto doc = result.document;
    for (const auto& [name, high] : inputs)
        for (auto& part : doc.components) if (part.id == result.link.identities.at("input:" + name)) part.high = high;
    DigitalSimulator simulator; wxString error;
    Check(simulator.Compile(doc, 1, error), "converted circuit compiles in the native simulator");
    const auto level = simulator.GetValue(result.link.identities.at("output:" + output), PinType::Input, 0);
    Check(level.has_value(), "output pin exists"); return *level == LogicValue::High;
}
inline VerilogImport::Result Convert(const wxString& code)
{
    VerilogImport::Result result; wxString error;
    if (!VerilogImport::Convert({{1,"design.v",{},code}}, "top", {}, {}, wxSize(2000, 1600), result, error))
        throw std::runtime_error(error.ToStdString(wxConvUTF8));
    return result;
}
inline void RealSemantics(const wxString& compiler)
{
    const std::vector<std::string> expressions{"a & b", "a | b", "a ^ b", "~a", "~(a & b)", "~(a | b)",
        "a ~^ b", "a ^~ b", "s ? a : b", "a == b", "a != b", "a > b", "a < b", "a >= b", "a <= b",
        "a | b & s", "a ^ b & s", "a && !b || s", "a ? b : s ? a : ~b", "a & 1'b1 | 1'b0"};
    std::ostringstream design, bench;
    design << "module top(input a,b,s";
    for(std::size_t i=0;i<expressions.size();++i) design<<",output y"<<i;
    design<<");\n";
    for(std::size_t i=0;i<expressions.size();++i) design<<"assign y"<<i<<"="<<expressions[i]<<";\n";
    design<<"endmodule\n";
    const auto converted=Convert(wxString::FromUTF8(design.str()));
    bench<<"module equivalence_tb; reg a,b,s; wire ["<<expressions.size()-1<<":0] y; top dut(.a(a),.b(b),.s(s)";
    for(std::size_t i=0;i<expressions.size();++i) bench<<",.y"<<i<<"(y["<<i<<"])";
    bench<<"); initial begin\n";
    for(int bits=0;bits<8;++bits)
    {
        const std::map<std::string,bool> values{{"a",bool(bits&1)},{"b",bool(bits&2)},{"s",bool(bits&4)}};
        bench<<"{s,b,a}=3'd"<<bits<<"; #1; if(y !== "<<expressions.size()<<"'b";
        for(std::size_t i=expressions.size();i--;) bench<<(Value(converted,values,"y"+std::to_string(i))?'1':'0');
        bench<<") $fatal(1,\"native/import semantics mismatch\");\n";
    }
    bench<<"$display(\"PASS: import equivalence\"); $finish; end endmodule\n";
    VerilogRunner::Request request;request.compiler=compiler;request.runtime=VerilogRunner::FindTool("vvp.exe",compiler);
    request.simulate=true;request.top="equivalence_tb";
    request.sources={{1,"design.v",{},wxString::FromUTF8(design.str())},{2,"equivalence_tb.v",{},wxString::FromUTF8(bench.str())}};
    std::atomic_bool cancelled{false};const auto result=VerilogRunner::Run(request,cancelled);
    if(!result.success)std::cerr<<result.output.ToStdString(wxConvUTF8)<<std::endl;
    Check(result.success&&result.output.Contains("PASS: import equivalence"),"native converted circuit matches actual Icarus for 20 expressions across all eight input combinations");
    std::cout<<"PASS: 160 scalar Verilog/import comparisons against real Icarus/VVP."<<std::endl;
}
inline void Run()
{
    VerilogImport::Result result; wxString error; VerilogWorkspace::Diagnostic diagnostic;
    struct Case { const char* expression; std::function<bool(bool,bool,bool)> expected; };
    const Case cases[] = {
        {"a & b", [](bool a,bool b,bool){return a&&b;}}, {"a | b", [](bool a,bool b,bool){return a||b;}},
        {"a ^ b", [](bool a,bool b,bool){return a!=b;}}, {"~a", [](bool a,bool,bool){return !a;}},
        {"~(a & b)", [](bool a,bool b,bool){return !(a&&b);}}, {"~(a | b)", [](bool a,bool b,bool){return !(a||b);}},
        {"a ~^ b", [](bool a,bool b,bool){return a==b;}}, {"a ^~ b", [](bool a,bool b,bool){return a==b;}},
        {"s ? a : b", [](bool a,bool b,bool s){return s?a:b;}},
        {"a == b", [](bool a,bool b,bool){return a==b;}}, {"a != b", [](bool a,bool b,bool){return a!=b;}},
        {"a > b", [](bool a,bool b,bool){return a>b;}}, {"a < b", [](bool a,bool b,bool){return a<b;}},
        {"a >= b", [](bool a,bool b,bool){return a>=b;}}, {"a <= b", [](bool a,bool b,bool){return a<=b;}},
        {"a | b & s", [](bool a,bool b,bool s){return a||(b&&s);}},
        {"a ^ b & s", [](bool a,bool b,bool s){return a!=(b&&s);}},
        {"a && !b || s", [](bool a,bool b,bool s){return (a&&!b)||s;}},
        {"a ? b : s ? a : ~b", [](bool a,bool b,bool s){return a?b:s?a:!b;}},
        {"a & 1'b1 | 1'b0", [](bool a,bool,bool){return a;}}
    };
    for (const auto& test : cases)
    {
        const auto code = "module top(input a,b,s, output y); assign y=" + wxString::FromUTF8(test.expression) + "; endmodule";
        result = Convert(code);
        for (int bits=0;bits<8;++bits)
        {
            const bool a=bits&1,b=bits&2,s=bits&4;
            Check(Value(result, {{"a",a},{"b",b},{"s",s}}, "y") == test.expected(a,b,s), test.expression);
        }
    }
    result = Convert("module top(a,b,y); input a,b; output y; wire t; nand g1(t,a,b); not g2(y,t); endmodule");
    Check(Value(result, {{"a",true},{"b",true}}, "y") && !Value(result, {{"a",true},{"b",false}}, "y"), "non-ANSI ports and gate instances");
    std::vector<VerilogWorkspace::Source> sources{{1,"full_adder.v",{},VerilogWorkspace::FullAdder()},
        {2,"full_adder_tb.v",{},VerilogWorkspace::FullAdderTestbench()}};
    Check(VerilogImport::Convert(sources,"full_adder",{},{},wxSize(2000,1600),result,error), "design can be selected alongside a testbench");
    for(int bits=0;bits<8;++bits)
    {
        const std::map<std::string,bool> values{{"a",bool(bits&1)},{"b",bool(bits&2)},{"cin",bool(bits&4)}};
        const int total=int(bool(bits&1))+int(bool(bits&2))+int(bool(bits&4));
        Check(Value(result,values,"sum")==bool(total&1) && Value(result,values,"cout")==bool(total&2), "full-adder import truth table");
    }
    sources.push_back({3,"top.v",{},"module top(input a,b,c,output sum,cout); full_adder u(.a(a),.b(b),.cin(c),.sum(sum),.cout(cout)); endmodule"});
    Check(VerilogImport::Convert(sources,"top",{},{},wxSize(2000,1600),result,error), "named hierarchical module instance");
    Check(Value(result,{{"a",true},{"b",true},{"c",true}},"sum") && Value(result,{{"a",true},{"b",true},{"c",true}},"cout"), "flattened hierarchy simulates correctly");
    result = Convert("module child(input a,b,output y); assign y=a^b; endmodule module top(input a,b,output y); child u(a,b,y); endmodule");
    Check(Value(result,{{"a",true},{"b",false}},"y"), "positional module instance");

    CircuitDocument original; original.formatVersion=3;
    original.components={{11,"INPUT",80,100,0,true},{22,"BUTTON",80,300,0},{33,"AND",400,100,2,false,90},{44,"PROBE",750,100,1}};
    original.components[3].probeLabel="observed";
    original.wires={{11,0,33,0,{}},{22,0,33,1,{}},{33,0,44,0,{}}};
    original.texts={{wxRect(20,600,180,40),14,wxS("保留标注")}};
    wxString code; Check(VerilogWorkspace::FromCircuit(original,code,error), "canvas exports for roundtrip");
    VerilogImport::Link link;link.linked=link.exportedNames=true;
    code.Replace(" & "," | ");
    Check(VerilogImport::Convert({{1,"roundtrip.v",{},code}},"circuit_top",original,link,wxSize(2000,1600),result,error), "edited export converts back");
    const auto& gate=Part(result.document,33);
    Check(gate.type=="OR" && gate.rotation==90 && gate.x==400 && gate.y==100, "logic changes while stable component placement and rotation remain");
    Check(Part(result.document,11).high && Part(result.document,22).type=="BUTTON" && Part(result.document,44).probeLabel=="observed", "input state, button role and probe role survive roundtrip");
    Check(result.document.texts.size()==1 && result.document.texts[0].text==original.texts[0].text, "existing annotations survive roundtrip");
    code.Replace(" | "," ^ ");
    VerilogImport::Result changed;
    Check(VerilogImport::Convert({{1,"roundtrip.v",{},code}},"circuit_top",result.document,result.link,wxSize(2000,1600),changed,error) && Part(changed.document,33).type=="XOR", "successive updates retain identities");
    result=Convert("module top(input a,b,output y); assign y=a&b; endmodule");
    Check(VerilogImport::Convert({{1,"top.v",{},"module top(input a,b,output y); assign y=a|b; endmodule"}},"top",result.document,result.link,wxSize(2000,1600),changed,error), "handwritten source supports repeated edits");
    Check(changed.link.identities==result.link.identities && changed.document.texts.size()==result.document.texts.size(), "repeated imports preserve IDs and avoid duplicate generated labels");

    const wxString rejected[] = {
        "module top(input [3:0] a,output y); assign y=a[0]; endmodule",
        "module top(input a,output reg y); always @* y=a; endmodule",
        "module top(input a,output y); assign y=missing; endmodule",
        "module top(input a,output y); assign y=a; assign y=~a; endmodule",
        "module top(input a,output y); wire t; assign t=~y; assign y=t; endmodule",
        "module top(input a,output y); assign y=a+1'b1; endmodule",
        "module top(input a,output y); assign y=1'bx; endmodule",
        "module top(input a,output y); assign y=!(~1); endmodule",
        "module top(input a,output y); top u(a,y); endmodule",
        "module top(input a,output y); missing u(a,y); endmodule",
        "module top(a,y); input a; wire y; assign y=a; endmodule",
        "module top(input a,output y); wire integer; assign y=a; endmodule",
        "module child(input a,output y); assign y=a; endmodule module top(input u,output y); child u(u,y); endmodule",
        "`include \"external.vh\"\nmodule top; endmodule"
    };
    for(const auto& invalid:rejected)
    {
        const auto priorSize=changed.document.components.size(); const auto priorTop=changed.top;
        Check(!VerilogImport::Convert({{91,"invalid.v",{},invalid}},"top",{},{},wxSize(2000,1600),changed,error,&diagnostic) && !error.empty(), "unsupported/invalid design is rejected");
        Check(changed.document.components.size()==priorSize && changed.top==priorTop, "failed import does not replace previous result");
    }
    Check(!VerilogImport::Convert({{1,"bad.v",{},"module top(input a,output y);\n assign y = ;\nendmodule"}},"top",{},{},wxSize(2000,1600),changed,error,&diagnostic)
        && diagnostic.sourceId==1 && diagnostic.line==2, "parser errors identify actual source and line");
    const auto deep="module top(input a,output y); assign y=" + wxString('~',300) + "a; endmodule";
    Check(!VerilogImport::Convert({{1,"deep.v",{},deep}},"top",{},{},wxSize(2000,1600),changed,error), "deep input fails safely");
    Check(!VerilogImport::Convert({{1,"small.v",{},VerilogWorkspace::FullAdder()}},"full_adder",{},{},wxSize(50,50),changed,error), "insufficient canvas area is rejected");
    std::cout<<"PASS: Verilog-to-canvas operators, full-adder truth tables, hierarchy, identity/layout preservation, labels and non-mutating rejection."<<std::endl;
}
}
