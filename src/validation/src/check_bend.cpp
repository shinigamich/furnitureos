// SPDX-License-Identifier: AGPL-3.0-only
/// Bent parts (ADR-0009), part of check 1.
#include "detail.hpp"

namespace fos::validation::detail {

namespace {
/// GENERIC heuristic, not material data: bending board to an inner radius below this multiple of
/// its thickness usually needs a special bendable board or close kerfing.
constexpr double kGenericMinBendRadiusFactor = 8.0;
} // namespace

void checkPartBend(Context& c, const domain::Assembly& a, const domain::Part& p) {
    if (!p.bend) return;
    const std::string pid = p.id.str(), aid = a.id.str();
    if (p.shape) {
        c.add(core::Severity::Error, "validation.bend.with_shape",
              label(p) + " is bent and has a contour; bent panels with a contour are not supported in this version "
                         "(the part is treated as flat).",
              pid, aid, pid);
        return;
    }
    if (auto r = domain::checkBend(*p.bend, p.length, p.thickness); !r) {
        c.add(core::Severity::Error, "validation.bend.invalid",
              label(p) + " has an invalid bend (the part is treated as flat): " + r.error().message, pid, aid, pid);
        return;
    }
    const double inner = domain::bendInnerRadius(*p.bend, p.thickness);
    const double limit = kGenericMinBendRadiusFactor * p.thickness;
    if (inner < limit - core::kLengthEps)
        c.add(core::Severity::Warning, "validation.bend.tight_radius",
              label(p) + " is bent to an inner radius of " + num(inner) + " mm, less than " +
                  num(kGenericMinBendRadiusFactor) + " x its thickness of " + num(p.thickness) +
                  " mm (" + num(limit) +
                  " mm). Generic heuristic, not material data: check the minimum radius with the board supplier "
                  "(bendable board or close kerfing).",
              pid, aid, pid);
}

} // namespace fos::validation::detail
