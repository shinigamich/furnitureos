// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/cam/setup.hpp"

#include "fos/cam/pocket.hpp"

#include "fos/core/units.hpp"
#include "fos/domain/model.hpp"
#include "fos/machining/face.hpp"
#include "fos/machining/flip.hpp"

#include <algorithm>
#include <cmath>

namespace fos::cam {

using core::ErrorCode;
using core::makeError;
using domain::Face;

const char* toString(Disposition d) noexcept {
    switch (d) {
    case Disposition::MachinableNow: return "machinable now";
    case Disposition::NeedsOtherSetup: return "needs other setup";
    case Disposition::Unsupported: return "unsupported";
    }
    return "unknown";
}

const char* toString(StockState s) noexcept {
    return s == StockState::SawBlank ? "saw blank (before pre-milling and edge banding)" : "finished panel (banded)";
}

namespace {

/// Edge order and names of domain::EdgeSide.
constexpr std::size_t at(domain::EdgeSide s) noexcept { return static_cast<std::size_t>(s); }

/// Fills edgeInset of a rectangular part from the domain rules (edgeBlankInset, cutContour).
core::Result<void> readEdgeInsets(const domain::Part& part, const domain::Model* model, SetupFrame& f) {
    auto check = [&](const std::optional<domain::EdgeBandId>& band, const std::string& edge) -> core::Result<void> {
        if (!band) return {};
        if (!model)
            return makeError(ErrorCode::InvalidArgument,
                             "'" + part.name + "' is to be machined as a saw blank, but the edge band '" + band->str() +
                                 "' on " + edge + " cannot be looked up without the model (Setup::model), so the size "
                                 "of the blank is unknown.",
                             part.id.str());
        if (!model->findEdgeBand(*band))
            return makeError(ErrorCode::NotFound,
                             "'" + part.name + "' is to be machined as a saw blank, but the edge band '" + band->str() +
                                 "' on " + edge + " is not in the model, so the size of the blank is unknown.",
                             part.id.str());
        return {};
    };
    if (part.shape) { // a rectangle drawn as a contour: bands per segment
        bool banded = false;
        for (std::size_t i = 0; i < part.shape->outerEdges.size(); ++i) {
            if (auto r = check(part.shape->outerEdges[i], "outline segment " + std::to_string(i + 1)); !r) return r;
            banded = banded || part.shape->outerEdges[i].has_value();
        }
        if (!banded) return {};
        auto raw = domain::cutContour(part, *model);
        if (!raw)
            return makeError(raw.error().code, "The saw blank of '" + part.name + "' cannot be computed: " +
                                                   raw.error().message, part.id.str());
        const geometry::Rect2 b = geometry::bounds(raw.value());
        f.edgeInset[at(domain::EdgeSide::L1)] = b.min.y;
        f.edgeInset[at(domain::EdgeSide::L2)] = part.width - b.max.y;
        f.edgeInset[at(domain::EdgeSide::W1)] = b.min.x;
        f.edgeInset[at(domain::EdgeSide::W2)] = part.length - b.max.x;
        return {};
    }
    for (const domain::EdgeSide side : domain::kAllEdges) {
        if (!part.edge(side)) continue;
        if (auto r = check(part.edge(side), std::string("edge ") + domain::toString(side)); !r) return r;
        f.edgeInset[at(side)] = domain::edgeBlankInset(part, side, *model);
    }
    return {};
}

} // namespace

geometry::Vec3 SetupFrame::partToMachine(geometry::Vec3 p) const noexcept {
    if (faceUp == Face::B) return origin + geometry::Vec3{p.x, width - p.y, thickness - p.z};
    return origin + p;
}

core::Result<SetupFrame> makeSetupFrame(const domain::Part& part, const Setup& setup) {
    if (setup.faceUp != Face::A && setup.faceUp != Face::B)
        return makeError(ErrorCode::Unsupported,
                         std::string("Face ") + domain::toString(setup.faceUp) + " of '" + part.name +
                             "' cannot face the spindle: a 3-axis vertical-spindle setup supports face A up or face B up only.",
                         part.id.str());
    if (!(part.length > 0 && part.width > 0 && part.thickness > 0))
        return makeError(ErrorCode::InvalidArgument,
                         "Part '" + part.name + "' has non-positive dimensions " + core::formatLength(part.length, 3) +
                             " x " + core::formatLength(part.width, 3) + " x " + core::formatLength(part.thickness, 3) +
                             " mm.",
                         part.id.str());
    if (!(setup.stockOrigin.z >= -core::kLengthEps))
        return makeError(ErrorCode::InvalidArgument,
                         "Setup of '" + part.name + "' puts the stock bottom at machine Z " +
                             core::formatLength(setup.stockOrigin.z, 3) +
                             " mm, below Z = 0. The machine frame requires Z = 0 at the spoilboard top and the stock "
                             "resting on or above it (the spoilboard limit is measured from the stock bottom); set the "
                             "work zero on the spoilboard.",
                         part.id.str());
    const double a = setup.blankAllowance;
    if (!(a >= 0) || !std::isfinite(a) || (a > 0 && domain::isRectangularOutline(part)))
        return makeError(ErrorCode::InvalidArgument,
                         "Setup of '" + part.name + "' has a blank allowance of " + core::formatLength(a, 3) +
                             " mm; it must be >= 0 and is only allowed for shaped parts whose outline is routed.",
                         part.id.str());
    SetupFrame f;
    f.faceUp = setup.faceUp;
    f.blankAllowance = a;
    f.origin = setup.stockOrigin + geometry::Vec3{a, a, 0};
    f.length = part.length;
    f.width = part.width;
    f.thickness = part.thickness;
    f.bottomZ = f.origin.z;
    f.topZ = f.origin.z + part.thickness;
    f.stock = {setup.stockOrigin,
               setup.stockOrigin + geometry::Vec3{part.length + 2 * a, part.width + 2 * a, part.thickness}};
    if (setup.stockState == StockState::SawBlank && domain::isRectangularOutline(part)) {
        f.stockState = StockState::SawBlank;
        if (auto r = readEdgeInsets(part, setup.model, f); !r) return r.error();
        const domain::Model none; // no banded edge: cutSize() needs no model
        const domain::CutSize cut = domain::cutSize(part, setup.model ? *setup.model : none);
        if (!(cut.length > core::kLengthEps) || !(cut.width > core::kLengthEps) || !std::isfinite(cut.length) ||
            !std::isfinite(cut.width))
            return makeError(ErrorCode::ConstraintViolation,
                             "The saw blank of '" + part.name + "' would be " + core::formatLength(cut.length, 3) +
                                 " x " + core::formatLength(cut.width, 3) +
                                 " mm (finished size minus the edge bands); there is nothing to clamp.",
                             part.id.str());
        const double yInset = f.edgeInset[at(f.faceUp == Face::B ? domain::EdgeSide::L2 : domain::EdgeSide::L1)];
        f.origin = setup.stockOrigin - geometry::Vec3{f.edgeInset[at(domain::EdgeSide::W1)], yInset, 0};
        f.stock.max = setup.stockOrigin + geometry::Vec3{cut.length, cut.width, part.thickness};
    }
    return f;
}

geometry::Vec2 faceToMachineXY(const domain::Part& part, const SetupFrame& frame, geometry::Vec2 uv) noexcept {
    geometry::Vec2 view = uv;
    if (frame.faceUp == Face::B) view = machining::flippedFaceCoordinates(part, Face::B, uv, machining::FlipAxis::Length);
    return {frame.origin.x + view.x, frame.origin.y + view.y};
}

namespace {

/// Extent of an A/B operation in part x/y (= u/v), of a groove including its width.
geometry::Rect2 footprint(const domain::Operation& op) {
    geometry::Rect2 r;
    auto add = [&r](geometry::Vec2 p) {
        r.min = {std::min(r.min.x, p.x), std::min(r.min.y, p.y)};
        r.max = {std::max(r.max.x, p.x), std::max(r.max.y, p.y)};
    };
    if (const auto* h = std::get_if<domain::Hole>(&op.shape)) {
        add({h->u - h->diameter / 2, h->v - h->diameter / 2});
        add({h->u + h->diameter / 2, h->v + h->diameter / 2});
    } else if (const auto* g = std::get_if<domain::Groove>(&op.shape)) {
        const geometry::Vec2 a{g->u1, g->v1}, b{g->u2, g->v2};
        const double len = geometry::length(b - a);
        const geometry::Vec2 d = len > core::kLengthEps ? (b - a) * (1.0 / len) : geometry::Vec2{1, 0};
        const geometry::Vec2 n = geometry::Vec2{-d.y, d.x} * (g->width / 2);
        for (const auto& p : {a + n, a - n, b + n, b - n}) add(p);
    } else {
        for (const auto& p : std::get<domain::Pocket>(op.shape).contour) add(p);
    }
    return r;
}

struct EdgeReach {
    domain::EdgeSide side = domain::EdgeSide::L1;
    double gap = 0;   ///< finished edge -> footprint, inwards positive
    double inset = 0; ///< finished edge -> stock edge, inwards positive
};

/// Edges whose future band the footprint of `op` reaches into (saw blank only).
std::vector<EdgeReach> bandReach(const domain::Part& part, const SetupFrame& f, const domain::Operation& op) {
    std::vector<EdgeReach> out;
    if (f.stockState != StockState::SawBlank) return out;
    const geometry::Rect2 r = footprint(op);
    const EdgeReach all[] = {{domain::EdgeSide::L1, r.min.y, 0},
                             {domain::EdgeSide::L2, part.width - r.max.y, 0},
                             {domain::EdgeSide::W1, r.min.x, 0},
                             {domain::EdgeSide::W2, part.length - r.max.x, 0}};
    for (EdgeReach e : all) {
        e.inset = f.edgeInset[at(e.side)];
        if (e.inset > core::kLengthEps && e.gap < e.inset - core::kLengthEps) out.push_back(e);
    }
    return out;
}

/// Reason why an operation cannot be made in the saw blank (SetupPlan), or nullopt.
std::optional<std::string> blankUnsupportedReason(const domain::Part& part, const SetupFrame& f,
                                                  const domain::Operation& op, const std::string& name) {
    const bool hole = std::holds_alternative<domain::Hole>(op.shape);
    const geometry::Rect2 r = footprint(op);
    for (const EdgeReach& e : bandReach(part, f, op)) {
        const bool length = e.side == domain::EdgeSide::W1 || e.side == domain::EdgeSide::W2;
        // Inwards end of the footprint: nothing of it may be left on the blank.
        const double depth = e.gap + (length ? r.max.x - r.min.x : r.max.y - r.min.y);
        const bool opens = !hole && e.gap <= core::kLengthEps;
        if (opens && depth > e.inset + core::kLengthEps) continue;
        return name + " reaches " + core::formatLength(e.inset - e.gap, 3) + " mm into the strip of edge " +
               domain::toString(e.side) + " that only the edge band will fill (the saw blank ends " +
               core::formatLength(e.inset, 3) + " mm inside the finished edge); make it after banding.";
    }
    return std::nullopt;
}

} // namespace

std::vector<std::string> bandClosedOpenings(const domain::Part& part, const SetupFrame& frame, const SetupPlan& plan) {
    std::vector<std::string> out;
    for (const auto& p : plan.machinableNow) {
        const auto& op = part.operations[p.index];
        std::string edges;
        if (std::holds_alternative<domain::Hole>(op.shape) || frame.stockState != StockState::SawBlank) continue;
        const geometry::Rect2 r = footprint(op);
        const double gaps[] = {r.min.y, part.width - r.max.y, r.min.x, part.length - r.max.x};
        for (const domain::EdgeSide side : domain::kAllEdges) {
            const bool banded = part.shape ? std::fabs(frame.edgeInset[at(side)]) > core::kLengthEps
                                           : part.edge(side).has_value();
            if (banded && gaps[at(side)] <= core::kLengthEps)
                edges += (edges.empty() ? "" : ", ") + std::string(domain::toString(side));
        }
        if (!edges.empty())
            out.push_back("Operation '" + op.id.str() + "' of '" + part.name + "' opens on edge " + edges +
                          ", which is banded after this program: the edge band will close the opening; cut it free "
                          "after banding if it must stay open.");
    }
    return out;
}

core::Result<SetupPlan> planSetup(const domain::Part& part, const Setup& setup, double pocketCornerRadius) {
    auto frame = makeSetupFrame(part, setup);
    if (!frame) return frame.error();
    SetupPlan plan;
    for (std::size_t i = 0; i < part.operations.size(); ++i) {
        const auto& op = part.operations[i];
        PlannedOperation p;
        p.index = i;
        p.id = op.id;
        const Face face = domain::faceOf(op);
        const std::string name = "Operation '" + op.id.str() + "' on face " + domain::toString(face) + " of '" +
                                 part.name + "'";
        if (machining::isEdgeFace(face)) {
            p.disposition = Disposition::Unsupported;
            p.reason = name + " is on an edge face; it needs a horizontal spindle or an angle aggregate, which a "
                              "3-axis vertical-spindle machine profile does not have.";
            plan.unsupported.push_back(std::move(p));
        } else if (const auto why = std::holds_alternative<domain::Pocket>(op.shape)
                                        ? pocketUnsupportedReason(part, frame.value(), op, pocketCornerRadius)
                                        : std::nullopt) {
            p.disposition = Disposition::Unsupported;
            p.reason = *why;
            plan.unsupported.push_back(std::move(p));
        } else if (const auto band = blankUnsupportedReason(part, frame.value(), op, name)) {
            p.disposition = Disposition::Unsupported;
            p.reason = *band;
            plan.unsupported.push_back(std::move(p));
        } else if (face != setup.faceUp) {
            p.disposition = Disposition::NeedsOtherSetup;
            p.requiredFaceUp = face;
            p.reason = name + " needs a setup with face " + domain::toString(face) + " up (current setup: face " +
                       domain::toString(setup.faceUp) + " up).";
            plan.needsOtherSetup.push_back(std::move(p));
        } else {
            p.disposition = Disposition::MachinableNow;
            plan.machinableNow.push_back(std::move(p));
        }
    }
    return plan;
}

HoleTarget holeTarget(const domain::Part& part, const SetupFrame& frame, const domain::Operation& op) {
    const auto& h = std::get<domain::Hole>(op.shape);
    HoleTarget t;
    t.id = op.id;
    t.centre = faceToMachineXY(part, frame, {h.u, h.v});
    t.radius = h.diameter / 2;
    t.topZ = frame.topZ;
    t.through = h.through;
    t.floorZ = h.through ? frame.bottomZ : frame.topZ - h.depth;
    return t;
}

namespace {
/// True if `p` lies on the face boundary and `outward` (unit, axis-parallel) leaves the face there.
bool endIsOpen(geometry::Vec2 p, geometry::Vec2 outward, double uMax, double vMax) {
    constexpr double eps = 1e-6;
    const bool alongU = std::fabs(outward.y) < eps, alongV = std::fabs(outward.x) < eps;
    if (alongU) return (outward.x > 0 && std::fabs(p.x - uMax) < eps) || (outward.x < 0 && std::fabs(p.x) < eps);
    if (alongV) return (outward.y > 0 && std::fabs(p.y - vMax) < eps) || (outward.y < 0 && std::fabs(p.y) < eps);
    return false;
}
} // namespace

GrooveTarget grooveTarget(const domain::Part& part, const SetupFrame& frame, const domain::Operation& op) {
    const auto& g = std::get<domain::Groove>(op.shape);
    GrooveTarget t;
    t.id = op.id;
    t.start = faceToMachineXY(part, frame, {g.u1, g.v1});
    t.end = faceToMachineXY(part, frame, {g.u2, g.v2});
    t.halfWidth = g.width / 2;
    t.topZ = frame.topZ;
    t.floorZ = frame.topZ - g.depth;
    const geometry::Vec2 a{g.u1, g.v1}, b{g.u2, g.v2};
    const double len = geometry::length(b - a);
    if (len > core::kLengthEps) {
        const geometry::Vec2 d = (b - a) * (1.0 / len);
        t.startOpen = endIsOpen(a, -d, part.length, part.width);
        t.endOpen = endIsOpen(b, d, part.length, part.width);
        // The blank may overhang the finished edge (pre-milling): keep the end open at the stock edge.
        auto overhang = [&](geometry::Vec2 outward) {
            using domain::EdgeSide;
            const EdgeSide side = std::fabs(outward.x) > 0.5 ? (outward.x > 0 ? EdgeSide::W2 : EdgeSide::W1)
                                                             : (outward.y > 0 ? EdgeSide::L2 : EdgeSide::L1);
            return std::max(0.0, -frame.edgeInset[at(side)]);
        };
        const geometry::Vec2 m = (t.end - t.start) * (1.0 / len); // unit, machine frame
        if (t.startOpen) t.start = t.start - m * overhang(-d);
        if (t.endOpen) t.end = t.end + m * overhang(d);
    }
    return t;
}

} // namespace fos::cam
