// SPDX-License-Identifier: AGPL-3.0-only
// Navigation, animated transitions, hover highlight, view cube, active tool and display
// options of ViewportWidget (the contract part and the events are in viewport_widget.cpp).
#include "fos/viewport/viewport_widget.hpp"

#include "view_cube_overlay.hpp"
#include "widget_impl.hpp"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace fos::viewport {

namespace {
QVector3D toVec(const QColor& c) { return QVector3D(float(c.redF()), float(c.greenF()), float(c.blueF())); }
QColor mix(const QColor& a, const QColor& b, double t) {
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}
bool isDark(const QColor& c) { return c.lightness() < 128; }
} // namespace

// --- Impl helpers ------------------------------------------------------------------------

geometry::Aabb ViewportWidget::Impl::selectedBounds() const {
    geometry::Aabb b;
    for (std::size_t i = 0; i < scene.parts().size(); ++i)
        if (scene.isVisible(i) && scene.isSelected(i))
            b.expand(geometry::Aabb::fromSize(scene.parts()[i].size).transformed(scene.parts()[i].world));
    return b;
}

QColor ViewportWidget::Impl::backgroundColor(const QPalette& palette) const {
    if (gradient) return mix(gradient->first, gradient->second, 0.5);
    if (background && background->isValid()) return *background;
    // Light palettes keep the established light grey; dark palettes use their base colour.
    const QColor base = palette.color(QPalette::Base);
    if (isDark(base)) return base;
    return QColor(detail::kBackgroundR, detail::kBackgroundG, detail::kBackgroundB);
}

std::pair<QColor, QColor> ViewportWidget::Impl::gridColors(const QPalette& palette) const {
    const QColor bg = backgroundColor(palette);
    const QColor ink = isDark(bg) ? QColor(Qt::white) : QColor(Qt::black);
    const QColor minor = gridMinor && gridMinor->isValid() ? *gridMinor : mix(bg, ink, 0.12);
    const QColor major = gridMajor && gridMajor->isValid() ? *gridMajor : mix(bg, ink, 0.28);
    return {minor, major};
}

detail::RenderStyle ViewportWidget::Impl::renderStyle(const QPalette& palette) const {
    detail::RenderStyle s;
    const QColor bg = backgroundColor(palette);
    s.background = toVec(bg);
    if (gradient) {
        s.backgroundTop = toVec(gradient->first);
        s.backgroundBottom = toVec(gradient->second);
        s.gradient = true;
    }
    if (isDark(bg)) {
        s.wireEdge = QVector3D(0.82f, 0.84f, 0.88f);
        s.edge = QVector3D(0.12f, 0.11f, 0.10f);
    }
    s.hover = toVec(palette.color(QPalette::Highlight));
    s.showGrid = display.showGrid;
    s.showTriad = display.showAxisTriad;
    s.xray = display.xray;
    s.groundShadow = display.groundShadow;
    return s;
}

// --- Setup, cursor, tool -------------------------------------------------------------------

void ViewportWidget::initNavigation() {
    d->animTimer = new QTimer(this);
    d->animTimer->setInterval(15);
    connect(d->animTimer, &QTimer::timeout, this, [this] {
        const double t = d->animMs > 0 ? double(d->animClock.elapsed()) / d->animMs : 1.0;
        if (t >= 1.0) {
            d->camera = d->animTo;
            d->animTimer->stop();
        } else {
            d->camera = Camera::interpolate(d->animFrom, d->animTo, easeInOut(t));
        }
        d->camera.setViewportSize(width(), height());
        update();
    });
}

void ViewportWidget::restoreCursor() {
    if (d->measuring) setCursor(Qt::CrossCursor);
    else if (d->tool) setCursor(d->tool->cursor());
    else unsetCursor();
}

void ViewportWidget::setActiveTool(ViewportTool* tool) {
    if (tool == d->tool) return;
    d->camera.setViewportSize(width(), height());
    if (d->tool) {
        ToolContext ctx(*this, d->camera, d->scene);
        d->tool->deactivated(ctx);
    }
    if (d->toolOwnsDrag) {
        d->toolOwnsDrag = false;
        d->dragButton = Qt::NoButton;
        d->dragging = false;
    }
    d->tool = tool;
    if (tool) {
        setMeasureMode(false);
        cancelResizeDrag();
        d->hoveredHandle.reset();
        ToolContext ctx(*this, d->camera, d->scene);
        tool->activated(ctx);
    }
    restoreCursor();
    update();
    emit activeToolChanged(tool);
}

ViewportTool* ViewportWidget::activeTool() const { return d->tool; }

const Scene& ViewportWidget::scene() const { return d->scene; }

// --- Animated camera ----------------------------------------------------------------------

void ViewportWidget::animateTo(const Camera& target) {
    d->camera.setViewportSize(width(), height());
    Camera to = target;
    to.setViewportSize(width(), height());
    d->updateSceneBounds();
    d->gridDirty = true;
    // Hidden widgets (and tests) jump: there is nothing to watch.
    if (d->animMs <= 0 || !isVisible()) {
        d->animTimer->stop();
        d->camera = to;
        update();
        return;
    }
    d->animFrom = d->camera;
    d->animTo = to;
    d->animClock.start();
    d->animTimer->start();
}

void ViewportWidget::stopAnimation() {
    if (d->animTimer && d->animTimer->isActive()) d->animTimer->stop(); // keep the current camera
}

bool ViewportWidget::isAnimating() const { return d->animTimer && d->animTimer->isActive(); }

void ViewportWidget::setAnimationDuration(int ms) { d->animMs = std::max(ms, 0); }
int ViewportWidget::animationDuration() const { return d->animMs; }

void ViewportWidget::animateViewPreset(ViewPreset preset) {
    static constexpr std::pair<ViewPreset, Camera::Preset> map[] = {
        {ViewPreset::Front, Camera::Preset::Front}, {ViewPreset::Back, Camera::Preset::Back},
        {ViewPreset::Left, Camera::Preset::Left},   {ViewPreset::Right, Camera::Preset::Right},
        {ViewPreset::Top, Camera::Preset::Top},     {ViewPreset::Bottom, Camera::Preset::Bottom},
        {ViewPreset::Isometric, Camera::Preset::Isometric}};
    Camera c = d->camera;
    c.setViewportSize(width(), height());
    for (const auto& [p, cp] : map)
        if (p == preset) c.setPreset(cp);
    c.fit(d->scene.visibleBounds());
    animateTo(c);
}

void ViewportWidget::animateViewDirection(geometry::Vec3 towardViewer) {
    const auto yp = yawPitchFor(towardViewer, d->camera.yaw());
    if (!yp) return;
    Camera c = d->camera;
    c.setViewportSize(width(), height());
    c.setOrientation(yp->first, yp->second);
    c.fit(d->scene.visibleBounds());
    animateTo(c);
}

void ViewportWidget::zoomExtents() {
    Camera c = d->camera;
    c.setViewportSize(width(), height());
    c.fit(d->scene.visibleBounds());
    animateTo(c);
}

void ViewportWidget::zoomToSelection() {
    const geometry::Aabb b = d->selectedBounds();
    if (b.empty()) {
        zoomExtents();
        return;
    }
    Camera c = d->camera;
    c.setViewportSize(width(), height());
    c.fit(b);
    animateTo(c);
}

// --- Options and colours -------------------------------------------------------------------

void ViewportWidget::setNavigationOptions(const NavigationOptions& options) { d->nav = options; }
NavigationOptions ViewportWidget::navigationOptions() const { return d->nav; }

void ViewportWidget::setDisplayOptions(const DisplayOptions& options) {
    const bool hoverOff = d->display.hoverHighlight && !options.hoverHighlight;
    d->display = options;
    if (hoverOff) setHoveredPart(std::nullopt);
    if (!options.showViewCube) d->cubeHover.reset();
    d->stateDirty = true;
    d->gridDirty = true;
    update();
}

DisplayOptions ViewportWidget::displayOptions() const { return d->display; }

void ViewportWidget::setBackgroundColor(const QColor& color) {
    d->background = color.isValid() ? std::optional<QColor>(color) : std::nullopt;
    d->gridDirty = true;
    update();
}

void ViewportWidget::setGridColors(const QColor& minor, const QColor& major) {
    d->gridMinor = minor.isValid() ? std::optional<QColor>(minor) : std::nullopt;
    d->gridMajor = major.isValid() ? std::optional<QColor>(major) : std::nullopt;
    d->gridDirty = true;
    update();
}

void ViewportWidget::setBackgroundGradient(const QColor& top, const QColor& bottom) {
    if (top.isValid() && bottom.isValid()) d->gradient = std::pair{top, bottom};
    else d->gradient.reset();
    d->gridDirty = true;
    update();
}

QColor ViewportWidget::backgroundColor() const { return d->backgroundColor(palette()); }

void ViewportWidget::setViewCubeLabels(const QStringList& labels) {
    if (labels.size() != 6) return;
    d->cubeLabels = labels;
    update();
}

GridSpacing ViewportWidget::gridSpacing() const {
    d->camera.setViewportSize(width(), height());
    return adaptiveGridSpacing(d->camera.pixelsPerMm());
}

void ViewportWidget::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
        d->gridDirty = true;
        update();
    }
    QOpenGLWidget::changeEvent(event);
}

void ViewportWidget::updateGrid() {
    const GridSpacing spacing = adaptiveGridSpacing(d->camera.pixelsPerMm());
    d->gridSpacing = spacing;
    // The window of a narrowed grid follows the target in steps of 20 major cells.
    const double cell = spacing.major * 20;
    const geometry::Vec3 focus{std::round(d->camera.target().x / cell) * cell,
                               std::round(d->camera.target().y / cell) * cell, 0};
    if (!d->gridDirty && d->gridKeySpacing == spacing && d->gridKeyFocus == focus) return;
    const auto [minor, major] = d->gridColors(palette());
    d->renderer.setGrid(gridLines(d->gridExtent(), spacing, focus), toVec(minor), toVec(major));
    d->gridKeySpacing = spacing;
    d->gridKeyFocus = focus;
    d->gridDirty = false;
}

// --- Hover, pivot, view cube --------------------------------------------------------------

std::string ViewportWidget::hoveredPart() const {
    return d->hoveredPart && *d->hoveredPart < d->scene.parts().size() ? d->scene.parts()[*d->hoveredPart].id
                                                                       : std::string();
}

void ViewportWidget::setHoveredPart(std::optional<std::size_t> index) {
    if (!d->display.hoverHighlight) index.reset();
    if (index == d->hoveredPart) return;
    d->hoveredPart = index;
    d->stateDirty = true;
    update();
    emit hoveredPartChanged(QString::fromStdString(hoveredPart()));
}

void ViewportWidget::updateHover(const QPoint& position) {
    QMouseEvent move(QEvent::MouseMove, QPointF(position), mapToGlobal(QPointF(position)), Qt::NoButton, Qt::NoButton,
                     Qt::NoModifier);
    d->camera.setViewportSize(width(), height());
    hoverMove(&move);
}

void ViewportWidget::hoverMove(QMouseEvent* event) {
    const QPoint pos = event->position().toPoint();
    const auto cube = viewCubeAt(pos);
    if (cube != d->cubeHover) {
        d->cubeHover = cube;
        update();
    }
    if (cube) {
        setHoveredPart(std::nullopt);
        setCursor(Qt::PointingHandCursor);
        return;
    }
    restoreCursor();
    if (d->tool) {
        ToolContext ctx(*this, d->camera, d->scene);
        const QPointF p = event->position();
        const ToolMouseEvent te{p, Qt::NoButton, event->buttons(), event->modifiers(), d->camera.rayThroughPixel(p.x(), p.y())};
        if (d->tool->mouseMove(ctx, te)) {
            setHoveredPart(std::nullopt);
            return;
        }
    } else if (d->measuring) {
        updateHoverSnap(pos);
        setHoveredPart(std::nullopt);
        return;
    } else if (const auto dim = dimensionAt(pos); dim || d->hoveredDimension) {
        if (dim != d->hoveredDimension) {
            d->hoveredDimension = dim;
            update();
        }
        if (dim) {
            setCursor(Qt::PointingHandCursor);
            setHoveredPart(std::nullopt);
            return;
        }
    }
    if (!d->tool && !d->measuring && d->target) {
        const auto hovered = handleAt(pos);
        if (hovered != d->hoveredHandle) {
            d->hoveredHandle = hovered;
            update();
        }
        if (hovered) {
            setCursor(Qt::PointingHandCursor);
            setHoveredPart(std::nullopt);
            return;
        }
    }
    if (!d->display.hoverHighlight) return;
    const auto ray = d->camera.rayThroughPixel(pos.x() + 0.5, pos.y() + 0.5);
    setHoveredPart(d->scene.pick(ray));
}

std::optional<geometry::Vec3> ViewportWidget::orbitPivotAt(QPointF position) const {
    switch (d->nav.pivot) {
    case OrbitPivot::Target: return std::nullopt;
    case OrbitPivot::Selection: return d->selectionCenter();
    case OrbitPivot::Cursor: break;
    }
    d->camera.setViewportSize(width(), height());
    if (const auto hit = d->scene.pickHit(d->camera.rayThroughPixel(position.x(), position.y()))) return hit->point;
    return d->selectionCenter();
}

std::optional<ViewCubeRegion> ViewportWidget::viewCubeAt(const QPoint& position) const {
    if (!d->display.showViewCube) return std::nullopt;
    const QPointF c = d->cubeCentre(width());
    const double u = (position.x() + 0.5 - c.x()) / Impl::kCubeHalf;
    const double v = -(position.y() + 0.5 - c.y()) / Impl::kCubeHalf;
    if (std::abs(u) > 2 || std::abs(v) > 2) return std::nullopt;
    return viewCubeHit(d->camera.basis(), u, v);
}

void ViewportWidget::paintNavigationOverlays(QPainter& painter) {
    const auto basis = d->camera.basis();
    if (d->display.showAxisTriad) detail::paintTriadLabels(painter, basis, height());
    if (!d->display.showViewCube) return;
    const QPalette pal = palette();
    const detail::ViewCubeColors colors{pal.color(QPalette::Button), pal.color(QPalette::Mid),
                                        pal.color(QPalette::ButtonText), pal.color(QPalette::Highlight)};
    detail::paintViewCube(painter, basis, d->cubeCentre(width()), Impl::kCubeHalf, d->cubeHover, d->cubeLabels, colors);
}

} // namespace fos::viewport
