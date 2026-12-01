// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/hardware/compatibility.hpp"
#include "fos/hardware/corner_joint.hpp"
#include "fos/hardware/placement.hpp"

#include <vector>

/// Cam connector (eccentric cam + bolt, "minifix"-type GENERIC model) for a butt joint between
/// two panels of ONE assembly frame: an edge face of the "edge part" lies against face A or B
/// of the "face part" (detected with detectButtJoint, corner_joint.hpp). Lengths in mm.
namespace fos::hardware {

struct CamJointConfig {
    domain::HardwareInstanceId instanceId; ///< Required; id of the produced instance.
    /// Connector positions as values of the butting edge face's u coordinate (operation.hpp:
    /// u = local x for L1/L2, local y for W1/W2). Each must lie inside the contact
    /// (ButtJoint::along). At least one.
    std::vector<double> positions;
    /// Face of the EDGE part (A or B) that receives the cam housings, i.e. the face from which
    /// the cam is turned. GENERIC choice of the caller (normally the hidden inside face).
    domain::Face camFace = domain::Face::B;
    double contactTolerance = 0.1; ///< Allowed gap/overlap between the two surfaces.
    FitOptions fit;
};

/// Places cam connectors of a definition of kind CamConnector (catalog.hpp keys cam_diameter,
/// cam_depth, cam_center_from_edge, bolt_hole_diameter, bolt_hole_depth, bolt_anchor_diameter,
/// bolt_anchor_depth). Per connector at edge coordinate u (operation ids `<instance>/op.N`):
///  * bolt anchor: blind hole (bolt_anchor_diameter, bolt_anchor_depth) in the CONTACT face of
///    `facePart`, coaxial with the bolt hole;
///  * bolt hole: blind hole (bolt_hole_diameter, bolt_hole_depth) in the butting edge of
///    `edgePart` at (u, thickness / 2);
///  * cam housing: blind hole (cam_diameter, cam_depth) in `camFace` of `edgePart`, its centre
///    cam_center_from_edge behind the butting edge on the bolt axis.
/// Operations are listed for facePart (anchors) then edgePart (per connector: bolt hole, then
/// housing). Result: one HardwareInstance (quantity = positions, parts {facePart, edgePart},
/// position = first bolt-anchor centre on the contact plane, assembly frame).
///
/// Errors (ConstraintViolation / InvalidArgument / Unsupported, naming parts and numbers): no
/// butt contact; definition not of kind CamConnector or a parameter missing / not positive;
/// camFace not A or B; no positions or a position outside the contact; cam_depth not below the
/// edge part thickness or not reaching the bolt axis (< thickness / 2); bolt hole wider than the
/// edge part thickness minus 2 * fit.minEdgeWall; bolt hole not reaching the housing
/// (bolt_hole_depth < cam_center_from_edge) or deeper than the panel behind the edge; bolt anchor
/// leaving <= fit.minRemainingMaterial in the face part; a hole not completely on its face.
core::Result<Placement> connectCam(const domain::Part& facePart, const domain::Part& edgePart,
                                   const domain::HardwareDefinition& cam, const CamJointConfig& config);

} // namespace fos::hardware
