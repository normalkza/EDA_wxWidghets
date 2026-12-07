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

bool PcbAutoRouter::Propose(const PcbDocument& board, int net,
    PcbRouteProposal& proposal, std::string& error)
{
    proposal = {}; error.clear();
    if (net <= 0 || !board.nets.contains(net))
    { error = "请选择有名称的网络。"; return false; }
    std::vector<const PcbPad*> pads;
    for (const auto& footprint : board.footprints)
        for (const auto& pad : footprint.pads) if (pad.net == net) pads.push_back(&pad);
    if (pads.size() != 2)
    { error = "当前版本只处理恰有两个焊盘的网络。"; return false; }
    for (const auto& track : board.tracks)
        if (track.net == net) { error = "该网络已有走线，请先选择尚未布线的网络。"; return false; }
    for (const auto& via : board.vias)
        if (via.net == net) { error = "该网络已有过孔，请先选择尚未布线的网络。"; return false; }
    PcbBounds bounds;
    if (!BoardRectangle(board, bounds))
    { error = "自动布线目前需要单个矩形板框；复杂板框请在 KiCad 中布线。"; return false; }
    std::string layer;
    for (const auto& candidate : {std::string("F.Cu"), std::string("B.Cu")})
        if (OnLayer(pads[0]->layers, candidate) && OnLayer(pads[1]->layers, candidate))
        { layer = candidate; break; }
    if (layer.empty()) { error = "两个焊盘没有共同的正面或背面铜层。"; return false; }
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
    const int start = nearest(pads[0]->position), end = nearest(pads[1]->position);
    if (start == end) { error = "两个焊盘位置过近，无法生成网格路径。"; return false; }
    const auto point = [&](int node) { return position(node % nx, node / nx); };
    if (!ClearSegment(board, pads[0]->position, point(start), net, layer, bounds, width) ||
        !ClearSegment(board, point(end), pads[1]->position, net, layer, bounds, width))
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
    std::vector<PcbPoint> route{pads[1]->position};
    for (int state = last; state >= 0; state = parent[state]) route.push_back(point(state / 3));
    route.push_back(pads[0]->position);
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

bool PcbAutoRouter::AddToCopy(const PcbDocument& board, const PcbRouteProposal& proposal,
    std::string& source, std::string& error)
{
    source.clear(); error.clear();
    if (proposal.path.size() < 2 || !board.nets.contains(proposal.net))
    { error = "没有可保存的布线结果。"; return false; }
    source = board.originalSource;
    const auto close = source.find_last_not_of(" \t\r\n");
    if (close == std::string::npos || source[close] != ')')
    { error = "板图文件结尾无效。"; return false; }
    std::ostringstream added;
    added << std::fixed << std::setprecision(6);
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
