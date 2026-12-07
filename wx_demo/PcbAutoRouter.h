#pragma once

#include "PcbDocument.h"
#include <string>
#include <vector>

// Conservative single-layer router for one unconnected two-pad net.
// It refuses unsupported board geometry instead of emitting unchecked copper.
struct PcbRouteProposal
{
    int net = 0;
    std::string layer;
    double width = 0.25;
    std::vector<PcbPoint> path;
};

class PcbAutoRouter
{
public:
    static bool Propose(const PcbDocument& board, int net, PcbRouteProposal& proposal, std::string& error);
    static bool AddToCopy(const PcbDocument& board, const PcbRouteProposal& proposal,
        std::string& source, std::string& error);
};
