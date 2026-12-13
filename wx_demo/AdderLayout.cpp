#include "AdderLayout.h"
#include "AiCircuitExecutor.h"
#include "CircuitValidation.h"
#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <tuple>

namespace
{
constexpr int Grid = 20;
using Roles = std::map<std::string, int>;
struct Segment
{
    wxPoint a, b;
    int net;
};
using Path = std::vector<wxPoint>;
int Snap(double n)
{
    return static_cast<int>(n / Grid + 0.5) * Grid;
}
int Floor(int n)
{
    return n / Grid * Grid;
}
bool SameText(const CircuitTextData &a, const CircuitTextData &b)
{
    return a.rect == b.rect && a.pointSize == b.pointSize && a.text == b.text;
}
wxPoint Pin(const CircuitComponentData &part, bool output, int pin = 0)
{
    if (part.type == "INPUT" || part.type == "OUTPUT")
        return {part.x + (output ? 40 : 0), part.y + 20};
    const int height = part.type == "AND" ? 80 : 120;
    return {part.x + (output               ? 80
                      : part.type == "XOR" ? -20
                                           : 0),
            part.y + height / 2 +
                (output ? 0
                 : pin  ? 20
                        : -20)};
}
bool Hits(const wxPoint &a, const wxPoint &b, const wxRect &rect)
{
    return a.y == b.y ? a.y >= rect.y && a.y <= rect.GetBottom() && std::max(a.x, b.x) >= rect.x &&
                            std::min(a.x, b.x) <= rect.GetRight()
                      : a.x >= rect.x && a.x <= rect.GetRight() && std::max(a.y, b.y) >= rect.y &&
                            std::min(a.y, b.y) <= rect.GetBottom();
}
bool Touches(const wxPoint &a, const wxPoint &b, const wxPoint &c, const wxPoint &d)
{
    if (a.y == b.y && c.y == d.y)
        return a.y == c.y && std::max(std::min(a.x, b.x), std::min(c.x, d.x)) <=
                                 std::min(std::max(a.x, b.x), std::max(c.x, d.x));
    if (a.x == b.x && c.x == d.x)
        return a.x == c.x && std::max(std::min(a.y, b.y), std::min(c.y, d.y)) <=
                                 std::min(std::max(a.y, b.y), std::max(c.y, d.y));
    if (a.y != b.y)
        return Touches(c, d, a, b);
    return c.x >= std::min(a.x, b.x) && c.x <= std::max(a.x, b.x) && a.y >= std::min(c.y, d.y) &&
           a.y <= std::max(c.y, d.y);
}
Path Simplify(const Path &points)
{
    Path result;
    for (const auto p : points)
    {
        if (!result.empty() && result.back() == p)
            continue;
        while (result.size() > 1)
        {
            const auto a = result[result.size() - 2], b = result.back();
            if ((a.x == b.x && b.x == p.x) || (a.y == b.y && b.y == p.y))
                result.pop_back();
            else
                break;
        }
        result.push_back(p);
    }
    return result;
}
Roles Recognize(const CircuitDocument &doc, const std::set<int> &ids)
{
    if (ids.size() != 6 && ids.size() != 10)
        return {};
    std::map<std::string, std::vector<int>> types;
    std::map<int, std::array<int, 2>> inputs;
    std::map<int, int> outputPort;
    std::size_t wireCount = 0;
    for (const auto &part : doc.components)
        if (ids.contains(part.id))
        {
            if (part.rotation || (part.type != "INPUT" && part.type != "OUTPUT" && part.inputCount != 2))
                return {};
            types[part.type].push_back(part.id);
        }
    for (const auto &wire : doc.wires)
        if (ids.contains(wire.sourceId))
        {
            if (wire.sourcePin != 0 || wire.targetPin < 0 || wire.targetPin > 1)
                return {};
            inputs[wire.targetId][wire.targetPin] = wire.sourceId;
            ++wireCount;
        }
    for (const auto out : types["OUTPUT"])
        outputPort[inputs[out][0]] = out;
    const auto pair = [&](int gate, int a, int b) {
        return (inputs[gate][0] == a && inputs[gate][1] == b) ||
               (inputs[gate][0] == b && inputs[gate][1] == a);
    };
    if (ids.size() == 6 && types["INPUT"].size() == 2 && types["OUTPUT"].size() == 2 &&
        types["XOR"].size() == 1 && types["AND"].size() == 1 && wireCount == 6)
    {
        const int sum = types["XOR"][0], carry = types["AND"][0], a = inputs[sum][0], b = inputs[sum][1];
        if (!std::count(types["INPUT"].begin(), types["INPUT"].end(), a) ||
            !std::count(types["INPUT"].begin(), types["INPUT"].end(), b) || a == b || !pair(carry, a, b) ||
            !outputPort.contains(sum) || !outputPort.contains(carry))
            return {};
        return {{"a", a},
                {"b", b},
                {"sum", sum},
                {"ab", carry},
                {"s", outputPort[sum]},
                {"cout", outputPort[carry]}};
    }
    if (ids.size() != 10 || types["INPUT"].size() != 3 || types["OUTPUT"].size() != 2 ||
        types["XOR"].size() != 2 || types["AND"].size() != 2 || types["OR"].size() != 1 || wireCount != 12)
        return {};
    for (const int first : types["XOR"])
    {
        const int second = types["XOR"][0] == first ? types["XOR"][1] : types["XOR"][0];
        const int a = inputs[first][0], b = inputs[first][1];
        if (!std::count(types["INPUT"].begin(), types["INPUT"].end(), a) ||
            !std::count(types["INPUT"].begin(), types["INPUT"].end(), b) || a == b)
            continue;
        const int cin = inputs[second][0] == first   ? inputs[second][1]
                        : inputs[second][1] == first ? inputs[second][0]
                                                     : 0;
        if (cin == a || cin == b || !std::count(types["INPUT"].begin(), types["INPUT"].end(), cin))
            continue;
        const int ab = pair(types["AND"][0], a, b)   ? types["AND"][0]
                       : pair(types["AND"][1], a, b) ? types["AND"][1]
                                                     : 0;
        const int cx = pair(types["AND"][0], first, cin)   ? types["AND"][0]
                       : pair(types["AND"][1], first, cin) ? types["AND"][1]
                                                           : 0;
        const int carry = types["OR"][0];
        if (!ab || !cx || ab == cx || !pair(carry, ab, cx) || !outputPort.contains(second) ||
            !outputPort.contains(carry))
            continue;
        return {{"a", a},
                {"b", b},
                {"cin", cin},
                {"x", first},
                {"sum", second},
                {"ab", ab},
                {"cx", cx},
                {"carry", carry},
                {"s", outputPort[second]},
                {"cout", outputPort[carry]}};
    }
    return {};
}
std::vector<std::set<int>> Groups(const CircuitDocument &doc)
{
    std::map<int, std::vector<int>> adjacent;
    for (const auto &part : doc.components)
        adjacent[part.id];
    for (const auto &wire : doc.wires)
    {
        adjacent[wire.sourceId].push_back(wire.targetId);
        adjacent[wire.targetId].push_back(wire.sourceId);
    }
    std::set<int> visited;
    std::vector<std::set<int>> result;
    for (const auto &[id, unused] : adjacent)
    {
        if (visited.contains(id))
            continue;
        std::set<int> group;
        std::queue<int> pending;
        pending.push(id);
        visited.insert(id);
        while (!pending.empty())
        {
            const auto next = pending.front();
            pending.pop();
            group.insert(next);
            for (const auto to : adjacent[next])
                if (visited.insert(to).second)
                    pending.push(to);
        }
        result.push_back(std::move(group));
    }
    return result;
}
bool Origin(const CircuitDocument &other, int width, int height, const wxSize &available, wxPoint &origin)
{
    std::vector<wxRect> occupied;
    std::map<int, wxRect> bounds;
    std::vector<int> xs{20}, ys{20};
    for (const auto &part : other.components)
    {
        auto box = AiCircuitExecutor::ComponentBounds(part);
        bounds[part.id] = box;
        occupied.push_back(box.Inflate(20));
    }
    for (const auto &text : other.texts)
        occupied.push_back(wxRect(text.rect).Inflate(12));
    for (const auto &wire : other.wires)
    {
        auto box = bounds[wire.sourceId];
        box.Union(bounds[wire.targetId]);
        for (const auto p : wire.route)
            box.Union(wxRect(p, wxSize(1, 1)));
        occupied.push_back(box.Inflate(20));
    }
    if (occupied.empty())
    {
        origin = {std::max(20, Floor((available.x - width) / 2)),
                  std::max(20, Floor((available.y - height) / 2))};
        return true;
    }
    for (const auto &box : occupied)
    {
        xs.push_back(Snap(box.GetRight() + 30));
        ys.push_back(Snap(box.GetBottom() + 30));
    }
    std::sort(xs.begin(), xs.end());
    std::sort(ys.begin(), ys.end());
    int best = std::numeric_limits<int>::max();
    for (const int y : ys)
        for (const int x : xs)
        {
            const wxRect block(x, y, width, height);
            if (!wxRect(0, 0, available.x, available.y).Contains(block))
                continue;
            if (std::any_of(occupied.begin(), occupied.end(),
                            [&](const auto &box) { return box.Intersects(block); }))
                continue;
            const int cost = x + 2 * y;
            if (cost < best)
            {
                best = cost;
                origin = {x, y};
            }
        }
    return best != std::numeric_limits<int>::max();
}
Path Route(const CircuitWireData &wire, const std::map<int, CircuitComponentData> &parts,
           const std::vector<wxRect> &labels, int width, int height, const std::vector<Segment> &previous,
           const std::vector<Segment> &terminals)
{
    const auto output = Pin(parts.at(wire.sourceId), true),
               input = Pin(parts.at(wire.targetId), false, wire.targetPin);
    const auto start = output + wxPoint(20, 0), finish = input - wxPoint(20, 0);
    std::vector<std::pair<int, wxRect>> bodies;
    for (const auto &[id, part] : parts)
        bodies.push_back({id, AiCircuitExecutor::ComponentBounds(part).Inflate(8)});
    const auto clear = [&](const wxPoint &a, const wxPoint &b, int skip = 0) {
        for (const auto &[id, box] : bodies)
            if (id != skip && Hits(a, b, box))
                return false;
        for (const auto &terminal : terminals)
            if (terminal.net != wire.sourceId && Hits(a, b, wxRect(terminal.a, terminal.b).Inflate(4)))
                return false;
        for (const auto &box : labels)
            if (Hits(a, b, box))
                return false;
        return true;
    };
    if (!clear(output, start, wire.sourceId) || !clear(finish, input, wire.targetId))
        return {};
    const int nx = width / 20 + 1, ny = height / 20 + 1;
    const auto valid = [&](wxPoint p) { return p.x >= 0 && p.y >= 0 && p.x <= width && p.y <= height; };
    if (!valid(start) || !valid(finish) || !clear(start, start) || !clear(finish, finish))
        return {};
    const auto node = [&](wxPoint p) { return (p.y / 20) * nx + p.x / 20; };
    const int begin = node(start), end = node(finish), states = nx * ny * 3;
    std::vector<int> distance(states, std::numeric_limits<int>::max()), from(states, -1);
    std::vector<unsigned char> blocked(nx * ny);
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x)
            blocked[y * nx + x] = !clear(wxPoint(x * 20, y * 20), wxPoint(x * 20, y * 20));
    using Entry = std::pair<int, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
    distance[begin * 3] = 0;
    queue.push({0, begin * 3});
    int final = -1;
    while (!queue.empty())
    {
        const auto [cost, state] = queue.top();
        queue.pop();
        if (cost != distance[state])
            continue;
        const int current = state / 3, x = current % nx, y = current / nx;
        if (current == end)
        {
            final = state;
            break;
        }
        const wxPoint a(x * 20, y * 20);
        for (const auto [dx, dy] : {std::pair{-1, 0}, std::pair{1, 0}, std::pair{0, -1}, std::pair{0, 1}})
        {
            const int xx = x + dx, yy = y + dy;
            if (xx < 0 || xx >= nx || yy < 0 || yy >= ny || blocked[yy * nx + xx])
                continue;
            const wxPoint b(xx * 20, yy * 20);
            if (!clear(a, b))
                continue;
            const int direction = dx ? 1 : 2;
            int extra = 20 + (state % 3 && state % 3 != direction ? 18 : 0);
            for (const auto &segment : previous)
                if (Touches(a, b, segment.a, segment.b))
                {
                    if (segment.net == wire.sourceId)
                    {
                        extra -= 2;
                        continue;
                    }
                    const bool parallel = (a.y == b.y) == (segment.a.y == segment.b.y);
                    extra += parallel ? 9000 : 4000;
                }
            extra = std::max(1, extra);
            const int next = (yy * nx + xx) * 3 + direction;
            if (cost + extra < distance[next])
            {
                distance[next] = cost + extra;
                from[next] = state;
                queue.push({distance[next], next});
            }
        }
    }
    if (final < 0)
        return {};
    Path result{input, finish};
    for (int state = final; state >= 0; state = from[state])
    {
        const int n = state / 3;
        result.emplace_back(n % nx * 20, n / nx * 20);
    }
    result.push_back(output);
    std::reverse(result.begin(), result.end());
    return Simplify(result);
}
long long Score(const std::vector<CircuitWireData> &wires)
{
    long long result = 0;
    std::vector<Segment> segments;
    for (const auto &wire : wires)
    {
        result += static_cast<long long>(wire.route.size()) * 20;
        for (std::size_t i = 1; i < wire.route.size(); ++i)
        {
            const auto a = wire.route[i - 1], b = wire.route[i];
            result += std::abs(a.x - b.x) + std::abs(a.y - b.y);
            for (const auto &old : segments)
                if (old.net != wire.sourceId && Touches(a, b, old.a, old.b))
                    result += 100000;
            segments.push_back({a, b, wire.sourceId});
        }
    }
    return result;
}
bool One(CircuitDocument &staged, const CircuitDocument &original, const std::set<int> &ids,
         const Roles &roles, const wxSize &available, bool onlyNew, wxString &error)
{
    const bool full = roles.contains("cin");
    std::map<int, CircuitComponentData> old;
    CircuitDocument other;
    for (const auto &part : staged.components)
        if (ids.contains(part.id))
            old.emplace(part.id, part);
        else
            other.components.push_back(part);
    for (const auto &wire : staged.wires)
        if (!ids.contains(wire.sourceId))
            other.wires.push_back(wire);
    const std::map<std::string, wxString> names{
        {"a", "A"},
        {"b", "B"},
        {"cin", "CIN"},
        {"x", wxS("U1 · XOR")},
        {"sum", full ? wxString(wxS("U2 · XOR")) : wxString(wxS("U1 · XOR"))},
        {"ab", full ? wxString(wxS("U3 · AND")) : wxString(wxS("U2 · AND"))},
        {"cx", wxS("U4 · AND")},
        {"carry", wxS("U5 · OR")},
        {"s", "S"},
        {"cout", "COUT"}};
    std::map<int, std::vector<CircuitTextData>> attached;
    for (const auto &text : staged.texts)
    {
        const bool protectedText =
            onlyNew && std::any_of(original.texts.begin(), original.texts.end(),
                                   [&](const auto &before) { return SameText(text, before); });
        int closest = 0;
        long long best = 200 * 200;
        if (!protectedText)
            for (const auto &[role, id] : roles)
                if (text.text == names.at(role))
                {
                    closest = id;
                    break;
                }
        if (!closest && !protectedText && text.text.length() <= 40 && !text.text.Contains('\n') &&
            text.rect.height <= 80)
            for (const auto &[id, part] : old)
            {
                const auto box = AiCircuitExecutor::ComponentBounds(part);
                auto region = wxRect(box).Inflate(100);
                if (!region.Intersects(text.rect))
                    continue;
                const auto delta = text.rect.GetTopLeft() +
                                   wxPoint(text.rect.width / 2, text.rect.height / 2) - box.GetTopLeft() -
                                   wxPoint(box.width / 2, box.height / 2);
                const auto distance =
                    static_cast<long long>(delta.x) * delta.x + static_cast<long long>(delta.y) * delta.y;
                if (distance < best)
                {
                    best = distance;
                    closest = id;
                }
            }
        if (closest)
            attached[closest].push_back(text);
        else
            other.texts.push_back(text);
    }
    for (const auto &[role, id] : roles)
        if (attached[id].empty())
            attached[id].push_back({{}, 11, names.at(role)});
    std::vector<wxSize> profiles;
    for (double factor : {1.0, 0.9, 0.8, 0.7, 0.6})
    {
        const int w = Floor(std::min(available.x - 40, static_cast<int>((full ? 1120 : 900) * factor)));
        const int h = Floor(std::min(available.y - 40, static_cast<int>((full ? 660 : 520) * factor)));
        if (w >= (full ? 700 : 500) && h >= (full ? 500 : 360) &&
            std::find(profiles.begin(), profiles.end(), wxSize(w, h)) == profiles.end())
            profiles.emplace_back(w, h);
    }
    // Also try a compact profile when only one dimension needs reduction.
    for (const auto size :
         {wxSize(full ? 900 : 700, full ? 540 : 400), wxSize(full ? 700 : 500, full ? 500 : 360)})
        if (size.x <= available.x - 40 && size.y <= available.y - 40)
            profiles.push_back(size);
    for (const auto profile : profiles)
    {
        wxPoint origin;
        if (!Origin(other, profile.x, profile.y, available, origin))
            continue;
        auto parts = old;
        const int w = profile.x, h = profile.y;
        const auto place = [&](const char *role, int x, int y) {
            parts.at(roles.at(role)).x = Snap(x);
            parts.at(roles.at(role)).y = Snap(y);
        };
        place("a", 60, 80);
        const int out = w - 60;
        if (full)
        {
            const int first = Snap(w * .24), second = Snap(w * .49), carry = Snap(w * .72), orY = h - 220;
            place("b", 60, 200);
            place("x", first, 60);
            place("sum", second, 60);
            place("ab", first, h - 160);
            place("cx", second, std::max(260, h - 280));
            place("carry", carry, orY);
            place("cin", second - 80, h - 80);
            place("s", out, 100);
            place("cout", out, orY + 40);
        }
        else
        {
            const int gates = Snap(w * .48);
            place("sum", gates, 60);
            place("ab", gates, h - 100);
            place("b", 60, h - 60);
            place("s", out, 100);
            place("cout", out, h - 80);
        }
        std::vector<CircuitTextData> labels;
        bool fits = true;
        for (const auto &[id, part] : parts)
        {
            const auto body = AiCircuitExecutor::ComponentBounds(part);
            if (!wxRect(0, 0, w, h).Contains(body))
            {
                fits = false;
                break;
            }
            for (auto text : attached[id])
            {
                text.pointSize = std::clamp(text.pointSize, 10, 13);
                int width = 16;
                for (const auto ch : text.text)
                    width += ch.GetValue() > 127 ? 18 : 9;
                width = std::clamp(width, 64, 240);
                const int center = body.x + body.width / 2;
                const std::array<wxPoint, 6> positions{
                    wxPoint(center - width / 2, body.y - 42),
                    wxPoint(part.x, body.y - 42),
                    wxPoint(body.GetRight() - width, body.y - 42),
                    wxPoint(center - width / 2, body.GetBottom() + 14),
                    wxPoint(body.x - width - 14, body.y + body.height / 2 - 14),
                    wxPoint(body.GetRight() + 14, body.y + body.height / 2 - 14)};
                bool found = false;
                for (const auto point : positions)
                {
                    text.rect = wxRect(point, wxSize(width, 28));
                    if (!wxRect(6, 6, w - 12, h - 12).Contains(text.rect))
                        continue;
                    if (std::any_of(parts.begin(), parts.end(), [&](const auto &item) {
                            return text.rect.Intersects(
                                AiCircuitExecutor::ComponentBounds(item.second).Inflate(8));
                        }))
                        continue;
                    if (std::any_of(labels.begin(), labels.end(), [&](const auto &oldLabel) {
                            return text.rect.Intersects(wxRect(oldLabel.rect).Inflate(6));
                        }))
                        continue;
                    labels.push_back(text);
                    found = true;
                    break;
                }
                if (!found)
                {
                    fits = false;
                    break;
                }
            }
            if (!fits)
                break;
        }
        if (!fits)
            continue;
        std::vector<CircuitWireData> wires;
        for (const auto &wire : staged.wires)
            if (ids.contains(wire.sourceId))
                wires.push_back(wire);
        // These are commutative gates: order the upper and lower signals to
        // avoid the avoidable crossover immediately before the carry OR.
        const auto order = [&](const char *gate, const char *upper, const char *lower) {
            for (auto &wire : wires)
                if (wire.targetId == roles.at(gate))
                    wire.targetPin = wire.sourceId == roles.at(upper)   ? 0
                                     : wire.sourceId == roles.at(lower) ? 1
                                                                        : wire.targetPin;
        };
        order(full ? "x" : "sum", "a", "b");
        order("ab", "a", "b");
        if (full)
        {
            order("sum", "x", "cin");
            order("cx", "x", "cin");
            order("carry", "cx", "ab");
        }
        std::vector<wxRect> barriers;
        for (const auto &label : labels)
            barriers.push_back(wxRect(label.rect).Inflate(6));
        std::vector<Segment> terminals;
        for (const auto &wire : wires)
        {
            const auto out = Pin(parts.at(wire.sourceId), true),
                       in = Pin(parts.at(wire.targetId), false, wire.targetPin);
            terminals.push_back({out, out + wxPoint(40, 0), wire.sourceId});
            terminals.push_back({in - wxPoint(40, 0), in, wire.sourceId});
        }
        std::vector<CircuitWireData> best;
        long long bestScore = std::numeric_limits<long long>::max();
        std::vector<std::size_t> indices(wires.size());
        for (std::size_t i = 0; i < indices.size(); ++i)
            indices[i] = i;
        for (int trial = 0; trial < 8; ++trial)
        {
            for (std::size_t i = 0; i < indices.size(); ++i)
                indices[i] = i;
            if (trial == 1)
                std::reverse(indices.begin(), indices.end());
            if (trial == 2 || trial == 3)
                std::stable_sort(indices.begin(), indices.end(), [&](auto a, auto b) {
                    return Pin(parts.at(wires[a].targetId), false, wires[a].targetPin).y <
                           Pin(parts.at(wires[b].targetId), false, wires[b].targetPin).y;
                });
            if (trial == 3)
                std::reverse(indices.begin(), indices.end());
            if (trial == 4 || trial == 5)
                std::stable_sort(indices.begin(), indices.end(), [&](auto a, auto b) {
                    return Pin(parts.at(wires[a].sourceId), true).y <
                           Pin(parts.at(wires[b].sourceId), true).y;
                });
            if (trial == 5)
                std::reverse(indices.begin(), indices.end());
            if (trial >= 6)
                std::rotate(indices.begin(), indices.begin() + indices.size() * (trial - 5) / 3,
                            indices.end());
            auto routed = wires;
            std::vector<Segment> segments;
            bool success = true;
            for (const auto i : indices)
            {
                auto &wire = routed[i];
                wire.route = Route(wire, parts, barriers, w, h, segments, terminals);
                if (wire.route.size() < 2)
                {
                    success = false;
                    break;
                }
                for (std::size_t j = 1; j < wire.route.size(); ++j)
                    segments.push_back({wire.route[j - 1], wire.route[j], wire.sourceId});
            }
            if (success)
            {
                const auto score = Score(routed);
                if (score < bestScore)
                {
                    bestScore = score;
                    best = std::move(routed);
                }
            }
        }
        if (best.empty())
            continue;
        for (auto &part : staged.components)
            if (ids.contains(part.id))
            {
                part = parts.at(part.id);
                part.x += origin.x;
                part.y += origin.y;
            }
        std::size_t index = 0;
        for (auto &wire : staged.wires)
            if (ids.contains(wire.sourceId))
            {
                wire = best[index++];
                for (auto &p : wire.route)
                    p += origin;
            }
        staged.texts = other.texts;
        for (auto &label : labels)
        {
            label.rect.Offset(origin);
            staged.texts.push_back(label);
        }
        return true;
    }
    error = wxS("绘图区放不下间距清晰的加器及标识，请放大主窗口后重试。");
    return false;
}
} // namespace
bool AdderLayout::IsSingleAdder(const CircuitDocument &document)
{
    std::set<int> ids;
    for (const auto &part : document.components)
        ids.insert(part.id);
    return !Recognize(document, ids).empty();
}
bool AdderLayout::Improve(const CircuitDocument &original, CircuitDocument &candidate,
                          const wxSize &available, wxString &error, bool onlyNew)
{
    if (available.x <= 0 || available.y <= 0)
        return true;
    auto staged = candidate;
    std::set<int> oldIds;
    for (const auto &part : original.components)
        oldIds.insert(part.id);
    for (const auto &group : Groups(staged))
    {
        if (onlyNew && std::any_of(group.begin(), group.end(), [&](int id) { return oldIds.contains(id); }))
            continue;
        const auto roles = Recognize(staged, group);
        if (roles.empty())
            continue;
        if (!One(staged, original, group, roles, available, onlyNew, error))
            return false;
    }
    if (!CircuitValidation::Validate(staged, error))
        return false;
    candidate = std::move(staged);
    return true;
}
