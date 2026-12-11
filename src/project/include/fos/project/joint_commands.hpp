// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Undoable commands on Project::joints (joints.hpp). Execute them through Document.
#include "fos/project/commands.hpp"
#include "fos/project/joints.hpp"

namespace fos::project {

/// Smallest unused id "joint.N" (N = 1, 2, ...).
std::string newJointId(const Project& project);

/// The joints "the same connectors on the opposite end" of joint `jointId` would save (ids
/// empty): for every contact of the OPPOSITE edge face of panel a (W1 <-> W2, L1 <-> L2;
/// detectContacts over all non-cabinet items of `model`, the joint's tolerance) whose kind
/// supports the connector, a joint with the same connector settings. EdgeToFace and EdgeToEdge
/// joints only (InvalidArgument for FaceToFace); NotFound for an unknown id;
/// ConstraintViolation when nothing touches the opposite edge.
core::Result<std::vector<Joint>> oppositeEndJoints(const Project& project, const domain::Model& model,
                                                   const std::string& jointId);
/// The joint "mirror to the symmetric panel" would save (id empty): for an EdgeToFace joint,
/// the contact rectangle is reflected across the middle plane of the FACE panel b along one of
/// the two axes of b's face (project frame; the first axis, in project X, Y, Z order, on which
/// the contact lies off the middle by more than the tolerance); the mirror is the contact of
/// ANOTHER panel's edge on the same face of b whose rectangle centre matches the reflection
/// within 1 mm plus the tolerance. The connector settings are copied. InvalidArgument for other
/// kinds; NotFound for an unknown id; ConstraintViolation when no panel lies there (the message
/// names the expected point).
core::Result<Joint> mirroredJoint(const Project& project, const domain::Model& model, const std::string& jointId);

/// Replacement of one connector type by another (commands::replaceConnectors).
struct ConnectorReplacement {
    ConnectorType from = ConnectorType::Confirmat;
    ConnectorType to = ConnectorType::CamLock;
    /// Hardware of the new connectors; empty = defaultHardwareId(to).
    std::string toHardwareId;
    bool addDowels = false; ///< `to` CamLock only: companion dowels (ConnectorSettings::addDowels).
    /// Items whose joints / cabinet constructions change; empty = the whole project.
    std::vector<std::string> itemIds;
};

namespace commands {

/// Adds or replaces one joint. Id empty: the joint already saved on the same two ends keeps its
/// id (and is replaced), otherwise newJointId(). An existing id replaces that joint in place.
/// Checks: validateJoint, both items exist (NotFound), no OTHER joint on the same ends. A
/// generic hardware definition the connector needs (genericJointHardware: the built-in
/// confirmat / dowel / cam / shelf pin or hw.screw_4x30) is appended to the hardware library
/// when missing (Affected::libraries); an unknown missing id fails (NotFound). Geometry is not
/// checked here: resolve() reports a joint without contact (project.joint.no_contact).
/// Label "Connect {0} and {1}" (item ids).
Command setJoint(Joint joint);
/// setJoint for several joints in ONE undo step (all or nothing). Label "Connect panels ({0} joints)".
Command setJoints(std::vector<Joint> joints);
/// Removes the joint (NotFound when absent). Label "Remove joint {0}".
Command removeJoint(std::string jointId);
/// Resolves the project, detects the contacts between the given items (ContactOptions; empty =
/// all non-cabinet items) and saves a joint with `settings` for every contact whose kind supports
/// settings.type (connectorSupported; other contacts are skipped). Joints already on the same
/// ends get the new settings. Fails (ConstraintViolation) when no contact can take the
/// connector. Label "Connect panels with {0}" (connector token).
Command autoConnect(std::vector<std::string> itemIds, ConnectorSettings settings,
                    double tolerance = kDefaultContactTolerance);

/// Saves oppositeEndJoints(jointId) in ONE undo step (setJoints semantics: a joint already on
/// the same ends is replaced). Label "Copy joint {0} to the opposite end".
Command copyJointToOppositeEnd(std::string jointId);
/// Saves mirroredJoint(jointId). Label "Mirror joint {0} to the symmetric panel".
Command mirrorJoint(std::string jointId);
/// Replaces connectors in ONE undo step; the drilling follows on the next resolve():
///  * every saved joint of type `from` with an end on one of the items (all joints when the list
///    is empty) whose contact kind supports `to` gets type `to`, hardware `toHardwareId` and
///    addDowels; its pattern (count, edge offset, max spacing, positions) is kept; joints whose
///    kind cannot take `to` are left unchanged;
///  * every cabinet among the items (all cabinets when empty) whose carcass, divider or drawer-box
///    fastener is `from` gets `to`, when both are cabinet fasteners (Confirmat, Dowel, None;
///    cabinets have no cam-lock construction and keep their fastener otherwise).
/// Missing generic hardware is appended to the library (setJoint). InvalidArgument when from == to,
/// addDowels without `to` CamLock, or an unknown item; ConstraintViolation when nothing uses
/// `from` in the scope. Label "Replace {0} with {1}" (connector tokens).
Command replaceConnectors(ConnectorReplacement replacement);

} // namespace commands
} // namespace fos::project
