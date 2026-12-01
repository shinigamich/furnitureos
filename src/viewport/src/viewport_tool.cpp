// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/viewport/viewport_tool.hpp"

#include "fos/viewport/viewport_widget.hpp"

namespace fos::viewport {

geometry::Ray3 ToolContext::ray(QPointF pos) const noexcept { return camera_.rayThroughPixel(pos.x(), pos.y()); }

std::optional<Scene::PickHit> ToolContext::pick(QPointF pos) const { return scene_.pickHit(ray(pos)); }

std::string ToolContext::partId(std::size_t index) const {
    return index < scene_.parts().size() ? scene_.parts()[index].id : std::string();
}

std::optional<SnapPoint> ToolContext::snap(QPointF pos, double radiusPx) const {
    return snapAt(scene_, camera_, pos.x(), pos.y(), radiusPx);
}

std::vector<SnapPoint> ToolContext::snapCandidates(std::size_t partIndex) const {
    if (partIndex >= scene_.parts().size()) return {};
    return partSnapPoints(scene_, partIndex);
}

std::optional<geometry::Vec3> ToolContext::intersectPlane(QPointF pos, geometry::Vec3 origin,
                                                          geometry::Vec3 normal) const noexcept {
    geometry::Ray3 r = ray(pos);
    // Orthographic rays start on the near plane, which may lie in front of geometry behind the
    // eye; start far enough back so a plane anywhere in the visible depth range is found.
    if (camera_.projection() == CameraProjection::Orthographic)
        r.origin = r.origin - r.direction * (camera_.farPlane() - camera_.nearPlane());
    return intersectRayPlane(r, origin, normal);
}

std::optional<QPointF> ToolContext::toScreen(geometry::Vec3 world) const noexcept {
    const auto p = camera_.projectToPixel(world);
    if (!p) return std::nullopt;
    return QPointF(p->x, p->y);
}

void ToolContext::update() const { widget_.update(); }

} // namespace fos::viewport
