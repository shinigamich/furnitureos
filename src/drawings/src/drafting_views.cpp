// SPDX-License-Identifier: AGPL-3.0-only
// Placed model views of drafting sheets, anchors, and the sheet assembly (renderDraftSheet).
#include "drafting_internal.hpp"

#include "fos/drawings/dxf.hpp"
#include "fos/drawings/overview.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace fos::drawings {

Vec2 RenderedSheetView::project(Vec3 p) const noexcept {
    return isPictorial(kind) ? isoProject(direction, p) : projectPoint(basis, p);
}

const RenderedSheetView* DraftSheetRender::findView(std::string_view viewId) const noexcept {
    for (const RenderedSheetView& v : views)
        if (v.id == viewId) return &v;
    return nullptr;
}

const DraftEntityState* DraftSheetRender::findEntity(std::string_view entityId) const noexcept {
    for (const DraftEntityState& e : entities)
        if (e.id == entityId) return &e;
    return nullptr;
}

namespace detail {

double angleDegOf(Vec2 d) noexcept { return core::radToDeg(std::atan2(d.y, d.x)); }
Vec2 unitAt(double deg) noexcept { return {std::cos(core::degToRad(deg)), std::sin(core::degToRad(deg))}; }

namespace {

/// The assembly drawn by a placed view: one assembly in its own frame, or several (all) in the
/// model frame (part placements composed with the assembly placement; ids unchanged).
std::optional<domain::Assembly> subjectAssembly(const SheetView& spec, const domain::Model& model, std::string& problem) {
    if (spec.assemblyIds.size() == 1) {
        const domain::Assembly* a = model.findAssembly(domain::AssemblyId(spec.assemblyIds.front()));
        if (a == nullptr) {
            problem = "item '" + spec.assemblyIds.front() + "' is not in the model (deleted, or its generation failed)";
            return std::nullopt;
        }
        return *a;
    }
    domain::Assembly out;
    out.id = domain::AssemblyId(spec.id);
    out.name = spec.assemblyIds.empty() ? "Project" : "Group";
    std::set<std::string> wanted(spec.assemblyIds.begin(), spec.assemblyIds.end());
    std::set<std::string> found;
    for (const domain::Assembly& a : model.assemblies) {
        if (!wanted.empty() && !wanted.contains(a.id.str())) continue;
        found.insert(a.id.str());
        for (const domain::Part& p : a.parts) {
            domain::Part copy = p;
            copy.placement = a.placement * p.placement;
            out.parts.push_back(std::move(copy));
        }
        for (const domain::ProfilePart& p : a.profiles) { // ADR-0010
            domain::ProfilePart copy = p;
            copy.placement = a.placement * p.placement;
            out.profiles.push_back(std::move(copy));
        }
    }
    for (const std::string& id : wanted)
        if (!found.contains(id)) {
            problem = "item '" + id + "' is not in the model (deleted, or its generation failed)";
            return std::nullopt;
        }
    if (out.parts.empty() && out.profiles.empty()) {
        problem = "the model has no parts to draw";
        return std::nullopt;
    }
    return out;
}

const domain::Part* findModelPart(const domain::Model& model, const std::string& partId) {
    for (const domain::Assembly& a : model.assemblies)
        if (const domain::Part* p = a.findPart(domain::PartId(partId))) return p;
    return nullptr;
}

void collectOrtho(const View& view, const ViewPlacement& pl, GeneratedSheetView& g) {
    for (const ViewSegment& s : view.segments)
        g.segments.push_back({pl.toPaper(s.a), pl.toPaper(s.b), view.id, s.sourceId, {}, {}, {}});
    for (const ViewCircle& c : view.circles)
        g.circles.push_back({pl.toPaper(c.center), c.radius * pl.scale, true, 0, 360, view.id, c.sourceId, {}, {}});
    for (const ViewArc& a : view.arcs)
        g.circles.push_back(
            {pl.toPaper(a.center), a.radius * pl.scale, false, a.startDeg, a.endDeg, view.id, a.sourceId, {}, {}});
}

/// Marks a generated view as drawn: paper bounds and the caption under it.
GeneratedSheetView finishView(const SheetView& spec, const DraftRenderOptions& options, GeneratedSheetView& g) {
    RenderedSheetView& rv = g.view;
    rv.ok = true;
    rv.paperBounds = boundsOf(g.primitives);
    if (!spec.label.empty() && !rv.paperBounds.empty()) {
        Text t;
        t.position = {rv.paperBounds.center().x, rv.paperBounds.min.y - 3.0 - options.viewLabelHeight};
        t.height = options.viewLabelHeight;
        t.hAlign = HAlign::Center;
        t.text = spec.label;
        t.elementId = spec.id + "/label";
        rv.paperBounds.expand(textBox(t));
        g.primitives.emplace_back(std::move(t));
    }
    return std::move(g);
}

} // namespace

GeneratedSheetView generateSheetView(const SheetView& spec, const domain::Model& model,
                                     const DraftRenderOptions& options) {
    GeneratedSheetView g;
    RenderedSheetView& rv = g.view;
    rv.id = spec.id;
    rv.kind = spec.kind;
    rv.direction = spec.direction;
    rv.placement = ViewPlacement{spec.origin, spec.scale.factor()};
    auto fail = [&](const std::string& why) {
        rv.ok = false;
        rv.problem = why;
        g.diagnostics.push_back({core::Severity::Error, "drawings.drafting.view_failed",
                                 "View '" + spec.id + "' (" + toString(spec.kind) + ") cannot be drawn: " + why + ".",
                                 spec.id});
        return g;
    };
    if (spec.kind == SheetViewKind::Part) {
        const domain::Part* part = findModelPart(model, spec.partId);
        if (part == nullptr)
            return fail("part '" + spec.partId + "' is not in the model (deleted, or its generation failed)");
        PartViewOptions po;
        po.face = spec.face;
        po.quantity = spec.quantity;
        po.labels = options.partLabels;
        View view = generatePartView(*part, po);
        view.id = spec.id;
        if (view.segments.empty() && view.arcs.empty() && view.circles.empty())
            return fail(view.diagnostics.empty() ? "the part has no drawable outline" : view.diagnostics.front().message);
        rv.basis = view.basis;
        const ViewAnnotations ann =
            annotatePartView(model, *part, view, rv.placement.scale, options.style.dimension, po);
        g.primitives = renderView(view, ann, rv.placement, options.style);
        collectOrtho(view, rv.placement, g);
        rv.parts.emplace(part->id.str(), DraftPartFrame{{part->length, part->width, part->thickness},
                                                        geometry::Transform::identity()});
        for (const core::Diagnostic& d : view.diagnostics) g.diagnostics.push_back(d);
        return finishView(spec, options, g);
    }
    std::string problem;
    const auto assembly = subjectAssembly(spec, model, problem);
    if (!assembly) return fail(problem);

    if (isPictorial(spec.kind)) {
        PictorialViewOptions vo;
        vo.kind = spec.kind == SheetViewKind::Exploded ? PictorialKind::Exploded : PictorialKind::Isometric;
        vo.direction = spec.direction;
        vo.explodeFactor = spec.explodeFactor;
        vo.id = spec.id;
        bool balloons = spec.balloons;
        if (spec.assemblyIds.size() == 1) {
            vo.firstPartNumber = firstPartListNumber(model, assembly->id);
        } else if (!spec.assemblyIds.empty() && balloons) {
            balloons = false; // numbers of a partial group would not match the part list
            g.diagnostics.push_back({core::Severity::Info, "drawings.drafting.balloons_group",
                                     "View '" + spec.id +
                                         "': part balloons are only drawn for one item or the whole project, "
                                         "because a group's numbers would not match the part list.",
                                     spec.id});
        }
        auto pv = generatePictorialView(*assembly, vo);
        if (!pv) return fail(pv.error().message);
        for (const core::Diagnostic& d : pv.value().diagnostics) g.diagnostics.push_back(d);
        PictorialRenderOptions ro;
        ro.balloons = balloons;
        g.primitives = renderPictorialView(pv.value(), rv.placement, ro);
        if (spec.autoDimensions && spec.kind == SheetViewKind::Isometric) {
            geometry::Aabb box;
            for (const domain::Part& part : assembly->parts)
                if (part.length > 0 && part.width > 0 && part.thickness > 0) box.expand(part.bounds());
            for (const IsoDimension& d : isoOverallDimensions(box, spec.direction, nullptr, rv.placement.scale,
                                                              options.style.dimension, spec.id))
                renderIsoDimension(d, spec.direction, rv.placement, rv.placement.scale, options.style.dimension,
                                   g.primitives);
        }
        for (const ViewSegment& s : pv.value().segments)
            g.segments.push_back({rv.placement.toPaper(s.a), rv.placement.toPaper(s.b), spec.id, s.sourceId, {}, {}, {}});
        for (const PictorialPart& pp : pv.value().parts)
            if (const domain::Part* part = assembly->findPart(pp.partId))
                rv.parts.emplace(part->id.str(),
                                 DraftPartFrame{{part->length, part->width, part->thickness},
                                                geometry::Transform::translation(pp.offset) * part->placement});
    } else {
        ViewOptions vo;
        vo.hiddenLines = spec.hiddenLines;
        vo.sectionPosition = spec.sectionPosition;
        vo.id = spec.id;
        std::optional<Run> run;
        std::optional<domain::Assembly> runFrame;
        if (isProjectView(spec.kind)) {
            OverviewOptions oo;
            oo.assemblyIds = spec.assemblyIds;
            std::vector<Run> runs = detectRuns(model, oo);
            if (runs.empty()) return fail("the selected items have no part with a positive size");
            const auto index = static_cast<std::size_t>(spec.runIndex);
            if (index >= runs.size())
                return fail("it shows straight run " + std::to_string(index + 1) + ", but the selected items form only " +
                            std::to_string(runs.size()) + " run(s)");
            if (runs.size() > 1)
                g.diagnostics.push_back({core::Severity::Info, "drawings.overview.runs",
                                         "View '" + spec.id + "': the selected items form " + std::to_string(runs.size()) +
                                             " straight runs (items with the same rotation and back line); the view shows run " +
                                             std::to_string(index + 1) + ", which holds " +
                                             std::to_string(runs[index].items.size()) +
                                             " item(s). Choose the run in the view properties, or place one view per run.",
                                         spec.id});
            run = std::move(runs[index]);
            runFrame = runAssembly(model, *run);
        }
        const domain::Assembly& shown = runFrame ? *runFrame : *assembly;
        View view = generateAssemblyView(shown, orthoKind(spec.kind), vo);
        if (view.segments.empty() && view.arcs.empty() && view.circles.empty())
            return fail("nothing of the model is visible in this view (empty model or section plane outside it)");
        rv.basis = view.basis;
        ViewAnnotations ann;
        if (spec.autoDimensions) {
            if (run && spec.kind == SheetViewKind::ProjectElevation)
                ann.dimensions = runElevationDimensions(*run, view, rv.placement.scale, options.style.dimension);
            else if (run)
                ann.dimensions = runPlanDimensions(*run, view, rv.placement.scale, options.style.dimension);
            else
                ann.dimensions = autoDimensionView(view, rv.placement.scale, options.style.dimension);
        }
        g.primitives = renderView(view, ann, rv.placement, options.style);
        collectOrtho(view, rv.placement, g);
        for (const domain::Part& part : shown.parts)
            rv.parts.emplace(part.id.str(),
                             DraftPartFrame{{part.length, part.width, part.thickness}, part.placement});
        for (const core::Diagnostic& d : view.diagnostics) g.diagnostics.push_back(d);
    }
    return finishView(spec, options, g);
}

} // namespace detail

std::optional<DraftAnchor> anchorAt(const RenderedSheetView& view, const std::string& partId, Vec2 paper) {
    if (!view.ok) return std::nullopt;
    const auto it = view.parts.find(partId);
    if (it == view.parts.end()) return std::nullopt;
    const DraftPartFrame& pf = it->second;
    const geometry::Transform& t = pf.toViewFrame;
    // q = o + A f with A = [project(xAxis L) project(yAxis W) project(zAxis T)] (2 x 3).
    const Vec2 q = view.placement.toView(paper);
    const Vec2 o = view.project(t.origin);
    const Vec2 a[3] = {view.project(t.xAxis * pf.size.x), view.project(t.yAxis * pf.size.y),
                       view.project(t.zAxis * pf.size.z)};
    // Minimum-norm deviation from the box centre c: f = c + A^T (A A^T)^-1 (q - o - A c).
    const double c[3] = {0.5, 0.5, 0.5};
    Vec2 ac{o};
    for (int i = 0; i < 3; ++i) ac = ac + a[i] * c[i];
    const Vec2 r = q - ac;
    double m00 = 0, m01 = 0, m11 = 0;
    for (const Vec2& col : a) {
        m00 += col.x * col.x;
        m01 += col.x * col.y;
        m11 += col.y * col.y;
    }
    const double det = m00 * m11 - m01 * m01;
    const double scaleRef = std::max(m00, m11);
    if (!(scaleRef > 0) || std::fabs(det) <= 1e-12 * scaleRef * scaleRef) return std::nullopt;
    const Vec2 lambda{(m11 * r.x - m01 * r.y) / det, (-m01 * r.x + m00 * r.y) / det};
    double f[3];
    for (int i = 0; i < 3; ++i) {
        f[i] = c[i] + dot(a[i], lambda);
        for (double snap : {0.0, 0.5, 1.0})
            if (std::fabs(f[i] - snap) <= 1e-6) f[i] = snap;
    }
    return DraftAnchor{view.id, partId, {f[0], f[1], f[2]}};
}

std::optional<Vec2> resolveAnchor(const DraftAnchor& anchor, const DraftSheetRender& render, std::string* problem) {
    auto why = [&](std::string text) -> std::optional<Vec2> {
        if (problem != nullptr) *problem = std::move(text);
        return std::nullopt;
    };
    const RenderedSheetView* v = render.findView(anchor.viewId);
    if (v == nullptr) return why("view '" + anchor.viewId + "' was removed from the sheet");
    if (!v->ok) return why("view '" + anchor.viewId + "' cannot be drawn (" + v->problem + ")");
    const auto it = v->parts.find(anchor.partId);
    if (it == v->parts.end())
        return why("part '" + anchor.partId + "' is no longer in view '" + anchor.viewId + "'");
    const DraftPartFrame& pf = it->second;
    const Vec3 local{anchor.fraction.x * pf.size.x, anchor.fraction.y * pf.size.y, anchor.fraction.z * pf.size.z};
    return v->placement.toPaper(v->project(pf.toViewFrame.applyPoint(local)));
}

Vec2 resolvedPoint(const DraftPoint& point, const DraftSheetRender& render) noexcept {
    if (point.anchor)
        if (auto p = resolveAnchor(*point.anchor, render)) return *p;
    return point.paper;
}

std::size_t refreshAnchorPositions(DraftSheet& sheet, const DraftSheetRender& render) {
    std::size_t changed = 0;
    for (DraftEntity& e : sheet.entities)
        for (DraftPoint* p : pointsOf(e))
            if (p->anchor)
                if (auto q = resolveAnchor(*p->anchor, render); q && !(*q == p->paper)) {
                    p->paper = *q;
                    ++changed;
                }
    return changed;
}

void translateEntity(DraftEntity& entity, Vec2 delta, const DraftSheetRender& render) {
    for (DraftPoint* p : pointsOf(entity)) {
        p->paper = resolvedPoint(*p, render) + delta;
        p->anchor.reset();
    }
}

namespace {

std::string scaleSummary(const DraftSheet& sheet) {
    std::vector<std::string> texts;
    for (const SheetView& v : sheet.views) {
        std::string t = v.scale.text();
        if (std::find(texts.begin(), texts.end(), t) == texts.end()) texts.push_back(std::move(t));
    }
    if (texts.empty()) return Scale{}.text();
    std::string out;
    for (const std::string& t : texts) out += (out.empty() ? "" : ", ") + t;
    return out;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::string cur;
    for (char ch : text) {
        if (ch == '\n') {
            lines.push_back(cur);
            cur.clear();
        } else if (ch != '\r') {
            cur += ch;
        }
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

/// ESKD material / mass of a sheet whose only placed view is a Part view (empty fields only).
void fillSinglePartFields(const DraftSheet& ds, const domain::Model& model, const DraftRenderOptions& options,
                          EskdTitleData& eskd) {
    if (ds.views.size() != 1 || ds.views.front().kind != SheetViewKind::Part) return;
    const domain::Part* part = detail::findModelPart(model, ds.views.front().partId);
    if (part == nullptr) return;
    if (eskd.material.empty())
        if (const domain::Material* m = model.findMaterial(part->material)) eskd.material = m->name;
    if (eskd.mass.empty() && options.partMassKg)
        if (const auto kg = options.partMassKg(*part); kg && std::isfinite(*kg) && *kg > 0)
            eskd.mass = core::formatLength(*kg, 2);
}

} // namespace

core::Result<DraftSheetRender> renderDraftSheet(const DraftDocument& doc, std::size_t sheetIndex,
                                                const domain::Model& model, const DraftRenderOptions& options) {
    if (sheetIndex >= doc.sheets.size())
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Sheet " + std::to_string(sheetIndex + 1) + " does not exist; the drawing has " +
                                   std::to_string(doc.sheets.size()) + " sheet(s).");
    const DraftSheet& ds = doc.sheets[sheetIndex];
    SheetOptions so;
    so.format = ds.format;
    so.orientation = ds.orientation;
    so.custom = ds.custom;
    so.margins = options.margins;
    so.labels = options.labels;
    so.calibration = options.calibration;
    so.title.project = ds.title.project;
    so.title.title = ds.title.title.empty() ? ds.name : ds.title.title;
    so.title.author = ds.title.drawnBy;
    so.title.date = ds.title.date;
    so.title.sheetNumber = static_cast<int>(sheetIndex) + 1;
    so.title.sheetCount = static_cast<int>(doc.sheets.size());
    so.titleStyle = ds.titleStyle;
    so.eskd = ds.eskd;
    so.eskdLabels = options.eskdLabels;
    if (ds.titleStyle == TitleBlockStyle::Eskd) fillSinglePartFields(ds, model, options, so.eskd);
    const Scale firstScale = ds.views.empty() ? Scale{} : ds.views.front().scale;
    auto sheet = makeSheet(so, firstScale, ds.id);
    if (!sheet) return sheet.error();

    DraftSheetRender out;
    out.sheet = std::move(sheet.value());
    const std::string scaleText = ds.title.scale.empty() ? scaleSummary(ds) : ds.title.scale;
    Rect2 titleBlock;
    for (Primitive& p : out.sheet.primitives) {
        if (auto* t = std::get_if<Text>(&p); t != nullptr && t->elementId == "sheet/title.scale") t->text = scaleText;
        if (elementIdOf(p) == "sheet/titleblock") titleBlock.expand(boundsOf(p));
    }
    const std::vector<std::string> notes = splitLines(ds.title.notes);
    if (!notes.empty() && !titleBlock.empty()) {
        std::vector<std::string> lines;
        if (!options.notesLabel.empty()) lines.push_back(options.notesLabel);
        lines.insert(lines.end(), notes.begin(), notes.end());
        const double h = 3.0, pitch = 4.5;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            Text t;
            t.position = {titleBlock.min.x + 1.0,
                          titleBlock.max.y + 3.0 + pitch * static_cast<double>(lines.size() - 1 - i)};
            t.height = h;
            t.text = lines[i];
            t.elementId = "sheet/notes";
            out.sheet.primitives.emplace_back(std::move(t));
        }
    }
    out.primitiveLayers.assign(out.sheet.primitives.size(), std::string());

    for (const SheetView& spec : ds.views) {
        detail::GeneratedSheetView g = detail::generateSheetView(spec, model, options);
        for (Primitive& p : g.primitives) out.sheet.primitives.push_back(std::move(p));
        out.primitiveLayers.resize(out.sheet.primitives.size());
        out.sheet.views.push_back({spec.id, g.view.placement, g.view.paperBounds});
        out.views.push_back(std::move(g.view));
        for (SnapSegment& s : g.segments) out.segments.push_back(std::move(s));
        for (SnapCircle& c : g.circles) out.circles.push_back(std::move(c));
        for (core::Diagnostic& d : g.diagnostics) out.diagnostics.push_back(std::move(d));
    }
    out.sheet.scale = firstScale;
    detail::renderEntities(doc, ds, options, out);
    return out;
}

std::string draftSheetToDxf(const DraftSheetRender& render) { return toDxf(render.sheet.primitives); }

} // namespace fos::drawings
