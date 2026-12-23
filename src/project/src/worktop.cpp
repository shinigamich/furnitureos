// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/worktop.hpp"

#include "cabinet_run.hpp"

#include "fos/furniture/panel.hpp"
#include "fos/project/kitchen_update.hpp"

#include <algorithm>
#include <cmath>

namespace fos::project {

const char* toString(WorktopCutoutKind kind) noexcept {
    switch (kind) {
    case WorktopCutoutKind::Sink: return "sink";
    case WorktopCutoutKind::Hob: return "hob";
    }
    return "sink";
}

namespace {

using detail::kRunEps;
constexpr double kEps = kRunEps;
constexpr double kTopTolerance = 1.0; ///< Allowed difference of cabinet top heights (mm).

core::Error invalid(std::string message, std::string context = {}) {
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(message), std::move(context));
}

std::string num(double v) { return detail::runNum(v); }
std::string mm(double v) { return detail::runMm(v); }

core::Result<void> checkRange(const char* what, double v, double lo, double hi) {
    if (!std::isfinite(v) || v < lo || v > hi)
        return invalid(std::string("Worktop ") + what + " must be between " + num(lo) + " and " + num(hi) + " mm, got " +
                       (std::isfinite(v) ? num(v) : std::string("a non-finite value")) + ".");
    return {};
}

std::string cutoutLabel(const WorktopCutout& c, std::size_t index) {
    return std::string(toString(c.kind)) + " cut-out #" + std::to_string(index + 1) + " (centre x = " + mm(c.centerX) +
           " mm)";
}

constexpr std::size_t kCornerZone = static_cast<std::size_t>(-1);

/// Forbidden x ranges (worktop coordinates) for joints: one per cut-out, plus the corner joint.
struct Zone {
    double lo, hi;
    std::size_t cutout;
};

bool inZone(double x, const std::vector<Zone>& zones) {
    return std::any_of(zones.begin(), zones.end(), [&](const Zone& z) { return x > z.lo + kEps && x < z.hi - kEps; });
}

/// Joint positions (from the left end) for `n` pieces of at most `maxPiece` over `length`,
/// moved out of the cut-out zones. Error when no position exists for a joint.
core::Result<std::vector<double>> layoutJoints(double length, double maxPiece, std::size_t n,
                                               const std::vector<Zone>& zones, const WorktopRequest& request,
                                               const std::vector<WorktopCutout>& cutouts) {
    std::vector<double> joints;
    double previous = 0;
    for (std::size_t k = 1; k < n; ++k) {
        // Every remaining piece must fit: joint >= length - (n - k) * maxPiece; and this piece too.
        const double lo = std::max(previous + kEps, length - static_cast<double>(n - k) * maxPiece);
        const double hi = previous + maxPiece;
        const double ideal = length * static_cast<double>(k) / static_cast<double>(n);
        std::vector<double> candidates{std::clamp(ideal, lo, hi)};
        for (const Zone& z : zones) {
            candidates.push_back(z.lo);
            candidates.push_back(z.hi);
        }
        std::optional<double> best;
        for (double c : candidates) {
            if (c < lo - kEps || c > hi + kEps || c <= previous + kEps || c >= length - kEps || inZone(c, zones)) continue;
            if (!best || std::fabs(c - ideal) < std::fabs(*best - ideal) - kEps) best = c;
        }
        if (!best) {
            std::string why = "Worktop \"" + request.id + "\" is " + mm(length) + " mm long and must be split into " +
                              std::to_string(n) + " pieces of at most " + mm(maxPiece) + " mm, but joint " +
                              std::to_string(k) + " (allowed between " + mm(lo) + " and " + mm(hi) +
                              " mm from the left end) cannot be placed at least " +
                              mm(request.rules.minJointDistance) + " mm (rule of thumb) away from every cut-out";
            for (const Zone& z : zones)
                if (z.hi > lo && z.lo < hi) {
                    why += "; " +
                           (z.cutout == kCornerZone ? std::string("the corner joint") : cutoutLabel(cutouts[z.cutout], z.cutout)) +
                           " blocks " + mm(z.lo) + " .. " + mm(z.hi) + " mm";
                }
            return invalid(why + ". Move the cut-out, or give a shorter maximum piece length.");
        }
        joints.push_back(*best);
        previous = *best;
    }
    return joints;
}

/// Cut-out rectangle in worktop coordinates (x from the left end, y from the front edge).
struct Rect {
    double x0, y0, x1, y1;
};

/// One run of the top while it is planned; x / y / z in its own reference frame.
struct Leg {
    detail::CabinetRun run;
    const std::vector<WorktopCutout>* cutouts = nullptr;
    double topHi = 0;
    double left = 0, right = 0, front = 0, back = 0, top = 0;
    bool bandLeft = false, bandRight = false;
    int cornerEnd = 0;               ///< -1 = the left end butts the other top, +1 = the right end.
    std::optional<std::pair<double, double>> cornerSpan; ///< Through top: x range covered by the other top.
    bool through = false;
    std::string label;               ///< " (run 2)" style context for messages of an L-shaped top.
    // results
    std::vector<Rect> rects;
    std::vector<double> joints;
    double length() const { return right - left; }
    double depth() const { return back - front; }
};

/// Run measurement, flush / gap / height findings.
core::Result<void> measureRun(const Project& project, const std::vector<std::string>& ids, Leg& leg,
                              core::Diagnostics& notes) {
    auto runR = detail::analyzeRun(project, ids, "worktop");
    if (!runR) return runR.error();
    leg.run = std::move(runR.value());
    const auto& cabinets = leg.run.cabinets;
    double topLo = cabinets.front().box.max.z, topHi = topLo;
    std::string topLoId = cabinets.front().id, topHiId = topLoId;
    for (const detail::RunCabinet& c : cabinets) {
        if (c.box.max.z < topLo) topLo = c.box.max.z, topLoId = c.id;
        if (c.box.max.z > topHi) topHi = c.box.max.z, topHiId = c.id;
    }
    for (const detail::RunGap& g : leg.run.gaps)
        notes.push_back({core::Severity::Warning, "project.worktop.gap",
                         "There is a " + mm(g.width) + " mm gap between cabinets \"" + g.leftId + "\" and \"" + g.rightId +
                             "\"; the worktop bridges it (add a filler or close the gap).",
                         g.rightId});
    if (topHi - topLo > kTopTolerance)
        return invalid("The cabinet tops are at different heights: \"" + topLoId + "\" ends at z = " + mm(topLo) +
                           " mm, \"" + topHiId + "\" at z = " + mm(topHi) +
                           " mm (more than 1 mm apart); level the cabinets before adding a worktop.",
                       topLoId);
    for (const detail::RunCabinet& c : cabinets)
        if (c.box.min.y - leg.run.box.min.y > detail::kRunFlushTolerance)
            notes.push_back({core::Severity::Info, "project.worktop.front_offset",
                             "The front of cabinet \"" + c.id + "\" is " + mm(c.box.min.y - leg.run.box.min.y) +
                                 " mm behind the foremost front; its overhang is larger by that amount.",
                             c.id});
    leg.topHi = topHi;
    return {};
}

/// Sets the extents of both legs of an L-shaped top (worktop.hpp "L-SHAPED TOPS").
core::Result<bool> joinCorner(const WorktopRequest& request, Leg& a, Leg& b, core::Diagnostics& notes) {
    const WorktopCorner& corner = *request.corner;
    const geometry::Transform ab = a.run.reference.inverse() * b.run.reference; // run 2 frame -> run 1 frame
    const geometry::Transform ba = ab.inverse();
    const bool upright = std::fabs(ab.zAxis.z - 1) < 1e-9;
    const bool right = upright && std::fabs(ab.xAxis.y + 1) < 1e-9;
    const bool left = upright && std::fabs(ab.xAxis.y - 1) < 1e-9;
    const std::string firstId = a.run.cabinets.front().id, secondId = b.run.cabinets.front().id;
    if (!right && !left)
        return invalid("The second run (\"" + secondId + "\") is not turned 90 degrees against the first (\"" + firstId +
                           "\"); an L-shaped worktop needs two runs at right angles.",
                       secondId);
    const geometry::Aabb boxA = a.run.box, boxB = b.run.box.transformed(ab);
    const double overlapX = std::min(boxA.max.x, boxB.max.x) - std::max(boxA.min.x, boxB.min.x);
    const double overlapY = std::min(boxA.max.y, boxB.max.y) - std::max(boxA.min.y, boxB.min.y);
    const double tol = detail::kRunFlushTolerance;
    if (overlapX > tol && overlapY > tol)
        return invalid("The two runs overlap in the corner by " + mm(overlapX) + " x " + mm(overlapY) +
                           " mm; move the cabinets apart.",
                       secondId);
    const auto acrossB = [&](double y) { return ab.applyPoint({0, y, 0}).x; }; // line of run 2 as x of run 1
    const auto acrossA = [&](double y) { return ba.applyPoint({0, y, 0}).x; };
    const double wallX = acrossB(b.run.box.max.y);
    const double beyond = right ? boxA.max.x - wallX : wallX - boxA.min.x;
    if (beyond > tol || boxB.max.y > boxA.max.y + tol || !(boxB.min.y < boxA.min.y - tol))
        return invalid("Runs \"" + firstId + "\" and \"" + secondId +
                           "\" do not meet in a corner: the second run must stand against the wall at the " +
                           (right ? "right" : "left") +
                           " end of the first one and come out in front of it, with neither run past the other's wall.",
                       secondId);
    a.front = a.run.box.min.y - request.frontOverhang;
    a.back = a.run.box.max.y - request.backGap;
    b.front = b.run.box.min.y - corner.frontOverhang;
    b.back = b.run.box.max.y - request.backGap;
    a.through = !corner.secondRunsThrough;
    b.through = corner.secondRunsThrough;
    const double aCorner = acrossB(a.through ? b.back : b.front);
    const double bCorner = acrossA(b.through ? a.back : a.front);
    if (right) { // run 1 meets the corner with its right end, run 2 with its left end
        a.cornerEnd = 1, b.cornerEnd = -1;
        a.right = aCorner, b.left = bCorner;
        a.left = a.run.box.min.x - corner.firstEndOverhang, b.right = b.run.box.max.x + corner.endOverhang;
        a.bandLeft = corner.bandFirstEnd, b.bandRight = corner.bandEnd;
    } else {
        a.cornerEnd = -1, b.cornerEnd = 1;
        a.left = aCorner, b.right = bCorner;
        a.right = a.run.box.max.x + corner.firstEndOverhang, b.left = b.run.box.min.x - corner.endOverhang;
        a.bandRight = corner.bandFirstEnd, b.bandLeft = corner.bandEnd;
    }
    Leg& through = a.through ? a : b;
    const auto& across = a.through ? std::pair{acrossB(b.front), acrossB(b.back)} : std::pair{acrossA(a.front), acrossA(a.back)};
    through.cornerSpan = std::pair{std::min(across.first, across.second), std::max(across.first, across.second)};
    a.label = " (run 1)";
    b.label = " (run 2)";
    const double unsupported = right ? wallX - boxA.max.x : boxA.min.x - wallX;
    if (unsupported > tol)
        notes.push_back({core::Severity::Info, "project.worktop.corner_gap",
                         "No cabinet of the first run stands under the last " + mm(unsupported) +
                             " mm before the corner; support the worktop there.",
                         firstId});
    return right;
}

/// Cut-outs (leg coordinates), their rule-of-thumb checks and the butt joints of one leg.
core::Result<void> layoutLeg(const WorktopRequest& request, Leg& leg, double usable) {
    const WorktopRules& rules = request.rules;
    const std::vector<WorktopCutout>& cutouts = *leg.cutouts;
    const double length = leg.length(), depth = leg.depth();
    std::vector<Zone> zones;
    for (std::size_t i = 0; i < cutouts.size(); ++i) {
        const WorktopCutout& c = cutouts[i];
        const std::string label = cutoutLabel(c, i) + leg.label;
        if (!std::isfinite(c.centerX) || !std::isfinite(c.length) || !std::isfinite(c.depth) || c.length <= 0 ||
            c.depth <= 0)
            return invalid("The " + label + " needs a finite position and a length and depth > 0.");
        if (!std::isfinite(c.cornerRadius) || c.cornerRadius < 0 ||
            c.cornerRadius > std::min(c.length, c.depth) / 2 + kEps)
            return invalid("The corner radius " + num(c.cornerRadius) + " mm of the " + label +
                           " must be between 0 and half its smaller size (" + mm(std::min(c.length, c.depth) / 2) +
                           " mm).");
        const double cx = c.centerX + (leg.run.box.min.x - leg.left);
        Rect r{cx - c.length / 2, 0, cx + c.length / 2, 0};
        if (c.frontSetback) {
            if (!std::isfinite(*c.frontSetback)) return invalid("The front setback of the " + label + " is not finite.");
            r.y0 = *c.frontSetback;
        } else {
            r.y0 = (depth - c.depth) / 2;
        }
        r.y1 = r.y0 + c.depth;
        if (r.y0 < rules.minEdgeDistance - kEps)
            return invalid("The " + label + " is " + mm(r.y0) + " mm from the front edge; keep at least " +
                           mm(rules.minEdgeDistance) + " mm (rule of thumb).");
        if (depth - r.y1 < rules.minEdgeDistance - kEps)
            return invalid("The " + label + " is " + mm(depth - r.y1) + " mm from the back edge of the " + mm(depth) +
                           " mm deep worktop; keep at least " + mm(rules.minEdgeDistance) + " mm (rule of thumb).");
        const auto endRule = [&](double distance, int end, const char* side) -> core::Result<void> {
            if (leg.cornerEnd == end && !leg.through) {
                if (distance < rules.minJointDistance - kEps)
                    return invalid("The " + label + " is " + mm(distance) + " mm from the corner joint; keep at least " +
                                   mm(rules.minJointDistance) + " mm (rule of thumb).");
            } else if (distance < rules.minEndDistance - kEps) {
                return invalid("The " + label + " is " + mm(distance) + " mm from the " + side +
                               " end of the worktop; keep at least " + mm(rules.minEndDistance) + " mm (rule of thumb).");
            }
            return {};
        };
        if (auto ok = endRule(r.x0, -1, "left"); !ok) return ok;
        if (auto ok = endRule(length - r.x1, 1, "right"); !ok) return ok;
        if (leg.cornerSpan) {
            const double lo = leg.cornerSpan->first - leg.left, hi = leg.cornerSpan->second - leg.left;
            const double distance = std::max({lo - r.x1, r.x0 - hi, 0.0});
            if (distance < rules.minJointDistance - kEps)
                return invalid("The " + label + " is " + mm(distance) + " mm from the corner joint; keep at least " +
                               mm(rules.minJointDistance) + " mm (rule of thumb).");
        }
        for (std::size_t j = 0; j < leg.rects.size(); ++j) {
            const Rect& o = leg.rects[j];
            const double dx = std::max({o.x0 - r.x1, r.x0 - o.x1, 0.0});
            const double dy = std::max({o.y0 - r.y1, r.y0 - o.y1, 0.0});
            const double d = std::hypot(dx, dy);
            if (d < rules.minCutoutGap - kEps)
                return invalid("The " + label + " is " + mm(d) + " mm from the " + cutoutLabel(cutouts[j], j) +
                               "; keep at least " + mm(rules.minCutoutGap) + " mm between cut-outs (rule of thumb).");
        }
        leg.rects.push_back(r);
        zones.push_back({r.x0 - rules.minJointDistance, r.x1 + rules.minJointDistance, i});
    }
    // No stock-length joint inside (or next to) the corner joint.
    if (leg.cornerSpan)
        zones.push_back({leg.cornerSpan->first - leg.left - rules.minJointDistance,
                         leg.cornerSpan->second - leg.left + rules.minJointDistance, kCornerZone});
    else if (leg.cornerEnd < 0)
        zones.push_back({-1.0, rules.minJointDistance, kCornerZone});
    else if (leg.cornerEnd > 0)
        zones.push_back({length - rules.minJointDistance, length + 1.0, kCornerZone});

    const auto pieces = static_cast<std::size_t>(std::ceil(length / usable - 1e-9));
    if (pieces > 20)
        return invalid("The worktop is " + mm(length) + " mm long and would need " + std::to_string(pieces) +
                       " pieces of at most " + mm(usable) + " mm (more than 20).");
    auto joints = layoutJoints(length, usable, std::max<std::size_t>(pieces, 1), zones, request, cutouts);
    if (!joints) return joints.error();
    leg.joints = joints.value();
    return {};
}

} // namespace

core::Result<WorktopPlan> planWorktop(const Project& project, const WorktopRequest& request) {
    if (request.id.empty()) return invalid("A worktop needs a non-empty item id.");
    if (auto r = checkRange("front overhang", request.frontOverhang, 0, 300); !r) return r.error();
    if (auto r = checkRange("left overhang", request.leftOverhang, 0, 1000); !r) return r.error();
    if (auto r = checkRange("right overhang", request.rightOverhang, 0, 1000); !r) return r.error();
    if (auto r = checkRange("back gap", request.backGap, 0, 100); !r) return r.error();
    for (double v : {request.rules.minEdgeDistance, request.rules.minEndDistance, request.rules.minJointDistance,
                     request.rules.minCutoutGap})
        if (auto r = checkRange("rule distance", v, 0, 1000); !r) return r.error();
    if (const auto& corner = request.corner) {
        if (auto r = checkRange("front overhang (run 2)", corner->frontOverhang, 0, 300); !r) return r.error();
        if (auto r = checkRange("end overhang (run 1)", corner->firstEndOverhang, 0, 1000); !r) return r.error();
        if (auto r = checkRange("end overhang (run 2)", corner->endOverhang, 0, 1000); !r) return r.error();
        for (const std::string& id : corner->itemIds)
            if (std::find(request.itemIds.begin(), request.itemIds.end(), id) != request.itemIds.end())
                return invalid("Cabinet \"" + id + "\" is listed in both runs of the worktop.", id);
    }

    WorktopPlan plan;
    std::vector<Leg> legs(request.corner ? 2 : 1);
    legs[0].cutouts = &request.cutouts;
    if (auto r = measureRun(project, request.itemIds, legs[0], plan.notes); !r) return r.error();
    const double minX = legs[0].run.box.min.x;
    if (request.corner) {
        legs[1].cutouts = &request.corner->cutouts;
        if (auto r = measureRun(project, request.corner->itemIds, legs[1], plan.notes); !r) return r.error();
        auto side = joinCorner(request, legs[0], legs[1], plan.notes);
        if (!side) return side.error();
        plan.cornerOnRight = side.value();
    } else {
        Leg& leg = legs[0];
        leg.left = minX - request.leftOverhang;
        leg.right = leg.run.box.max.x + request.rightOverhang;
        leg.front = leg.run.box.min.y - request.frontOverhang;
        leg.back = leg.run.box.max.y - request.backGap;
        leg.bandLeft = request.bandLeftEnd;
        leg.bandRight = request.bandRightEnd;
    }
    // The top lies on the highest cabinet of all runs.
    legs[0].top = legs[0].topHi;
    if (request.corner) {
        const geometry::Transform ab = legs[0].run.reference.inverse() * legs[1].run.reference;
        const double other = ab.applyPoint({0, 0, legs[1].topHi}).z;
        if (std::fabs(other - legs[0].topHi) > kTopTolerance)
            return invalid("The tops of the two runs are at different heights (" + mm(legs[0].topHi) + " and " + mm(other) +
                               " mm); level the cabinets before adding a worktop.",
                           request.corner->itemIds.front());
        legs[0].top = std::max(legs[0].topHi, other);
        legs[1].top = ab.inverse().applyPoint({0, 0, legs[0].top}).z;
    }

    // --- material and band ---
    furniture::Libraries libs = project.libraries;
    const domain::Material* material = nullptr;
    const std::string materialId = request.materialId.empty() ? kGenericWorktopMaterial : request.materialId;
    material = libs.findMaterial(domain::MaterialId(materialId));
    if (material == nullptr) {
        if (!request.materialId.empty())
            return core::makeError(core::ErrorCode::NotFound,
                                   "The project library has no material \"" + materialId + "\" for the worktop.",
                                   materialId);
        domain::Material m;
        m.id = domain::MaterialId(kGenericWorktopMaterial);
        m.name = "Generic worktop 38 mm (placeholder)";
        m.kind = domain::MaterialKind::Particleboard;
        m.thickness = 38.0;
        m.sheetLength = 4100.0;
        m.sheetWidth = 650.0;
        m.hasGrain = true;
        plan.addedMaterial = m;
        libs.materials.push_back(m);
        material = &libs.materials.back();
        plan.notes.push_back({core::Severity::Info, "project.worktop.library_added",
                              "Added the generic placeholder material \"" + materialId +
                                  "\" (38 mm, stock 4100 x 650 mm, cost unknown) to the library.",
                              materialId});
    }
    const double thickness = material->thickness;
    if (!std::isfinite(thickness) || thickness <= 0)
        return invalid("Material \"" + materialId + "\" has no valid thickness.", materialId);

    std::optional<domain::EdgeBandId> band;
    const bool anyBand = request.bandFront || request.bandBack || request.bandLeftEnd || request.bandRightEnd;
    if (anyBand) {
        if (!request.frontBandId.empty()) {
            const domain::EdgeBand* b = libs.findEdgeBand(domain::EdgeBandId(request.frontBandId));
            if (b == nullptr)
                return core::makeError(core::ErrorCode::NotFound,
                                       "The project library has no edge band \"" + request.frontBandId + "\".",
                                       request.frontBandId);
            if (b->width + kEps < thickness)
                return invalid("Edge band \"" + request.frontBandId + "\" is " + mm(b->width) +
                                   " mm wide and does not cover the " + mm(thickness) + " mm worktop edge.",
                               request.frontBandId);
            band = b->id;
        } else {
            std::vector<const domain::EdgeBand*> fit;
            for (const auto& b : libs.edgeBands)
                if (b.width + kEps >= thickness) fit.push_back(&b);
            std::sort(fit.begin(), fit.end(), [](auto* a, auto* b) { return a->id < b->id; });
            if (!fit.empty()) {
                band = fit.front()->id;
            } else if (const auto* g = libs.findEdgeBand(domain::EdgeBandId(kGenericWorktopEdgeBand)); g != nullptr) {
                return invalid("Edge band \"" + std::string(kGenericWorktopEdgeBand) + "\" (" + mm(g->width) +
                               " mm) does not cover the " + mm(thickness) + " mm worktop edge; name a wider band.");
            } else {
                domain::EdgeBand e;
                e.id = domain::EdgeBandId(kGenericWorktopEdgeBand);
                e.name = "Generic ABS 2 x 45 (placeholder)";
                e.thickness = 2.0;
                e.width = 45.0;
                if (e.width + kEps < thickness)
                    return invalid("No library edge band covers the " + mm(thickness) +
                                   " mm worktop edge; add a wide enough band and name it.");
                plan.addedEdgeBand = e;
                libs.edgeBands.push_back(e);
                band = e.id;
                plan.notes.push_back({core::Severity::Info, "project.worktop.library_added",
                                      "Added the generic placeholder edge band \"" + std::string(kGenericWorktopEdgeBand) +
                                          "\" (ABS 2 x 45 mm, cost unknown) to the library.",
                                      kGenericWorktopEdgeBand});
            }
        }
    }

    // --- dimensions ---
    const CuttingSettings& cut = project.cutting.forMaterial(materialId);
    const double stockLength = material->sheetLength - cut.trim.left - cut.trim.right;
    const double stockWidth = material->sheetWidth - cut.trim.top - cut.trim.bottom;
    for (const Leg& leg : legs) {
        if (!(leg.depth() > 0))
            return invalid("The worktop depth would be " + mm(leg.depth()) + " mm (back gap " + mm(request.backGap) +
                           " mm is larger than the cabinet depth plus front overhang).");
        if (!(leg.length() > 0))
            return invalid("The worktop" + leg.label + " would have no length; the runs are too short for a corner.");
        if (leg.depth() > stockWidth + kEps)
            return invalid("The worktop is " + mm(leg.depth()) + " mm deep but material \"" + materialId +
                               "\" gives at most " + mm(stockWidth) + " mm (stock width " + mm(material->sheetWidth) +
                               " mm minus trims); choose wider stock or a smaller front overhang.",
                           materialId);
    }
    plan.thickness = thickness;
    plan.usableStockLength = stockLength;
    if (request.maxPieceLength) {
        const double m = *request.maxPieceLength;
        if (!std::isfinite(m) || m <= 0 || m > stockLength + kEps)
            return invalid("The maximum worktop piece length must be > 0 and at most the usable stock length " +
                           mm(stockLength) + " mm of \"" + materialId + "\", got " + num(m) + " mm.");
        plan.usableStockLength = m;
    }
    if (!(plan.usableStockLength > 0))
        return invalid("Material \"" + materialId + "\" has no usable stock length after trims.", materialId);

    std::size_t total = 0;
    for (Leg& leg : legs) {
        if (auto r = layoutLeg(request, leg, plan.usableStockLength); !r) return r.error();
        total += leg.joints.size() + 1;
    }

    // --- pieces ---
    std::size_t number = 0;
    std::vector<std::size_t> cornerPiece(legs.size(), 0); // index into plan.items
    for (std::size_t l = 0; l < legs.size(); ++l) {
        const Leg& leg = legs[l];
        std::vector<double> bounds{0.0};
        bounds.insert(bounds.end(), leg.joints.begin(), leg.joints.end());
        bounds.push_back(leg.length());
        const std::size_t n = bounds.size() - 1;
        for (std::size_t k = 0; k < n; ++k) {
            const double x0 = bounds[k], x1 = bounds[k + 1];
            ++number;
            const std::string id = total == 1 ? request.id : request.id + "." + std::to_string(number);
            const std::string name =
                total == 1 ? request.name : request.name + " " + std::to_string(number) + "/" + std::to_string(total);
            if (project.findItem(id) != nullptr)
                return core::makeError(core::ErrorCode::AlreadyExists,
                                       "The project already has a furniture item \"" + id + "\".", id);
            furniture::PanelDefinition def =
                furniture::makePanel(domain::PartId(id + "/panel"), name, domain::MaterialId(materialId));
            def.role = domain::PartRole::Worktop;
            def.orientation = furniture::PanelOrientation::Horizontal;
            parametric::Transaction tx;
            tx.setValue(furniture::panel_param::kLength, x1 - x0)
                .setValue(furniture::panel_param::kWidth, leg.depth())
                .setValue(furniture::panel_param::kX, leg.left + x0)
                .setValue(furniture::panel_param::kY, leg.front)
                .setValue(furniture::panel_param::kZ, leg.top);
            if (auto r = def.parameters.apply(tx); !r)
                return invalid("Worktop piece \"" + id + "\": " + r.error().message, id);
            const auto setEdge = [&](domain::EdgeSide s, bool on) {
                if (on && band) def.edges[static_cast<std::size_t>(s)] = band;
            };
            setEdge(domain::EdgeSide::L1, request.bandFront);
            setEdge(domain::EdgeSide::L2, request.bandBack);
            setEdge(domain::EdgeSide::W1, leg.bandLeft && k == 0);
            setEdge(domain::EdgeSide::W2, leg.bandRight && k + 1 == n);
            furniture::ContourSpec spec;
            for (std::size_t idx = 0; idx < leg.rects.size(); ++idx) {
                const Rect& r = leg.rects[idx];
                if (r.x1 <= x0 || r.x0 >= x1) continue; // joints never cross a cut-out (zones)
                furniture::CutoutSpec cs;
                cs.kind = furniture::CutoutKind::Rectangle;
                cs.x = num(r.x0 - x0);
                cs.y = num(r.y0);
                cs.length = num(r.x1 - r.x0);
                cs.width = num(r.y1 - r.y0);
                if ((*leg.cutouts)[idx].cornerRadius > 0) cs.radius = num((*leg.cutouts)[idx].cornerRadius);
                spec.cutouts.push_back(cs);
            }
            if (!spec.cutouts.empty()) def.contour = spec;
            auto generated = furniture::generatePanel(def, libs);
            if (!generated)
                return invalid("Worktop piece \"" + id + "\" cannot be generated: " + generated.error().message, id);
            PanelItem panel{domain::AssemblyId(id), leg.run.reference, std::move(def)};
            Item item;
            item.definition = std::move(panel);
            if ((leg.cornerEnd < 0 && k == 0) || (leg.cornerEnd > 0 && k + 1 == n)) cornerPiece[l] = plan.items.size();
            plan.items.push_back(std::move(item));
            if (k + 1 < n)
                plan.notes.push_back({core::Severity::Info, "project.worktop.butt_joint",
                                      "Butt joint between \"" + id + "\" and the next piece at " + mm(x1) +
                                          " mm from the left end (square raw ends; connector bolts are not modelled).",
                                      id});
        }
        WorktopLeg out;
        out.length = leg.length();
        out.depth = leg.depth();
        out.joints = leg.joints;
        for (const detail::RunCabinet& c : leg.run.cabinets) out.runOrder.push_back(c.id);
        out.pieces = n;
        plan.legs.push_back(std::move(out));
    }
    if (request.corner) {
        // The through piece is the one under the middle of the joint.
        const std::size_t t = legs[0].through ? 0 : 1;
        std::size_t index = t == 0 ? 0 : plan.legs[0].pieces;
        const Leg& leg = legs[t];
        const double middle = (leg.cornerSpan->first + leg.cornerSpan->second) / 2 - leg.left;
        for (double j : leg.joints)
            if (j < middle) ++index;
        const std::string through = plan.items[index].id(), other = plan.items[cornerPiece[1 - t]].id();
        plan.notes.push_back({core::Severity::Info, "project.worktop.corner_joint",
                              "Butt joint in the corner: the end of \"" + other + "\" butts against the front edge of \"" +
                                  through + "\" (square cut, no mitre; connector bolts are not modelled).",
                              other});
    }
    plan.length = plan.legs[0].length;
    plan.depth = plan.legs[0].depth;
    plan.joints = plan.legs[0].joints;
    plan.runOrder = plan.legs[0].runOrder;
    plan.runStart = minX;
    plan.left = legs[0].left;
    plan.front = legs[0].front;
    plan.top = legs[0].top;
    return plan;
}

core::Result<WorktopPlan> addWorktop(Project& project, const WorktopRequest& request) {
    auto plan = planWorktop(project, request);
    if (!plan) return plan;
    if (plan.value().addedMaterial) project.libraries.materials.push_back(*plan.value().addedMaterial);
    if (plan.value().addedEdgeBand) project.libraries.edgeBands.push_back(*plan.value().addedEdgeBand);
    detail::stampWorktop(project, request, plan.value(), plan.value().items);
    for (const Item& item : plan.value().items) project.items.push_back(item);
    return plan;
}

namespace commands {
Command addWorktop(WorktopRequest request) {
    Command c;
    std::string run;
    for (const auto& id : request.itemIds) run += (run.empty() ? "" : ", ") + id;
    c.label = CommandLabel{"Add worktop {0} over {1}", {request.id, run}};
    c.apply = [request](Project& p) -> core::Result<Affected> {
        auto plan = project::addWorktop(p, request);
        if (!plan) return plan.error();
        Affected a;
        for (const Item& item : plan.value().items) a.items.push_back(item.id());
        a.libraries = plan.value().addedMaterial.has_value() || plan.value().addedEdgeBand.has_value();
        return a;
    };
    return c;
}
} // namespace commands

} // namespace fos::project
