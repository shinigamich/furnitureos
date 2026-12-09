// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/viewport/viewport_widget.hpp"

#include "fos/core/log.hpp"
#include "fos/viewport/camera.hpp"
#include "fos/viewport/scene.hpp"
#include "gl_renderer.hpp"
#include "dimension_overlay.hpp"
#include "handle_overlay.hpp"
#include "measure_overlay.hpp"
#include "widget_impl.hpp"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QShowEvent>
#include <QSurfaceFormat>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace fos::viewport {

namespace {
/// A press-release with less movement than this (logical pixels, Manhattan) is a click.
constexpr int kClickThreshold = 4;

Camera::Preset toCameraPreset(ViewPreset p) {
    switch (p) {
    case ViewPreset::Front: return Camera::Preset::Front;
    case ViewPreset::Back: return Camera::Preset::Back;
    case ViewPreset::Left: return Camera::Preset::Left;
    case ViewPreset::Right: return Camera::Preset::Right;
    case ViewPreset::Top: return Camera::Preset::Top;
    case ViewPreset::Bottom: return Camera::Preset::Bottom;
    case ViewPreset::Isometric: break;
    }
    return Camera::Preset::Isometric;
}
} // namespace

ViewportWidget::ViewportWidget(QWidget* parent) : QOpenGLWidget(parent), d(std::make_unique<Impl>()) {
    QSurfaceFormat fmt = format();
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8); // section caps
    fmt.setSamples(4);
    setFormat(fmt);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(64, 64);
    // Hover highlight, view-cube hover, snapping and tools all need moves without a button.
    setMouseTracking(true);
    d->updateSceneBounds();
    initNavigation();
}

ViewportWidget::~ViewportWidget() {
    if (d->glInitialized && context()) {
        makeCurrent();
        d->renderer.destroy();
        doneCurrent();
    }
}

void ViewportWidget::setModel(const domain::Model& model, bool fit) {
    d->scene.setModel(model);
    d->hoveredPart.reset();
    d->gridDirty = true;
    d->updateSceneBounds();
    d->geometryDirty = d->stateDirty = true;
    if (fit) fitAll();
    update();
}

void ViewportWidget::setRoom(std::vector<RoomDisplaySolid> solids, bool hideFacingWalls) {
    geometry::Aabb b;
    for (const auto& s : solids) b.expand(geometry::bounds(s.mesh));
    d->roomBounds = b;
    d->updateSceneBounds();
    d->renderer.setRoom(std::move(solids), hideFacingWalls);
    update();
}

void ViewportWidget::setSelection(const std::vector<std::string>& partIds) {
    d->scene.setSelected(partIds);
    d->stateDirty = true;
    update();
}

void ViewportWidget::setHiddenParts(const std::vector<std::string>& partIds) {
    d->scene.setHidden(partIds);
    d->stateDirty = true;
    update();
}

void ViewportWidget::setIsolatedParts(const std::vector<std::string>& partIds) {
    d->scene.setIsolated(partIds);
    d->stateDirty = true;
    update();
}

void ViewportWidget::setViewPreset(ViewPreset preset) {
    stopAnimation();
    d->camera.setPreset(toCameraPreset(preset));
    fitAll();
}

void ViewportWidget::setProjection(Projection projection) {
    d->camera.setProjection(projection == Projection::Perspective ? CameraProjection::Perspective
                                                                  : CameraProjection::Orthographic);
    update();
}

Projection ViewportWidget::projection() const {
    return d->camera.projection() == CameraProjection::Perspective ? Projection::Perspective
                                                                   : Projection::Orthographic;
}

void ViewportWidget::setDisplayMode(DisplayMode mode) {
    d->mode = mode;
    update();
}

DisplayMode ViewportWidget::displayMode() const { return d->mode; }

void ViewportWidget::fitAll() {
    stopAnimation();
    d->camera.setViewportSize(width(), height());
    d->camera.fit(d->scene.visibleBounds());
    update();
}

std::string ViewportWidget::partAt(const QPoint& position) const {
    d->camera.setViewportSize(width(), height());
    // Sample at the pixel centre.
    const auto ray = d->camera.rayThroughPixel(position.x() + 0.5, position.y() + 0.5);
    const auto hit = d->scene.pick(ray);
    return hit ? d->scene.parts()[*hit].id : std::string();
}

const Camera& ViewportWidget::camera() const {
    d->camera.setViewportSize(width(), height());
    return d->camera;
}

void ViewportWidget::setCamera(const Camera& camera) {
    stopAnimation();
    d->camera = camera;
    d->updateSceneBounds();
    update();
}

void ViewportWidget::setMeasureMode(bool on) {
    if (d->measuring == on) return;
    d->measuring = on;
    d->measurePoints.clear();
    d->hover.reset();
    d->handleDrag.reset();
    d->hoveredHandle.reset();
    if (d->dragButton == Qt::LeftButton && !d->dragging) d->dragButton = Qt::NoButton;
    if (on) {
        setCursor(Qt::CrossCursor);
    } else {
        restoreCursor();
    }
    update();
    emit measureModeChanged(on);
    emit measurementChanged();
}

bool ViewportWidget::measureMode() const { return d->measuring; }

void ViewportWidget::cancelMeasurement() {
    if (d->measurePoints.empty()) return;
    d->measurePoints.clear();
    update();
    emit measurementChanged();
}

std::vector<SnapPoint> ViewportWidget::measurePoints() const { return d->measurePoints; }

std::optional<Measurement> ViewportWidget::measurement() const {
    if (d->measurePoints.size() < 2) return std::nullopt;
    return Measurement{d->measurePoints[0].point, d->measurePoints[1].point};
}

std::optional<SnapPoint> ViewportWidget::hoverSnap() const { return d->hover; }

void ViewportWidget::updateHoverSnap(const QPoint& position) {
    if (!d->measuring) return;
    d->camera.setViewportSize(width(), height());
    const auto snap = snapAt(d->scene, d->camera, position.x() + 0.5, position.y() + 0.5);
    const bool changed = snap.has_value() != d->hover.has_value() ||
                         (snap && (snap->point != d->hover->point || snap->kind != d->hover->kind));
    d->hover = snap;
    if (changed) {
        update();
        emit measurementChanged();
    }
}

void ViewportWidget::setLengthSuffix(const QString& suffix) {
    d->lengthSuffix = suffix;
    update();
}

void ViewportWidget::setSectionPlane(const std::optional<SectionPlane>& plane) {
    d->scene.setSection(plane);
    // Points that are now cut away stay (measurements are independent of the display), but the
    // hover snap is recomputed on the next mouse move.
    d->hover.reset();
    update();
}

std::optional<SectionPlane> ViewportWidget::sectionPlane() const { return d->scene.section(); }

geometry::Aabb ViewportWidget::modelBounds() const { return d->scene.allBounds(); }

void ViewportWidget::setTextureDirectory(const QString& directory) {
    if (directory == d->textureDirectory) return;
    d->textureDirectory = directory;
    d->renderer.setTextureDirectory(directory);
    d->geometryDirty = true;
    update();
}

void ViewportWidget::setResizeTarget(const std::optional<ResizeTarget>& target) {
    if (d->handleDrag) {
        d->handleDrag.reset();
        d->dragButton = Qt::NoButton;
    }
    d->target = target;
    d->hoveredHandle.reset();
    if (!d->measuring) restoreCursor();
    update();
}

std::optional<ResizeTarget> ViewportWidget::resizeTarget() const { return d->target; }

void ViewportWidget::setResizeSteps(double step, double coarseStep) {
    d->resizeStep = step;
    d->resizeCoarseStep = coarseStep;
}

double ViewportWidget::resizeStep() const { return d->resizeStep; }
double ViewportWidget::resizeCoarseStep() const { return d->resizeCoarseStep; }

std::optional<std::size_t> ViewportWidget::handleAt(const QPoint& position) const {
    if (!d->target || d->measuring || d->tool) return std::nullopt;
    d->camera.setViewportSize(width(), height());
    return handleAtPixel(*d->target, d->camera, position.x() + 0.5, position.y() + 0.5,
                         detail::kHandleRadiusPx + 3.0);
}

void ViewportWidget::setDimensionLines(const std::vector<DimensionLine>& lines) {
    d->dimensions = lines;
    d->hoveredDimension.reset();
    d->dimensionPress.reset();
    update();
}

std::vector<DimensionLine> ViewportWidget::dimensionLines() const { return d->dimensions; }

std::optional<std::size_t> ViewportWidget::dimensionAt(const QPoint& position) const {
    if (d->dimensions.empty() || d->measuring || d->tool) return std::nullopt;
    d->camera.setViewportSize(width(), height());
    return detail::dimensionAtPixel(fontMetrics(), d->camera, d->dimensions, position.x() + 0.5, position.y() + 0.5);
}

std::optional<std::pair<std::size_t, double>> ViewportWidget::resizeDrag() const {
    if (!d->handleDrag) return std::nullopt;
    return std::make_pair(d->handleDrag->handle, d->handleDrag->value);
}

void ViewportWidget::cancelResizeDrag() {
    if (!d->handleDrag) return;
    d->handleDrag.reset();
    // The rest of the press (moves, release) is swallowed: the button state is dropped.
    d->dragButton = Qt::NoButton;
    d->dragging = false;
    update();
}

void ViewportWidget::initializeGL() {
    std::string error;
    d->glInitialized = true;
    d->glInfo = currentGlInfo();
    const std::string details = glInfoText(d->glInfo).replace(QLatin1Char('\n'), QStringLiteral("; ")).toStdString();
    if (!d->renderer.initialize(error)) {
        core::logWarning("viewport", error + " The 3D view shows a message instead; all other functions keep "
                                     "working. " + details);
        setGlFailure(QString::fromStdString(error));
    } else {
        core::logInfo("viewport", details + "; " + std::to_string(format().samples()) + " MSAA samples requested.");
        d->glError.clear();
        if (d->glMessage) d->glMessage->hide();
        emit glStatusChanged(true);
    }
    d->geometryDirty = d->stateDirty = true;
}

GlInfo ViewportWidget::glInfo() const { return d->glInfo; }

QString ViewportWidget::glError() const { return d->glError; }

void ViewportWidget::setGlUnavailableTexts(const QString& title, const QString& advice) {
    d->glTitle = title;
    d->glAdvice = advice;
    if (!d->glError.isEmpty()) setGlFailure(d->glError); // refresh the shown message
}

void ViewportWidget::setGlFailure(const QString& reason) {
    d->glError = reason;
    if (!d->glMessage) {
        // A plain child widget, not QPainter output: it is also shown when no OpenGL context
        // exists at all (then paintGL() never runs). Selectable, so testers can copy the reason.
        d->glMessage = new QLabel(this);
        d->glMessage->setObjectName(QStringLiteral("glUnavailableMessage"));
        d->glMessage->setWordWrap(true);
        d->glMessage->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        d->glMessage->setTextInteractionFlags(Qt::TextSelectableByMouse);
        d->glMessage->setAutoFillBackground(true);
        d->glMessage->setBackgroundRole(QPalette::Base);
        d->glMessage->setFrameShape(QFrame::StyledPanel);
        d->glMessage->setMargin(16);
        d->glMessage->setCursor(Qt::IBeamCursor);
    }
    d->glMessage->setText(d->glTitle + QStringLiteral("\n\n") + reason + QStringLiteral("\n\n") + d->glAdvice);
    layoutGlMessage();
    d->glMessage->show();
    d->glMessage->raise();
    emit glStatusChanged(false);
}

void ViewportWidget::layoutGlMessage() {
    if (!d->glMessage) return;
    // Near the top edge: the application's centred overlays (e.g. the empty-project card)
    // stay readable below it.
    const int w = std::max(64, std::min(width() - 32, 560));
    const int h = std::min(height(), d->glMessage->heightForWidth(w));
    d->glMessage->setGeometry((width() - w) / 2, std::min(16, std::max(0, height() - h)), w, h);
}

void ViewportWidget::resizeEvent(QResizeEvent* event) {
    QOpenGLWidget::resizeEvent(event);
    layoutGlMessage();
}

void ViewportWidget::showEvent(QShowEvent* event) {
    QOpenGLWidget::showEvent(event);
    // QOpenGLWidget creates its context on the first resize/paint while visible. When that
    // fails (no usable OpenGL at all) initializeGL() is never called; detect it once the
    // show has been processed (a short delay, so a slow but working start is not reported).
    QTimer::singleShot(300, this, [this] {
        if (d->glInitialized || !isVisible() || size().isEmpty() || isValid()) return;
        d->glInfo = GlInfo{};
        d->glInfo.error = QStringLiteral("no OpenGL context could be created for the 3D view");
        core::logWarning("viewport", "No OpenGL context could be created; the 3D view shows a message instead.");
        setGlFailure(QStringLiteral("No OpenGL context could be created (no usable OpenGL driver)."));
    });
}

void ViewportWidget::resizeGL(int w, int h) { d->camera.setViewportSize(w, h); }

void ViewportWidget::paintGL() {
    if (d->geometryDirty) {
        d->renderer.uploadGeometry(d->scene);
        d->geometryDirty = false;
        d->gridDirty = true;
    }
    if (d->stateDirty) {
        d->renderer.uploadState(d->scene, d->display.hoverHighlight ? d->hoveredPart : std::nullopt);
        d->stateDirty = false;
    }
    d->camera.setViewportSize(width(), height());
    updateGrid();
    const double dpr = devicePixelRatioF();
    d->renderer.render(d->camera, d->mode, static_cast<int>(std::lround(width() * dpr)),
                       static_cast<int>(std::lround(height() * dpr)), dpr, d->scene.section(), d->renderStyle(palette()));
    const bool measureOverlay = d->measuring && (!d->measurePoints.empty() || d->hover);
    const bool handleOverlay = d->target && !d->measuring && !d->tool && !d->target->handles.empty();
    QPainter painter(this);
    if (!d->dimensions.empty() && !d->measuring && !d->tool)
        detail::paintDimensionOverlay(painter, d->camera, d->dimensions, d->hoveredDimension);
    if (measureOverlay)
        detail::paintMeasureOverlay(painter, d->camera, d->measurePoints, d->hover, d->lengthSuffix);
    if (handleOverlay) {
        std::optional<detail::HandleDragState> drag;
        if (d->handleDrag) drag = detail::HandleDragState{d->handleDrag->handle, d->handleDrag->value};
        detail::paintHandleOverlay(painter, d->camera, *d->target, d->hoveredHandle, drag, d->lengthSuffix);
    }
    if (d->tool) {
        painter.save();
        ToolContext ctx(*this, d->camera, d->scene);
        d->tool->paintOverlay(ctx, painter);
        painter.restore();
    }
    paintNavigationOverlays(painter);
}

namespace {
ToolMouseEvent toolEvent(const QMouseEvent* e, const Camera& camera) {
    const QPointF p = e->position();
    return ToolMouseEvent{p, e->button(), e->buttons(), e->modifiers(), camera.rayThroughPixel(p.x(), p.y())};
}
} // namespace

void ViewportWidget::mousePressEvent(QMouseEvent* event) {
    if (d->dragButton != Qt::NoButton) return; // a drag with another button is in progress
    const Qt::MouseButton b = event->button();
    if (b != Qt::LeftButton && b != Qt::MiddleButton && b != Qt::RightButton) return;
    stopAnimation();
    d->camera.setViewportSize(width(), height());
    d->dragButton = b;
    d->pressPos = d->lastPos = event->position().toPoint();
    d->dragging = false;
    d->toolOwnsDrag = false;
    d->cubePress.reset();
    d->pivot.reset();
    if (b == Qt::LeftButton) {
        if (const auto region = viewCubeAt(d->pressPos)) {
            d->cubePress = region; // a click turns the view; a drag orbits as usual
        } else if (d->tool) {
            ToolContext ctx(*this, d->camera, d->scene);
            if (d->tool->mousePress(ctx, toolEvent(event, d->camera))) {
                d->toolOwnsDrag = true;
                event->accept();
                return;
            }
        } else if (const auto handle = handleAt(d->pressPos)) {
            const QPointF p = event->position();
            const auto ray = d->camera.rayThroughPixel(p.x(), p.y());
            const auto s0 = closestAxisParameter(ray, handleAnchor(*d->target, *handle),
                                                 handleDirection(*d->target, *handle));
            if (s0) { // an axis seen end-on cannot be dragged; the press then orbits as usual
                const double v = d->target->handles[*handle].value;
                d->handleDrag = Impl::HandleDrag{*handle, *s0, v, v};
                update();
                event->accept();
                return;
            }
        } else if (const auto dim = dimensionAt(d->pressPos)) {
            d->dimensionPress = dim; // a click on the label emits dimensionClicked on release
            event->accept();
            return;
        }
    }
    if (b != Qt::MiddleButton && !d->cubePress) d->pivot = orbitPivotAt(event->position());
    event->accept();
}

void ViewportWidget::mouseMoveEvent(QMouseEvent* event) {
    d->camera.setViewportSize(width(), height());
    if (d->handleDrag) {
        const QPointF p = event->position();
        const auto& h = *d->handleDrag;
        const auto s = closestAxisParameter(d->camera.rayThroughPixel(p.x(), p.y()), handleAnchor(*d->target, h.handle),
                                            handleDirection(*d->target, h.handle));
        if (s) {
            const double step = (event->modifiers() & Qt::ShiftModifier) ? d->resizeCoarseStep : d->resizeStep;
            const double value = dragValue(h.startValue, h.s0, *s, step, std::max(step, 1.0));
            if (value != h.value) {
                d->handleDrag->value = value;
                update();
            }
        }
        event->accept();
        return;
    }
    if (d->dimensionPress) {
        event->accept();
        return;
    }
    if (d->toolOwnsDrag && d->tool) {
        ToolContext ctx(*this, d->camera, d->scene);
        d->tool->mouseMove(ctx, toolEvent(event, d->camera));
        event->accept();
        return;
    }
    if (d->dragButton == Qt::NoButton) {
        hoverMove(event);
        return;
    }
    const QPoint p = event->position().toPoint();
    if (!d->dragging && (p - d->pressPos).manhattanLength() < kClickThreshold) return;
    if (!d->dragging) {
        d->dragging = true;
        d->lastPos = d->pressPos;
        d->cubePress.reset();
        if (d->hoveredPart) { // no hover tint while the view moves
            d->hoveredPart.reset();
            d->stateDirty = true;
        }
    }
    const QPoint delta = p - d->lastPos;
    d->lastPos = p;
    const bool panning = d->dragButton == Qt::MiddleButton || (event->modifiers() & Qt::ShiftModifier);
    if (panning)
        d->camera.pan(delta.x(), delta.y());
    else if (d->pivot)
        d->camera.orbitAbout(*d->pivot, delta.x(), delta.y(), d->nav.orbitDegPerPixel);
    else
        d->camera.orbit(delta.x(), delta.y(), d->nav.orbitDegPerPixel);
    update();
    event->accept();
}

void ViewportWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != d->dragButton) return;
    if (d->toolOwnsDrag) {
        d->toolOwnsDrag = false;
        d->dragButton = Qt::NoButton;
        d->dragging = false;
        if (d->tool) {
            ToolContext ctx(*this, d->camera, d->scene);
            d->tool->mouseRelease(ctx, toolEvent(event, d->camera));
        }
        event->accept();
        return;
    }
    if (d->handleDrag) {
        const Impl::HandleDrag h = *d->handleDrag;
        d->handleDrag.reset();
        d->dragButton = Qt::NoButton;
        d->dragging = false;
        update();
        event->accept();
        const auto& spec = d->target->handles[h.handle];
        if (h.value != h.startValue)
            emit resizeRequested(QString::fromStdString(d->target->itemId), spec.axis, spec.negative, h.value);
        else if ((event->position().toPoint() - d->pressPos).manhattanLength() < kClickThreshold)
            emit handleClicked(QString::fromStdString(d->target->itemId), spec.axis, spec.negative, spec.value);
        return;
    }
    if (d->dimensionPress) {
        const std::size_t pressed = *d->dimensionPress;
        d->dimensionPress.reset();
        d->dragButton = Qt::NoButton;
        d->dragging = false;
        event->accept();
        if (dimensionAt(event->position().toPoint()) == pressed) emit dimensionClicked(static_cast<int>(pressed));
        return;
    }
    const bool wasClick = !d->dragging && d->dragButton == Qt::LeftButton;
    const bool wasRightClick = !d->dragging && d->dragButton == Qt::RightButton;
    d->dragButton = Qt::NoButton;
    d->dragging = false;
    d->pivot.reset();
    const auto cube = d->cubePress;
    d->cubePress.reset();
    if (wasRightClick) { // below the click threshold: a context menu, not an orbit
        event->accept();
        const QPoint p = event->position().toPoint();
        emit contextMenuRequested(QString::fromStdString(partAt(p)), p);
        return;
    }
    if (wasClick && cube) {
        if (!d->suppressNextClick) animateViewDirection(cube->direction());
        d->suppressNextClick = false;
        event->accept();
        return;
    }
    if (wasClick && !d->suppressNextClick && d->tool) {
        d->camera.setViewportSize(width(), height());
        ToolContext ctx(*this, d->camera, d->scene);
        if (d->tool->mouseRelease(ctx, toolEvent(event, d->camera))) {
            event->accept();
            return;
        }
    }
    if (wasClick && !d->suppressNextClick && d->measuring && !d->tool) {
        updateHoverSnap(event->position().toPoint());
        if (d->hover) {
            if (d->measurePoints.size() >= 2) d->measurePoints.clear();
            d->measurePoints.push_back(*d->hover);
            update();
            emit measurementChanged();
        }
    } else if (wasClick && !d->suppressNextClick) {
        const bool additive = event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
        emit partClicked(QString::fromStdString(partAt(event->position().toPoint())), additive);
    }
    d->suppressNextClick = false;
    event->accept();
}

void ViewportWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    // The release that follows a double click must not emit a second partClicked.
    d->dragButton = Qt::LeftButton;
    d->pressPos = d->lastPos = event->position().toPoint();
    d->dragging = false;
    d->suppressNextClick = true;
    if (viewCubeAt(d->pressPos)) {
        event->accept();
        return;
    }
    if (d->tool) {
        d->camera.setViewportSize(width(), height());
        ToolContext ctx(*this, d->camera, d->scene);
        if (d->tool->mouseDoubleClick(ctx, toolEvent(event, d->camera))) {
            event->accept();
            return;
        }
    }
    if (d->measuring || handleAt(d->pressPos) || dimensionAt(d->pressPos)) { // no part action (measuring, or on a handle)
        event->accept();
        return;
    }
    const std::string id = partAt(event->position().toPoint());
    if (!id.empty()) emit partDoubleClicked(QString::fromStdString(id));
    event->accept();
}

void ViewportWidget::wheelEvent(QWheelEvent* event) {
    double steps = event->angleDelta().y() / 120.0;
    if (steps == 0) return;
    if (d->nav.invertWheel) steps = -steps;
    stopAnimation();
    d->camera.setViewportSize(width(), height());
    const QPointF p = event->position();
    const double f = std::clamp(d->nav.wheelZoomFactor, 0.1, 0.99);
    d->camera.zoomAt(p.x(), p.y(), std::pow(f, steps));
    d->gridDirty = true;
    update();
    event->accept();
}

void ViewportWidget::keyPressEvent(QKeyEvent* event) {
    if (d->tool) {
        d->camera.setViewportSize(width(), height());
        ToolContext ctx(*this, d->camera, d->scene);
        if (d->tool->keyPress(ctx, *event)) {
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            setActiveTool(nullptr);
            event->accept();
            return;
        }
    }
    if (event->key() == Qt::Key_Escape && d->handleDrag) {
        cancelResizeDrag();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape && d->measuring) {
        if (!d->measurePoints.empty())
            cancelMeasurement();
        else
            setMeasureMode(false);
        event->accept();
        return;
    }
    QOpenGLWidget::keyPressEvent(event);
}

void ViewportWidget::leaveEvent(QEvent* event) {
    if (d->hoveredDimension) {
        d->hoveredDimension.reset();
        update();
    }
    if (d->hoveredHandle && !d->handleDrag) {
        d->hoveredHandle.reset();
        update();
    }
    if (d->hover) {
        d->hover.reset();
        update();
        emit measurementChanged();
    }
    if (d->tool) {
        ToolContext ctx(*this, d->camera, d->scene);
        d->tool->hoverLeft(ctx);
    }
    setHoveredPart(std::nullopt);
    if (d->cubeHover) {
        d->cubeHover.reset();
        update();
    }
    QOpenGLWidget::leaveEvent(event);
}

} // namespace fos::viewport
