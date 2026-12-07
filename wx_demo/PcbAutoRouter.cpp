#include "PcbAutoRouter.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <queue>
#include <random>
#include <sstream>

namespace
{
constexpr double Clearance = 0.20;
constexpr double Grid = 0.25;
constexpr double Epsilon = 1e-8;

double Distance(PcbPoint a, PcbPoint b) { return std::hypot(a.x - b.x, a.y - b.y); }
double SegmentDistance(PcbPoint p, PcbPoint a, PcbPoint b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double length = dx * dx + dy * dy;
    const double t = length > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0, 1.0) : 0;
    return Distance(p, {a.x + t * dx, a.y + t * dy});
}
double Cross(PcbPoint a, PcbPoint b, PcbPoint c)
{ return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
bool Intersect(PcbPoint a, PcbPoint b, PcbPoint c, PcbPoint d)
{
    if (std::max(a.x, b.x) + Epsilon < std::min(c.x, d.x) ||
        std::max(c.x, d.x) + Epsilon < std::min(a.x, b.x) ||
        std::max(a.y, b.y) + Epsilon < std::min(c.y, d.y) ||
        std::max(c.y, d.y) + Epsilon < std::min(a.y, b.y)) return false;
    return Cross(a, b, c) * Cross(a, b, d) <= Epsilon &&
        Cross(c, d, a) * Cross(c, d, b) <= Epsilon;
}
double SegmentDistance(PcbPoint a, PcbPoint b, PcbPoint c, PcbPoint d)
{
    if (Intersect(a, b, c, d)) return 0;
    return std::min({SegmentDistance(a, c, d), SegmentDistance(b, c, d),
        SegmentDistance(c, a, b), SegmentDistance(d, a, b)});
}
bool OnLayer(const std::vector<std::string>& layers, const std::string& layer)
{
    return std::find(layers.begin(), layers.end(), layer) != layers.end() ||
        std::find(layers.begin(), layers.end(), "*.Cu") != layers.end();
}
bool BoardRectangle(const PcbDocument& board, PcbBounds& bounds)
{
    // A single rectangular outline is the only shape whose interior can be
    // established without interpreting arcs, cutouts, and multiple contours.
    int outlines = 0;
    for (const auto& graphic : board.graphics)
    {
        if (graphic.layer != "Edge.Cuts") continue;
        ++outlines;
        if (graphic.kind != PcbGraphicKind::Rect || graphic.points.size() < 2) return false;
        for (const auto& point : graphic.points) bounds.Include(point);
    }
    return outlines == 1 && bounds.valid && bounds.Width() > 2 && bounds.Height() > 2;
}
double PadRadius(const PcbPad& pad)
{
    // A circumscribed circle is conservative for rotated rects and ovals.
    return std::hypot(pad.size.x, pad.size.y) / 2;
}
bool ClearSegment(const PcbDocument& board, PcbPoint a, PcbPoint b,
    int net, const std::string& layer, const PcbBounds& bounds, double width)
{
    const double edge = Clearance + width / 2;
    for (const auto p : {a, b})
        if (p.x < bounds.minX + edge - Epsilon || p.x > bounds.maxX - edge + Epsilon ||
            p.y < bounds.minY + edge - Epsilon || p.y > bounds.maxY - edge + Epsilon) return false;
    for (const auto& footprint : board.footprints)
        for (const auto& pad : footprint.pads)
        {
            if (!OnLayer(pad.layers, layer) || pad.net == net) continue;
            if (SegmentDistance(pad.position, a, b) < PadRadius(pad) + edge - Epsilon) return false;
        }
    for (const auto& track : board.tracks)
    {
        if (track.layer != layer || track.net == net) continue;
        // Arcs are rejected before searching; a chord alone is not a safe obstacle.
        if (SegmentDistance(a, b, track.start, track.end) <
            (track.width + width) / 2 + Clearance - Epsilon) return false;
    }
    for (const auto& via : board.vias)
        if (via.net != net && OnLayer(via.layers, layer) &&
            SegmentDistance(via.position, a, b) < via.diameter / 2 + edge - Epsilon) return false;
    return true;
}
std::string Escape(const std::string& value)
{
    std::string out;
    for (char c : value) { if (c == '\\' || c == '"') out += '\\'; out += c; }
    return out;
}
std::string Uuid()
{
    std::random_device random;
    std::uniform_int_distribution<int> hex(0, 15);
    std::string value;
    for (int i = 0; i < 36; ++i)
    {
        if (i == 8 || i == 13 || i == 18 || i == 23) value += '-';
        else value += "0123456789abcdef"[hex(random)];
    }
    value[14] = '4'; value[19] = "89ab"[hex(random) % 4];
    return value;
}
}

static bool RoutePair(const PcbDocument& board, int net, const PcbPad& sourcePad,
    const PcbPad& targetPad, const std::string& layer,
    PcbRouteProposal& proposal, std::string& error)
{
    proposal = {}; error.clear();
    PcbBounds bounds;
    if (!BoardRectangle(board, bounds))
    { error = "自动布线目前需要单个矩形板框；复杂板框请在 KiCad 中布线。"; return false; }
    for (const auto& zone : board.zones)
        if (OnLayer(zone.layers, layer))
        { error = "该铜层有覆铜或禁止区域，当前算法无法安全处理。"; return false; }
    for (const auto& track : board.tracks)
        if (track.layer == layer && track.mid)
        { error = "该铜层有弧形走线，当前算法无法安全处理。"; return false; }

    const double width = 0.25;
    const int nx = static_cast<int>(std::floor(bounds.Width() / Grid)) + 1;
    const int ny = static_cast<int>(std::floor(bounds.Height() / Grid)) + 1;
    if (nx < 2 || ny < 2 || static_cast<long long>(nx) * ny > 400000)
    { error = "板图超过当前寻路范围。"; return false; }
    const auto position = [&](int x, int y) { return PcbPoint{bounds.minX + x * Grid, bounds.minY + y * Grid}; };
    const auto nearest = [&](PcbPoint p) {
        const int x = std::clamp(static_cast<int>(std::lround((p.x - bounds.minX) / Grid)), 0, nx - 1);
        const int y = std::clamp(static_cast<int>(std::lround((p.y - bounds.minY) / Grid)), 0, ny - 1);
        return y * nx + x;
    };
    const int start = nearest(sourcePad.position), end = nearest(targetPad.position);
    if (start == end) { error = "两个焊盘位置过近，无法生成网格路径。"; return false; }
    const auto point = [&](int node) { return position(node % nx, node / nx); };
    if (!ClearSegment(board, sourcePad.position, point(start), net, layer, bounds, width) ||
        !ClearSegment(board, point(end), targetPad.position, net, layer, bounds, width))
    { error = "焊盘入口不满足边缘或铜间距要求。"; return false; }

    const int states = nx * ny * 3;
    std::vector<int> best(states, std::numeric_limits<int>::max()), parent(states, -1);
    // A* uses Manhattan distance; a direction change adds a small bend cost.
    using Entry = std::pair<int, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
    const auto heuristic = [&](int node) {
        return (std::abs(node % nx - end % nx) + std::abs(node / nx - end / nx)) * 10;
    };
    best[start * 3] = 0;
    queue.push({heuristic(start), start * 3});
    int last = -1, expanded = 0;
    while (!queue.empty() && expanded++ < 250000)
    {
        const auto [priority, state] = queue.top(); queue.pop();
        const int node = state / 3, cost = best[state];
        if (priority != cost + heuristic(node)) continue;
        if (node == end) { last = state; break; }
        const int x = node % nx, y = node / nx;
        for (const auto [dx, dy] : {std::pair{-1, 0}, std::pair{1, 0}, std::pair{0, -1}, std::pair{0, 1}})
        {
            const int xx = x + dx, yy = y + dy;
            if (xx < 0 || xx >= nx || yy < 0 || yy >= ny) continue;
            const int nextNode = yy * nx + xx;
            if (!ClearSegment(board, point(node), point(nextNode), net, layer, bounds, width)) continue;
            const int direction = dx ? 1 : 2;
            const int next = nextNode * 3 + direction;
            const int nextCost = cost + 10 + (state % 3 && state % 3 != direction ? 4 : 0);
            if (nextCost >= best[next]) continue;
            best[next] = nextCost; parent[next] = state;
            queue.push({nextCost + heuristic(nextNode), next});
        }
    }
    if (last < 0) { error = "没有找到满足间距的单层路径。"; return false; }
    std::vector<PcbPoint> route{targetPad.position};
    for (int state = last; state >= 0; state = parent[state]) route.push_back(point(state / 3));
    route.push_back(sourcePad.position);
    std::reverse(route.begin(), route.end());
    std::vector<PcbPoint> simple;
    for (const auto p : route)
    {
        if (!simple.empty() && Distance(simple.back(), p) < Epsilon) continue;
        while (simple.size() >= 2 && std::abs(Cross(simple[simple.size() - 2], simple.back(), p)) < Epsilon)
            simple.pop_back();
        simple.push_back(p);
    }
    if (simple.size() < 2) { error = "无法构造有效路径。"; return false; }
    for (std::size_t i = 1; i < simple.size(); ++i)
        if (!ClearSegment(board, simple[i - 1], simple[i], net, layer, bounds, width))
        { error = "路径简化后未通过间距检查。"; return false; }
    proposal = {net, layer, width, std::move(simple)};
    return true;
}

bool PcbAutoRouter::Propose(const PcbDocument& board, int net,
    PcbRouteProposal& proposal, std::string& error)
{
    proposal = {};
    std::vector<PcbRouteProposal> routes;
    if (!ProposeNet(board, net, routes, error)) return false;
    if (routes.size() != 1)
    { error = "该网络需要多条路径，请使用多焊盘布线接口。"; return false; }
    proposal = std::move(routes.front());
    return true;
}

bool PcbAutoRouter::ProposeNet(const PcbDocument& board, int net,
    std::vector<PcbRouteProposal>& routes, std::string& error)
{
    routes.clear(); error.clear();
    if (net <= 0 || !board.nets.contains(net))
    { error = "请选择有名称的网络。"; return false; }
    std::vector<const PcbPad*> pads;
    for (const auto& footprint : board.footprints)
        for (const auto& pad : footprint.pads) if (pad.net == net) pads.push_back(&pad);
    if (pads.size() < 2)
    { error = "该网络需要至少两个焊盘。"; return false; }
    if (pads.size() > 64)
    { error = "该网络超过当前 64 个焊盘的处理上限。"; return false; }
    for (const auto& track : board.tracks)
        if (track.net == net) { error = "该网络已有走线，当前只处理尚未布线的网络。"; return false; }
    for (const auto& via : board.vias)
        if (via.net == net) { error = "该网络已有过孔，当前只处理尚未布线的网络。"; return false; }
    std::vector<std::string> layers;
    for (const auto& candidate : {std::string("F.Cu"), std::string("B.Cu")})
        if (std::all_of(pads.begin(), pads.end(), [&](const PcbPad* pad) {
            return OnLayer(pad->layers, candidate);
        })) layers.push_back(candidate);
    if (layers.empty())
    { error = "所有焊盘需要共有的正面或背面铜层。"; return false; }

    // Prim-style topology: each successful path joins one unconnected pad to
    // the already connected set. Retry on the other common layer if needed.
    for (const auto& layer : layers)
    {
        PcbDocument working = board;
        std::vector<bool> connected(pads.size(), false);
        connected[0] = true;
        std::vector<PcbRouteProposal> candidateRoutes;
        bool completed = true;
        for (std::size_t joined = 1; joined < pads.size(); ++joined)
        {
            struct Pair { double distance; std::size_t from, to; };
            std::vector<Pair> choices;
            for (std::size_t from = 0; from < pads.size(); ++from)
                if (connected[from])
                    for (std::size_t to = 0; to < pads.size(); ++to)
                        if (!connected[to]) choices.push_back({Distance(pads[from]->position, pads[to]->position), from, to});
            std::sort(choices.begin(), choices.end(), [](const Pair& a, const Pair& b) {
                if (a.distance != b.distance) return a.distance < b.distance;
                return std::pair{a.from, a.to} < std::pair{b.from, b.to};
            });
            bool found = false;
            std::string lastReason;
            for (const auto choice : choices)
            {
                PcbRouteProposal route;
                if (!RoutePair(working, net, *pads[choice.from], *pads[choice.to], layer, route, lastReason)) continue;
                for (std::size_t i = 1; i < route.path.size(); ++i)
                    working.tracks.push_back({route.path[i - 1], route.path[i], std::nullopt,
                        route.width, route.layer, route.net});
                candidateRoutes.push_back(std::move(route));
                connected[choice.to] = true;
                found = true;
                break;
            }
            if (!found)
            {
                error = "无法把所有焊盘连通：" + (lastReason.empty() ? std::string("没有可用路径。") : lastReason);
                completed = false;
                break;
            }
        }
        if (completed)
        {
            routes = std::move(candidateRoutes);
            error.clear();
            return true;
        }
    }
    return false;
}

bool PcbAutoRouter::ProposeAll(const PcbDocument& board, PcbRouteBatch& batch, std::string& error)
{
    batch = {}; error.clear();
    PcbDocument working = board;
    std::size_t candidates = 0;
    for (const auto& [net, name] : board.nets)
    {
        if (net <= 0) continue;
        std::size_t pads = 0;
        for (const auto& footprint : board.footprints)
            for (const auto& pad : footprint.pads) if (pad.net == net) ++pads;
        if (pads < 2) continue;
        ++candidates;
        std::vector<PcbRouteProposal> routes;
        std::string reason;
        if (!ProposeNet(working, net, routes, reason))
        { batch.skipped.push_back({net, std::move(reason)}); continue; }
        for (const auto& route : routes)
        {
            for (std::size_t i = 1; i < route.path.size(); ++i)
                working.tracks.push_back({route.path[i - 1], route.path[i], std::nullopt,
                    route.width, route.layer, route.net});
            batch.routes.push_back(route);
        }
    }
    if (batch.routes.empty())
    {
        error = candidates == 0 ? "板图没有至少两个焊盘的网络。" :
            "没有网络能在当前单层规则下完成布线。";
        return false;
    }
    return true;
}

bool PcbAutoRouter::AddToCopy(const PcbDocument& board, const PcbRouteProposal& proposal,
    std::string& source, std::string& error)
{
    return AddToCopy(board, std::vector<PcbRouteProposal>{proposal}, source, error);
}

bool PcbAutoRouter::AddToCopy(const PcbDocument& board,
    const std::vector<PcbRouteProposal>& routes, std::string& source, std::string& error)
{
    source.clear(); error.clear();
    if (routes.empty() || std::any_of(routes.begin(), routes.end(), [&](const PcbRouteProposal& route) {
        return route.path.size() < 2 || !board.nets.contains(route.net);
    }))
    { error = "没有可保存的布线结果。"; return false; }
    source = board.originalSource;
    const auto close = source.find_last_not_of(" \t\r\n");
    if (close == std::string::npos || source[close] != ')')
    { error = "板图文件结尾无效。"; return false; }
    std::ostringstream added;
    added << std::fixed << std::setprecision(6);
    for (const auto& proposal : routes)
    for (std::size_t i = 1; i < proposal.path.size(); ++i)
    {
        const auto a = proposal.path[i - 1], b = proposal.path[i];
        if (Distance(a, b) < Epsilon) continue;
        added << "\n  (segment (start " << a.x << ' ' << a.y << ") (end " << b.x << ' ' << b.y
            << ") (width " << proposal.width << ") (layer \"" << Escape(proposal.layer) << "\")";
        if (board.version >= 20260000) added << " (net \"" << Escape(board.nets.at(proposal.net)) << "\")";
        else added << " (net " << proposal.net << ')';
        added << " (uuid \"" << Uuid() << "\"))";
    }
    source.insert(close, added.str() + "\n");
    return true;
}
