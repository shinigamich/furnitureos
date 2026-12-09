// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// Private state of ViewportWidget, shared by viewport_widget.cpp (contract, events) and
/// widget_navigation.cpp (navigation, animation, display options).
#include "fos/viewport/camera.hpp"
#include "fos/viewport/scene.hpp"
#include "fos/viewport/view_options.hpp"
#include "fos/viewport/viewport_tool.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "gl_renderer.hpp"

#include <QColor>
#include <QLabel>
#include <QElapsedTimer>
#include <QPalette>
#include <QPointF>
#include <QStringList>
#include <QTimer>

#include <optional>
#include <utility>
#include <vector>

namespace fos::viewport {

struct ViewportWidget::Impl {
    Scene scene;
    mutable Camera camera;
    DisplayMode mode = DisplayMode::ShadedWithEdges;
    detail::GlRenderer renderer;
    bool glInitialized = false;
    GlInfo glInfo;
    QString glError;          ///< Empty while rendering works.
    QString glTitle = QStringLiteral("The 3D view is not available");
    QString glAdvice = QStringLiteral(
        "Try software rendering: Edit > Preferences > 3D view > Rendering: Software (compatible), then restart. "
        "On Linux you can also start the application with LIBGL_ALWAYS_SOFTWARE=1. "
        "Everything except the 3D view keeps working.");
    QLabel* glMessage = nullptr; ///< Child label shown instead of the 3D view (glError non-empty).
    bool geometryDirty = true;
    bool stateDirty = true;

    Qt::MouseButton dragButton = Qt::NoButton;
    QPoint pressPos, lastPos;
    bool dragging = false;
    bool suppressNextClick = false;

    bool measuring = false;
    std::vector<SnapPoint> measurePoints;
    std::optional<SnapPoint> hover;
    QString lengthSuffix = QStringLiteral(" mm");
    QString textureDirectory;

    // Resize handles.
    struct HandleDrag {
        std::size_t handle = 0;
        double s0 = 0;          ///< Axis parameter at the press.
        double startValue = 0;
        double value = 0;       ///< Current snapped value.
    };
    std::optional<ResizeTarget> target;
    std::optional<std::size_t> hoveredHandle;
    std::optional<HandleDrag> handleDrag;
    double resizeStep = 1.0, resizeCoarseStep = 10.0;
    std::vector<DimensionLine> dimensions;
    std::optional<std::size_t> hoveredDimension;
    std::optional<std::size_t> dimensionPress; ///< Label pressed (click emits dimensionClicked).

    // --- Navigation / display -------------------------------------------------------------
    ViewportTool* tool = nullptr;
    bool toolOwnsDrag = false;          ///< The tool consumed the left press of the current drag.
    std::optional<geometry::Vec3> pivot; ///< Orbit pivot of the current drag.
    std::optional<ViewCubeRegion> cubePress, cubeHover;
    NavigationOptions nav;
    DisplayOptions display;
    std::optional<std::size_t> hoveredPart;
    std::optional<QColor> background, gridMinor, gridMajor; ///< Explicit colours (else palette).
    std::optional<std::pair<QColor, QColor>> gradient;       ///< Background top/bottom.
    QStringList cubeLabels{QStringLiteral("Front"), QStringLiteral("Back"), QStringLiteral("Left"),
                           QStringLiteral("Right"), QStringLiteral("Top"),  QStringLiteral("Bottom")};
    GridSpacing gridSpacing;
    // Grid upload cache key.
    std::optional<GridSpacing> gridKeySpacing;
    geometry::Vec3 gridKeyFocus;
    bool gridDirty = true;

    // Animation.
    QTimer* animTimer = nullptr;
    QElapsedTimer animClock;
    Camera animFrom, animTo;
    int animMs = 250;

    geometry::Aabb roomBounds; ///< Bounds of the room solids (empty = no room); only widens the clip range.

    void updateSceneBounds() {
        // Near/far must contain the parts AND the floor grid (grid spans parts +- >= 1 m).
        geometry::Aabb b = scene.allBounds();
        b.expand(geometry::Vec3{-1000, -1000, 0});
        b.expand(geometry::Vec3{1000, 1000, 0});
        if (!scene.allBounds().empty()) {
            b.expand(scene.allBounds().min - geometry::Vec3{1500, 1500, 0});
            b.expand(scene.allBounds().max + geometry::Vec3{1500, 1500, 0});
        }
        if (!roomBounds.empty()) b.expand(roomBounds);
        camera.setSceneBounds(b);
    }
    /// Floor area covered by the grid: parts + 500 mm, at least 2 m x 2 m around the origin.
    geometry::Aabb gridExtent() const {
        geometry::Aabb b{{-1000, -1000, 0}, {1000, 1000, 0}};
        const auto parts = scene.allBounds();
        if (!parts.empty()) {
            b.expand(parts.min - geometry::Vec3{500, 500, 0});
            b.expand(parts.max + geometry::Vec3{500, 500, 0});
        }
        return b;
    }
    /// Centre of the selected visible parts (nullopt without one).
    std::optional<geometry::Vec3> selectionCenter() const {
        geometry::Aabb b = selectedBounds();
        if (b.empty()) return std::nullopt;
        return b.center();
    }
    geometry::Aabb selectedBounds() const;
    /// Effective colours (explicit, else derived from the palette).
    QColor backgroundColor(const QPalette& palette) const;
    std::pair<QColor, QColor> gridColors(const QPalette& palette) const;
    detail::RenderStyle renderStyle(const QPalette& palette) const;
    /// View cube placement (logical pixels): centre and half edge.
    QPointF cubeCentre(int widgetWidth) const { return QPointF(widgetWidth - kCubeMargin - kCubeBox / 2, kCubeMargin + kCubeBox / 2); }
    static constexpr double kCubeBox = 110, kCubeMargin = 10, kCubeHalf = kCubeBox / 2 / 1.8;
};

} // namespace fos::viewport
