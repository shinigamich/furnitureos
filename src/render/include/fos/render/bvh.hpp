// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/render/vec.hpp"

#include <cstdint>
#include <optional>
#include <vector>

/// Bounding volume hierarchy over triangles (binned SAH, 12 bins, at most 4 triangles per leaf)
/// with closest-hit and any-hit queries. Immutable after build(), so queries are thread-safe.
namespace fos::render {

struct Triangle {
    V3 a, b, c;
};

struct Ray {
    V3 origin;
    V3 direction; ///< Need not be unit length; t is measured in multiples of it.
    float tMin = 0.0f;
    float tMax = 3.0e38f;
};

struct Hit {
    float t = 0;               ///< Ray parameter of the hit.
    std::uint32_t triangle = 0; ///< Index into the triangle list given to build().
    float b1 = 0, b2 = 0;      ///< Barycentric weights of corners b and c.
};

/// Möller–Trumbore ray/triangle test (both facings). nullopt on a miss or outside (tMin, tMax).
std::optional<Hit> intersectTriangle(const Ray& ray, const Triangle& tri, std::uint32_t index) noexcept;

/// Closest hit by testing every triangle (reference for tests).
std::optional<Hit> bruteForceIntersect(const std::vector<Triangle>& tris, const Ray& ray) noexcept;

class Bvh {
public:
    /// Decides whether a candidate hit counts (closest-hit queries): return false to ignore it
    /// and continue past it. `context` is passed through unchanged.
    using AcceptFn = bool (*)(const void* context, const Ray& ray, const Hit& hit);
    /// Any-hit visitor (occlusion queries): return false to stop (the ray is blocked), true to
    /// continue past the hit (e.g. through glass, after attenuating a transmittance in `context`).
    using AnyHitFn = bool (*)(void* context, const Ray& ray, const Hit& hit);

    Bvh() = default;
    explicit Bvh(std::vector<Triangle> triangles) { build(std::move(triangles)); }
    /// Builds the hierarchy (deterministic: same input, same tree). Degenerate triangles are kept
    /// (they are never hit).
    void build(std::vector<Triangle> triangles);

    /// Closest hit in (tMin, tMax); `accept` (optional) filters candidates.
    std::optional<Hit> intersect(const Ray& ray, AcceptFn accept = nullptr, const void* context = nullptr) const noexcept;
    /// True when something blocks the ray in (tMin, tMax). With `visit`, every hit is offered to
    /// it (in no particular order) until it returns false.
    bool occluded(const Ray& ray, AnyHitFn visit = nullptr, void* context = nullptr) const noexcept;

    std::size_t triangleCount() const noexcept { return order_.size(); }
    std::size_t nodeCount() const noexcept { return nodes_.size(); }
    /// Bounds of everything (empty scene: min > max).
    V3 boundsMin() const noexcept;
    V3 boundsMax() const noexcept;
    /// Original triangle by its index.
    const Triangle& triangle(std::uint32_t index) const noexcept { return source_[index]; }

private:
    struct Node {
        V3 bmin;
        std::uint32_t leftOrFirst = 0; ///< Inner: index of the left child (right = left + 1). Leaf: first slot in order_.
        V3 bmax;
        std::uint32_t count = 0;       ///< Triangles in a leaf; 0 for inner nodes.
    };
    void subdivide(std::uint32_t node, std::vector<V3>& centroids, int depth);
    template <class Visit> void traverse(const Ray& ray, float& tMax, Visit&& visit) const noexcept;

    std::vector<Triangle> source_;     ///< In input order.
    std::vector<Triangle> ordered_;    ///< In leaf order (cache friendly).
    std::vector<std::uint32_t> order_; ///< ordered_[i] == source_[order_[i]].
    std::vector<Node> nodes_;
};

} // namespace fos::render
