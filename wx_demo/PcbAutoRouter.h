#pragma once

#include "PcbDocument.h"
#include <string>
#include <utility>
#include <vector>

// One same-layer connection between two pads of a net.
struct PcbRouteProposal
{
    int net = 0;
    std::string layer;
    double width = 0.25;
    std::vector<PcbPoint> path;
};

struct PcbRouteBatch
{
    std::vector<PcbRouteProposal> routes;
    // Networks that could not be completed are omitted from routes entirely.
    std::vector<std::pair<int, std::string>> skipped;
};

class PcbAutoRouter
{
public:
    static bool Propose(const PcbDocument& board, int net, PcbRouteProposal& proposal, std::string& error);
    static bool ProposeNet(const PcbDocument& board, int net,
        std::vector<PcbRouteProposal>& routes, std::string& error);
    static bool ProposeAll(const PcbDocument& board, PcbRouteBatch& batch, std::string& error);
    static bool AddToCopy(const PcbDocument& board, const PcbRouteProposal& proposal,
        std::string& source, std::string& error);
    static bool AddToCopy(const PcbDocument& board, const std::vector<PcbRouteProposal>& routes,
        std::string& source, std::string& error);
};
