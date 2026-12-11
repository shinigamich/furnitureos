// SPDX-License-Identifier: AGPL-3.0-only
// Project overview drawing: views of all runs, automatic sheet arrangement.
#include "fos/drawings/overview.hpp"
#include "overview_internal.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>

namespace fos::drawings {

namespace {

struct Piece {
    enum class Kind { Elevation, Plan, Iso } kind = Kind::Elevation;
    std::string id;
    const Run* run = nullptr; ///< Ortho pieces; Iso: the run when it shows exactly one.
    View view;                ///< Ortho pieces.
    PictorialView pictorial;  ///< Iso piece.
    geometry::Aabb isoBox;
};

struct Rendered {
    std::vector<Primitive> primitives; ///< Origin (0, 0).
    Rect2 box;
    ViewAnnotations annotations;
    std::vector<IsoDimension> isoDimensions;
};

Rendered renderPiece(const Piece& piece, double scale, const OverviewOptions& options) {
    Rendered r;
    const ViewPlacement at{{0, 0}, scale};
    if (piece.kind == Piece::Kind::Iso) {
        r.primitives = renderPictorialView(piece.pictorial, at, {});
        if (options.dimensions) {
            r.isoDimensions = isoOverallDimensions(piece.isoBox, options.isoDirection, piece.run, scale,
                                                   options.style.dimension, piece.id, options);
            for (const IsoDimension& d : r.isoDimensions)
                renderIsoDimension(d, options.isoDirection, at, scale, options.style.dimension, r.primitives);
        }
        r.box = boundsOf(r.primitives);
        return r;
    }
    if (options.dimensions)
        r.annotations.dimensions = piece.kind == Piece::Kind::Elevation
                                       ? runElevationDimensions(*piece.run, piece.view, scale, options.style.dimension, options)
                                       : runPlanDimensions(*piece.run, piece.view, scale, options.style.dimension, options);
    r.primitives = renderView(piece.view, r.annotations, at, options.style);
    r.box = boundsOf(r.primitives);
    r.box.expand(Rect2{piece.view.bounds.min * scale, piece.view.bounds.max * scale});
    return r;
}

using Rows = std::vector<std::vector<std::size_t>>; ///< Piece indices; rows are stacked top to bottom.

struct Layout {
    std::vector<Vec2> origins; ///< Per piece of the group (group order).
    Rect2 total;
};

/// Rows: top aligned, `gap` apart. The first piece of a row has view origin x = 0 when it is
/// orthographic (so plan and elevation of a run share their u axis), the others follow to its right.
Layout layoutRows(const std::vector<Piece>& pieces, const std::vector<Rendered>& rendered, const Rows& rows,
                  const std::vector<std::size_t>& order, double gap) {
    Layout layout;
    layout.origins.assign(order.size(), {});
    const auto slot = [&](std::size_t pieceIndex) {
        return static_cast<std::size_t>(std::find(order.begin(), order.end(), pieceIndex) - order.begin());
    };
    double rowTop = 0;
    for (const auto& row : rows) {
        double rowHeight = 0, right = 0;
        bool first = true;
        for (std::size_t pi : row) {
            const Rect2& box = rendered[pi].box;
            Vec2 o{};
            if (first) o.x = pieces[pi].kind == Piece::Kind::Iso ? -box.min.x : 0.0;
            else o.x = right + gap - box.min.x;
            o.y = rowTop - box.max.y;
            layout.origins[slot(pi)] = o;
            layout.total.expand(box.translated(o));
            right = box.max.x + o.x;
            rowHeight = std::max(rowHeight, box.height());
            first = false;
        }
        rowTop -= rowHeight + gap;
    }
    return layout;
}

struct SheetPlan {
    Rows rows;
    std::vector<std::size_t> order; ///< Pieces of the sheet in row order.
};

struct Placed {
    Sheet sheet;
    Scale scale;
    std::vector<Vec2> origins;
    std::vector<Rendered> rendered;
};

core::Error fitError(const Scale& scale, const Sheet& sheet, const Rect2& total, bool explicitScale,
                     const std::string& what) {
    const std::string paper = core::formatLength(sheet.width) + " x " + core::formatLength(sheet.height);
    return core::makeError(
        core::ErrorCode::ConstraintViolation,
        (explicitScale ? "At scale " + scale.text() + " " : "Even at the smallest standard scale " + scale.text() + " ") +
            what + " with dimensions need " + core::formatLength(total.width()) + " x " + core::formatLength(total.height()) +
            " mm, but the drawing area of the " + paper + " mm sheet is only " + core::formatLength(sheet.drawingArea.width()) +
            " x " + core::formatLength(sheet.drawingArea.height()) + " mm. Choose a smaller scale, a larger sheet or fit-to-page.",
        "overview");
}

/// Paper mm kept free between the views and the frame / title block strip when possible.
constexpr double kFrameClearance = 2.0;

/// Largest candidate scale at which the sheet plan fits with kFrameClearance on every side of
/// the drawing area; when no candidate does, the largest at which it fits at all (centred, it may
/// then touch the frame); the error of the last candidate otherwise.
core::Result<Placed> placeSheet(const std::vector<Piece>& pieces, const SheetPlan& plan, const SheetOptions& so,
                                const std::vector<Scale>& candidates, bool explicitScale, const std::string& sheetId,
                                const OverviewOptions& options) {
    std::optional<core::Error> last;
    for (const double clearance : {kFrameClearance, 0.0}) {
        for (const Scale& scale : candidates) {
            auto made = makeSheet(so, scale, sheetId);
            if (!made) return made.error();
            Sheet sheet = std::move(made).value();
            std::vector<Rendered> rendered(pieces.size());
            for (std::size_t pi : plan.order) rendered[pi] = renderPiece(pieces[pi], scale.factor(), options);
            const Layout layout = layoutRows(pieces, rendered, plan.rows, plan.order, options.viewGap);
            const Rect2& area = sheet.drawingArea;
            if (layout.total.width() + 2 * clearance > area.width() + 1e-6 ||
                layout.total.height() + 2 * clearance > area.height() + 1e-6) {
                last = fitError(scale, sheet, layout.total, explicitScale,
                                plan.order.size() == 1 ? "this view" : "these views");
                continue;
            }
            Placed placed;
            const Vec2 shift = area.center() - layout.total.center();
            placed.origins = layout.origins;
            for (Vec2& o : placed.origins) o = o + shift;
            placed.sheet = std::move(sheet);
            placed.scale = scale;
            placed.rendered = std::move(rendered);
            return placed;
        }
    }
    return *last;
}

} // namespace

core::Result<DrawingResult> generateOverviewDrawing(const domain::Model& model, const OverviewOptions& options) {
    if (!options.elevations && !options.plans && !options.isometric)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "The overview drawing has nothing to draw: enable at least one of elevations, plans and the isometric view.");
    for (const std::string& id : options.assemblyIds)
        if (model.findAssembly(domain::AssemblyId(id)) == nullptr)
            return core::makeError(core::ErrorCode::NotFound, "Item '" + id + "' is not in the model (deleted, or its generation failed).", id);
    const std::vector<Run> runs = detectRuns(model, options);
    if (runs.empty())
        return core::makeError(core::ErrorCode::NotFound, "The model has no part with a positive size, so there is nothing to draw.");

    std::vector<Piece> pieces;
    core::Diagnostics diagnostics;
    ViewOptions vo;
    vo.hiddenLines = options.hiddenLines;
    std::vector<std::size_t> elevations, plans;
    for (const Run& run : runs) {
        const domain::Assembly assembly = runAssembly(model, run);
        for (const auto kind : {Piece::Kind::Elevation, Piece::Kind::Plan}) {
            if (kind == Piece::Kind::Elevation ? !options.elevations : !options.plans) continue;
            Piece p;
            p.kind = kind;
            p.run = &run;
            p.id = "overview/" + run.id + (kind == Piece::Kind::Elevation ? "/elevation" : "/plan");
            vo.id = p.id;
            p.view = generateAssemblyView(assembly, kind == Piece::Kind::Elevation ? ViewKind::Front : ViewKind::Top, vo);
            diagnostics.insert(diagnostics.end(), p.view.diagnostics.begin(), p.view.diagnostics.end());
            (kind == Piece::Kind::Elevation ? elevations : plans).push_back(pieces.size());
            pieces.push_back(std::move(p));
        }
    }
    std::optional<std::size_t> isoIndex;
    if (options.isometric) {
        Piece p;
        p.kind = Piece::Kind::Iso;
        p.id = "overview/iso";
        domain::Assembly assembly;
        if (runs.size() == 1) {
            assembly = runAssembly(model, runs.front());
            p.run = &runs.front();
        } else {
            std::vector<const domain::Assembly*> all;
            for (const Run& run : runs)
                for (const RunItem& item : run.items)
                    if (const domain::Assembly* a = model.findAssembly(domain::AssemblyId(item.assemblyId))) all.push_back(a);
            assembly = detail::assemblyIn(geometry::Transform::identity(), all, p.id, "Project");
        }
        PictorialViewOptions pvo;
        pvo.kind = PictorialKind::Isometric;
        pvo.direction = options.isoDirection;
        pvo.id = p.id;
        auto pv = generatePictorialView(assembly, pvo);
        if (!pv) return pv.error();
        p.pictorial = std::move(pv).value();
        diagnostics.insert(diagnostics.end(), p.pictorial.diagnostics.begin(), p.pictorial.diagnostics.end());
        for (const domain::Part& part : assembly.parts)
            if (part.length > 0 && part.width > 0 && part.thickness > 0) p.isoBox.expand(part.bounds());
        isoIndex = pieces.size();
        pieces.push_back(std::move(p));
    }
    for (const Piece& p : pieces)
        if (p.kind != Piece::Kind::Iso && p.view.bounds.empty())
            return core::makeError(core::ErrorCode::NotFound, "The view '" + p.id + "' has nothing to draw.", p.id);

    // --- arrangements: everything on one sheet / elevation + plan per run and a sheet for the
    // isometric view / one view per sheet. -------------------------------------------------------
    std::vector<std::vector<SheetPlan>> attempts;
    {
        SheetPlan all;
        for (std::size_t r = 0; r < runs.size(); ++r) {
            for (const auto* list : {&elevations, &plans})
                if (r < list->size()) all.rows.push_back({(*list)[r]});
        }
        if (isoIndex) {
            if (runs.size() == 1 && !all.rows.empty()) all.rows.back().push_back(*isoIndex);
            else all.rows.push_back({*isoIndex});
        }
        // Rows were pushed as elevation row then plan row per run only when both lists have the run.
        for (const auto& row : all.rows) all.order.insert(all.order.end(), row.begin(), row.end());
        attempts.push_back({all});
        if (runs.size() == 1 && isoIndex && !elevations.empty() && !plans.empty()) {
            // Isometric view beside the elevation, plan below it.
            SheetPlan beside;
            beside.rows = {{elevations.front(), *isoIndex}, {plans.front()}};
            for (const auto& row : beside.rows) beside.order.insert(beside.order.end(), row.begin(), row.end());
            attempts.push_back({beside});
        }

        std::vector<SheetPlan> perRun;
        for (std::size_t r = 0; r < runs.size(); ++r) {
            SheetPlan sp;
            for (const auto* list : {&elevations, &plans})
                if (r < list->size()) sp.rows.push_back({(*list)[r]});
            for (const auto& row : sp.rows) sp.order.insert(sp.order.end(), row.begin(), row.end());
            if (!sp.order.empty()) perRun.push_back(std::move(sp));
        }
        if (isoIndex) perRun.push_back({{{*isoIndex}}, {*isoIndex}});
        attempts.push_back(perRun);

        std::vector<SheetPlan> single;
        for (std::size_t i = 0; i < pieces.size(); ++i) single.push_back({{{i}}, {i}});
        attempts.push_back(single);
    }

    SheetOptions so = options.sheet;
    if (so.title.title.empty()) so.title.title = "Project overview";
    const bool explicitScale = so.scale.mode == ScaleRequest::Mode::Explicit;
    std::vector<Scale> candidates;
    if (explicitScale) {
        if (!(so.scale.scale.numerator > 0 && so.scale.scale.denominator > 0))
            return core::makeError(core::ErrorCode::InvalidArgument, "Drawing scale " + so.scale.scale.text() +
                                                                         " is not valid; both numbers must be positive.");
        candidates.push_back(so.scale.scale);
    } else {
        candidates = standardScales();
    }

    std::optional<std::vector<Placed>> best;
    const std::vector<SheetPlan>* bestPlan = nullptr;
    double bestMinScale = -1;
    std::optional<core::Error> failure;
    for (const auto& attempt : attempts) {
        std::vector<Placed> placedSheets;
        bool ok = true;
        double minScale = 1e300;
        for (std::size_t s = 0; s < attempt.size(); ++s) {
            auto placed = placeSheet(pieces, attempt[s], so, candidates, explicitScale, "overview/sheet." + std::to_string(s + 1), options);
            if (!placed) {
                failure = placed.error();
                ok = false;
                break;
            }
            minScale = std::min(minScale, placed.value().scale.factor());
            placedSheets.push_back(std::move(placed).value());
        }
        if (!ok) continue;
        // Largest minimum scale wins, ties the arrangement with fewer sheets (attempts are ordered so).
        if (minScale > bestMinScale + 1e-12) {
            bestMinScale = minScale;
            best = std::move(placedSheets);
            bestPlan = &attempt;
        }
    }
    if (!best) return *failure;

    DrawingResult result;
    const int first = so.title.sheetNumber;
    const int count = std::max(so.title.sheetCount, first + static_cast<int>(best->size()) - 1);
    for (std::size_t s = 0; s < best->size(); ++s) {
        Placed& placed = (*best)[s];
        const SheetPlan& plan = (*bestPlan)[s];
        // Title block numbers: rebuild the sheet frame with the final sheet number.
        SheetOptions numbered = so;
        numbered.title.sheetNumber = first + static_cast<int>(s);
        numbered.title.sheetCount = count;
        auto remade = makeSheet(numbered, placed.scale, placed.sheet.id);
        if (!remade) return remade.error();
        Sheet sheet = std::move(remade).value();
        for (std::size_t k = 0; k < plan.order.size(); ++k) {
            const std::size_t pi = plan.order[k];
            const Piece& piece = pieces[pi];
            Rendered& rendered = placed.rendered[pi];
            const Vec2 origin = placed.origins[k];
            for (Primitive& prim : rendered.primitives) {
                translate(prim, origin);
                sheet.primitives.push_back(std::move(prim));
            }
            sheet.views.push_back({piece.id, {origin, placed.scale.factor()}, rendered.box.translated(origin)});
            if (piece.kind == Piece::Kind::Iso) {
                GeneratedPictorial g;
                g.view = piece.pictorial;
                g.dimensions = std::move(rendered.isoDimensions);
                g.annotationScale = 1.0 / placed.scale.factor();
                g.modelSpace = pictorialModelSpacePrimitives(piece.pictorial, {}, g.annotationScale);
                const DimensionStyle scaledStyle = scaled(options.style, g.annotationScale).dimension;
                for (const IsoDimension& d : g.dimensions)
                    renderIsoDimension(d, options.isoDirection, ViewPlacement{{0, 0}, 1.0}, placed.scale.factor(), scaledStyle,
                                       g.modelSpace);
                g.sheetIndex = s;
                result.pictorials.push_back(std::move(g));
            } else {
                result.views.push_back({piece.view, std::move(rendered.annotations), s});
            }
        }
        result.sheets.push_back(std::move(sheet));
    }
    result.diagnostics = std::move(diagnostics);
    return result;
}

} // namespace fos::drawings
