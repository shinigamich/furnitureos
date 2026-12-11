// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/edge_banding.hpp"

#include "fos/furniture/edit.hpp"
#include "fos/furniture/panel.hpp"
#include "fos/machining/face.hpp"
#include "fos/project/joints.hpp"
#include "fos/project/resolve.hpp"
#include "joints_internal.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace fos::project {
namespace {

using domain::EdgeSide;
using domain::Face;

Face faceOfEdge(EdgeSide s) {
    switch (s) {
    case EdgeSide::L1: return Face::L1;
    case EdgeSide::L2: return Face::L2;
    case EdgeSide::W1: return Face::W1;
    case EdgeSide::W2: return Face::W2;
    }
    return Face::L1;
}

struct Placed {
    std::string item;
    domain::Part part; // project frame
    geometry::Vec3 min, max;
};

Placed place(const domain::Assembly& a, const domain::Part& part) {
    Placed p{a.id.str(), detail::inProjectFrame(a, part), {1e300, 1e300, 1e300}, {-1e300, -1e300, -1e300}};
    for (int i = 0; i < 8; ++i) {
        const geometry::Vec3 c = p.part.placement.applyPoint(
            {(i & 1) ? p.part.length : 0.0, (i & 2) ? p.part.width : 0.0, (i & 4) ? p.part.thickness : 0.0});
        p.min = {std::min(p.min.x, c.x), std::min(p.min.y, c.y), std::min(p.min.z, c.z)};
        p.max = {std::max(p.max.x, c.x), std::max(p.max.y, c.y), std::max(p.max.z, c.z)};
    }
    return p;
}

bool near(const Placed& a, const Placed& b, double tol) {
    return a.min.x <= b.max.x + tol && b.min.x <= a.max.x + tol && a.min.y <= b.max.y + tol &&
           b.min.y <= a.max.y + tol && a.min.z <= b.max.z + tol && b.min.z <= a.max.z + tol;
}

bool skipped(const domain::Part& p) {
    return p.role == domain::PartRole::Back || p.role == domain::PartRole::DrawerBottom;
}

/// The edge face lies flat on the floor (all corners at z = 0 of the project frame, within
/// kCoveredEdgeGap): a plinth or a side standing on the floor shows no edge there.
bool onFloor(const domain::Part& part, Face f, const machining::FaceExtents& ext) {
    for (const double u : {ext.u.min, ext.u.max})
        for (const double v : {ext.v.min, ext.v.max})
            if (std::abs(machining::faceToAssembly(part, f, u, v).z) > kCoveredEdgeGap) return false;
    return true;
}

bool coveredEdge(const Placed& self, EdgeSide side, const std::vector<Placed>& all) {
    const Face f = faceOfEdge(side);
    const auto ext = machining::faceExtents(self.part, f);
    if (onFloor(self.part, f, ext)) return true;
    const double area = ext.u.length() * ext.v.length();
    double covered = 0;
    for (const Placed& o : all) {
        if (&o == &self || !near(self, o, kCoveredEdgeGap)) continue;
        for (const Face of : machining::kAllFaces) {
            auto c = contactBetween(self.part, f, o.part, of, kCoveredEdgeGap);
            if (c) covered += c.value().length * c.value().width;
        }
    }
    return covered >= area / 2 - core::kLengthEps;
}

} // namespace

std::vector<OpenEdge> openEdges(const Project& project, const domain::Model& model,
                                const std::vector<EdgeTarget>& targets) {
    std::vector<Placed> all;
    for (const auto& a : model.assemblies)
        for (const auto& part : a.parts)
            if (part.length > 0 && part.width > 0 && part.thickness > 0) all.push_back(place(a, part));
    std::vector<OpenEdge> out;
    std::set<std::pair<std::string, std::string>> seen;
    for (const EdgeTarget& t : targets) {
        if (project.findItem(t.item) == nullptr) continue;
        for (const Placed& p : all) {
            if (p.item != t.item || (!t.part.empty() && p.part.id.str() != t.part) || skipped(p.part)) continue;
            if (!seen.insert({p.item, p.part.id.str()}).second) continue;
            for (const EdgeSide side : domain::kAllEdges) {
                if (p.part.edge(side)) continue;
                out.push_back({p.item, p.part.id.str(), side, coveredEdge(p, side, all)});
            }
        }
    }
    return out;
}

namespace commands {

Command bandOpenEdges(std::vector<EdgeTarget> targets, std::string bandId, EdgeFilter filter) {
    Command c;
    c.label = {"Edge band {0} on open edges", {bandId}};
    c.apply = [targets, bandId, filter](Project& p) -> core::Result<Affected> {
        const domain::EdgeBandId band(bandId);
        if (p.libraries.findEdgeBand(band) == nullptr)
            return core::makeError(core::ErrorCode::NotFound,
                                   "Edge band \"" + bandId + "\" is not in the project library.", bandId);
        if (targets.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "Select the panels whose open edges get the band.");
        for (const EdgeTarget& t : targets)
            if (p.findItem(t.item) == nullptr)
                return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + t.item + "\".",
                                       t.item);
        auto resolved = resolve(p);
        if (!resolved) return resolved.error();
        const domain::Model& model = resolved.value().model;
        // Collect per item: panel edges, or cabinet slot edges.
        std::map<std::string, std::map<std::string, std::vector<EdgeSide>>> work; // item -> part -> sides
        int count = 0;
        for (const OpenEdge& e : openEdges(p, model, targets)) {
            if (filter == EdgeFilter::Visible && e.covered) continue;
            work[e.item][e.part].push_back(e.side);
            ++count;
        }
        if (count == 0)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   filter == EdgeFilter::Visible
                                       ? "The selected parts have no visible edge without an edge band."
                                       : "The selected parts have no edge without an edge band.");
        std::vector<std::string> changed;
        for (Item& item : p.items) {
            const auto it = work.find(item.id());
            if (it == work.end()) continue;
            if (PanelItem* panel = item.panel()) {
                for (const auto& [part, sides] : it->second)
                    for (const EdgeSide s : sides) panel->panel.edges[static_cast<std::size_t>(s)] = band;
                if (auto g = furniture::generatePanel(panel->panel, p.libraries); !g) return g.error();
            } else if (furniture::CabinetDefinition* cab = item.cabinet()) {
                const domain::Assembly* a = model.findAssembly(domain::AssemblyId(item.id()));
                auto r = furniture::applyEdit(*cab, p.libraries, [&](furniture::CabinetDefinition& d) -> core::Result<void> {
                    for (const auto& [part, sides] : it->second) {
                        const domain::Part* gp = a == nullptr ? nullptr : a->findPart(domain::PartId(part));
                        if (gp == nullptr || gp->custom.count("furniture.slot") == 0)
                            return core::makeError(core::ErrorCode::NotFound,
                                                   "Part '" + part + "' of cabinet '" + item.id() + "' has no slot.", part);
                        furniture::PartOverride& o = d.materials.overrides[gp->custom.at("furniture.slot")];
                        for (const EdgeSide s : sides) o.edges[s] = band;
                    }
                    return {};
                });
                if (!r) return r.error();
            }
            changed.push_back(item.id());
        }
        Affected a;
        a.items = std::move(changed);
        return a;
    };
    return c;
}

} // namespace commands
} // namespace fos::project
