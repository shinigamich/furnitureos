// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/cam/generate.hpp"

#include "arc_math.hpp"
#include "builder.hpp"
#include "contour_gen.hpp"
#include "pocket_gen.hpp"

#include "fos/core/units.hpp"
#include "fos/machining/ordering.hpp"
#include "fos/machining/validation.hpp"

#include <algorithm>
#include <cmath>

namespace fos::cam {

using core::ErrorCode;
using core::makeError;
using geometry::Vec2;
using geometry::Vec3;

using detail::Builder;
using detail::checkToolLimits;

namespace {

std::string mm(double v) { return core::formatLength(v, 3); }

void drill(Builder& b, const HoleTarget& h, double floorZ, const Tool& t, const CamOptions& o, double topZ) {
    b.moveAbove(h.centre, h.id);
    std::vector<double> levels;
    const double depth = topZ - floorZ;
    if (o.peckDepth > 0) {
        for (int k = 1;; ++k) {
            const double d = k * o.peckDepth;
            if (d >= depth - core::kLengthEps) break;
            levels.push_back(topZ - d);
        }
    }
    levels.push_back(floorZ);
    for (std::size_t i = 0; i < levels.size(); ++i) {
        b.linear({h.centre.x, h.centre.y, levels[i]}, t.plungeRate, h.id);
        if (i + 1 == levels.size() && o.dwellAtHoleBottom > 0) b.dwell(o.dwellAtHoleBottom, h.id);
        b.retract(h.id);
    }
}

core::Result<void> groove(Builder& b, const GrooveTarget& g, const Tool& t, const CamOptions& o,
                          const domain::Part& part, core::Diagnostics& diags) {
    const double r = t.diameter / 2;
    const double len = geometry::length(g.end - g.start);
    const Vec2 dir = (g.end - g.start) * (1.0 / len);
    const Vec2 nrm{-dir.y, dir.x};
    const double closedNeeded = (g.startOpen ? 0 : r) + (g.endOpen ? 0 : r);
    if (len < closedNeeded - core::kLengthEps)
        return makeError(ErrorCode::ConstraintViolation,
                         "Groove '" + g.id.str() + "' of '" + part.name + "' is " + mm(len) +
                             " mm long, too short for end mill '" + t.id + "' (" + mm(t.diameter) +
                             " mm) at its closed end(s).", part.id.str());
    for (bool open : {g.startOpen, g.endOpen})
        if (!open)
            diags.push_back({core::Severity::Warning, "cam.groove.rounded_end",
                             "Groove '" + g.id.str() + "' of '" + part.name +
                                 "' ends inside the panel; the end mill leaves that end rounded with radius " +
                                 mm(r) + " mm (the corners are not cut).", part.id.str()});
    const Vec2 s = g.start + dir * (g.startOpen ? -(r + o.grooveLeadOut) : r);
    const Vec2 e = g.end + dir * (g.endOpen ? (r + o.grooveLeadOut) : -r);
    const double span = std::max(0.0, 2 * g.halfWidth - t.diameter);
    int passes = 1;
    if (span > core::kLengthEps) passes = static_cast<int>(std::ceil(span / (o.stepoverFraction * t.diameter) - 1e-9)) + 1;
    const double depth = g.topZ - g.floorZ;
    std::vector<double> levels;
    for (int k = 1;; ++k) {
        const double d = k * t.maxDepthOfCut;
        if (d >= depth - core::kLengthEps) break;
        levels.push_back(g.topZ - d);
    }
    levels.push_back(g.floorZ);
    for (double z : levels) {
        for (int i = 0; i < passes; ++i) {
            const double off = passes == 1 ? 0.0 : -span / 2 + span * i / (passes - 1);
            const Vec2 p0 = s + nrm * off, p1 = e + nrm * off;
            b.moveAbove(p0, g.id);
            b.linear({p0.x, p0.y, z}, t.plungeRate, g.id);
            b.linear({p1.x, p1.y, z}, t.feedRate, g.id);
            b.retract(g.id);
        }
    }
    return {};
}

/// Every generated position must be reachable; a program that leaves the envelope (e.g. a groove
/// lead-out past the panel edge with the stock clamped near the envelope limit) is refused here
/// instead of being produced for the simulator / postprocessor to reject.
core::Result<void> checkEnvelope(const Program& prog, const MachineProfile& m, const domain::Part& part,
                                 const CamOptions& o) {
    for (std::size_t i = 0; i < prog.motions.size(); ++i) {
        const Motion& mo = prog.motions[i];
        if (mo.kind != MotionKind::Rapid && !isFeedMove(mo.kind)) continue;
        bool xyOut = !mo.zOnly && (!m.envelopeX.contains(mo.target.x) || !m.envelopeY.contains(mo.target.y));
        if (isArc(mo.kind) && i > 0) {
            // The whole arc must be reachable, not only its end point (extreme points included).
            const Motion& prev = prog.motions[i - 1];
            const detail::ArcGeom a = detail::arcFromEndpoints({prev.target.x, prev.target.y},
                                                               {mo.target.x, mo.target.y}, mo.centre,
                                                               mo.kind == MotionKind::ArcCCW);
            double x0, y0, x1, y1;
            detail::arcBounds(a, x0, y0, x1, y1);
            xyOut = xyOut || !m.envelopeX.contains(x0) || !m.envelopeX.contains(x1) || !m.envelopeY.contains(y0) ||
                    !m.envelopeY.contains(y1);
        }
        if (!xyOut && m.envelopeZ.contains(mo.target.z)) continue;
        const std::string src = mo.source.str();
        const std::string what = src.empty() ? std::string("A set-up move") : "Operation '" + src + "'";
        std::string hint = "Move the stock (Setup::stockOrigin) further into the envelope";
        for (const auto& op : part.operations)
            if (op.id.str() == src && std::holds_alternative<domain::Groove>(op.shape))
                hint += " or shorten the groove lead-out (" + mm(o.grooveLeadOut) +
                        " mm plus the tool radius beyond each open end)";
        return makeError(ErrorCode::ConstraintViolation,
                         what + " of '" + part.name + "' needs the tool at machine X " + mm(mo.target.x) + ", Y " +
                             mm(mo.target.y) + ", Z " + mm(mo.target.z) + " mm (motion #" + std::to_string(i) +
                             "), outside the envelope of machine '" + m.name + "' (X [" + mm(m.envelopeX.min) + ", " +
                             mm(m.envelopeX.max) + "], Y [" + mm(m.envelopeY.min) + ", " + mm(m.envelopeY.max) +
                             "], Z [" + mm(m.envelopeZ.min) + ", " + mm(m.envelopeZ.max) + "] mm). " + hint +
                             ". No program is generated.",
                         part.id.str());
    }
    return {};
}

} // namespace

core::Result<CamResult> generateProgram(const domain::Part& part, const Setup& setup, const MachineProfile& machine,
                                        const ToolLibrary& tools, const CamOptions& o) {
    // THE bought-in rule lives in domain: a glass pane is ordered cut to size, never machined.
    if (domain::isBoughtIn(part))
        return makeError(ErrorCode::Unsupported,
                         "Part '" + part.name + "' (" + part.id.str() +
                             ") is a bought-in glass pane (ordered cut to size from a glazier); it is not machined "
                             "and gets no CNC program.",
                         part.id.str());
    auto frameR = makeSetupFrame(part, setup);
    if (!frameR) return frameR.error();
    const SetupFrame& frame = frameR.value();
    CamResult res;
    for (auto& d : validateProfile(machine)) {
        if (d.severity == core::Severity::Error) return makeError(ErrorCode::InvalidArgument, d.message, machine.name);
        res.diagnostics.push_back(std::move(d));
    }
    if (!(o.stepoverFraction > 0 && o.stepoverFraction <= 1) || o.peckDepth < 0 || o.breakthroughAllowance < 0 ||
        o.dwellAtHoleBottom < 0 || o.spindleSpinUpDwell < 0 || o.grooveLeadOut < 0 || !(o.contourLeadRadius >= 0))
        return makeError(ErrorCode::InvalidArgument,
                         "CAM options are invalid: stepoverFraction must be in (0, 1] and peck depth, breakthrough "
                         "allowance, dwells, lead-out and contour lead radius must not be negative.");
    if (!(o.pocketCornerRadius >= 0) || !(o.pocketStepoverFraction > 0 && o.pocketStepoverFraction <= 1) ||
        !(o.pocketFinishAllowance >= 0) || !(o.pocketRampAngle > 0 && o.pocketRampAngle <= 45))
        return makeError(ErrorCode::InvalidArgument,
                         "CAM pocket options are invalid: pocketCornerRadius and pocketFinishAllowance must not be "
                         "negative, pocketStepoverFraction must be in (0, 1] and pocketRampAngle in (0, 45] degrees.");
    const auto vd = machining::validateOperations(part);
    std::size_t nErr = 0;
    const core::Diagnostic* first = nullptr;
    for (const auto& d : vd)
        if (d.severity == core::Severity::Error) { ++nErr; if (!first) first = &d; }
    if (first)
        return makeError(ErrorCode::ConstraintViolation,
                         "Part '" + part.name + "' has " + std::to_string(nErr) +
                             " machining validation error(s); no toolpath is generated. First: " + first->message,
                         part.id.str());
    auto planR = planSetup(part, setup, o.pocketCornerRadius);
    if (!planR) return planR.error();
    res.plan = std::move(planR).value();
    for (const auto& p : res.plan.needsOtherSetup)
        res.diagnostics.push_back({core::Severity::Warning, "cam.setup.needs_other_setup", p.reason, part.id.str()});
    for (const auto& p : res.plan.unsupported)
        res.diagnostics.push_back({core::Severity::Warning, "cam.setup.unsupported", p.reason, part.id.str()});
    for (const auto& text : bandClosedOpenings(part, frame, res.plan))
        res.diagnostics.push_back({core::Severity::Warning, "cam.blank.band_closes_opening", text, part.id.str()});
    if (domain::isBent(part))
        res.diagnostics.push_back({core::Severity::Warning, "cam.part.bent_manual",
                                   "Part '" + part.name + "' is bent (" + domain::describeBend(*part.bend, part.length, part.thickness) +
                                       "): the program machines the flat blank in its flat coordinates; bending is a "
                                       "manual step after machining and is not part of the program.",
                                   part.id.str()});

    Program& prog = res.program;
    prog.partId = part.id.str();
    prog.partName = part.name;
    prog.faceUp = setup.faceUp;
    prog.safeZ = machine.safeZ;
    prog.clearanceZ = frame.topZ + machine.clearance;
    if (machine.safeZ < prog.clearanceZ - core::kLengthEps)
        return makeError(ErrorCode::ConstraintViolation,
                         "Safe Z " + mm(machine.safeZ) + " mm of machine '" + machine.name +
                             "' is below the clearance plane Z " + mm(prog.clearanceZ) + " mm for '" + part.name +
                             "' (stock top " + mm(frame.topZ) + " mm + clearance " + mm(machine.clearance) + " mm).",
                         part.id.str());

    std::vector<bool> now(part.operations.size(), false);
    for (const auto& p : res.plan.machinableNow) now[p.index] = true;

    Builder b(prog, o);
    b.start();
    const auto order = machining::orderOperations(part);
    for (const auto& group : order.groups) {
        if (group.face != setup.faceUp || group.tool == machining::ToolKind::PocketMill) continue;
        for (std::size_t idx : group.order) {
            if (!now[idx]) continue;
            const auto& op = part.operations[idx];
            if (const auto* h = std::get_if<domain::Hole>(&op.shape)) {
                const HoleTarget t = holeTarget(part, frame, op);
                double floorZ = t.floorZ;
                if (h->through) {
                    if (o.breakthroughAllowance > machine.maxSpoilboardPenetration + core::kLengthEps)
                        return makeError(ErrorCode::ConstraintViolation,
                                         "Through hole '" + op.id.str() + "' of '" + part.name +
                                             "': breakthrough allowance " + mm(o.breakthroughAllowance) +
                                             " mm exceeds the spoilboard limit " +
                                             mm(machine.maxSpoilboardPenetration) + " mm of machine '" + machine.name +
                                             "'.", part.id.str());
                    floorZ = frame.bottomZ - o.breakthroughAllowance;
                }
                auto tool = tools.selectDrill(h->diameter, frame.topZ - floorZ);
                if (!tool)
                    return makeError(tool.error().code, "Hole '" + op.id.str() + "' of '" + part.name + "': " +
                                                            tool.error().message, part.id.str());
                if (auto lim = checkToolLimits(*tool.value(), machine); !lim) return lim.error();
                b.useTool(*tool.value());
                drill(b, t, floorZ, *tool.value(), o, frame.topZ);
                if (std::find(res.toolsUsed.begin(), res.toolsUsed.end(), tool.value()->number) == res.toolsUsed.end())
                    res.toolsUsed.push_back(tool.value()->number);
            } else if (const auto* g = std::get_if<domain::Groove>(&op.shape)) {
                auto tool = tools.selectGrooveCutter(g->width, g->depth);
                if (!tool)
                    return makeError(tool.error().code, "Groove '" + op.id.str() + "' of '" + part.name + "': " +
                                                            tool.error().message, part.id.str());
                if (auto lim = checkToolLimits(*tool.value(), machine); !lim) return lim.error();
                b.useTool(*tool.value());
                if (auto r = groove(b, grooveTarget(part, frame, op), *tool.value(), o, part, res.diagnostics); !r)
                    return r.error();
                if (std::find(res.toolsUsed.begin(), res.toolsUsed.end(), tool.value()->number) == res.toolsUsed.end())
                    res.toolsUsed.push_back(tool.value()->number);
            }
        }
    }
    for (const auto& p : res.plan.machinableNow) {
        const auto& op = part.operations[p.index];
        if (!std::holds_alternative<domain::Pocket>(op.shape)) continue;
        const PocketTarget t = pocketTarget(part, frame, op, o.pocketCornerRadius);
        auto tool = detail::selectPocketTool(t, part, tools, o);
        if (!tool) return tool.error();
        if (auto lim = checkToolLimits(*tool.value(), machine); !lim) return lim.error();
        if (t.hasInnerCorner() && !t.radiusFromModel)
            res.diagnostics.push_back({core::Severity::Warning, "cam.pocket.rounded_corner",
                                       "Pocket '" + op.id.str() + "' of '" + part.name +
                                           "' has sharp inner corners in the model; they are cut with the accepted "
                                           "radius " + mm(t.cornerRadius) + " mm.", part.id.str()});
        b.useTool(*tool.value());
        if (auto r = detail::millPocket(b, t, *tool.value(), part, o); !r) return r.error();
        if (std::find(res.toolsUsed.begin(), res.toolsUsed.end(), tool.value()->number) == res.toolsUsed.end())
            res.toolsUsed.push_back(tool.value()->number);
    }
    if (o.routeContours) {
        auto targets = contourTargets(part, frame, o.model);
        if (!targets) return targets.error();
        if (auto r = detail::routeContours(b, targets.value(), part, frame, machine, tools, o, res); !r)
            return r.error();
    }
    b.finish();
    if (auto env = checkEnvelope(prog, machine, part, o); !env) return env.error();
    return res;
}

} // namespace fos::cam
