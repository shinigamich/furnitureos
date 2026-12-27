// SPDX-License-Identifier: AGPL-3.0-only
#include "plan_canvas.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/theme.hpp"
#include "fos/project/room_geometry.hpp"

#include <QFileInfo>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QSvgGenerator>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {

QPainterPath unionPath(const PlanFootprint& f) {
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    for (const auto& poly : f.outlines) {
        const geometry::Polygon2 ccw = geometry::normalizedCcw(poly);
        QPolygonF q;
        for (const auto& v : ccw.vertices) q << QPointF(v.x, v.y);
        if (!q.isEmpty()) q << q.front();
        path.addPolygon(q);
    }
    return path.simplified();
}

/// Horizontal or vertical dimension line between device points a and b with end ticks and a label.
void dimension(QPainter& p, QPointF a, QPointF b, const QString& text, double tick) {
    p.drawLine(a, b);
    const bool horizontal = std::fabs(a.y() - b.y()) < std::fabs(a.x() - b.x());
    const QPointF t = horizontal ? QPointF(0, tick) : QPointF(tick, 0);
    p.drawLine(a - t, a + t);
    p.drawLine(b - t, b + t);
    const QPointF mid = (a + b) / 2;
    const QFontMetricsF fm(p.font());
    const double w = fm.horizontalAdvance(text);
    if (horizontal) {
        p.drawText(QPointF(mid.x() - w / 2, mid.y() - fm.descent() - 2), text);
    } else {
        p.save();
        p.translate(mid.x() - 2 - fm.descent(), mid.y() + w / 2);
        p.rotate(-90);
        p.drawText(QPointF(0, 0), text);
        p.restore();
    }
}

/// The wall (hidden ones too) whose footprint is at `point`, -1 for none.
int wallAt(const project::RoomSettings& room, geometry::Vec2 point, double tolerance) {
    project::RoomSettings all = room;
    all.hiddenWalls.clear(); // hidden walls are drawn dashed and can be edited
    const auto hit = planWallAt(all, point, tolerance);
    return hit ? hit->wall : -1;
}

} // namespace

PlanCanvas::PlanCanvas(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("planCanvas"));
    setMouseTracking(true); // cursor shape over walls and dimensions
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(320, 240);
    setAutoFillBackground(false);
}

void PlanCanvas::setFootprints(std::vector<PlanFootprint> footprints) {
    footprints_ = std::move(footprints);
    paths_.clear();
    paths_.reserve(footprints_.size());
    for (const auto& f : footprints_) paths_.push_back(unionPath(f));
    if (!fitted_ && !footprints_.empty()) fitToView();
    update();
}

void PlanCanvas::setRoom(std::optional<project::RoomSettings> room) {
    if (room != room_) { // the project changed under a drag or a value field
        cancelWallDrag();
        closeDimensionEditor();
    }
    if (!room || (room_ && room->wallCount() != room_->wallCount())) selectedWall_ = -1;
    room_ = std::move(room);
    update();
}

void PlanCanvas::setSelectedWall(int wall) {
    if (!room_ || wall >= static_cast<int>(room_->wallCount())) wall = -1;
    if (selectedWall_ == wall) return;
    closeDimensionEditor();
    selectedWall_ = wall;
    update();
}

void PlanCanvas::setSelectedItem(const std::string& itemId) {
    if (selected_ == itemId) return;
    if (!itemId.empty()) setSelectedWall(-1);
    selected_ = itemId;
    update();
}

void PlanCanvas::setAddOpeningMode(std::optional<project::RoomOpening::Kind> kind) {
    addKind_ = kind;
    if (kind) setCursor(Qt::CrossCursor);
    else unsetCursor();
}

void PlanCanvas::setSelectedOpening(const std::string& openingId) {
    if (selectedOpening_ == openingId) return;
    closeDimensionEditor();
    if (!openingId.empty()) selectedWall_ = -1;
    selectedOpening_ = openingId;
    update();
}

void PlanCanvas::setExtraSelectedItems(std::vector<std::string> itemIds) {
    if (extraSelected_ == itemIds) return;
    extraSelected_ = std::move(itemIds);
    update();
}

bool PlanCanvas::isSelected(const std::string& itemId) const {
    return !itemId.empty() && (itemId == selected_ ||
                               std::find(extraSelected_.begin(), extraSelected_.end(), itemId) != extraSelected_.end());
}

bool PlanCanvas::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) { // keep Esc and typed digits out of window shortcuts
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool digit = key->key() >= Qt::Key_0 && key->key() <= Qt::Key_9;
        if ((key->key() == Qt::Key_Escape && (drag_ == Drag::Wall || selectedWall_ >= 0)) ||
            (digit && selectedWall_ >= 0 && !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier)))) {
            event->accept();
            return true;
        }
    }
    return QWidget::event(event);
}

void PlanCanvas::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && drag_ == Drag::Wall) {
        cancelWallDrag();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape && selectedWall_ >= 0) {
        setSelectedWall(-1);
        emit wallSelected(-1);
        event->accept();
        return;
    }
    const QString text = event->text();
    if (selectedWall_ >= 0 && drag_ == Drag::None && text.size() == 1 && text.at(0).isDigit()) {
        openDimensionEditor(PlanDimension::Kind::WallLength, text);
        event->accept();
        return;
    }
    const double step = (event->modifiers() & Qt::ShiftModifier) ? 10.0 : 1.0;
    switch (event->key()) {
    case Qt::Key_Left: emit nudgeRequested(-step, 0); break;
    case Qt::Key_Right: emit nudgeRequested(step, 0); break;
    case Qt::Key_Up: emit nudgeRequested(0, step); break; // +Y is up on screen
    case Qt::Key_Down: emit nudgeRequested(0, -step); break;
    default: QWidget::keyPressEvent(event); return;
    }
    event->accept();
}

geometry::Rect2 PlanCanvas::contentRect() const {
    geometry::Rect2 r = planExtents(footprints_);
    if (room_ && project::checkRoomSettings(*room_).ok()) r.expand(planRoomInner(*room_).inflated(room_->wallThickness));
    return r;
}

void PlanCanvas::fitToView() {
    const geometry::Rect2 r = contentRect();
    if (r.empty() || width() <= 0 || height() <= 0) return;
    constexpr double margin = 60; // px: room for the overall dimension lines
    const double w = std::max(r.width(), 1.0), h = std::max(r.height(), 1.0);
    scale_ = std::clamp(std::min((width() - 2 * margin) / w, (height() - 2 * margin) / h), 0.005, 50.0);
    const geometry::Vec2 c = r.center();
    origin_ = QPointF(width() / 2.0 - c.x * scale_, height() / 2.0 + c.y * scale_);
    fitted_ = true;
    update();
}

void PlanCanvas::zoomBy(double factor) {
    const QPointF centre(width() / 2.0, height() / 2.0);
    const double next = std::clamp(scale_ * factor, 0.005, 50.0);
    origin_ = centre + (origin_ - centre) * (next / scale_);
    scale_ = next;
    update();
}

geometry::Vec2 PlanCanvas::toProject(QPointF s) const {
    return {(s.x() - origin_.x()) / scale_, (origin_.y() - s.y()) / scale_};
}

double PlanCanvas::labelPixels() const { return std::max(9.0, font().pointSizeF() * 1.3); }

std::vector<PlanDimension> PlanCanvas::dimensions() const {
    std::vector<PlanDimension> out;
    const auto& source = drag_ == Drag::Wall && dragRoom_ ? dragRoom_ : room_;
    if (!source || !project::checkRoomSettings(*source).ok()) return out;
    const project::RoomSettings& room = *source;
    const auto segs = project::roomWallSegments(room);
    const project::RoomOpening* opening = nullptr;
    for (const auto& o : room.openings)
        if (o.id == selectedOpening_) opening = &o;
    const int wall = opening ? opening->wall : selectedWall_;
    if (wall < 0 || wall >= static_cast<int>(segs.size())) return out;
    const auto& s = segs[static_cast<std::size_t>(wall)];

    QFont font = this->font();
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(labelPixels()))));
    const QFontMetricsF fm(font);
    const QPointF normal(s.outward.x, -s.outward.y); // screen direction out of the room
    const auto add = [&](PlanDimension::Kind kind, double u0, double u1, double value) {
        PlanDimension d;
        d.kind = kind;
        d.value = value;
        const double w = fm.horizontalAdvance(planLengthText(value)) + 8, h = fm.height() + 2;
        // Outside the wall; far enough that a horizontal label clears the hatching.
        const double half = std::abs(normal.x()) * w / 2 + std::abs(normal.y()) * h / 2;
        const double off = room.wallThickness * scale_ + std::max(labelPixels() * 1.4, half + 4);
        const auto point = [&](double u) {
            return toScreen({s.a.x + s.dir.x * u, s.a.y + s.dir.y * u}) + normal * off;
        };
        d.from = point(u0);
        d.to = point(u1);
        const QPointF mid = (d.from + d.to) / 2;
        d.label = QRectF(mid.x() - w / 2, mid.y() - h / 2, w, h);
        // Short pieces: move further out until the label is clear of the earlier ones.
        for (int n = 0; n < 4; ++n) {
            if (std::none_of(out.begin(), out.end(), [&](const auto& e) { return e.label.intersects(d.label); })) break;
            d.label.translate(normal * (2 * half + 2));
        }
        d.label.moveLeft(std::clamp(d.label.left(), 0.0, std::max(0.0, width() - d.label.width())));
        d.label.moveTop(std::clamp(d.label.top(), 0.0, std::max(0.0, height() - d.label.height())));
        out.push_back(d);
    };
    if (opening) {
        const double end = opening->offset + opening->width;
        add(PlanDimension::Kind::OpeningWidth, opening->offset, end, opening->width);
        add(PlanDimension::Kind::OpeningStart, 0, opening->offset, opening->offset);
        add(PlanDimension::Kind::OpeningEnd, end, s.length, std::max(0.0, s.length - end));
    } else {
        add(PlanDimension::Kind::WallLength, 0, s.length, s.length);
    }
    return out;
}

void PlanCanvas::openDimensionEditor(PlanDimension::Kind kind, const QString& typed) {
    closeDimensionEditor();
    for (const auto& d : dimensions()) {
        if (d.kind != kind) continue;
        editKind_ = kind;
        editor_ = new QLineEdit(this);
        editor_->setObjectName(QStringLiteral("planDimensionEdit"));
        editor_->setAlignment(Qt::AlignCenter);
        editor_->setToolTip(tr("Exact value in mm; Enter applies, Esc cancels"));
        QString value = planLengthText(d.value);
        value = value.left(value.indexOf(QLatin1Char(' ')));
        editor_->setText(typed.isEmpty() ? value : typed);
        const int w = std::max(90, static_cast<int>(d.label.width()) + 30), h = editor_->sizeHint().height();
        const int x = std::clamp(static_cast<int>(d.label.center().x()) - w / 2, 0, std::max(0, width() - w));
        const int y = std::clamp(static_cast<int>(d.label.center().y()) - h / 2, 0, std::max(0, height() - h));
        editor_->setGeometry(x, y, w, h);
        editor_->installEventFilter(this);
        connect(editor_, &QLineEdit::returnPressed, this, &PlanCanvas::commitDimension);
        editor_->show();
        editor_->setFocus();
        if (typed.isEmpty()) editor_->selectAll();
        return;
    }
}

void PlanCanvas::closeDimensionEditor() {
    if (editor_ == nullptr) return;
    QLineEdit* gone = editor_;
    editor_ = nullptr;
    gone->removeEventFilter(this);
    const bool focused = gone->hasFocus();
    gone->hide();
    gone->deleteLater();
    if (focused) setFocus();
}

void PlanCanvas::commitDimension() {
    if (editor_ == nullptr) return;
    QString text = editor_->text().trimmed();
    if (text.endsWith(tr("mm"))) text.chop(tr("mm").size());
    else if (text.endsWith(QStringLiteral("mm"))) text.chop(2);
    text = text.trimmed().replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = false;
    const double value = text.toDouble(&ok);
    const QString typed = editor_->text();
    const PlanDimension::Kind kind = editKind_;
    const int wall = selectedWall_;
    const QString opening = QString::fromStdString(selectedOpening_);
    closeDimensionEditor();
    if (ok && std::isfinite(value)) emit dimensionEntered(kind, wall, opening, value);
    else emit dimensionRejected(typed);
}

bool PlanCanvas::eventFilter(QObject* watched, QEvent* event) {
    if (editor_ != nullptr && watched == editor_) {
        const bool key = event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride;
        if (key && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            if (event->type() == QEvent::KeyPress) closeDimensionEditor();
            event->accept();
            return true;
        }
        if (event->type() == QEvent::FocusOut) closeDimensionEditor();
    }
    return QWidget::eventFilter(watched, event);
}

void PlanCanvas::updateWallDrag(QPointF pos, Qt::KeyboardModifiers modifiers) {
    if (!room_) return;
    const auto segs = project::roomWallSegments(*room_);
    const auto& s = segs[static_cast<std::size_t>(selectedWall_)];
    const geometry::Vec2 now = toProject(pos), from = toProject(pressPos_);
    double distance = (now.x - from.x) * s.outward.x + (now.y - from.y) * s.outward.y;
    std::string flush;
    if (modifiers & Qt::AltModifier) {
        distance = std::round(distance);
    } else {
        const auto snap = snapRoomWall(*room_, selectedWall_, distance, footprints_, kSnapPixels / scale_);
        flush = snap.itemId;
        distance = flush.empty() ? std::round(distance / 10.0) * 10.0 : snap.distance;
    }
    dragWallDistance_ = distance;
    auto moved = movedRoomWall(*room_, selectedWall_, distance);
    if (moved) {
        dragRoom_ = std::move(moved.value());
        dragNote_ = planSizeText(dragRoom_->width, dragRoom_->depth);
        QString step = planLengthText(distance);
        if (distance > 0) step.prepend(QLatin1Char('+'));
        dragNote_ += QStringLiteral("  (") + step + QLatin1Char(')');
        for (const auto& f : footprints_)
            if (f.itemId == flush) dragNote_ += QLatin1Char('\n') + tr("flush with %1").arg(QString::fromStdString(f.name));
    } else {
        dragRoom_.reset();
        dragNote_ = engineText(moved.error().message);
    }
    update();
}

void PlanCanvas::cancelWallDrag() {
    if (drag_ != Drag::Wall) return;
    drag_ = Drag::None;
    dragWallStarted_ = false;
    dragRoom_.reset();
    dragNote_.clear();
    update();
}

void PlanCanvas::updateHoverCursor(QPointF pos) {
    if (addKind_) return;
    const auto dims = dimensions();
    if (std::any_of(dims.begin(), dims.end(), [&](const auto& d) { return d.label.contains(pos); })) {
        setCursor(Qt::PointingHandCursor);
        return;
    }
    if (room_ && project::checkRoomSettings(*room_).ok()) {
        const geometry::Vec2 at = toProject(pos);
        if (planOpeningAt(*room_, at, 2.0 / scale_).empty() && planItemAt(footprints_, at).empty()) {
            if (const int wall = wallAt(*room_, at, 4.0 / scale_); wall >= 0) {
                const auto segs = project::roomWallSegments(*room_);
                const auto& n = segs[static_cast<std::size_t>(wall)].outward;
                setCursor(std::abs(n.y) >= std::abs(n.x) ? Qt::SizeVerCursor : Qt::SizeHorCursor);
                return;
            }
        }
    }
    unsetCursor();
}

/// Screen-only overlays: overlap warning, selected wall, dimensions, drag ghost and size.
void PlanCanvas::paintRoomEdits(QPainter& p) const {
    if (!room_ || !project::checkRoomSettings(*room_).ok()) return;
    const bool dragging = drag_ == Drag::Wall && dragWallStarted_;
    const project::RoomSettings& shown = dragging && dragRoom_ ? *dragRoom_ : *room_;
    const QColor field = palette().color(QPalette::Base);
    const bool dark = relativeLuminance(field) < 0.4;
    const QColor accent = dark ? QColor(255, 170, 60) : QColor(200, 95, 0);
    const QColor warn = dark ? QColor(255, 110, 110) : QColor(200, 30, 30);
    QFont font = p.font();
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(labelPixels()))));
    p.setFont(font);
    const QFontMetricsF fm(font);
    const auto quadPoly = [&](const std::array<geometry::Vec2, 4>& q) {
        QPolygonF poly;
        for (const auto& v : q) poly << toScreen(v);
        return poly;
    };
    const auto box = [&](QRectF r, const QColor& colour, const QString& text) {
        p.setPen(QPen(colour, 1));
        p.setBrush(field);
        p.drawRoundedRect(r, 3, 3);
        p.drawText(r, Qt::AlignCenter, text);
        p.setBrush(Qt::NoBrush);
    };

    // Items reaching into a wall.
    const auto overlaps = itemsOverlappingWalls(shown, footprints_);
    QStringList names;
    for (const auto& o : overlaps) {
        names << QString::fromStdString(o.name);
        for (const auto& f : footprints_)
            if (f.itemId == o.itemId) {
                p.setPen(QPen(warn, 2.0, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawRect(QRectF(toScreen({f.bounds.min.x, f.bounds.max.y}), toScreen({f.bounds.max.x, f.bounds.min.y})));
            }
    }
    if (!names.isEmpty()) {
        const QString text = fm.elidedText(tr("Overlaps a wall: %1").arg(names.join(QStringLiteral(", "))),
                                           Qt::ElideRight, width() - 20);
        box(QRectF(6, 6, fm.horizontalAdvance(text) + 12, fm.height() + 6), warn, text);
    }

    const int wall = selectedWall_;
    if (wall >= 0 && wall < static_cast<int>(shown.wallCount())) {
        const auto length = [](const project::RoomSettings& r, int w) { return project::roomWallLength(r, w); };
        if (dragging) { // ghost of where the wall was
            if (const auto q = project::roomWallFootprint(*room_, wall, 0.0, length(*room_, wall))) {
                p.setPen(QPen(dark ? QColor(190, 190, 190) : QColor(110, 110, 110), 1.2, Qt::DashLine));
                p.setBrush(QColor(128, 128, 128, 45));
                p.drawPolygon(quadPoly(*q));
                p.setBrush(Qt::NoBrush);
            }
        }
        if (const auto q = project::roomWallFootprint(shown, wall, 0.0, length(shown, wall))) {
            p.setPen(QPen(accent, 2.2));
            p.setBrush(QColor(255, 180, 70, shown.openings.empty() ? 80 : 40));
            p.drawPolygon(quadPoly(*q));
            p.setBrush(Qt::NoBrush);
        }
    }

    for (const auto& d : dimensions()) {
        p.setPen(QPen(accent, 1));
        p.drawLine(d.from, d.to);
        const QPointF along = d.to - d.from;
        const double len = std::hypot(along.x(), along.y());
        if (len > 0) {
            const QPointF tick(-along.y() / len * 5, along.x() / len * 5);
            p.drawLine(d.from - tick, d.from + tick);
            p.drawLine(d.to - tick, d.to + tick);
        }
        box(d.label, accent, planLengthText(d.value));
    }

    if (dragging && !dragNote_.isEmpty()) {
        const bool refused = !dragRoom_;
        const QRectF text = fm.boundingRect(QRectF(0, 0, std::max(200.0, width() * 0.6), height()),
                                            Qt::AlignCenter | Qt::TextWordWrap, dragNote_);
        QRectF r(0, 0, text.width() + 16, text.height() + 10);
        const auto segs = project::roomWallSegments(shown);
        const auto& s = segs[static_cast<std::size_t>(wall)];
        // Inside the room, next to the middle of the wall.
        const QPointF mid = toScreen({(s.a.x + s.b.x) / 2, (s.a.y + s.b.y) / 2});
        const QPointF inward(-s.outward.x, s.outward.y);
        r.moveCenter(mid + QPointF(inward.x() * (r.width() / 2 + 12), inward.y() * (r.height() / 2 + 12)));
        r.moveLeft(std::clamp(r.left(), 2.0, std::max(2.0, width() - r.width() - 2)));
        r.moveTop(std::clamp(r.top(), 2.0, std::max(2.0, height() - r.height() - 2)));
        p.setPen(QPen(refused ? warn : accent, 1.5));
        p.setBrush(field);
        p.drawRoundedRect(r, 4, 4);
        p.drawText(r, Qt::AlignCenter | Qt::TextWordWrap, dragNote_);
        p.setBrush(Qt::NoBrush);
    }
}

void PlanCanvas::render(QPainter& p, double scale, QPointF origin, double textPixels, bool interactive) const {
    const QTransform world(scale, 0, 0, -scale, origin.x(), origin.y());
    auto map = [&](double x, double y) { return world.map(QPointF(x, y)); };
    p.setRenderHint(QPainter::Antialiasing, true);
    // On screen in a dark theme the plan uses light ink on the dark field colour; exports and
    // light themes keep the printed colours.
    const QColor field = palette().color(QPalette::Base);
    const bool dark = interactive && relativeLuminance(field) < 0.4;
    const auto ink = [dark, &field](QColor light, double onDark) {
        return dark ? mixColors(QColor(235, 235, 235), field, onDark) : light;
    };
    QFont font = p.font();
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(textPixels))));
    p.setFont(font);
    const QFontMetricsF fm(font);

    // Footprints as they are drawn (the dragged one moved by the snapped delta).
    std::vector<PlanFootprint> shown = footprints_;
    const geometry::Vec2 moveBy = (interactive && drag_ == Drag::Move && snap_) ? snap_->delta : geometry::Vec2{};
    for (auto& f : shown)
        if (f.itemId == dragItem_ && (moveBy.x != 0 || moveBy.y != 0)) {
            f.bounds = {f.bounds.min + moveBy, f.bounds.max + moveBy};
            for (auto& poly : f.outlines) poly = geometry::translated(poly, moveBy);
        }

    // Room: walls (with thickness, outside the interior), openings, hidden walls dashed.
    const bool hasRoom = room_ && project::checkRoomSettings(*room_).ok();
    if (hasRoom) {
        project::RoomSettings shownRoom = interactive && drag_ == Drag::Wall && dragRoom_ ? *dragRoom_ : *room_;
        if (interactive && drag_ == Drag::Opening)
            for (auto& o : shownRoom.openings)
                if (o.id == dragOpening_) o.offset = dragOpeningOffset_;
        const auto toPoly = [&](const std::array<geometry::Vec2, 4>& q) {
            QPolygonF poly;
            for (const auto& v : q) poly << map(v.x, v.y);
            return poly;
        };
        const QColor wallInk = ink(QColor(60, 60, 60), 0.2);
        const QColor hatchInk = ink(QColor(150, 150, 150), 0.55);
        const auto shapes = planRoomShapes(shownRoom);
        for (const auto& piece : shapes.pieces) {
            p.setPen(QPen(piece.hidden ? ink(QColor(150, 150, 150), 0.6) : wallInk, 1.2,
                          piece.hidden ? Qt::DashLine : Qt::SolidLine));
            p.setBrush(piece.hidden ? Qt::NoBrush : QBrush(hatchInk, Qt::BDiagPattern));
            p.drawPolygon(toPoly(piece.corners));
        }
        // The inner room outline (also the only wall drawing when the thickness is 0).
        QPolygonF inner;
        for (const auto& v : shownRoom.interior()) inner << map(v.x, v.y);
        p.setPen(QPen(wallInk, 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(inner);
        const QColor openInk = dark ? QColor(150, 200, 255) : QColor(30, 100, 190);
        for (const auto& o : shapes.openings) {
            const bool sel = o.id == selectedOpening_;
            const QColor col = sel ? (dark ? QColor(255, 170, 60) : QColor(220, 110, 0)) : openInk;
            const QPolygonF q = toPoly(o.corners);
            p.setPen(QPen(col, sel ? 2.2 : 1.2, o.hidden ? Qt::DashLine : Qt::SolidLine));
            p.setBrush(QBrush(sel ? QColor(255, 190, 90, 90) : QColor(120, 180, 240, 60)));
            p.drawPolygon(q);
            p.setBrush(Qt::NoBrush);
            const QPointF a = map(o.start.x, o.start.y), b = map(o.end.x, o.end.y);
            if (o.kind == project::RoomOpening::Kind::Window) {
                // Glass: a centre line between the inner and outer face lines.
                p.drawLine((q[0] + q[3]) / 2.0, (q[1] + q[2]) / 2.0);
            } else {
                // Door leaf hinged at the start of the opening, open 90 degrees into the room, and its swing.
                const double w = std::hypot(o.end.x - o.start.x, o.end.y - o.start.y);
                const geometry::Vec2 tip{o.start.x + o.inward.x * w, o.start.y + o.inward.y * w};
                const QPointF t = map(tip.x, tip.y);
                p.drawLine(a, t);
                const double a0 = std::atan2(-(b.y() - a.y()), b.x() - a.x()) * 180.0 / 3.14159265358979323846;  // end of opening
                const double a1 = std::atan2(-(t.y() - a.y()), t.x() - a.x()) * 180.0 / 3.14159265358979323846;  // leaf tip
                double sweep = a1 - a0;
                while (sweep > 180) sweep -= 360;
                while (sweep < -180) sweep += 360;
                const double r = w * scale;
                p.drawArc(QRectF(a.x() - r, a.y() - r, 2 * r, 2 * r), static_cast<int>(std::lround(a0 * 16)),
                          static_cast<int>(std::lround(sweep * 16)));
            }
        }
    }

    // Items.
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const bool selected = isSelected(shown[i].itemId);
        QPainterPath path = paths_[i];
        if (shown[i].itemId == dragItem_ || (selected && isSelected(dragItem_))) path.translate(moveBy.x, moveBy.y);
        p.setPen(QPen(selected ? (dark ? QColor(110, 170, 255) : QColor(20, 90, 200)) : ink(QColor(40, 40, 40), 0.1),
                      selected ? 2.2 : 1.2));
        p.setBrush(dark ? mixColors(selected ? QColor(60, 110, 190) : QColor(150, 130, 100), field, 0.35)
                        : (selected ? QColor(200, 220, 250) : QColor(235, 225, 205)));
        p.drawPath(world.map(path));
    }
    p.setBrush(Qt::NoBrush);

    // Snap guides.
    if (interactive && drag_ == Drag::Move && snap_) {
        p.setPen(QPen(QColor(230, 60, 60), 1, Qt::DashLine));
        if (snap_->guideX) {
            const double x = map(*snap_->guideX, 0).x();
            p.drawLine(QPointF(x, 0), QPointF(x, height()));
        }
        if (snap_->guideY) {
            const double y = map(0, *snap_->guideY).y();
            p.drawLine(QPointF(0, y), QPointF(width(), y));
        }
    }

    // Names and sizes at the centre of each footprint.
    p.setPen(ink(QColor(20, 20, 20), 0.0));
    for (const auto& f : shown) {
        if (f.bounds.empty()) continue;
        const QPointF c = map(f.bounds.center().x, f.bounds.center().y);
        const QString name = QString::fromStdString(f.name);
        const QString size = planSizeText(f.bounds.width(), f.bounds.height());
        // Kept inside the footprint, so neighbours stay readable: down to 60 % of the text size,
        // then the name is shortened in the middle (its number stays) and the size left out.
        const double room = f.bounds.width() * scale * 0.94;
        const double widest = std::max(fm.horizontalAdvance(name), fm.horizontalAdvance(size));
        const double k = widest > 0 ? std::clamp(room / widest, 0.6, 1.0) : 1.0;
        const QString shownName = fm.elidedText(name, Qt::ElideMiddle, room / k);
        p.save();
        p.translate(c);
        p.scale(k, k);
        p.drawText(QPointF(-fm.horizontalAdvance(shownName) / 2, -2), shownName);
        if (fm.horizontalAdvance(size) * k <= room + 0.5)
            p.drawText(QPointF(-fm.horizontalAdvance(size) / 2, fm.ascent()), size);
        p.restore();
    }

    // Gaps along X.
    const double tick = textPixels * 0.4;
    p.setPen(QPen(dark ? QColor(110, 210, 150) : QColor(0, 120, 60), 1));
    for (const auto& g : planGapsX(shown, interactive && drag_ == Drag::Wall && dragRoom_ ? dragRoom_ : room_))
        dimension(p, map(g.fromX, g.y), map(g.toX, g.y), planLengthText(g.gap()), tick);

    // Overall dimensions of all items: width below, depth on the left.
    const geometry::Rect2 ext = planExtents(shown);
    if (!ext.empty()) {
        p.setPen(QPen(dark ? QColor(160, 160, 240) : QColor(60, 60, 140), 1));
        const double off = textPixels * 2.2;
        const QPointF bl = map(ext.min.x, ext.min.y), br = map(ext.max.x, ext.min.y), tl = map(ext.min.x, ext.max.y);
        dimension(p, bl + QPointF(0, off), br + QPointF(0, off), planLengthText(ext.width()), tick);
        dimension(p, bl - QPointF(off, 0), tl - QPointF(off, 0), planLengthText(ext.height()), tick);
    }
}

void PlanCanvas::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Base));
    render(p, scale_, origin_, labelPixels(), true);
    paintRoomEdits(p);
    if (footprints_.empty()) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(rect(), Qt::AlignCenter, tr("No generated items to show."));
    }
}

void PlanCanvas::mousePressEvent(QMouseEvent* event) {
    if (drag_ == Drag::Wall && event->button() != Qt::LeftButton) return; // one gesture at a time
    pressPos_ = lastPos_ = event->position();
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        closeDimensionEditor();
        drag_ = Drag::Pan;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (event->button() != Qt::LeftButton || drag_ == Drag::Wall) return;
    for (const auto& d : dimensions())
        if (d.label.contains(event->position())) {
            openDimensionEditor(d.kind);
            return;
        }
    closeDimensionEditor();
    if (room_ && project::checkRoomSettings(*room_).ok()) {
        const geometry::Vec2 at = toProject(event->position());
        if (addKind_) {
            if (const auto hit = planWallAt(*room_, at, 6.0 / scale_)) emit wallClicked(hit->wall, hit->offset);
            return;
        }
        const std::string opening = planOpeningAt(*room_, at, 2.0 / scale_);
        if (!opening.empty()) {
            const auto it = std::find_if(room_->openings.begin(), room_->openings.end(),
                                         [&](const auto& o) { return o.id == opening; });
            const auto segs = project::roomWallSegments(*room_);
            const auto& seg = segs[static_cast<std::size_t>(it->wall)];
            const double u = (at.x - seg.a.x) * seg.dir.x + (at.y - seg.a.y) * seg.dir.y;
            drag_ = Drag::Opening;
            dragOpening_ = opening;
            dragOpeningGrab_ = u - it->offset;
            dragOpeningOffset_ = it->offset;
            if (selectedWall_ >= 0) {
                selectedWall_ = -1;
                emit wallSelected(-1);
            }
            selectedOpening_ = opening;
            emit openingSelected(QString::fromStdString(opening));
            update();
            return;
        }
    }
    if (!selectedOpening_.empty()) {
        selectedOpening_.clear();
        emit openingSelected(QString());
    }
    // A wall, unless an item is right under the cursor.
    if (room_ && project::checkRoomSettings(*room_).ok() && !(event->modifiers() & Qt::ControlModifier)) {
        const geometry::Vec2 at = toProject(event->position());
        if (planItemAt(footprints_, at).empty()) {
            if (const int wall = wallAt(*room_, at, 4.0 / scale_); wall >= 0) {
                emit itemClicked(QString());
                selectedWall_ = wall;
                drag_ = Drag::Wall;
                dragWallStarted_ = false;
                dragWallDistance_ = 0.0;
                setFocus();
                emit wallSelected(wall);
                update();
                return;
            }
        }
    }
    if (selectedWall_ >= 0) {
        selectedWall_ = -1;
        emit wallSelected(-1);
        update();
    }
    const std::string id = planItemAt(footprints_, toProject(event->position()), 3.0 / scale_);
    if ((event->modifiers() & Qt::ControlModifier) && !id.empty()) {
        emit itemToggled(QString::fromStdString(id));
        return;
    }
    // Pressing on an item of a multi-selection keeps the selection (the drag moves all of it).
    if (!(isSelected(id) && !extraSelected_.empty())) emit itemClicked(QString::fromStdString(id));
    if (!id.empty()) {
        drag_ = Drag::Move;
        dragItem_ = id;
        snap_.reset();
    }
}

void PlanCanvas::mouseMoveEvent(QMouseEvent* event) {
    const QPointF pos = event->position();
    if (drag_ == Drag::None) {
        updateHoverCursor(pos);
    } else if (drag_ == Drag::Wall) {
        if (!dragWallStarted_ && (pos - pressPos_).manhattanLength() < 3) return; // a click, not a drag yet
        dragWallStarted_ = true;
        updateWallDrag(pos, event->modifiers());
    } else if (drag_ == Drag::Pan) {
        origin_ += pos - lastPos_;
        lastPos_ = pos;
        update();
    } else if (drag_ == Drag::Opening && room_) {
        const geometry::Vec2 at = toProject(pos);
        const auto it = std::find_if(room_->openings.begin(), room_->openings.end(),
                                     [&](const auto& o) { return o.id == dragOpening_; });
        if (it == room_->openings.end()) return;
        const auto segs = project::roomWallSegments(*room_);
        const auto& seg = segs[static_cast<std::size_t>(it->wall)];
        const double u = (at.x - seg.a.x) * seg.dir.x + (at.y - seg.a.y) * seg.dir.y;
        dragOpeningOffset_ = clampOpeningOffset(*room_, dragOpening_, std::round(u - dragOpeningGrab_));
        update();
    } else if (drag_ == Drag::Move) {
        if ((pos - pressPos_).manhattanLength() < 3 && !snap_) return; // a click, not a drag yet
        const QPointF d = (pos - pressPos_) / scale_;
        snap_ = snapPlanMove(footprints_, dragItem_, {d.x(), -d.y()}, kSnapPixels / scale_, room_);
        update();
    }
}

void PlanCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && room_ && !addKind_) {
        const std::string opening = planOpeningAt(*room_, toProject(event->position()), 2.0 / scale_);
        if (!opening.empty()) {
            emit openingDoubleClicked(QString::fromStdString(opening));
            return;
        }
    }
    QWidget::mouseDoubleClickEvent(event);
}

void PlanCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (drag_ == Drag::Wall && event->button() != Qt::LeftButton) return;
    if (drag_ == Drag::Wall) {
        const bool move = dragWallStarted_ && dragWallDistance_ != 0.0;
        const double distance = dragWallDistance_;
        const int wall = selectedWall_;
        cancelWallDrag(); // ends the drag; the room itself only changes through the request
        if (move) emit wallMoveRequested(wall, distance);
    }
    if (drag_ == Drag::Opening && room_) {
        const auto it = std::find_if(room_->openings.begin(), room_->openings.end(),
                                     [&](const auto& o) { return o.id == dragOpening_; });
        if (it != room_->openings.end() && std::abs(it->offset - dragOpeningOffset_) > 1e-9)
            emit openingMoveRequested(QString::fromStdString(dragOpening_), dragOpeningOffset_);
    }
    if (drag_ == Drag::Move && snap_ && (snap_->delta.x != 0 || snap_->delta.y != 0))
        emit moveRequested(QString::fromStdString(dragItem_), snap_->delta.x, snap_->delta.y);
    drag_ = Drag::None;
    dragItem_.clear();
    dragOpening_.clear();
    snap_.reset();
    if (addKind_) setCursor(Qt::CrossCursor);
    else unsetCursor();
    update();
}

void PlanCanvas::wheelEvent(QWheelEvent* event) {
    const double steps = event->angleDelta().y() / 120.0;
    if (steps == 0 || drag_ == Drag::Wall) return;
    closeDimensionEditor();
    const QPointF at = event->position();
    const double next = std::clamp(scale_ * std::pow(1.2, steps), 0.005, 50.0);
    origin_ = at + (origin_ - at) * (next / scale_);
    scale_ = next;
    update();
}

void PlanCanvas::resizeEvent(QResizeEvent*) {
    if (!fitted_) fitToView();
}

bool PlanCanvas::exportSvg(const QString& path, const QString& title) const {
    geometry::Rect2 r = contentRect();
    if (r.empty()) return false;
    const double textMm = std::clamp(std::max(r.width(), r.height()) / 80.0, 8.0, 60.0);
    r = r.inflated(textMm * 4); // overall dimension lines and labels
    QSvgGenerator svg;
    svg.setFileName(path);
    svg.setTitle(title);
    svg.setDescription(tr("FurnitureOS plan, 1 unit = 1 mm"));
    const QSize size(static_cast<int>(std::ceil(r.width())), static_cast<int>(std::ceil(r.height())));
    svg.setSize(size);
    svg.setViewBox(QRect(QPoint(0, 0), size));
    svg.setResolution(25); // ~1 unit per mm when printed
    QPainter p;
    if (!p.begin(&svg)) return false;
    p.fillRect(QRectF(QPointF(0, 0), QSizeF(size)), Qt::white);
    render(p, 1.0, QPointF(-r.min.x, r.max.y), textMm, false);
    const bool ok = p.end();
    return ok && QFileInfo(path).size() > 0;
}

} // namespace fos::app::gui
