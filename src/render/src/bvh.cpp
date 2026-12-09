// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/bvh.hpp"

#include <array>
#include <limits>
#include <numeric>

namespace fos::render {
namespace {

constexpr int kBins = 12;
constexpr std::uint32_t kMaxLeaf = 4;
constexpr int kMaxDepth = 60;

struct Box {
    V3 lo{3e38f, 3e38f, 3e38f}, hi{-3e38f, -3e38f, -3e38f};
    void grow(V3 p) noexcept { lo = vmin(lo, p); hi = vmax(hi, p); }
    void grow(const Box& b) noexcept { lo = vmin(lo, b.lo); hi = vmax(hi, b.hi); }
    float area() const noexcept {
        if (lo.x > hi.x) return 0;
        const V3 e = hi - lo;
        return e.x * e.y + e.y * e.z + e.z * e.x;
    }
};

Box triBox(const Triangle& t) noexcept {
    Box b;
    b.grow(t.a);
    b.grow(t.b);
    b.grow(t.c);
    return b;
}

/// Slab test; returns the entry distance or +inf on a miss.
inline float slab(V3 lo, V3 hi, V3 o, V3 inv, float tMin, float tMax) noexcept {
    const float tx1 = (lo.x - o.x) * inv.x, tx2 = (hi.x - o.x) * inv.x;
    float tn = std::min(tx1, tx2), tf = std::max(tx1, tx2);
    const float ty1 = (lo.y - o.y) * inv.y, ty2 = (hi.y - o.y) * inv.y;
    tn = std::max(tn, std::min(ty1, ty2));
    tf = std::min(tf, std::max(ty1, ty2));
    const float tz1 = (lo.z - o.z) * inv.z, tz2 = (hi.z - o.z) * inv.z;
    tn = std::max(tn, std::min(tz1, tz2));
    tf = std::min(tf, std::max(tz1, tz2));
    tn = std::max(tn, tMin);
    tf = std::min(tf, tMax);
    return tn <= tf ? tn : std::numeric_limits<float>::infinity();
}

V3 safeInverse(V3 d) noexcept {
    const auto inv = [](float x) { return std::abs(x) > 1e-30f ? 1.0f / x : std::copysign(1e30f, x); };
    return {inv(d.x), inv(d.y), inv(d.z)};
}

} // namespace

std::optional<Hit> intersectTriangle(const Ray& ray, const Triangle& tri, std::uint32_t index) noexcept {
    const V3 e1 = tri.b - tri.a, e2 = tri.c - tri.a;
    const V3 p = cross(ray.direction, e2);
    const float det = dot(e1, p);
    if (std::abs(det) < 1e-12f) return std::nullopt;
    const float inv = 1.0f / det;
    const V3 s = ray.origin - tri.a;
    const float u = dot(s, p) * inv;
    if (u < 0.0f || u > 1.0f) return std::nullopt;
    const V3 q = cross(s, e1);
    const float v = dot(ray.direction, q) * inv;
    if (v < 0.0f || u + v > 1.0f) return std::nullopt;
    const float t = dot(e2, q) * inv;
    if (!(t > ray.tMin && t < ray.tMax)) return std::nullopt;
    return Hit{t, index, u, v};
}

std::optional<Hit> bruteForceIntersect(const std::vector<Triangle>& tris, const Ray& ray) noexcept {
    std::optional<Hit> best;
    Ray r = ray;
    for (std::size_t i = 0; i < tris.size(); ++i) {
        if (auto h = intersectTriangle(r, tris[i], static_cast<std::uint32_t>(i))) {
            best = h;
            r.tMax = h->t;
        }
    }
    return best;
}

void Bvh::build(std::vector<Triangle> triangles) {
    source_ = std::move(triangles);
    order_.resize(source_.size());
    std::iota(order_.begin(), order_.end(), 0u);
    nodes_.clear();
    ordered_.clear();
    if (source_.empty()) return;
    std::vector<V3> centroids(source_.size());
    for (std::size_t i = 0; i < source_.size(); ++i)
        centroids[i] = (source_[i].a + source_[i].b + source_[i].c) * (1.0f / 3.0f);
    nodes_.reserve(source_.size() * 2);
    Node root;
    root.leftOrFirst = 0;
    root.count = static_cast<std::uint32_t>(source_.size());
    nodes_.push_back(root);
    subdivide(0, centroids, 0);
    ordered_.reserve(order_.size());
    for (const std::uint32_t i : order_) ordered_.push_back(source_[i]);
}

void Bvh::subdivide(std::uint32_t nodeIndex, std::vector<V3>& centroids, int depth) {
    Box bounds, cbounds;
    {
        const Node& n = nodes_[nodeIndex];
        for (std::uint32_t i = 0; i < n.count; ++i) {
            const std::uint32_t t = order_[n.leftOrFirst + i];
            bounds.grow(triBox(source_[t]));
            cbounds.grow(centroids[t]);
        }
    }
    nodes_[nodeIndex].bmin = bounds.lo;
    nodes_[nodeIndex].bmax = bounds.hi;
    const std::uint32_t first = nodes_[nodeIndex].leftOrFirst, count = nodes_[nodeIndex].count;
    if (count <= kMaxLeaf || depth >= kMaxDepth) return;

    // Binned SAH over the centroid bounds.
    float bestCost = std::numeric_limits<float>::infinity();
    int bestAxis = -1, bestSplit = 0;
    for (int axis = 0; axis < 3; ++axis) {
        const float lo = cbounds.lo[axis], hi = cbounds.hi[axis];
        if (!(hi > lo)) continue;
        std::array<Box, kBins> bins;
        std::array<std::uint32_t, kBins> counts{};
        const float scale = static_cast<float>(kBins) / (hi - lo);
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint32_t t = order_[first + i];
            const int b = std::min(kBins - 1, static_cast<int>((centroids[t][axis] - lo) * scale));
            ++counts[static_cast<std::size_t>(b)];
            bins[static_cast<std::size_t>(b)].grow(triBox(source_[t]));
        }
        std::array<float, kBins - 1> leftArea{}, rightArea{};
        std::array<std::uint32_t, kBins - 1> leftCount{}, rightCount{};
        Box lb, rb;
        std::uint32_t lc = 0, rc = 0;
        for (int i = 0; i < kBins - 1; ++i) {
            const auto li = static_cast<std::size_t>(i), ri = static_cast<std::size_t>(kBins - 2 - i);
            lc += counts[li];
            lb.grow(bins[li]);
            leftCount[li] = lc;
            leftArea[li] = lb.area();
            rc += counts[ri + 1];
            rb.grow(bins[ri + 1]);
            rightCount[ri] = rc;
            rightArea[ri] = rb.area();
        }
        for (int i = 0; i < kBins - 1; ++i) {
            const auto ii = static_cast<std::size_t>(i);
            if (leftCount[ii] == 0 || rightCount[ii] == 0) continue;
            const float cost = static_cast<float>(leftCount[ii]) * leftArea[ii] + static_cast<float>(rightCount[ii]) * rightArea[ii];
            if (cost < bestCost) {
                bestCost = cost;
                bestAxis = axis;
                bestSplit = i;
            }
        }
    }
    // A leaf is cheaper than the best split: keep it unless it is large (stacked triangles).
    const float leafCost = static_cast<float>(count) * bounds.area();
    if (bestAxis >= 0 && bestCost >= leafCost && count <= 16) return;
    std::uint32_t mid = first;
    if (bestAxis >= 0) {
        const float lo = cbounds.lo[bestAxis];
        const float scale = static_cast<float>(kBins) / (cbounds.hi[bestAxis] - lo);
        std::uint32_t i = first, j = first + count;
        while (i < j) {
            const std::uint32_t t = order_[i];
            const int b = std::min(kBins - 1, static_cast<int>((centroids[t][bestAxis] - lo) * scale));
            if (b <= bestSplit) ++i;
            else std::swap(order_[i], order_[--j]);
        }
        mid = i;
    }
    if (mid == first || mid == first + count) mid = first + count / 2; // identical centroids
    const auto left = static_cast<std::uint32_t>(nodes_.size());
    Node l, r;
    l.leftOrFirst = first;
    l.count = mid - first;
    r.leftOrFirst = mid;
    r.count = first + count - mid;
    nodes_.push_back(l);
    nodes_.push_back(r);
    nodes_[nodeIndex].leftOrFirst = left;
    nodes_[nodeIndex].count = 0;
    subdivide(left, centroids, depth + 1);
    subdivide(left + 1, centroids, depth + 1);
}

template <class Visit>
void Bvh::traverse(const Ray& ray, float& tMax, Visit&& visit) const noexcept {
    if (nodes_.empty()) return;
    const V3 inv = safeInverse(ray.direction);
    std::array<std::uint32_t, 64> stack{};
    int sp = 0;
    if (slab(nodes_[0].bmin, nodes_[0].bmax, ray.origin, inv, ray.tMin, tMax) == std::numeric_limits<float>::infinity())
        return;
    std::uint32_t node = 0;
    for (;;) {
        const Node& n = nodes_[node];
        if (n.count > 0) {
            for (std::uint32_t i = 0; i < n.count; ++i)
                if (!visit(n.leftOrFirst + i)) return;
        } else {
            const std::uint32_t a = n.leftOrFirst, b = n.leftOrFirst + 1;
            float da = slab(nodes_[a].bmin, nodes_[a].bmax, ray.origin, inv, ray.tMin, tMax);
            float db = slab(nodes_[b].bmin, nodes_[b].bmax, ray.origin, inv, ray.tMin, tMax);
            std::uint32_t near = a, far = b;
            if (db < da) {
                std::swap(da, db);
                std::swap(near, far);
            }
            if (da != std::numeric_limits<float>::infinity()) {
                if (db != std::numeric_limits<float>::infinity() && sp < 64) stack[static_cast<std::size_t>(sp++)] = far;
                node = near;
                continue;
            }
        }
        if (sp == 0) return;
        node = stack[static_cast<std::size_t>(--sp)];
    }
}

std::optional<Hit> Bvh::intersect(const Ray& ray, AcceptFn accept, const void* context) const noexcept {
    std::optional<Hit> best;
    float tMax = ray.tMax;
    traverse(ray, tMax, [&](std::uint32_t slot) {
        Ray r = ray;
        r.tMax = tMax;
        if (auto h = intersectTriangle(r, ordered_[slot], order_[slot])) {
            if (accept == nullptr || accept(context, ray, *h)) {
                best = h;
                tMax = h->t;
            }
        }
        return true;
    });
    return best;
}

bool Bvh::occluded(const Ray& ray, AnyHitFn visit, void* context) const noexcept {
    bool blocked = false;
    float tMax = ray.tMax;
    traverse(ray, tMax, [&](std::uint32_t slot) {
        if (auto h = intersectTriangle(ray, ordered_[slot], order_[slot])) {
            if (visit == nullptr || !visit(context, ray, *h)) {
                blocked = true;
                return false;
            }
        }
        return true;
    });
    return blocked;
}

V3 Bvh::boundsMin() const noexcept { return nodes_.empty() ? V3{1, 1, 1} : nodes_[0].bmin; }
V3 Bvh::boundsMax() const noexcept { return nodes_.empty() ? V3{0, 0, 0} : nodes_[0].bmax; }

} // namespace fos::render
