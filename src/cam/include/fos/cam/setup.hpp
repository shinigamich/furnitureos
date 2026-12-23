// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/core/result.hpp"
#include "fos/domain/model.hpp"
#include "fos/domain/part.hpp"
#include "fos/geometry/aabb.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

/// One clamping of a part on a 3-axis vertical-spindle machine, and the mapping from the
/// part frame to the machine frame.
///
/// FRAME MAPPING (L, W, T = part length, width, thickness; o = Setup::stockOrigin):
///  * Face A up (part lies as modelled):  machine = o + (x, y, z).
///    Face A point (u, v) -> machine XY (o.x + u, o.y + v), surface at Z = o.z + T.
///  * Face B up: the panel is turned over about its LENGTH axis (rotation of 180 degrees
///    about local X, a proper rotation, det = +1):  machine = o + (x, W - y, T - z).
///    Face B point (u, v) -> machine XY (o.x + u, o.y + W - v), surface at Z = o.z + T.
///    This is exactly machining::flippedFaceCoordinates(part, B, (u, v), FlipAxis::Length).
/// In both cases the part's length runs along machine +X and the stock occupies
/// [o.x, o.x + L] x [o.y, o.y + W] x [o.z, o.z + T]. Edge faces cannot face the spindle.
///
/// BLANK ALLOWANCE (routed shaped parts only, contour.hpp): with Setup::blankAllowance = a > 0 the
/// clamped stock is the blank [s.x, s.x + L + 2a] x [s.y, s.y + W + 2a] x [s.z, s.z + T]
/// (s = Setup::stockOrigin, the blank's min corner) and the part frame origin sits at
/// o = s + (a, a, 0); all formulas above use o. a = 0 (the default) is exactly the old behaviour.
///
/// STOCK STATE (rectangular parts only): with StockState::SawBlank the clamped stock is the panel
/// as it comes from the saw, before pre-milling and edge banding: size domain::cutSize(), minimum
/// corner s = Setup::stockOrigin. With i(E) = domain::edgeBlankInset() of edge E (band thickness -
/// pre-milling allowance, negative when the blank overhangs the finished edge) the part frame
/// origin sits at o = s - (i(W1), i(L1), 0) with face A up and o = s - (i(W1), i(L2), 0) with face
/// B up (L2 is then at the minimum Y), so every operation lands at its place measured from the
/// FINISHED edges once the panel is banded. All formulas above use o; the stock box is
/// [s.x, s.x + cut length] x [s.y, s.y + cut width] x [s.z, s.z + T].
/// Example: 600 x 400 panel, 2 mm band all round: blank 596 x 396, a hole at (50, 50) of face A is
/// drilled at s + (48, 48).
/// Shaped (routed) parts ignore the stock state: they keep the blank allowance rule above.
namespace fos::cam {

/// What is clamped on the table for a RECTANGULAR part.
enum class StockState {
    FinishedPanel, ///< The finished panel, edge bands on (default).
    SawBlank,      ///< The saw blank before pre-milling and edge banding (domain::cutSize).
};
const char* toString(StockState s) noexcept;

struct Setup {
    domain::Face faceUp = domain::Face::A; ///< Only A or B are valid.
    /// Machine coordinates of the clamped stock's minimum corner (front-left-bottom as
    /// seen on the table): the fixture offset. o.z is the stock bottom (normally 0); it must
    /// not be negative because Z = 0 is the spoilboard top (makeSetupFrame refuses it).
    geometry::Vec3 stockOrigin;
    /// mm added on every side of the part's bounding box to form the blank (>= 0). Only valid for
    /// parts that need contour routing (makeSetupFrame refuses it otherwise).
    double blankAllowance = 0;
    /// Rectangular parts: finished panel or saw blank (STOCK STATE above). Ignored for routed parts.
    StockState stockState = StockState::FinishedPanel;
    /// Model with the edge bands, for StockState::SawBlank; may be null when no edge of the part is
    /// banded. Not owned; must outlive every use of the setup.
    const domain::Model* model = nullptr;
};

/// Derived, validated geometry of a setup.
struct SetupFrame {
    domain::Face faceUp = domain::Face::A;
    geometry::Vec3 origin;  ///< machine position of the PART frame origin (stockOrigin + allowance)
    double length = 0, width = 0, thickness = 0; ///< part dimensions
    double blankAllowance = 0;
    /// SawBlank only for a rectangular part set up as one; FinishedPanel for every routed part.
    StockState stockState = StockState::FinishedPanel;
    /// Finished edge -> stock edge, inwards positive, indexed by domain::EdgeSide (all 0 unless
    /// stockState is SawBlank): domain::edgeBlankInset().
    std::array<double, 4> edgeInset{};
    double topZ = 0;     ///< machine Z of the upward face
    double bottomZ = 0;  ///< machine Z of the stock bottom
    geometry::Aabb stock;///< machine frame (the blank when blankAllowance > 0 or SawBlank)

    /// Part-frame point -> machine frame (formulas above).
    geometry::Vec3 partToMachine(geometry::Vec3 partPoint) const noexcept;
};

/// Errors: faceUp not A/B (Unsupported), non-positive part dimensions (InvalidArgument),
/// stockOrigin.z < 0, i.e. stock bottom below the spoilboard top Z = 0 (InvalidArgument; NaN too),
/// blankAllowance < 0 or > 0 for a part that needs no contour routing (InvalidArgument).
/// StockState::SawBlank of a rectangular part: a banded edge without Setup::model
/// (InvalidArgument) or whose band is not in the model (NotFound, naming edge and band); a saw
/// blank without positive size (ConstraintViolation).
core::Result<SetupFrame> makeSetupFrame(const domain::Part& part, const Setup& setup);

/// Machine XY of a point (u, v) on the UPWARD face, computed with the machining flip
/// helper for face B. Precondition: frame was made from `part`.
geometry::Vec2 faceToMachineXY(const domain::Part& part, const SetupFrame& frame, geometry::Vec2 uv) noexcept;

enum class Disposition { MachinableNow, NeedsOtherSetup, Unsupported };
const char* toString(Disposition d) noexcept;

struct PlannedOperation {
    std::size_t index = 0;          ///< into Part::operations
    domain::OperationId id;
    Disposition disposition = Disposition::Unsupported;
    std::optional<domain::Face> requiredFaceUp; ///< NeedsOtherSetup: the face that must be up.
    std::string reason;             ///< English explanation (empty for MachinableNow).
};

/// Explicit partition of ALL operations of the part; every operation is in exactly one list,
/// each list in Part::operations order. Unsupported: edge-face operations (no horizontal
/// spindle) and pockets whose shape pocket.hpp does not support (through pockets, non-rectangular
/// contours, sharp inner corners (Pocket::cornerRadius 0) while `pocketCornerRadius` is 0, ...; checked for every A/B pocket,
/// whichever face is up).
/// StockState::SawBlank: an operation that reaches into the strip the edge band will fill, without
/// opening on the finished edge, cannot be made in the blank and is Unsupported (drill it after
/// banding). One that opens on that edge (an open groove end, an open pocket side, a rebate) is
/// machined; bandClosedOpenings() lists it, because the band applied later closes the opening.
struct SetupPlan {
    std::vector<PlannedOperation> machinableNow;
    std::vector<PlannedOperation> needsOtherSetup;
    std::vector<PlannedOperation> unsupported;
};

/// `pocketCornerRadius` (mm, >= 0): fallback inner corner radius of SHARP pockets (pocket.hpp; a
/// pocket's own Pocket::cornerRadius > 0 takes precedence); pass the
/// same value as CamOptions::pocketCornerRadius / SimulationOptions::pocketCornerRadius.
core::Result<SetupPlan> planSetup(const domain::Part& part, const Setup& setup, double pocketCornerRadius = 0);

/// StockState::SawBlank: one English sentence per operation on the upward face that is machinable
/// but opens on an edge that gets a band afterwards (see SetupPlan). Empty for a finished panel.
std::vector<std::string> bandClosedOpenings(const domain::Part& part, const SetupFrame& frame, const SetupPlan& plan);

/// Nominal hole volume in the machine frame (from the domain operation only).
struct HoleTarget {
    domain::OperationId id;
    geometry::Vec2 centre;  ///< machine XY
    double radius = 0;
    double topZ = 0;
    double floorZ = 0;      ///< topZ - depth; stock bottom for through holes
    bool through = false;
};
/// Nominal groove volume: rectangle around the centre line start-end, |lateral| <= halfWidth.
/// An end is OPEN when it lies on the panel boundary and the groove runs perpendicular to
/// that boundary edge (the tool may run out past it, giving a square end); otherwise the end
/// is CLOSED and an end mill leaves it rounded. When the saw blank overhangs the finished edge
/// (negative edgeInset) an open end is moved out to the stock edge, so it stays open there.
struct GrooveTarget {
    domain::OperationId id;
    geometry::Vec2 start, end; ///< machine XY of the centre-line ends
    double halfWidth = 0;
    double topZ = 0;
    double floorZ = 0;
    bool startOpen = false, endOpen = false;
};
/// Preconditions: the operation lies on frame.faceUp and has the respective shape.
HoleTarget holeTarget(const domain::Part& part, const SetupFrame& frame, const domain::Operation& op);
GrooveTarget grooveTarget(const domain::Part& part, const SetupFrame& frame, const domain::Operation& op);

} // namespace fos::cam
