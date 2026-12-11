// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Placement" group of the inspector: position (X / Y / Z of the item's box minimum corner),
/// rotation (about Z; also X and Y for free panels) and, for free panels, length / width
/// (thickness is shown read-only: it comes from the material). Each edit is ONE project
/// command (one undo step) built from the existing item commands (moveItemsToCommand,
/// setPlacement, setParameter). Widget-free.
///
/// Frame and units: the PROJECT frame (X right, Y depth away from the front, Z up), mm and
/// degrees. The box is the axis-aligned bounding box of the item's generated assembly
/// (edit_tools.hpp itemBounds()).
///
/// Rotation angles are Z-Y-X angles of the item placement: R = Rz(z) * Ry(y) * Rx(x) (first
/// about project X, then Y, then Z), each in (-180, 180]. Editing an angle rebuilds R with the
/// new angle and rotates the item rigidly about the CENTRE of its box (as the Rotate tool).
#include "fos/core/result.hpp"
#include "fos/geometry/transform.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/resolve.hpp"

#include <QString>

#include <optional>
#include <string>

namespace fos::app {

class Session;

/// Z-Y-X rotation angles in degrees (see file comment).
struct EulerAngles {
    double x = 0, y = 0, z = 0;
};

/// Angles of the rotation part of `t` (values within 1e-9 degrees of a whole number are
/// rounded to it; gimbal lock at y = +-90 puts the whole turn into z, x = 0).
EulerAngles eulerAngles(const geometry::Transform& t);
/// Rotation (no translation) Rz(z) * Ry(y) * Rx(x); multiples of 90 degrees are exact.
geometry::Transform rotationFromEuler(EulerAngles angles);

/// The editable placement fields.
enum class PlacementField { X, Y, Z, RotateX, RotateY, RotateZ, Length, Width };

/// Current values shown in the group.
struct PlacementView {
    geometry::Vec3 min;        ///< Box minimum corner, mm.
    geometry::Vec3 size;       ///< Box size along X / Y / Z, mm.
    EulerAngles rotation;      ///< Degrees.
    bool freePanel = false;    ///< RotateX / RotateY / Length / Width apply.
    bool profile = false;      ///< A profile item (ADR-0010): RotateX / RotateY and Length apply.
    double length = 0, width = 0, thickness = 0; ///< Free panel only, mm (thickness from the material); a profile: length.
};

/// Values of item `itemId`; nullopt when the item is unknown or was not generated.
std::optional<PlacementView> placementView(const project::Project& project, const project::Resolved& resolved,
                                           const std::string& itemId);

/// Value typed into a placement field: a plain number ("600", "12,5", "600 mm") or an
/// expression evaluated once to a number ("600-18", "width / 2" over the item's parameters).
/// Empty text, a parse error or an unknown name: the parametric engine's error (the project
/// is not touched).
core::Result<double> evaluatePlacementInput(const project::Project& project, const std::string& itemId,
                                            const QString& text);

/// ONE command setting `field` of item `itemId` to `value`:
/// X / Y / Z: moveItemsToCommand with that coordinate of the minimum corner replaced;
/// RotateX / RotateY / RotateZ: setPlacement rotating about the box centre to the new angles
///   (RotateX / RotateY of a cabinet: InvalidArgument as rotateItemsCommand);
/// Length / Width: setParameter "length" / "width" of a free panel (InvalidArgument for a cabinet).
/// NotFound for an unknown or ungenerated item, InvalidArgument for a non-finite value.
/// Size limits are judged when the command is executed (furniture messages).
core::Result<project::Command> placementCommand(const project::Project& project, const project::Resolved& resolved,
                                                const std::string& itemId, PlacementField field, double value);

/// Evaluates `text` and executes placementCommand() on the session (one undo step). A value
/// equal to the current one (within 1e-9) changes nothing and succeeds.
core::Result<void> applyPlacementInput(Session& session, const std::string& itemId, PlacementField field,
                                       const QString& text);

} // namespace fos::app
