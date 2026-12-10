// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/panel_ops_rows.hpp"

#include "fos/domain/model.hpp"
#include "fos/geometry/contour.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace fos::app {
namespace {

class PanelOpsText {
    Q_DECLARE_TR_FUNCTIONS(PanelOpsText)
};

using project::FaceAxis;
using project::HoleRow;
using project::PanelGroove;
using project::PanelOperation;
using project::RectPocket;

QString mm(double v) { return QString::number(v, 'g', 10); }
QString at(double u, double v) { return QStringLiteral("(%1, %2)").arg(mm(u), mm(v)); }
QString axisText(FaceAxis a) { return a == FaceAxis::U ? QStringLiteral("u") : QStringLiteral("v"); }

QString holeText(double d, double depth, bool through) {
    return through ? PanelOpsText::tr("Ø%1 through").arg(mm(d)) : PanelOpsText::tr("Ø%1 × %2").arg(mm(d), mm(depth));
}

bool isOpposite(domain::Face a, domain::Face b) {
    return (a == domain::Face::A && b == domain::Face::B) || (a == domain::Face::B && b == domain::Face::A);
}

} // namespace

PanelOpKind panelOpKind(const PanelOperation& op) noexcept {
    switch (op.shape.index()) {
    case 0: return PanelOpKind::Hole;
    case 1: return PanelOpKind::HoleRow;
    case 2: case 4: return PanelOpKind::Groove; // 4: free groove (kept exactly by Convert to panels)
    default: return PanelOpKind::Pocket;
    }
}

QString panelOpKindText(const PanelOperation& op) {
    switch (panelOpKind(op)) {
    case PanelOpKind::Hole: return PanelOpsText::tr("Hole");
    case PanelOpKind::HoleRow: return PanelOpsText::tr("Hole row");
    case PanelOpKind::Groove: return PanelOpsText::tr("Groove");
    case PanelOpKind::Pocket:
        if (const auto* f = std::get_if<domain::Pocket>(&op.shape))
            return f->through ? PanelOpsText::tr("Cut-out") : PanelOpsText::tr("Pocket");
        return std::get<RectPocket>(op.shape).through ? PanelOpsText::tr("Cut-out") : PanelOpsText::tr("Pocket");
    }
    return {};
}

QString panelFaceText(domain::Face face) {
    switch (face) {
    case domain::Face::A: return PanelOpsText::tr("A (top)");
    case domain::Face::B: return PanelOpsText::tr("B (bottom)");
    case domain::Face::L1: return PanelOpsText::tr("L1 (edge y = 0)");
    case domain::Face::L2: return PanelOpsText::tr("L2 (edge y = W)");
    case domain::Face::W1: return PanelOpsText::tr("W1 (edge x = 0)");
    case domain::Face::W2: return PanelOpsText::tr("W2 (edge x = L)");
    }
    return {};
}

QString panelOpSummary(const PanelOperation& op) {
    if (const auto* h = std::get_if<domain::Hole>(&op.shape))
        return PanelOpsText::tr("%1 at %2").arg(holeText(h->diameter, h->depth, h->through), at(h->u, h->v));
    if (const auto* r = std::get_if<HoleRow>(&op.shape))
        return PanelOpsText::tr("%1 × %2, pitch %3 along %4 from %5")
            .arg(QString::number(r->count), holeText(r->diameter, r->depth, r->through), mm(r->pitch), axisText(r->axis),
                 at(r->u, r->v));
    if (const auto* g = std::get_if<PanelGroove>(&op.shape)) {
        const QString edge = g->fromFarEdge ? PanelOpsText::tr("%1 from the far edge").arg(mm(g->offset))
                                            : PanelOpsText::tr("%1 from the near edge").arg(mm(g->offset));
        const QString run = g->fullLength ? PanelOpsText::tr("full length along %1").arg(axisText(g->axis))
                                          : PanelOpsText::tr("%1 to %2 along %3").arg(mm(g->start), mm(g->end), axisText(g->axis));
        return PanelOpsText::tr("%1 × %2, %3, %4").arg(mm(g->width), mm(g->depth), run, edge);
    }
    if (const auto* fg = std::get_if<domain::Groove>(&op.shape))
        return PanelOpsText::tr("%1 × %2, from %3 to %4").arg(mm(fg->width), mm(fg->depth), at(fg->u1, fg->v1), at(fg->u2, fg->v2));
    if (const auto* fp = std::get_if<domain::Pocket>(&op.shape)) {
        const QString d = fp->through ? PanelOpsText::tr("through") : PanelOpsText::tr("%1 deep").arg(mm(fp->depth));
        return PanelOpsText::tr("%1 corners, %2 from %3").arg(QString::number(fp->contour.size()), d,
                                                             at(fp->contour.front().x, fp->contour.front().y));
    }
    const auto& p = std::get<RectPocket>(op.shape);
    const QString depth = p.through ? PanelOpsText::tr("through") : PanelOpsText::tr("%1 deep").arg(mm(p.depth));
    const QString radius = p.cornerRadius > 0 ? PanelOpsText::tr(", r %1").arg(mm(p.cornerRadius)) : QString();
    return PanelOpsText::tr("%1 × %2, %3%4 at %5").arg(mm(p.sizeU), mm(p.sizeV), depth, radius, at(p.u, p.v));
}

std::vector<PanelOpRow> panelOpRows(const std::vector<PanelOperation>& operations) {
    std::vector<PanelOpRow> rows;
    for (const auto& op : operations)
        rows.push_back({op.id, panelOpKindText(op), panelFaceText(panelOpFace(op)), panelOpSummary(op),
                        QString::fromStdString(op.note)});
    return rows;
}

domain::Face panelOpFace(const PanelOperation& op) noexcept {
    return std::visit([](const auto& s) { return s.face; }, op.shape);
}

geometry::Vec2 panelOpAnchor(const PanelOperation& op, geometry::Vec2 extent) noexcept {
    if (const auto* h = std::get_if<domain::Hole>(&op.shape)) return {h->u, h->v};
    if (const auto* r = std::get_if<HoleRow>(&op.shape)) return {r->u, r->v};
    if (const auto* g = std::get_if<PanelGroove>(&op.shape)) {
        const double across = g->axis == FaceAxis::U ? extent.y : extent.x;
        const double c = g->fromFarEdge ? across - g->offset : g->offset;
        const double s = g->fullLength ? 0.0 : std::min(g->start, g->end);
        return g->axis == FaceAxis::U ? geometry::Vec2{s, c} : geometry::Vec2{c, s};
    }
    if (const auto* fg = std::get_if<domain::Groove>(&op.shape)) return {fg->u1, fg->v1};
    if (const auto* fp = std::get_if<domain::Pocket>(&op.shape)) return fp->contour.front();
    const auto& p = std::get<RectPocket>(op.shape);
    return {p.u, p.v};
}

void movePanelOp(PanelOperation& op, geometry::Vec2 to, geometry::Vec2 extent) noexcept {
    if (auto* h = std::get_if<domain::Hole>(&op.shape)) {
        h->u = to.x, h->v = to.y;
    } else if (auto* r = std::get_if<HoleRow>(&op.shape)) {
        r->u = to.x, r->v = to.y;
    } else if (auto* g = std::get_if<PanelGroove>(&op.shape)) {
        const double along = g->axis == FaceAxis::U ? to.x : to.y;
        const double c = g->axis == FaceAxis::U ? to.y : to.x;
        const double acrossExtent = g->axis == FaceAxis::U ? extent.y : extent.x;
        g->offset = g->fromFarEdge ? acrossExtent - c : c;
        if (!g->fullLength) {
            const double shift = along - std::min(g->start, g->end);
            g->start += shift;
            g->end += shift;
        }
    } else if (auto* p = std::get_if<RectPocket>(&op.shape)) {
        p->u = to.x, p->v = to.y;
    } else if (auto* fg = std::get_if<domain::Groove>(&op.shape)) {
        const double du = to.x - fg->u1, dv = to.y - fg->v1;
        fg->u1 += du, fg->u2 += du, fg->v1 += dv, fg->v2 += dv;
    } else if (auto* fp = std::get_if<domain::Pocket>(&op.shape); fp != nullptr && !fp->contour.empty()) {
        const geometry::Vec2 d = to - fp->contour.front();
        for (auto& pt : fp->contour) pt = pt + d;
    }
}

PanelOperation newPanelOp(PanelOpKind kind, const std::vector<PanelOperation>& existing, domain::Face face,
                          geometry::Vec2 to, geometry::Vec2 extent) {
    PanelOperation op;
    op.id = project::nextPanelOperationId(existing);
    switch (kind) {
    case PanelOpKind::Hole: op.shape = domain::Hole{face, 0, 0, 5.0, 13.0, false}; break;
    case PanelOpKind::HoleRow: {
        HoleRow r;
        r.face = face;
        r.count = 5;
        op.shape = r;
        break;
    }
    case PanelOpKind::Groove: {
        PanelGroove g;
        g.face = face;
        op.shape = g;
        break;
    }
    case PanelOpKind::Pocket: {
        RectPocket p;
        p.face = face;
        op.shape = p;
        break;
    }
    }
    movePanelOp(op, to, extent);
    return op;
}

geometry::Vec2 snapToGrid(geometry::Vec2 p, double grid, geometry::Vec2 extent) noexcept {
    if (grid > 0 && std::isfinite(grid)) {
        p.x = std::round(p.x / grid) * grid;
        p.y = std::round(p.y / grid) * grid;
    }
    return {std::clamp(p.x, 0.0, std::max(0.0, extent.x)), std::clamp(p.y, 0.0, std::max(0.0, extent.y))};
}

PanelPreview panelPreview(const domain::Part& part, domain::Face viewFace) {
    using domain::Face;
    if (viewFace != Face::A && viewFace != Face::B) viewFace = Face::A;
    PanelPreview out;
    out.length = part.length;
    out.width = part.width;
    if (part.shape && part.shape->outer.size() >= 3) {
        out.outline = geometry::tessellate(part.shape->outer, 0.5).vertices;
        for (const auto& c : part.shape->cutouts) out.cutouts.push_back(geometry::tessellate(c, 0.5).vertices);
    } else {
        out.outline = {{0, 0}, {part.length, 0}, {part.length, part.width}, {0, part.width}};
    }
    for (const auto& op : part.operations) {
        const bool user = op.source == "user";
        const Face face = domain::faceOf(op);
        const bool edge = face != Face::A && face != Face::B;
        if (const auto* h = std::get_if<domain::Hole>(&op.shape)) {
            if (edge) {
                out.edgeMarks.push_back({face, h->u - h->diameter / 2, h->u + h->diameter / 2,
                                         h->through ? (face == Face::L1 || face == Face::L2 ? part.width : part.length) : h->depth,
                                         user, op.id.str()});
                continue;
            }
            out.circles.push_back({{h->u, h->v}, h->diameter / 2, user, isOpposite(face, viewFace) && !h->through,
                                   h->through, op.id.str()});
        } else if (const auto* g = std::get_if<domain::Groove>(&op.shape)) {
            if (edge) {
                out.edgeMarks.push_back({face, std::min(g->u1, g->u2), std::max(g->u1, g->u2), g->depth, user, op.id.str()});
                continue;
            }
            const geometry::Vec2 a{g->u1, g->v1}, b{g->u2, g->v2};
            const geometry::Vec2 d = b - a;
            const double len = std::hypot(d.x, d.y);
            if (!(len > 0)) continue;
            const geometry::Vec2 n{-d.y / len * g->width / 2, d.x / len * g->width / 2};
            out.polygons.push_back({{a - n, b - n, b + n, a + n}, user, isOpposite(face, viewFace), false, op.id.str()});
        } else if (const auto* p = std::get_if<domain::Pocket>(&op.shape)) {
            if (edge) continue; // pockets on edge faces are not drawn (as in drawings::generatePartView)
            out.polygons.push_back({p->contour, user, isOpposite(face, viewFace) && !p->through, p->through, op.id.str()});
        }
    }
    return out;
}

geometry::Vec2 PreviewMapping::toView(geometry::Vec2 uv) const noexcept {
    return {offsetX + uv.x * scale, offsetY - uv.y * scale};
}

geometry::Vec2 PreviewMapping::toFace(geometry::Vec2 s) const noexcept {
    return {(s.x - offsetX) / scale, (offsetY - s.y) / scale};
}

PreviewMapping fitPreview(double length, double width, double viewWidth, double viewHeight, double margin) noexcept {
    PreviewMapping m;
    const double w = std::max(1.0, viewWidth - 2 * margin), h = std::max(1.0, viewHeight - 2 * margin);
    m.scale = (length > 0 && width > 0) ? std::min(w / length, h / width) : 1.0;
    m.offsetX = (viewWidth - length * m.scale) / 2;
    m.offsetY = (viewHeight + width * m.scale) / 2; // screen y of v = 0 (bottom edge of the panel)
    return m;
}

PanelSizeFacts panelSizeFacts(const domain::Part& part, const domain::Model& model) {
    PanelSizeFacts f;
    f.length = part.length;
    f.width = part.width;
    f.thickness = part.thickness;
    const auto cut = domain::cutSize(part, model);
    f.cutLength = cut.length;
    f.cutWidth = cut.width;
    f.finishedText = PanelOpsText::tr("%1 × %2 × %3 mm").arg(mm(f.length), mm(f.width), mm(f.thickness));
    f.cutText = PanelOpsText::tr("%1 × %2 mm").arg(mm(f.cutLength), mm(f.cutWidth));
    return f;
}

const domain::Part* panelItemPart(const project::Project& project, const project::Resolved& resolved,
                                  const std::string& itemId) {
    const project::Item* item = project.findItem(itemId);
    if (item == nullptr || item->panel() == nullptr) return nullptr;
    for (const auto& a : resolved.model.assemblies)
        if (a.id.str() == itemId)
            return a.findPart(item->panel()->panel.id);
    return nullptr;
}

std::vector<std::string> sameSizePanels(const project::Project& project, const project::Resolved& resolved,
                                        const std::string& itemId) {
    std::vector<std::string> out;
    const domain::Part* source = panelItemPart(project, resolved, itemId);
    if (source == nullptr) return out;
    for (const auto& item : project.items) {
        if (item.id() == itemId || item.panel() == nullptr) continue;
        const domain::Part* p = panelItemPart(project, resolved, item.id());
        if (p != nullptr && std::abs(p->length - source->length) <= core::kLengthEps &&
            std::abs(p->width - source->width) <= core::kLengthEps &&
            std::abs(p->thickness - source->thickness) <= core::kLengthEps)
            out.push_back(item.id());
    }
    return out;
}

} // namespace fos::app
