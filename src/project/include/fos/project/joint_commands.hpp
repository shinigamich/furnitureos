// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Undoable commands on Project::joints (joints.hpp). Execute them through Document.
#include "fos/project/commands.hpp"
#include "fos/project/joints.hpp"

namespace fos::project {

/// Smallest unused id "joint.N" (N = 1, 2, ...).
std::string newJointId(const Project& project);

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

} // namespace commands
} // namespace fos::project
