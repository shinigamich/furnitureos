// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/geometry/mesh.hpp"
#include "fos/render/bvh.hpp"

#include <gtest/gtest.h>

using namespace fos::render;

namespace {

std::vector<Triangle> boxTriangles(fos::geometry::Vec3 lo, fos::geometry::Vec3 size) {
    const auto m = fos::geometry::transformed(fos::geometry::makeBox(size), fos::geometry::Transform::translation(lo));
    std::vector<Triangle> out;
    for (std::size_t t = 0; t < m.triangleCount(); ++t)
        out.push_back({toV3(m.positions[m.indices[3 * t]]), toV3(m.positions[m.indices[3 * t + 1]]),
                       toV3(m.positions[m.indices[3 * t + 2]])});
    return out;
}

} // namespace

TEST(RenderBvh, TriangleHitBarycentrics) {
    // Triangle (0,0,0) (10,0,0) (0,10,0); a ray down through (2,3) hits at t = 5 (from z = 5)
    // with barycentric weights b1 = 2/10 (corner b) and b2 = 3/10 (corner c).
    const Triangle t{{0, 0, 0}, {10, 0, 0}, {0, 10, 0}};
    const auto h = intersectTriangle({{2, 3, 5}, {0, 0, -1}}, t, 7);
    ASSERT_TRUE(h);
    EXPECT_FLOAT_EQ(h->t, 5.0f);
    EXPECT_NEAR(h->b1, 0.2f, 1e-6f);
    EXPECT_NEAR(h->b2, 0.3f, 1e-6f);
    EXPECT_EQ(h->triangle, 7u);
    EXPECT_FALSE(intersectTriangle({{8, 8, 5}, {0, 0, -1}}, t, 0)); // outside (u + v > 1)
    EXPECT_FALSE(intersectTriangle({{2, 3, 5}, {0, 0, 1}}, t, 0));  // behind the origin
    EXPECT_FALSE(intersectTriangle({{2, 3, 5}, {1, 0, 0}}, t, 0));  // parallel
}

TEST(RenderBvh, RayBoxHits) {
    // Box [100,200] x [0,50] x [0,20]. A ray from x = 0 along +x at (y, z) = (25, 10) enters the
    // W1 face x = 100 at t = 100; from inside (x = 150) it leaves at x = 200, t = 50.
    const Bvh bvh(boxTriangles({100, 0, 0}, {100, 50, 20}));
    const auto h = bvh.intersect({{0, 25, 10}, {1, 0, 0}});
    ASSERT_TRUE(h);
    EXPECT_NEAR(h->t, 100.0f, 1e-4f);
    const auto inside = bvh.intersect({{150, 25, 10}, {1, 0, 0}});
    ASSERT_TRUE(inside);
    EXPECT_NEAR(inside->t, 50.0f, 1e-4f);
    // Misses above the box (z = 25 > 20) and when tMax ends before the box.
    EXPECT_FALSE(bvh.intersect({{0, 25, 25}, {1, 0, 0}}));
    EXPECT_FALSE(bvh.intersect({{0, 25, 10}, {1, 0, 0}, 0.0f, 99.0f}));
    EXPECT_TRUE(bvh.occluded({{0, 25, 10}, {1, 0, 0}, 0.0f, 101.0f}));
    EXPECT_FALSE(bvh.occluded({{0, 25, 10}, {1, 0, 0}, 0.0f, 99.0f}));
}

TEST(RenderBvh, MatchesBruteForceOnRandomScene) {
    Rng rng(42, 1);
    std::vector<Triangle> tris;
    for (int i = 0; i < 3000; ++i) {
        const V3 c{rng.next() * 2000 - 1000, rng.next() * 2000 - 1000, rng.next() * 2000 - 1000};
        const auto r = [&] { return V3{rng.next() * 80 - 40, rng.next() * 80 - 40, rng.next() * 80 - 40}; };
        tris.push_back({c + r(), c + r(), c + r()});
    }
    // A few big and stacked (identical) triangles too.
    tris.push_back({{-3000, -3000, 0}, {3000, -3000, 0}, {0, 3000, 0}});
    for (int i = 0; i < 20; ++i) tris.push_back({{0, 0, 500}, {50, 0, 500}, {0, 50, 500}});
    const Bvh bvh(tris);
    EXPECT_EQ(bvh.triangleCount(), tris.size());
    int hits = 0;
    for (int i = 0; i < 4000; ++i) {
        const V3 o{rng.next() * 3000 - 1500, rng.next() * 3000 - 1500, rng.next() * 3000 - 1500};
        const V3 d = normalize(V3{rng.next() - 0.5f, rng.next() - 0.5f, rng.next() - 0.5f});
        const Ray ray{o, d};
        const auto a = bvh.intersect(ray);
        const auto b = bruteForceIntersect(tris, ray);
        ASSERT_EQ(a.has_value(), b.has_value()) << "ray " << i;
        EXPECT_EQ(bvh.occluded(ray), b.has_value()) << "ray " << i;
        if (a) {
            ++hits;
            EXPECT_FLOAT_EQ(a->t, b->t) << "ray " << i;
        }
    }
    EXPECT_GT(hits, 500); // the comparison exercised real hits
}

TEST(RenderBvh, EmptyAndFilteredQueries) {
    const Bvh empty;
    EXPECT_FALSE(empty.intersect({{0, 0, 0}, {1, 0, 0}}));
    EXPECT_FALSE(empty.occluded({{0, 0, 0}, {1, 0, 0}}));
    // Two parallel walls at x = 10 (triangles 0..1 of the first box) and x = 20: rejecting
    // the first box's triangles lets the ray reach the second.
    std::vector<Triangle> tris = boxTriangles({10, -5, -5}, {1, 10, 10});
    const auto first = tris.size();
    auto more = boxTriangles({20, -5, -5}, {1, 10, 10});
    tris.insert(tris.end(), more.begin(), more.end());
    const Bvh bvh(tris);
    struct Ctx {
        std::size_t first;
    } ctx{first};
    const auto accept = [](const void* c, const Ray&, const Hit& h) {
        return h.triangle >= static_cast<const Ctx*>(c)->first;
    };
    const auto h = bvh.intersect({{0, 1.3f, 2.1f}, {1, 0, 0}}, accept, &ctx);
    ASSERT_TRUE(h);
    EXPECT_NEAR(h->t, 20.0f, 1e-4f);
    int visits = 0;
    const auto passAll = [](void* c, const Ray&, const Hit&) {
        ++*static_cast<int*>(c);
        return true;
    };
    EXPECT_FALSE(bvh.occluded({{0, 1.3f, 2.1f}, {1, 0, 0}}, passAll, &visits));
    EXPECT_EQ(visits, 4); // entry + exit face of each box
}
