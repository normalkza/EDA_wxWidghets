#pragma once
#include "AdderLayout.h"
#include "AiCircuitExecutor.h"
#include "CircuitValidation.h"
#include "ComponentRegistry.h"
#include <set>
#include <tuple>

namespace adder_layout_regression
{
inline void Check(bool ok, const char *message)
{
    if (!ok)
        throw std::runtime_error(std::string("adder layout: ") + message);
}
inline bool Hits(wxPoint a, wxPoint b, const wxRect &box)
{
    return a.y == b.y ? a.y >= box.y && a.y <= box.GetBottom() && std::max(a.x, b.x) >= box.x &&
                            std::min(a.x, b.x) <= box.GetRight()
                      : a.x >= box.x && a.x <= box.GetRight() && std::max(a.y, b.y) >= box.y &&
                            std::min(a.y, b.y) <= box.GetBottom();
}
inline void Geometry(const CircuitDocument &doc, const wxSize &size, int maxCrossings)
{
    Check(doc.texts.size() >= doc.components.size(), "every component has an external identifier");
    for (std::size_t i = 0; i < doc.texts.size(); ++i)
    {
        Check(wxRect(wxPoint(), size).Contains(doc.texts[i].rect), "identifier fits visible canvas");
        for (const auto &part : doc.components)
            Check(!doc.texts[i].rect.Intersects(AiCircuitExecutor::ComponentBounds(part).Inflate(8)),
                  "identifier has clearance from all symbols");
        for (std::size_t j = 0; j < i; ++j)
            Check(!doc.texts[i].rect.Intersects(wxRect(doc.texts[j].rect).Inflate(6)),
                  "identifiers do not overlap each other");
    }
    for (const auto &wire : doc.wires)
    {
        wxString error;
        Check(!wire.route.empty() && CircuitValidation::ValidateRoute(wire.route, error),
              "explicit orthogonal routes persist");
        for (std::size_t i = 1; i < wire.route.size(); ++i)
        {
            for (const auto &text : doc.texts)
                Check(!Hits(wire.route[i - 1], wire.route[i], wxRect(text.rect).Inflate(2)),
                      "wire does not cross an identifier");
            for (const auto &part : doc.components)
            {
                if ((part.id == wire.sourceId && i == 1) ||
                    (part.id == wire.targetId && i + 1 == wire.route.size()))
                    continue;
                Check(!Hits(wire.route[i - 1], wire.route[i], AiCircuitExecutor::ComponentBounds(part)),
                      "wire avoids unrelated symbols and its own body after leaving a pin");
            }
        }
    }
    std::set<std::tuple<std::size_t, std::size_t, int, int>> crossings;
    for (std::size_t i = 0; i < doc.wires.size(); ++i)
        for (std::size_t j = 0; j < i; ++j)
        {
            const auto &lhs = doc.wires[i];
            const auto &rhs = doc.wires[j];
            if (lhs.sourceId == rhs.sourceId)
                continue;
            for (std::size_t a = 1; a < lhs.route.size(); ++a)
                for (std::size_t b = 1; b < rhs.route.size(); ++b)
                {
                    auto p = lhs.route[a - 1], q = lhs.route[a], r = rhs.route[b - 1], s = rhs.route[b];
                    const bool ph = p.y == q.y, rh = r.y == s.y;
                    if (ph == rh)
                    {
                        if (ph && p.y == r.y)
                            Check(std::min(std::max(p.x, q.x), std::max(r.x, s.x)) <=
                                      std::max(std::min(p.x, q.x), std::min(r.x, s.x)),
                                  "different signals never share a horizontal wire segment");
                        if (!ph && p.x == r.x)
                            Check(std::min(std::max(p.y, q.y), std::max(r.y, s.y)) <=
                                      std::max(std::min(p.y, q.y), std::min(r.y, s.y)),
                                  "different signals never share a vertical wire segment");
                        continue;
                    }
                    if (!ph)
                    {
                        std::swap(p, r);
                        std::swap(q, s);
                    }
                    if (r.x >= std::min(p.x, q.x) && r.x <= std::max(p.x, q.x) && p.y >= std::min(r.y, s.y) &&
                        p.y <= std::max(r.y, s.y))
                        crossings.emplace(i, j, r.x, p.y);
                }
        }
    std::cout << "Adder geometry: " << doc.components.size() << " components, " << crossings.size()
              << " distinct foreign-net crossings" << std::endl;
    Check(static_cast<int>(crossings.size()) <= maxCrossings,
          "routing keeps different-signal crossings below the layout target");
}
inline void OnlinePatch(const CircuitDocument &design)
{
    CircuitDocument original;
    original.components = {{99, "INPUT", 20, 20, 0}};
    original.texts = {{wxRect(10, 100, 100, 26), 11, "Existing"}};
    AiCircuitPatch patch;
    for (const auto &part : design.components)
        patch.operations.push_back({"add_component",
                                    "n" + std::to_string(part.id),
                                    {{"type", wxString::FromUTF8(part.type)},
                                     {"x", wxString::Format("%d", part.x)},
                                     {"y", wxString::Format("%d", part.y)},
                                     {"inputCount", wxString::Format("%d", part.inputCount)}},
                                    {}});
    for (std::size_t i = 0; i < design.wires.size(); ++i)
    {
        const auto &wire = design.wires[i];
        const CircuitComponentData *source = nullptr, *target = nullptr;
        for (const auto &part : design.components)
        {
            if (part.id == wire.sourceId)
                source = &part;
            if (part.id == wire.targetId)
                target = &part;
        }
        auto a = ComponentRegistry::Create(source->type, source->inputCount),
             b = ComponentRegistry::Create(target->type, target->inputCount);
        patch.operations.push_back({"add_wire",
                                    "nw" + std::to_string(i),
                                    {{"from", "n" + std::to_string(wire.sourceId)},
                                     {"to", "n" + std::to_string(wire.targetId)},
                                     {"outPin", wxString::FromUTF8(a->outputs[wire.sourcePin].name)},
                                     {"inPin", wxString::FromUTF8(b->inputs[wire.targetPin].name)}},
                                    {}});
    }
    const auto &input = design.components[0];
    patch.operations.push_back({"add_text",
                                "nlabel",
                                {{"x", wxString::Format("%d", input.x)},
                                 {"y", wxString::Format("%d", input.y)},
                                 {"width", "64"},
                                 {"height", "28"},
                                 {"pointSize", "12"},
                                 {"text", "A"}},
                                {}});
    CircuitDocument candidate;
    wxString error;
    if (!AiCircuitExecutor::BuildPatchCandidate(original, patch, candidate, error, wxSize(1800, 1200)))
        throw std::runtime_error(error.ToStdString(wxConvUTF8));
    Check(candidate.components[0].id == 99 && candidate.components[0].x == 20 &&
              candidate.texts[0].text == "Existing",
          "online append keeps unrelated objects");
    CircuitDocument added = candidate;
    std::erase_if(added.components, [](const auto &part) { return part.id == 99; });
    added.texts.erase(added.texts.begin());
    Geometry(added, wxSize(1800, 1200), design.components.size() == 6 ? 0 : 1);
    auto invalid = patch;
    invalid.operations = {{"add_text",
                           "nbad",
                           {{"x", "20"}, {"y", "20"}, {"width", "60"}, {"height", "24"}, {"text", "overlap"}},
                           {}}};
    const auto previous = candidate.components.size();
    Check(!AiCircuitExecutor::BuildPatchCandidate(original, invalid, candidate, error, wxSize(1800, 1200)) &&
              candidate.components.size() == previous,
          "overlapping non-adder label is rejected without changing prior candidate");
    auto tooSmall = design;
    const auto position = tooSmall.components[0].x;
    Check(!AdderLayout::Improve({}, tooSmall, wxSize(100, 100), error) &&
              tooSmall.components[0].x == position,
          "insufficient area does not partially change layout");
}
} // namespace adder_layout_regression
