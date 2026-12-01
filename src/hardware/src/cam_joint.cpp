// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/hardware/cam_joint.hpp"

#include "fos/hardware/catalog.hpp"
#include "util.hpp"

namespace fos::hardware {
using namespace detail;
using domain::Face;
using domain::Part;
using geometry::Vec3;

core::Result<Placement> connectCam(const Part& facePart, const Part& edgePart, const domain::HardwareDefinition& cam,
                                   const CamJointConfig& cfg) {
    if (auto r = checkInstanceId(cfg.instanceId); !r) return r.error();
    auto fail = [&](const std::string& m, const Part& p) {
        return core::makeError(core::ErrorCode::ConstraintViolation, m, p.id.str());
    };
    if (cam.kind != domain::HardwareKind::CamConnector)
        return core::makeError(core::ErrorCode::Unsupported,
                               "connectCam needs a fitting of kind CamConnector, but '" + cam.id.str() + "' is of kind " +
                                   domain::toString(cam.kind) + ".",
                               cam.id.str());
    if (cfg.camFace != Face::A && cfg.camFace != Face::B)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               std::string("The cam housing face must be A or B, got ") + domain::toString(cfg.camFace) +
                                   ".",
                               edgePart.id.str());
    double camD = 0, camDepth = 0, camFromEdge = 0, boltD = 0, boltDepth = 0, anchorD = 0, anchorDepth = 0;
    for (auto [key, out] : {std::pair{keys::kCamDiameter, &camD}, std::pair{keys::kCamDepth, &camDepth},
                            std::pair{keys::kCamCenterFromEdge, &camFromEdge}, std::pair{keys::kBoltHoleDiameter, &boltD},
                            std::pair{keys::kBoltHoleDepth, &boltDepth}, std::pair{keys::kBoltAnchorDiameter, &anchorD},
                            std::pair{keys::kBoltAnchorDepth, &anchorDepth}}) {
        auto v = requireParam(cam, key);
        if (!v) return v.error();
        *out = v.value();
    }
    if (cfg.positions.empty())
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "No cam connector positions were given for the joint of " + quoted(edgePart) + ".",
                               edgePart.id.str());

    auto joint = detectButtJoint(facePart, edgePart, cfg.contactTolerance);
    if (!joint) return joint.error();
    const ButtJoint j = joint.value();
    const double t = edgePart.thickness;
    const double behindEdge = machining::faceExtents(edgePart, j.edgeOnEdgePart).materialDepth;
    const std::string what = cam.name.empty() ? cam.id.str() : cam.name;

    if (camDepth >= t)
        return fail("The " + num(camDepth) + " mm deep cam housing of " + what + " would go through " +
                        quoted(edgePart) + ", which is only " + num(t) + " mm thick.",
                    edgePart);
    if (camDepth < t / 2)
        return fail("The " + num(camDepth) + " mm deep cam housing of " + what + " does not reach the bolt axis at " +
                        num(t / 2) + " mm (half the " + num(t) + " mm thickness of " + quoted(edgePart) + ").",
                    edgePart);
    if (boltD + 2 * cfg.fit.minEdgeWall > t + core::kLengthEps)
        return fail("The " + num(boltD) + " mm bolt hole of " + what + " needs a " + num(boltD + 2 * cfg.fit.minEdgeWall) +
                        " mm thick panel (" + num(cfg.fit.minEdgeWall) + " mm wall each side), but " +
                        quoted(edgePart) + " is " + num(t) + " mm thick.",
                    edgePart);
    if (boltDepth < camFromEdge)
        return fail("The " + num(boltDepth) + " mm bolt hole of " + what + " does not reach the cam housing " +
                        num(camFromEdge) + " mm behind the edge of " + quoted(edgePart) + ".",
                    edgePart);
    if (boltDepth >= behindEdge || camFromEdge + camD / 2 > behindEdge + core::kLengthEps)
        return fail("The cam connector " + what + " needs " + num(std::max(boltDepth, camFromEdge + camD / 2)) +
                        " mm of panel behind edge " + domain::toString(j.edgeOnEdgePart) + " of " + quoted(edgePart) +
                        ", but the panel is only " + num(behindEdge) + " mm deep there.",
                    edgePart);
    if (anchorDepth >= facePart.thickness - cfg.fit.minRemainingMaterial)
        return fail("The " + num(anchorDepth) + " mm deep bolt anchor hole of " + what + " leaves only " +
                        num(facePart.thickness - anchorDepth) + " mm of " + quoted(facePart) + " (" +
                        num(facePart.thickness) + " mm thick; more than " + num(cfg.fit.minRemainingMaterial) +
                        " mm must remain).",
                    facePart);

    OpWriter w(cfg.instanceId);
    domain::HardwareInstance inst;
    inst.id = cfg.instanceId;
    inst.definition = cam.id;
    inst.quantity = static_cast<int>(cfg.positions.size());
    inst.parts = {facePart.id, edgePart.id};
    inst.note = "Cam connector: bolt in edge " + std::string(domain::toString(j.edgeOnEdgePart)) + " of " +
                quoted(edgePart) + " (cam from face " + domain::toString(cfg.camFace) + "), anchor in face " +
                domain::toString(j.faceOnFacePart) + " of " + quoted(facePart);

    // Collect first so the face part's operations come first (OpWriter groups per part in
    // order of first use).
    struct Spot {
        double u;
        machining::FaceCoord anchor, housing;
    };
    std::vector<Spot> spots;
    const double vCentre = t / 2;
    for (const double u : cfg.positions) {
        if (!j.along.contains(u))
            return fail("Cam connector position " + num(u) + " mm on edge " + domain::toString(j.edgeOnEdgePart) +
                            " of " + quoted(edgePart) + " lies outside the contact (" + num(j.along.min) + " to " +
                            num(j.along.max) + " mm).",
                        edgePart);
        const Vec3 p = machining::faceToAssembly(edgePart, j.edgeOnEdgePart, u, vCentre);
        const Vec3 h = machining::faceToAssembly(edgePart, j.edgeOnEdgePart, u, vCentre, camFromEdge);
        Spot s{u, machining::assemblyToFace(facePart, j.faceOnFacePart, p), machining::assemblyToFace(edgePart, cfg.camFace, h)};
        if (!circleOnFace(facePart, j.faceOnFacePart, s.anchor.u, s.anchor.v, anchorD / 2))
            return fail("The " + num(anchorD) + " mm bolt anchor hole at (" + num(s.anchor.u) + ", " + num(s.anchor.v) +
                            ") on face " + domain::toString(j.faceOnFacePart) + " of " + quoted(facePart) +
                            " would not lie completely on the panel.",
                        facePart);
        if (!circleOnFace(edgePart, cfg.camFace, s.housing.u, s.housing.v, camD / 2))
            return fail("The " + num(camD) + " mm cam housing at (" + num(s.housing.u) + ", " + num(s.housing.v) +
                            ") on face " + domain::toString(cfg.camFace) + " of " + quoted(edgePart) +
                            " would not lie completely on the panel; move the connector away from the panel end.",
                        edgePart);
        if (spots.empty()) inst.position = p;
        spots.push_back(s);
    }
    for (const auto& s : spots)
        w.add(facePart, domain::Hole{j.faceOnFacePart, s.anchor.u, s.anchor.v, anchorD, anchorDepth, false},
              what + ": bolt anchor");
    for (const auto& s : spots) {
        w.add(edgePart, domain::Hole{j.edgeOnEdgePart, s.u, vCentre, boltD, boltDepth, false}, what + ": bolt hole");
        w.add(edgePart, domain::Hole{cfg.camFace, s.housing.u, s.housing.v, camD, camDepth, false},
              what + ": cam housing");
    }
    Placement out;
    out.instances = {inst};
    out.operations = w.take();
    return out;
}

} // namespace fos::hardware
