// SPDX-License-Identifier: AGPL-3.0-only
// Projection view: state, coordinate mapping and painting (input: projection_canvas_input.cpp).
#include "projection_canvas.hpp"

#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "theme_manager.hpp"
#include "value_box.hpp"

#include <QFontMetricsF>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {

QColor roleColour(domain::PartRole role) {
    using R = domain::PartRole;
    switch (role) {
    case R::Side: case R::Partition: return QColor(0xC8, 0x9B, 0x6A);
    case R::Top: case R::Bottom: return QColor(0xB8, 0x8A, 0x5C);
    case R::Shelf: return QColor(0xD9, 0xB3, 0x80);
    case R::Back: return QColor(0x9C, 0xA3, 0xAE);
    case R::Door: return QColor(0x6E, 0x9C, 0xC9);
    case R::DrawerFront: return QColor(0x7B, 0xB0, 0x8E);
    case R::DrawerSide: case R::DrawerBack: case R::DrawerBottom: return QColor(0xA9, 0xC4, 0x8F);
    case R::Plinth: return QColor(0x8A, 0x7F, 0x74);
    case R::Worktop: return QColor(0xA0, 0x8C, 0xC0);
    case R::Rail: return QColor(0xC0, 0xA0, 0x80);
    case R::Generic: return QColor(0xD2, 0xB4, 0x8C);
    }
    return QColor(0xD2, 0xB4, 0x8C);
}

QRectF pixelRect(const ProjectionCanvas& c, const geometry::Rect2& r) {
    return QRectF(c.toScreen(r.min), c.toScreen(r.max)).normalized();
}

QString mm(double v) { return QString::fromStdString(core::formatLength(v)); }

} // namespace

geometry::Rect2 movedEdgeRect(const ProjectionEdge& e, double position) {
    const double a = std::min(position, e.opposite), b = std::max(position, e.opposite);
    if (isVertical(e.side)) return {{a, e.extentMin}, {b, e.extentMax}};
    return {{e.extentMin, a}, {e.extentMax, b}};
}

namespace {

} // namespace

ProjectionCanvas::ProjectionCanvas(ProjectionController& controller, ProjectionView view, QWidget* parent)
    : QWidget(parent), controller_(controller), view_(view) {
    setObjectName(QStringLiteral("projectionCanvas_%1").arg(QString::fromLatin1(fos::app::toString(view))));
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(160, 120);
    setAttribute(Qt::WA_OpaquePaintEvent);
    connect(&controller_, &ProjectionController::changed, this, qOverload<>(&QWidget::update));
    connect(&controller_.session(), &Session::projectChanged, this, [this] {
        stale_ = true;
        if (drag_ == Drag::Edge || drag_ == Drag::Move || drag_ == Drag::Draw || drag_ == Drag::Feature)
            cancelInteraction();
        hover_ = {};
        featureHover_.reset();
        target_.reset();
        measure_.reset();
        update();
    });
    connect(&controller_, &ProjectionController::visibilityChanged, this, [this] {
        stale_ = true;
        hover_ = {};
        cancelInteraction(); // a target or a picked item may be hidden now
    });
    connect(&controller_, &ProjectionController::toolChanged, this, [this] {
        cancelInteraction();
        update();
    });
    connect(&controller_.session(), &Session::selectionChanged, this, [this] {
        if (hasFocus() || (coordLine_ && coordLine_->hasFocus())) updateHint();
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void ProjectionCanvas::setView(ProjectionView view) {
    if (view == view_) return;
    cancelInteraction();
    view_ = view;
    setObjectName(QStringLiteral("projectionCanvas_%1").arg(QString::fromLatin1(fos::app::toString(view))));
    stale_ = true;
    hover_ = {};
    update();
}

const Projection& ProjectionCanvas::projection() const {
    if (stale_ || projection_.view != view_) {
        projection_ = controller_.visibleProjection(view_);
        stale_ = false;
        detailsStale_ = true;
    }
    return projection_;
}

double ProjectionCanvas::pixelsPerMm() const { return controller_.camera().scale(); }

QPointF ProjectionCanvas::toScreen(geometry::Vec2 uv) const {
    const geometry::Vec2 c = fos::app::toView(view_, controller_.camera().centre());
    const double s = pixelsPerMm();
    return {width() / 2.0 + (uv.x - c.x) * s, height() / 2.0 - (uv.y - c.y) * s};
}

geometry::Vec2 ProjectionCanvas::toView(QPointF pixel) const {
    const geometry::Vec2 c = fos::app::toView(view_, controller_.camera().centre());
    const double s = pixelsPerMm();
    return {c.x + (pixel.x() - width() / 2.0) / s, c.y - (pixel.y() - height() / 2.0) / s};
}

void ProjectionCanvas::zoomAt(QPointF pixel, double factor) {
    ProjectionCamera& cam = controller_.camera();
    const geometry::Vec2 m = toView(pixel);
    const double s = std::clamp(cam.scale() * factor, ProjectionCamera::kMinScale, ProjectionCamera::kMaxScale);
    const geometry::Vec2 c{m.x - (pixel.x() - width() / 2.0) / s, m.y + (pixel.y() - height() / 2.0) / s};
    cam.set(s, fromView(view_, c, viewDepth(view_, cam.centre())));
}

std::optional<ProjectionEdge> ProjectionCanvas::selectedEdge() const {
    const auto& key = controller_.selectedEdge();
    if (!key || key->view != view_) return std::nullopt;
    const Projection& pr = projection();
    if (key->partId.empty()) {
        if (const auto* o = pr.findOutline(key->itemId)) return o->edge(key->side);
    } else if (const auto* part = pr.findPart(key->partId)) {
        return part->edge(key->side);
    }
    return std::nullopt;
}

bool ProjectionCanvas::isSelected(const ProjectedPart& part) const {
    const Selection& sel = controller_.session().selection();
    if (!sel.partIds.empty())
        return std::find(sel.partIds.begin(), sel.partIds.end(), part.partId) != sel.partIds.end();
    if (part.itemId == sel.itemId) return true;
    return std::find(sel.extraItemIds.begin(), sel.extraItemIds.end(), part.itemId) != sel.extraItemIds.end();
}

QColor ProjectionCanvas::fillColour(const ProjectedPart& part) const {
    const ThemeColors& t = ThemeManager::instance().colors();
    QColor base = roleColour(part.role);
    if (controller_.colouring() == ProjectionColouring::Material) {
        const Session& s = controller_.session();
        if (const domain::Part* p = s.findPart(part.partId); p && s.resolved())
            if (const auto* m = s.resolved()->model.findMaterial(p->material))
                base = QColor(m->color.r, m->color.g, m->color.b);
    }
    // Soft fills: lighter on light themes, darker on dark ones, so outlines stay readable.
    return mixColors(base, t.base, ThemeManager::instance().isDark() ? 0.55 : 0.35);
}

void ProjectionCanvas::paintEvent(QPaintEvent*) {
    QPainter p(this);
    render(p);
}

void ProjectionCanvas::render(QPainter& p) {
    const ThemeColors& t = ThemeManager::instance().colors();
    p.fillRect(rect(), t.base);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Grid: the snap grid when it is at least 12 px, else a multiple of it.
    const double s = pixelsPerMm();
    double step = controller_.grid() > 0 ? controller_.grid() : 10.0;
    while (step * s < 12) step *= 10;
    {
        const geometry::Vec2 a = toView(QPointF(0, height())), b = toView(QPointF(width(), 0));
        QColor minor = mixColors(t.base, t.text, 0.06), major = mixColors(t.base, t.text, 0.13);
        p.setRenderHint(QPainter::Antialiasing, false);
        for (double u = std::floor(a.x / step) * step; u <= b.x; u += step) {
            p.setPen(std::fmod(std::fabs(u), step * 10) < step * 0.5 ? major : minor);
            const double x = toScreen({u, 0}).x();
            p.drawLine(QPointF(x, 0), QPointF(x, height()));
        }
        for (double v = std::floor(a.y / step) * step; v <= b.y; v += step) {
            p.setPen(std::fmod(std::fabs(v), step * 10) < step * 0.5 ? major : minor);
            const double y = toScreen({0, v}).y();
            p.drawLine(QPointF(0, y), QPointF(width(), y));
        }
        p.setRenderHint(QPainter::Antialiasing, true);
    }

    paintParts(p);
    paintSelection(p);
    paintDimensions(p);
    paintToolsOverlay(p);
    paintFeatureSelection(p);
    paintFeatureTools(p);
    paintToolOverlay(p);
    paintHiddenIndicator(p);

    // View name and scale, top-left.
    QFont bold = font();
    bold.setBold(true);
    p.setFont(bold);
    p.setPen(t.text);
    const QString label = projectionViewName(view_);
    p.drawText(QPointF(10, 10 + QFontMetricsF(bold).ascent()), label);
    p.setFont(font());
    p.setPen(ThemeManager::instance().mutedText());
    p.drawText(QPointF(10 + QFontMetricsF(bold).horizontalAdvance(label) + 10, 10 + QFontMetricsF(bold).ascent()),
               tr("grid %1 mm").arg(step, 0, 'g', 6));
    if (projection().parts.empty()) {
        p.drawText(rect(), Qt::AlignCenter,
                   controller_.hiddenPartCount() > 0  ? tr("Every part is hidden: Alt+H shows all.")
                   : controller_.session().resolved() ? tr("Nothing to show: add a cabinet or draw a panel (R).")
                                                    : tr("The project could not be resolved."));
    }
    if (hasFocus()) {
        p.setPen(QPen(t.highlight, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
    }
}

void ProjectionCanvas::paintParts(QPainter& p) const {
    const ThemeColors& t = ThemeManager::instance().colors();
    const Projection& pr = projection();
    const QColor line = mixColors(t.text, t.base, 0.15);
    // Far to near: nearer parts cover the ones behind them (painter's algorithm).
    for (const ProjectedPart& part : pr.parts) {
        const bool sel = isSelected(part);
        QColor fill = fillColour(part);
        if (sel) fill = mixColors(fill, t.highlight, 0.35);
        p.setBrush(fill);
        p.setPen(QPen(sel ? t.highlight : line, sel ? 1.6 : 1.0));
        if (!part.contour.empty()) {
            // Openings are holes in the fill: what lies behind the panel shows through them.
            const auto add = [this](QPainterPath& path, const geometry::Polygon2& polygon) {
                QPolygonF poly;
                for (const auto& v : polygon.vertices) poly << toScreen(v);
                path.addPolygon(poly);
                path.closeSubpath();
            };
            QPainterPath path; // odd-even fill
            add(path, part.contour);
            for (const ProjectedOpening& o : openings())
                if (o.partId == part.partId) add(path, o.polygon);
            p.drawPath(path);
        } else {
            p.drawRect(pixelRect(*this, part.rect));
        }
        paintPartDetails(p, part);
    }
    if (controller_.showHidden()) {
        // Edges behind other parts: dashed on top (a solid visible edge stays solid underneath).
        QPen dash(mixColors(t.text, t.base, 0.45), 1.0, Qt::DashLine);
        p.setPen(dash);
        p.setBrush(Qt::NoBrush);
        for (const ProjectedPart& part : pr.parts) p.drawRect(pixelRect(*this, part.rect));
    }
    // Cabinet envelopes of selected / hovered cabinets: dash-dot.
    const Selection& sel = controller_.session().selection();
    for (const ProjectedOutline& o : pr.outlines) {
        const bool selected = o.itemId == sel.itemId && sel.partIds.empty();
        const bool hovered = hover_.kind != HitKind::None && hover_.itemId == o.itemId && hover_.partId.empty();
        if (!selected && !hovered) continue;
        p.setPen(QPen(t.highlight, selected ? 1.5 : 1.0, Qt::DashDotLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(pixelRect(*this, o.rect));
    }
}

void ProjectionCanvas::paintSelection(QPainter& p) {
    const ThemeColors& t = ThemeManager::instance().colors();
    const Projection& pr = projection();
    const QColor muted = ThemeManager::instance().mutedText();
    auto drawEdge = [&](const ProjectionEdge& e, double width, const QColor& colour) {
        p.setPen(QPen(colour, width, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(toScreen(e.start()), toScreen(e.end()));
    };
    auto grip = [&](const ProjectionEdge& e, const QColor& colour) {
        const QPointF m = (toScreen(e.start()) + toScreen(e.end())) / 2;
        p.setPen(QPen(t.base, 1));
        p.setBrush(colour);
        p.drawRect(QRectF(m - QPointF(4, 4), QSizeF(8, 8)));
    };

    // Hovered part: outline + corner markers; the edge under the cursor thick.
    if (hover_.kind != HitKind::None && drag_ != Drag::Pan && !featureHover_ && drag_ != Drag::Feature) {
        geometry::Rect2 r;
        if (const auto* part = pr.findPart(hover_.partId); part && !hover_.onOutline) r = part->rect;
        else if (const auto* o = pr.findOutline(hover_.itemId)) r = o->rect;
        if (!r.empty()) {
            const QRectF q = pixelRect(*this, r);
            p.setPen(QPen(t.highlight, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRect(q);
            p.setBrush(t.highlight);
            p.setPen(Qt::NoPen);
            for (const QPointF c : {q.topLeft(), q.topRight(), q.bottomLeft(), q.bottomRight()})
                p.drawRect(QRectF(c - QPointF(2.5, 2.5), QSizeF(5, 5)));
        }
        if (hover_.edge && tool() == ProjectionTool::Select)
            drawEdge(*hover_.edge, 4.5, hover_.edge->mapping.editable() ? t.highlight : muted);
        if (hover_.edge2 && tool() == ProjectionTool::Select)
            drawEdge(*hover_.edge2, 4.5, hover_.edge2->mapping.editable() ? t.highlight : muted);
    }

    // A single selected part (or cabinet outline): its four edges as grab handles. A selected hole
    // or opening is what the next drag and Del act on, so the handles step back.
    if (controller_.selectedFeature()) return;
    const Selection& sel = controller_.session().selection();
    const ProjectedPart* one = sel.partIds.size() == 1 ? pr.findPart(sel.partIds.front()) : nullptr;
    const ProjectedOutline* outline =
        (sel.partIds.empty() && sel.extraItemIds.empty()) ? pr.findOutline(sel.itemId) : nullptr;
    const ProjectedPart* freePanel = nullptr;
    if (!one && !outline && sel.extraItemIds.empty() && !sel.itemId.empty()) {
        // A free panel item selected without its part: its only part.
        for (const auto& part : pr.parts)
            if (part.itemId == sel.itemId && !part.cabinetPart) freePanel = &part;
    }
    if (!one) one = freePanel;
    if (one || outline) {
        const auto& edges = one ? one->edges : outline->edges;
        for (const ProjectionEdge& e : edges) {
            const QColor c = e.mapping.editable() ? t.highlight : muted;
            drawEdge(e, 3.0, c);
            grip(e, c);
        }
    }
    if (const auto e = selectedEdge()) {
        drawEdge(*e, 6.0, e->mapping.editable() ? t.highlight : muted);
        grip(*e, t.highlight);
    }
}

void ProjectionCanvas::addDimension(QPainter& p, ProjectionDimension dim, double) {
    const ThemeColors& t = ThemeManager::instance().colors();
    const QColor ink = dim.editable ? t.highlight : ThemeManager::instance().mutedText();
    p.setPen(QPen(ink, 1));
    p.drawLine(dim.from, dim.to);
    const QPointF d = dim.to - dim.from;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1) return;
    const QPointF n(-d.y() / len * 5, d.x() / len * 5);
    p.drawLine(dim.from - n, dim.from + n);
    p.drawLine(dim.to - n, dim.to + n);
    const QString text = mm(dim.value);
    const QFontMetricsF fm(font());
    const QPointF mid = (dim.from + dim.to) / 2;
    QRectF box(0, 0, fm.horizontalAdvance(text) + 8, fm.height() + 2);
    box.moveCenter(mid);
    QColor bg = t.base;
    bg.setAlpha(230);
    p.setBrush(bg);
    p.setPen(QPen(ink, dim.editable ? 1 : 0.5));
    p.drawRoundedRect(box, 3, 3);
    p.setPen(ink);
    p.drawText(box, Qt::AlignCenter, text);
    dim.label = box;
    dims_.push_back(std::move(dim));
}

void ProjectionCanvas::paintDimensions(QPainter& p) {
    dims_.clear();
    if (drag_ == Drag::Edge || drag_ == Drag::Move || drag_ == Drag::Draw) return; // the drag shows its own
    if (controller_.selectedFeature() || drag_ == Drag::Feature) return; // the feature shows its own
    const ProjectionTool tl = tool();
    if (isMachiningTool(tl) || tl == ProjectionTool::Measure || tl == ProjectionTool::OpeningCircle ||
        tl == ProjectionTool::OpeningRect || tl == ProjectionTool::Notch || isCornerTool(tl))
        return;
    if (!picks_.empty()) return; // a point tool at work shows its own (gaps of the moved items)
    const Projection& pr = projection();
    const Selection& sel = controller_.session().selection();
    if (sel.itemId.empty()) return;
    ProjectionController& ctl = controller_;

    // 1. Overall size of the selection, with the edges that set it (one part / one outline).
    geometry::Rect2 box;
    const ProjectedPart* one = nullptr;
    const ProjectedOutline* outline = nullptr;
    int count = 0;
    for (const auto& part : pr.parts)
        if (isSelected(part)) {
            box.expand(part.rect);
            one = &part;
            ++count;
        }
    if (count != 1) one = nullptr;
    if (sel.partIds.empty() && sel.extraItemIds.empty())
        if ((outline = pr.findOutline(sel.itemId))) box = outline->rect;
    if (box.empty()) return;
    auto sizeEdge = [&](ViewSide a, ViewSide b) -> std::optional<ProjectionEdge> {
        for (ViewSide side : {a, b}) {
            const ProjectionEdge& e = one ? one->edge(side) : outline ? outline->edge(side) : ProjectionEdge{};
            if ((one || outline) && e.mapping.editable()) return e;
        }
        return std::nullopt;
    };
    const QRectF q = pixelRect(*this, box);
    {
        ProjectionDimension d;
        d.caption = tr("Width");
        d.value = box.width();
        d.from = QPointF(q.left(), q.bottom() + 22);
        d.to = QPointF(q.right(), q.bottom() + 22);
        const auto e = sizeEdge(ViewSide::Right, ViewSide::Left);
        d.editable = e.has_value();
        if (e) d.command = [e](const project::Project& prj, double v) { return setEdgeSizeCommand(prj, *e, v); };
        addDimension(p, std::move(d), 0);
    }
    {
        ProjectionDimension d;
        d.caption = tr("Height");
        d.value = box.height();
        d.from = QPointF(q.right() + 22, q.bottom());
        d.to = QPointF(q.right() + 22, q.top());
        const auto e = sizeEdge(ViewSide::Top, ViewSide::Bottom);
        d.editable = e.has_value();
        if (e) d.command = [e](const project::Project& prj, double v) { return setEdgeSizeCommand(prj, *e, v); };
        addDimension(p, std::move(d), 0);
    }

    // 2. Selected edge: distance to the nearest parallel edge of another item on each side.
    if (const auto edge = selectedEdge()) {
        const ProjectionEdge* best[2] = {nullptr, nullptr};
        double bestD[2] = {1e300, 1e300};
        for (const auto& part : pr.parts) {
            if (part.itemId == edge->itemId) continue;
            for (const ProjectionEdge& o : part.edges) {
                if (isVertical(o.side) != isVertical(edge->side)) continue;
                const double dd = o.position - edge->position;
                if (std::fabs(dd) < 1e-6) continue;
                const int k = dd > 0 ? 1 : 0;
                if (std::fabs(dd) < bestD[k]) {
                    bestD[k] = std::fabs(dd);
                    best[k] = &o;
                }
            }
        }
        for (const ProjectionEdge* o : best) {
            if (!o) continue;
            const auto dist = edgeDistance(*edge, *o);
            if (!dist) continue;
            ProjectionDimension d;
            d.caption = tr("Distance");
            d.value = dist.value().distance;
            d.from = toScreen(dist.value().from);
            d.to = toScreen(dist.value().to);
            const ProjectionEdge moving = *edge, fixed = *o;
            d.command = [moving, fixed](const project::Project& prj, double v) {
                return setEdgeDistanceCommand(prj, moving, fixed, v);
            };
            addDimension(p, std::move(d), 0);
        }
        return;
    }

    // 3. Clear gaps of the primary item to its neighbours (in this view's plane).
    if (const auto* r = ctl.visibleResolved(); r && sel.extraItemIds.empty()) {
        for (const ViewGap& g : viewGaps(*r, view_, sel.itemId)) {
            ProjectionDimension d;
            d.caption = tr("Gap");
            d.value = g.gap.gap;
            d.from = toScreen(g.from);
            d.to = toScreen(g.to);
            const GapDimension gap = g.gap;
            Session* session = &ctl.session();
            d.command = [gap, session](const project::Project& prj, double v) -> core::Result<project::Command> {
                if (!session->resolved())
                    return core::Error{core::ErrorCode::InvalidArgument, "The project could not be resolved.", {}};
                return gapMoveCommand(prj, *session->resolved(), gap, v);
            };
            addDimension(p, std::move(d), 0);
        }
    }
}

void ProjectionCanvas::paintToolOverlay(QPainter& p) const {
    const ThemeColors& t = ThemeManager::instance().colors();
    const Projection& pr = projection();
    auto guide = [&](std::optional<double> u, std::optional<double> v) {
        p.setPen(QPen(ThemeManager::instance().warningText(), 1, Qt::DashLine));
        if (u) p.drawLine(QPointF(toScreen({*u, 0}).x(), 0), QPointF(toScreen({*u, 0}).x(), height()));
        if (v) p.drawLine(QPointF(0, toScreen({0, *v}).y()), QPointF(width(), toScreen({0, *v}).y()));
    };
    QColor ghost = t.highlight;
    ghost.setAlpha(60);
    const QPen ghostPen(t.highlight, 1.5, Qt::DashLine);

    if (drag_ == Drag::Edge && dragEdge_) {
        const ProjectionEdge& e = *dragEdge_;
        const geometry::Rect2 r = movedEdgeRect(e, edgePos_);
        guide(isVertical(e.side) ? edgeGuide_ : std::nullopt, isVertical(e.side) ? std::nullopt : edgeGuide_);
        p.setPen(ghostPen);
        p.setBrush(ghost);
        p.drawRect(pixelRect(*this, r));
        p.setPen(QPen(t.highlight, 5, Qt::SolidLine, Qt::FlatCap));
        ProjectionEdge moved = e;
        moved.position = edgePos_;
        p.drawLine(toScreen(moved.start()), toScreen(moved.end()));
    } else if (drag_ == Drag::Move) {
        guide(moveSnap_.guideU, moveSnap_.guideV);
        p.setPen(ghostPen);
        p.setBrush(ghost);
        for (const auto& part : pr.parts) {
            if (std::find(moveItems_.begin(), moveItems_.end(), part.itemId) == moveItems_.end()) continue;
            geometry::Rect2 r = part.rect;
            r.min = r.min + moveSnap_.value;
            r.max = r.max + moveSnap_.value;
            p.drawRect(pixelRect(*this, r));
        }
    } else if (drag_ == Drag::Draw) {
        guide(guideU_, guideV_);
        p.setPen(ghostPen);
        p.setBrush(ghost);
        p.drawRect(QRectF(toScreen(drawStart_), toScreen(drawEnd_)).normalized());
    }

    if (tool() == ProjectionTool::Mirror && underMouse() && drag_ == Drag::None) {
        p.setPen(QPen(t.highlight, 1.5, Qt::DashDotLine));
        const QPointF c = toScreen(toolPoint_);
        if (mirrorHorizontal_) p.drawLine(QPointF(0, c.y()), QPointF(width(), c.y()));
        else p.drawLine(QPointF(c.x(), 0), QPointF(c.x(), height()));
        // Preview of the mirrored rectangles.
        p.setPen(ghostPen);
        p.setBrush(ghost);
        const auto items = controller_.selectedItems();
        for (const auto& part : pr.parts) {
            if (std::find(items.begin(), items.end(), part.itemId) == items.end()) continue;
            geometry::Rect2 r = part.rect;
            if (mirrorHorizontal_) r = {{r.min.x, 2 * toolPoint_.y - r.max.y}, {r.max.x, 2 * toolPoint_.y - r.min.y}};
            else r = {{2 * toolPoint_.x - r.max.x, r.min.y}, {2 * toolPoint_.x - r.min.x, r.max.y}};
            p.drawRect(pixelRect(*this, r));
        }
    }
    if (tool() == ProjectionTool::Scale) {
        const QPointF c = toScreen(scaleBase_ ? *scaleBase_ : toolPoint_);
        p.setPen(QPen(t.highlight, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, 5, 5);
        p.drawLine(c - QPointF(9, 0), c + QPointF(9, 0));
        p.drawLine(c - QPointF(0, 9), c + QPointF(0, 9));
    }
    if (entryOpen_)
        paintValueBox(p, palette(), QRectF(rect()), entryAnchor_, caption_, fields_);
}

} // namespace fos::app::gui
