// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// PANEL JOINTS ("connect all details"): contact detection between panels, the connector
/// spacing rule, and the derivation of connectors (holes on both panels + hardware instances)
/// from the joints saved in Project::joints (joint.hpp). All lengths in mm; geometry in the
/// PROJECT frame unless stated otherwise. Undoable commands: joint_commands.hpp.
///
/// Diagnostics added by resolve() through applyJoints() (all Warning; entityId = joint id):
///   project.joint.invalid            the saved joint is inconsistent (message says why)
///   project.joint.missing_part       an end refers to an item / part that is not in the model
///   project.joint.no_contact         the two faces do not touch any more (e.g. a panel moved)
///   project.joint.hardware_missing   the connector's hardware definition is not in the library
///   project.joint.placement_failed   the connectors cannot be placed (contact too short, panel
///                                    too thin, hole off the panel, ...; message says why)
/// A joint that produces a diagnostic generates nothing; it is never dropped from the project.
#include "fos/core/diagnostic.hpp"
#include "fos/core/result.hpp"
#include "fos/hardware/placement.hpp"
#include "fos/project/joint.hpp"
#include "fos/project/project.hpp"

#include <string>
#include <vector>

namespace fos::project {

// ------------------------------------------------------------------ connectors

/// Whether `type` can be generated for a contact of `kind`:
///   EdgeToFace: Confirmat, Dowel, CamLock, ShelfPin, Screw;   FaceToFace: Screw;
///   EdgeToEdge: Dowel.   None is allowed for every kind (a joint that generates nothing).
bool connectorSupported(ContactKind kind, ConnectorType type) noexcept;

/// Library id used when ConnectorSettings::hardwareId is empty: Confirmat hw.confirmat_7x50,
/// Dowel hw.dowel_8x30, CamLock hw.cam_15, ShelfPin hw.shelf_pin_5, Screw hw.screw_4x30
/// (kGenericScrewId), None "".
std::string defaultHardwareId(ConnectorType type);
/// ConnectorSettings::hardwareId or defaultHardwareId(type).
std::string hardwareIdOf(const ConnectorSettings& settings);

/// Id of the generic chipboard screw used by Screw joints.
inline constexpr const char* kGenericScrewId = "hw.screw_4x30";
/// GENERIC chipboard screw 4 x 30 (kind Screw; unverified typical values, cost 0):
/// length 30, through_diameter 4.5 (clearance hole in the panel under the head),
/// pilot_diameter 2.5, pilot_extra_depth 2 (pilot depth = 30 - thickness of the first panel + 2).
/// Keys are the confirmat keys of hardware/catalog.hpp.
domain::HardwareDefinition genericScrewDefinition();
/// hardware::builtinDefinition(id), or genericScrewDefinition() for kGenericScrewId; NotFound otherwise.
core::Result<domain::HardwareDefinition> genericJointHardware(const std::string& id);

/// RULE OF THUMB (a heuristic, not a structural calculation) for the number of connectors along
/// a contact of `length` mm: 2 up to 400 mm, then one more per started 300 mm:
///   n = 2 for length <= 400, n = 2 + ceil((length - 400) / 300) otherwise
///   (401..700 -> 3, 701..1000 -> 4, ...).
int ruleOfThumbCount(double length) noexcept;

/// Connector positions along a contact of `length` mm, measured from its start, ascending:
///  * settings.positions non-empty: those values (each must lie in [0, length]);
///  * otherwise n = settings.count, or when 0: with settings.maxSpacing > 0 the smallest
///    n >= 2 that keeps neighbours at most maxSpacing apart, n = max(2, ceil((length -
///    2 * edgeOffset) / maxSpacing) + 1), else ruleOfThumbCount(length) (ShelfPin: 2); evenly
///    spaced from edgeOffset to length - edgeOffset (hardware::fastenerPositions). An automatic
///    count on a contact not longer than 2 * edgeOffset gives one centred connector.
/// Errors (InvalidArgument / ConstraintViolation, with the numbers): non-positive length,
/// negative or non-finite settings, a position outside the contact, an explicit count >= 2 on
/// a contact not longer than 2 * edgeOffset.
core::Result<std::vector<double>> connectorPositions(double length, const ConnectorSettings& settings);

/// Structural check of a joint (no geometry): non-empty id and end ids, a and b differ,
/// faces match the kind (joint.hpp), connectorSupported, count in [0, 1000], edgeOffset,
/// maxSpacing and positions finite and >= 0 (at most 1000 positions), camFace A/B, addDowels
/// only with CamLock and then dowelOffset > 0, tolerance in (0, 50].
core::Result<void> validateJoint(const Joint& joint);

// ------------------------------------------------------------------ contacts

/// A contact between two parts. The contact rectangle (project frame) is
/// origin + uAxis * [0, length] + vAxis * [0, width], lying on the surface of a's face; uAxis is
/// the JOINT AXIS along which connectors are spaced: for edge faces of a the edge's length
/// direction (vAxis then spans a's thickness), for FaceToFace the longer side of the rectangle.
struct Contact {
    ContactKind kind = ContactKind::EdgeToFace;
    JointEnd a; ///< Roles as in Joint (joint.hpp).
    JointEnd b;
    std::string aName; ///< Part names (for messages and the UI).
    std::string bName;
    geometry::Vec3 origin;
    geometry::Vec3 uAxis;
    geometry::Vec3 vAxis;
    geometry::Vec3 normal; ///< Outward normal of a's face (points into b).
    double length = 0;     ///< Along uAxis.
    double width = 0;      ///< Along vAxis.
    double gap = 0;        ///< Signed distance of b's surface in front of a's (negative = overlap).
    /// Point of the rectangle at (s along uAxis, t along vAxis).
    geometry::Vec3 at(double s, double t) const noexcept { return origin + uAxis * s + vAxis * t; }
};

/// The contact between face `aFace` of `a` and face `bFace` of `b`; both parts must be given
/// in ONE frame (Part::placement into it). Succeeds when the faces look at each other
/// (anti-parallel), lie in one plane within `tolerance`, the parts are axis-aligned to each other
/// and the faces overlap by more than `tolerance` in both directions. ConstraintViolation
/// otherwise, naming the parts, faces and the numbers (e.g. the distance). The kind follows
/// from the faces. Ends get the part ids; items are left empty.
core::Result<Contact> contactBetween(const domain::Part& a, domain::Face aFace, const domain::Part& b,
                                     domain::Face bFace, double tolerance = kDefaultContactTolerance);

struct ContactOptions {
    double tolerance = kDefaultContactTolerance;
    /// Item ids to look at; BOTH parts of a reported contact belong to these items. Empty = every
    /// item that is not a cabinet (cabinets have their own construction joints).
    std::vector<std::string> items;
};

/// All contacts between parts of different items, and between different parts of one
/// non-cabinet item, in `model` (normally resolve(project).model; parts are placed through
/// their assembly placement). Panels are treated as boxes (L x W x T); contours are ignored.
/// Order: model assembly / part order of the first part of the pair, then of the second,
/// then face order A, B, L1, L2, W1, W2. EdgeToFace contacts have the edge part as `a`; for the
/// symmetric kinds `a` is the earlier part. Deterministic.
std::vector<Contact> detectContacts(const Project& project, const domain::Model& model,
                                    const ContactOptions& options = {});

/// The saved joint on the same two ends as `contact` (for the symmetric kinds in either order),
/// or nullptr.
const Joint* findJoint(const Project& project, const Contact& contact);
/// Joint by id, or nullptr.
const Joint* findJointById(const Project& project, const std::string& id);
/// Ids of the joints that have an end on item `itemId` (project order).
std::vector<std::string> jointsOfItem(const Project& project, const std::string& itemId);
/// A Joint for `contact` with `settings` (id empty; tolerance kDefaultContactTolerance).
Joint jointFromContact(const Contact& contact, const ConnectorSettings& settings);

// ------------------------------------------------------------------ derivation

/// What one joint generates. Operations carry part ids of the model; the instance position is
/// in the PROJECT frame (applyJoints converts it into the assembly frame of item a).
struct JointOutput {
    Contact contact;
    hardware::Placement placement; ///< Empty for ConnectorType::None.
    int connectorCount() const noexcept;
    int holeCount() const noexcept;
};

/// Positions of the companion dowels of a CamLock joint with addDowels: each cam position s
/// moved dowelOffset towards the middle of the contact (s + offset when s <= length / 2, else
/// s - offset). ConstraintViolation when a dowel would leave [0, length].
core::Result<std::vector<double>> companionDowelPositions(double length, const std::vector<double>& camPositions,
                                                          double dowelOffset);

/// Re-checks the contact of `joint` in `model` and computes its connectors without changing
/// anything (used by applyJoints and by previews). Errors: see the diagnostics at the top of
/// this file (the error message is the diagnostic message; Error::context holds the code).
core::Result<JointOutput> evaluateJoint(const domain::Model& model, const Joint& joint);

/// Adds the connectors of every joint of `project` to `model` (hardware instance with id =
/// joint id in the assembly of item a, holes appended to both parts; the companion dowels of a
/// cam joint are a second instance "<joint id>.dowels" with operations "<joint id>.dowels/op.N").
/// Called by resolve().
/// Returns the diagnostics listed at the top of this file.
core::Diagnostics applyJoints(const Project& project, domain::Model& model);

} // namespace fos::project
