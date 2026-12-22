// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/cam/contour.hpp"

#include "fos/core/units.hpp"

#include <algorithm>

namespace fos::cam {

using core::ErrorCode;
using core::makeError;

bool needsContourRouting(const domain::Part& part) noexcept { return !domain::isRectangularOutline(part); }

geometry::Contour contourToMachineXY(const SetupFrame& frame, const geometry::Contour& partContour) {
    geometry::Contour out = partContour;
    for (auto& v : out.vertices) {
        const geometry::Vec3 m = frame.partToMachine({v.point.x, v.point.y, 0});
        v.point = {m.x, m.y};
        if (frame.faceUp == domain::Face::B) v.bulge = -v.bulge; // mirror image: arcs change direction
    }
    return geometry::normalizedCcw(out);
}

core::Result<std::vector<ContourTarget>> contourTargets(const domain::Part& part, const SetupFrame& frame,
                                                        const domain::Model* model) {
    std::vector<ContourTarget> out;
    if (!needsContourRouting(part)) return out;
    const domain::PartShape& shape = *part.shape;
    const domain::Model empty;
    if (!model) {
        for (const auto& band : shape.outerEdges)
            if (band)
                return makeError(ErrorCode::InvalidArgument,
                                 "Part '" + part.name + "' has edge-banded outline segments; its raw outline needs the "
                                 "model's edge bands. Pass the model (CamOptions::model / SimulationOptions::model).",
                                 part.id.str());
        model = &empty;
    }
    auto raw = domain::cutContour(part, *model);
    if (!raw)
        return makeError(raw.error().code, "The raw outline of '" + part.name + "' cannot be computed: " +
                                               raw.error().message, part.id.str());
    if (auto v = geometry::validateContour(raw.value()); !v)
        return makeError(ErrorCode::InvalidArgument,
                         "The raw outline of '" + part.name + "' is invalid: " + v.error().message, part.id.str());
    for (std::size_t k = 0; k < shape.cutouts.size(); ++k) {
        if (auto v = geometry::validateContour(shape.cutouts[k]); !v)
            return makeError(ErrorCode::InvalidArgument, "Cut-out " + std::to_string(k) + " of '" + part.name +
                                                             "' is invalid: " + v.error().message, part.id.str());
        ContourTarget t;
        t.id = domain::OperationId("contour.cutout." + std::to_string(k));
        t.cutoutIndex = k;
        t.contour = contourToMachineXY(frame, shape.cutouts[k]);
        out.push_back(std::move(t));
    }
    // A pre-milling allowance above the band thickness puts the raw outline outside the finished
    // part (ADR-0004); without blank allowance the stock is then too small to route it from.
    bool overhangs = false;
    for (std::size_t i = 0; i < shape.outer.size(); ++i)
        overhangs = overhangs || domain::contourBlankInset(part, i, *model) < 0;
    if (overhangs) {
        const geometry::Rect2 b = geometry::bounds(raw.value());
        const double over = std::max({-b.min.x, -b.min.y, b.max.x - part.length, b.max.y - part.width});
        if (over > frame.blankAllowance + core::kLengthEps)
            return makeError(ErrorCode::ConstraintViolation,
                             "The raw outline of '" + part.name + "' reaches " + core::formatLength(over, 3) +
                                 " mm beyond the finished size (pre-milling allowance larger than the band thickness), "
                                 "but the clamped blank has only " + core::formatLength(frame.blankAllowance, 3) +
                                 " mm allowance per side; use a larger blank allowance.",
                             part.id.str());
    }
    ContourTarget o;
    o.id = domain::OperationId("contour.outline");
    o.outer = true;
    o.contour = contourToMachineXY(frame, raw.value());
    out.push_back(std::move(o));
    for (const auto& t : out)
        for (const auto& op : part.operations)
            if (op.id == t.id)
                return makeError(ErrorCode::AlreadyExists,
                                 "Operation id '" + op.id.str() + "' of '" + part.name +
                                     "' is reserved for contour routing; rename the operation.",
                                 part.id.str());
    return out;
}

} // namespace fos::cam
