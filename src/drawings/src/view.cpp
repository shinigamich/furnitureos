// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/drawings/view.hpp"

#include "fos/drawings/hlr.hpp"

#include "view_bend.hpp"
#include "view_profile.hpp"
#include "view_shape.hpp"

#include <cmath>

namespace fos::drawings {

ViewBasis viewBasis(ViewKind k) noexcept {
    switch (k) {
    case ViewKind::Front: return {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    case ViewKind::Back: return {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}};
    case ViewKind::Left: return {{0, -1, 0}, {0, 0, 1}, {-1, 0, 0}};
    case ViewKind::Right: return {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}};
    case ViewKind::Top: return {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    case ViewKind::Bottom: return {{1, 0, 0}, {0, -1, 0}, {0, 0, -1}};
    }
    return {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
}

const char* toString(ViewKind k) noexcept {
    switch (k) {
    case ViewKind::Front: return "front";
    case ViewKind::Back: return "back";
    case ViewKind::Left: return "left";
    case ViewKind::Right: return "right";
    case ViewKind::Top: return "top";
    case ViewKind::Bottom: return "bottom";
    }
    return "?";
}

bool isAxisAligned(const geometry::Transform& placement) noexcept {
    const auto axisOk = [](Vec3 a) {
        const double c[3] = {std::fabs(a.x), std::fabs(a.y), std::fabs(a.z)};
        int ones = 0, zeros = 0;
        for (const double v : c) {
            if (std::fabs(v - 1.0) <= 1e-9) ++ones;
            if (v <= 1e-9) ++zeros;
        }
        return ones == 1 && zeros == 2;
    };
    return axisOk(placement.xAxis) && axisOk(placement.yAxis) && axisOk(placement.zAxis);
}

View generateAssemblyView(const domain::Assembly& assembly, ViewKind kind, const ViewOptions& options) {
    View view;
    view.kind = kind;
    view.subject = ViewSubject::Assembly;
    view.basis = viewBasis(kind);
    view.sectionPosition = options.sectionPosition;
    view.id = !options.id.empty()
                  ? options.id
                  : assembly.id.str() + (options.sectionPosition ? "/section." : "/view.") + toString(kind);

    const ViewBasis& b = view.basis;
    // toViewer is +/- one assembly axis, so the plane "axis = position" has this depth:
    const double axisSign = b.toViewer.x + b.toViewer.y + b.toViewer.z;
    const bool section = options.sectionPosition.has_value();
    const double planeDepth = section ? *options.sectionPosition * axisSign : 0.0;

    std::vector<HlrBox> boxes;
    std::vector<HlrLooseEdge> loose;
    std::vector<HlrEdge> shapeEdges;
    std::vector<HlrArc> shapeArcs;
    std::vector<detail::FaceOnShape> faceOnShapes;
    std::size_t cutIndex = 0;

    for (const domain::Part& part : assembly.parts) {
        const std::string& pid = part.id.str();
        if (!(part.length > 0 && part.width > 0 && part.thickness > 0)) {
            view.diagnostics.push_back(
                {core::Severity::Warning, "drawings.view.degenerate_part",
                 "Part '" + part.name + "' has a non-positive size (" + core::formatLength(part.length) + " x " +
                     core::formatLength(part.width) + " x " + core::formatLength(part.thickness) +
                     " mm) and was left out of the view.",
                 pid});
            continue;
        }
        if (domain::isBent(part)) {
            // Bent parts (ADR-0009): tessellated outline, hideable lines, no occluder.
            PartFootprint fp;
            detail::appendBentPartLines(part, b, shapeEdges, fp);
            if (section && fp.depthFar >= planeDepth - core::kLengthEps) continue; // entirely on the viewer's side
            view.footprints.push_back(fp);
            view.bounds.expand(fp.rect);
            view.diagnostics.push_back(
                {core::Severity::Warning, "drawings.hlr.bent_approximate",
                 "Part '" + part.name + "' is bent (" + domain::describeBend(*part.bend, part.length, part.thickness) +
                     "); its outline is drawn from a tessellated body (chord tolerance " +
                     core::formatLength(detail::kBentViewChordTolerance) +
                     " mm) and hidden-line removal is approximate: other panels hide its lines, but it hides "
                     "nothing, not even its own far edges" +
                     (section ? ", and the section plane does not cut it." : "."),
                 pid});
            continue;
        }
        if (!isAxisAligned(part.placement)) {
            const geometry::Aabb lb = part.localBounds();
            Vec2 p2[8];
            double dp[8];
            PartFootprint fp;
            fp.partId = pid;
            fp.role = part.role;
            fp.aspect = PanelAspect::Oblique;
            fp.depthNear = -std::numeric_limits<double>::infinity();
            fp.depthFar = std::numeric_limits<double>::infinity();
            for (int i = 0; i < 8; ++i) {
                const Vec3 p = part.placement.applyPoint(
                    {(i & 1) ? lb.max.x : lb.min.x, (i & 2) ? lb.max.y : lb.min.y, (i & 4) ? lb.max.z : lb.min.z});
                p2[i] = projectPoint(b, p);
                dp[i] = depthOf(b, p);
                fp.rect.expand(p2[i]);
                fp.depthNear = std::max(fp.depthNear, dp[i]);
                fp.depthFar = std::min(fp.depthFar, dp[i]);
            }
            for (int i = 0; i < 8; ++i)
                for (const int bit : {1, 2, 4})
                    if (!(i & bit)) loose.push_back({p2[i], p2[i | bit], std::max(dp[i], dp[i | bit]), pid});
            view.footprints.push_back(fp);
            view.bounds.expand(fp.rect);
            view.diagnostics.push_back(
                {core::Severity::Warning, "drawings.hlr.not_axis_aligned",
                 "Part '" + part.name + "' is rotated off the assembly axes; hidden-line removal" +
                     (section ? " and section cutting are" : " is") +
                     " only implemented for axis-aligned panels, so all of its edges are drawn as visible and it "
                     "does not hide other parts.",
                 pid});
            continue;
        }

        const geometry::Aabb box = part.bounds();
        const Vec2 q0 = projectPoint(b, box.min), q1 = projectPoint(b, box.max);
        const double d0 = depthOf(b, box.min), d1 = depthOf(b, box.max);
        PartFootprint fp;
        fp.partId = pid;
        fp.role = part.role;
        fp.rect = Rect2::fromCorners(q0, q1);
        fp.depthNear = std::max(d0, d1);
        fp.depthFar = std::min(d0, d1);
        const Vec3 t = part.placement.zAxis;
        if (std::fabs(dot(t, b.right)) > 0.5)
            fp.aspect = PanelAspect::EdgeOnVertical;
        else if (std::fabs(dot(t, b.up)) > 0.5)
            fp.aspect = PanelAspect::EdgeOnHorizontal;
        else
            fp.aspect = PanelAspect::FaceOn;

        const bool contoured = detail::isContoured(part);
        if (section) {
            if (fp.depthFar >= planeDepth - core::kLengthEps) continue; // entirely on the viewer's side
            if (fp.depthNear > planeDepth + core::kLengthEps) {
                fp.depthNear = planeDepth;
                fp.cut = true;
                view.cuts.push_back({fp.rect, (cutIndex++ % 2 == 0) ? 45.0 : 135.0, pid});
                if (contoured)
                    view.diagnostics.push_back(
                        {core::Severity::Warning, "drawings.section.shape_approximated",
                         "Part '" + part.name +
                             "' has a contoured outline; the section plane cuts it as its bounding box, so its "
                             "hatched cross-section is the rectangle " +
                             core::formatLength(fp.rect.width()) + " x " + core::formatLength(fp.rect.height()) +
                             " mm (approximation).",
                         pid});
            }
        }
        if (contoured && fp.aspect == PanelAspect::FaceOn) {
            // Exact outline, bounding box as occluder (see generateAssemblyView docs).
            detail::FaceOnShape shape = detail::makeFaceOnShape(part, b, fp.depthNear, boxes.size());
            detail::appendHlrGeometry(shape, shapeEdges, shapeArcs);
            faceOnShapes.push_back(std::move(shape));
            HlrBox occluder{fp.rect, fp.depthNear, fp.depthFar, pid};
            occluder.drawEdges = false;
            boxes.push_back(std::move(occluder));
            view.footprints.push_back(fp);
            view.bounds.expand(fp.rect);
            continue;
        }
        boxes.push_back({fp.rect, fp.depthNear, fp.depthFar, pid});
        view.footprints.push_back(fp);
        view.bounds.expand(fp.rect);
    }

    for (const domain::ProfilePart& prof : assembly.profiles) {
        // Profile parts (ADR-0010): section outline on both cut surfaces and lengthwise lines,
        // hideable lines, no occluder.
        const std::string& pid = prof.id.str();
        if (auto ok = domain::validateProfilePart(prof); !ok) {
            view.diagnostics.push_back({core::Severity::Warning, "drawings.view.degenerate_part",
                                        "Profile '" + prof.name + "' is invalid and was left out of the view: " +
                                            ok.error().message,
                                        pid});
            continue;
        }
        PartFootprint fp;
        detail::appendProfileLines(prof, prof.placement, b, shapeEdges, fp);
        if (section && fp.depthFar >= planeDepth - core::kLengthEps) continue; // entirely on the viewer's side
        view.footprints.push_back(fp);
        view.bounds.expand(fp.rect);
        view.diagnostics.push_back(
            {core::Severity::Info, "drawings.profile.approximate",
             "Profile '" + prof.name + "' is drawn from its section outline (arcs as chords within " +
                 core::formatLength(detail::kProfileViewChordTolerance) +
                 " mm); hidden-line removal is approximate: panels hide its lines, but it hides nothing, not even "
                 "its own far edges" +
                 (section ? ", and the section plane does not cut it." : "."),
             pid});
    }

    if (faceOnShapes.empty()) {
        view.segments = shapeEdges.empty() ? removeHiddenLines(boxes, loose, options.hiddenLines)
                                           : removeHiddenLines(boxes, shapeEdges, loose, options.hiddenLines);
        return view;
    }
    view.segments = removeHiddenLines(boxes, shapeEdges, loose, options.hiddenLines);
    view.arcs = removeHiddenArcs(boxes, shapeArcs, options.hiddenLines);
    const core::Diagnostics approx =
        detail::shapeApproximationDiagnostics(view.id, assembly, boxes, faceOnShapes, shapeEdges, shapeArcs);
    view.diagnostics.insert(view.diagnostics.end(), approx.begin(), approx.end());
    return view;
}

} // namespace fos::drawings
