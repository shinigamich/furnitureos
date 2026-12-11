// SPDX-License-Identifier: AGPL-3.0-only
/// Profile parts (ADR-0010), run with check 4 (assembly interference): invalid profiles and
/// box interference of profiles with panels and with other profiles in the project frame.
#include "detail.hpp"

#include "fos/domain/profile.hpp"
#include "fos/validation/obb.hpp"

#include <algorithm>

namespace fos::validation::detail {
namespace {

std::string profileLabel(const domain::ProfilePart& p) {
    return p.name.empty() ? "profile '" + p.id.str() + "'" : "profile '" + p.name + "'";
}

struct Box {
    const domain::Assembly* assembly;
    std::string id;
    std::string text;
    Obb obb;
    geometry::Aabb aabb;
    bool profile;
};

bool overlapsAabb(const geometry::Aabb& a, const geometry::Aabb& b, double tol) {
    return a.min.x < b.max.x - tol && b.min.x < a.max.x - tol && a.min.y < b.max.y - tol && b.min.y < a.max.y - tol &&
           a.min.z < b.max.z - tol && b.min.z < a.max.z - tol;
}

} // namespace

void checkProfileInterference(Context& c) {
    const double tol = std::max(c.options.interferenceTolerance, core::kLengthEps);
    std::vector<Box> profiles, panels;
    for (const auto& a : c.model.assemblies) {
        if (a.profiles.empty() && profiles.empty() && a.parts.empty()) continue;
        const bool placed = validPlacement(a.placement);
        for (const auto& pr : a.profiles) {
            if (auto ok = domain::validateProfilePart(pr); !ok) {
                c.add(core::Severity::Error, "validation.profile.invalid",
                      profileLabel(pr) + " of " + label(a) + " is invalid: " + ok.error().message, pr.id.str(),
                      a.id.str(), pr.id.str());
                continue;
            }
            if (!placed || !validPlacement(pr.placement)) continue;
            const geometry::Transform t = a.placement * pr.placement;
            profiles.push_back({&a, pr.id.str(), profileLabel(pr), makeObb(pr.localBounds(), t),
                                pr.localBounds().transformed(t), true});
        }
        if (!placed) continue;
        for (const auto& p : a.parts) {
            if (!validSize(p) || !validPlacement(p.placement)) continue;
            const geometry::Transform t = a.placement * p.placement;
            panels.push_back({&a, p.id.str(), label(p), makeObb(p.localBounds(), t), p.localBounds().transformed(t), false});
        }
    }
    if (profiles.empty()) return;
    auto test = [&](const Box& x, const Box& y) {
        if (!overlapsAabb(x.aabb, y.aabb, tol)) return;
        const ObbOverlap r = intersectObb(x.obb, y.obb, tol);
        if (!r.intersects) return;
        c.add(core::Severity::Warning, "validation.profile.interference",
              x.text + " of " + label(*x.assembly) + " overlaps " + y.text + " of " + label(*y.assembly) + " by " +
                  num(r.depth) + " mm along " + axisName(r.axis) +
                  " (project frame; checked with bounding boxes: the section shape and mitred ends are not "
                  "considered, so the real parts may be clear).",
              x.id, x.assembly->id.str(), x.id, {y.id, y.assembly->id.str()});
    };
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        for (std::size_t j = i + 1; j < profiles.size(); ++j) test(profiles[i], profiles[j]);
        for (const Box& p : panels) test(profiles[i], p);
    }
}

} // namespace fos::validation::detail
