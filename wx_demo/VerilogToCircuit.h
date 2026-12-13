#pragma once

#include "VerilogWorkspace.h"
#include <map>

// A bounded, two-state, scalar combinational Verilog importer. Parsing and
// staging never modify a Canvas or the caller's previous successful result.
namespace VerilogImport
{
struct Module { wxString name; unsigned sourceId = 0; };
struct Link
{
    bool linked = false;
    bool exportedNames = false;
    std::map<std::string, int> identities;
    std::vector<CircuitTextData> labels;
};
struct Result
{
    CircuitDocument document;
    Link link;
    wxString top;
};
bool ListModules(const std::vector<VerilogWorkspace::Source>& sources,
    std::vector<Module>& modules, wxString& error, VerilogWorkspace::Diagnostic* diagnostic = nullptr);
bool Convert(const std::vector<VerilogWorkspace::Source>& sources, const wxString& top,
    const CircuitDocument& baseline, const Link& previous, const wxSize& available,
    Result& result, wxString& error, VerilogWorkspace::Diagnostic* diagnostic = nullptr);
}
