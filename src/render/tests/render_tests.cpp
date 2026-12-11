// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/domain/fixtures.hpp"
#include "fos/render/renderer.hpp"

#include "../src/thread_pool.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <thread>
#include <vector>

using namespace fos;
using namespace fos::render;

namespace {

/// Uniform sky of radiance `sky` above the horizon, black below; no sun, no area lights.
std::shared_ptr<const Lighting> uniformSky(float sky) {
    auto l = std::make_shared<Lighting>();
    l->sunIrradiance = {0, 0, 0};
    l->sky = Sky{{sky, sky, sky}, {sky, sky, sky}, {0, 0, 0}, 0.0f};
    return l;
}

/// Only the default floor, matte grey of the given albedo.
std::shared_ptr<const Scene> floorScene(float albedo) {
    SceneOptions o;
    o.finish.floor = {Finish::Matte, {albedo, albedo, albedo}, 1.0f, TextureKind::None};
    return std::make_shared<const Scene>(buildScene(domain::Model{}, o));
}

RenderCamera lookingDown() {
    RenderCamera c;
    c.eye = {0, 0, 1000};
    c.target = {0, 0, 0};
    c.up = {0, 1, 0};
    return c;
}

double meanLuminance(const FloatImage& img) {
    double s = 0;
    for (const V3& p : img.pixels) s += luminance(p);
    return s / static_cast<double>(img.pixels.size());
}

/// A horizontal pane 1000 x 1000 x 4 mm at z = 500 of the given material kind.
domain::Model pane(domain::MaterialKind kind) {
    domain::Model m;
    domain::Material mat;
    mat.id = domain::MaterialId("mat.pane");
    mat.kind = kind;
    mat.color = {255, 255, 255};
    m.materials.push_back(mat);
    domain::Assembly a;
    a.id = domain::AssemblyId("a");
    domain::Part p;
    p.id = domain::PartId("a/pane");
    p.length = 1000;
    p.width = 1000;
    p.thickness = 4;
    p.material = mat.id;
    p.placement = geometry::Transform::translation({-500, -500, 500});
    a.parts.push_back(p);
    m.assemblies.push_back(a);
    return m;
}

} // namespace

TEST(RenderCamera, CentreRayAndFieldOfView) {
    const CameraRays cam(lookingDown(), 64, 64);
    const Ray centre = cam.ray(32, 32);
    EXPECT_NEAR(centre.direction.z, -1.0f, 1e-6f);
    // Top edge of the image: 15 degrees off axis (30 degree vertical field of view), towards +y (up).
    const Ray top = cam.ray(32, 0);
    EXPECT_NEAR(std::acos(-top.direction.z) * 180.0f / kPi, 15.0f, 1e-3f);
    EXPECT_GT(top.direction.y, 0.0f);
    // Depth of field is off by default: lens samples do not move the origin.
    EXPECT_EQ(cam.ray(10, 10, 0.0f, 0.0f).origin, cam.ray(10, 10, 1.0f, 1.0f).origin);
}

TEST(RenderPathTracer, FurnaceDiffuseFloorUnderUniformSky) {
    // A Lambertian floor of albedo 0.5 under a uniform sky of radiance 1 reflects
    // L = albedo * L_sky = 0.5 in every direction; every cosine-sampled bounce escapes to the
    // sky, so each sample is exactly 0.5.
    RenderSettings s;
    s.width = 64;
    s.height = 64;
    s.threads = 2;
    Renderer r(floorScene(0.5f), uniformSky(1.0f), lookingDown(), s);
    EXPECT_EQ(r.renderPasses(8), 8);
    EXPECT_EQ(r.samples(), 8);
    const FloatImage img = r.radiance();
    ASSERT_EQ(img.pixels.size(), 64u * 64u);
    EXPECT_NEAR(meanLuminance(img), 0.5, 1e-4);
    for (const V3& p : img.pixels) EXPECT_NEAR(p.y, 0.5f, 1e-4f);
}

TEST(RenderPathTracer, SunOnFloorMatchesLambert) {
    // Sun of irradiance 2 at 45 degrees elevation, black sky: radiance of a Lambertian floor of
    // albedo 0.5 = albedo / pi * E * cos(45 deg) = 0.5 / 3.14159 * 2 * 0.70711 = 0.22508.
    auto l = std::make_shared<Lighting>(*uniformSky(0.0f));
    l->sunDirection = normalize(V3{0, -1, 1});
    l->sunIrradiance = {2, 2, 2};
    RenderSettings s;
    s.width = 64;
    s.height = 64;
    Renderer r(floorScene(0.5f), l, lookingDown(), s);
    r.renderPasses(16);
    const FloatImage img = r.radiance();
    EXPECT_NEAR(meanLuminance(img), 0.22508, 0.0023); // 1 %: the 0.5 degree sun cone varies cos
    // Every pixel is lit (no occluders): standard deviation small.
    double var = 0;
    for (const V3& p : img.pixels) var += (p.y - 0.22508) * (p.y - 0.22508);
    EXPECT_LT(std::sqrt(var / static_cast<double>(img.pixels.size())), 0.005);
}

TEST(RenderPathTracer, CabinetCastsShadowAndImageIsDeterministic) {
    // Basic cabinet on the floor in sunlight: the image has dark (shadow) and bright pixels,
    // and does not depend on the number of threads.
    auto scene = std::make_shared<const Scene>(buildScene(domain::fixtures::basicCabinet(), SceneOptions{}));
    auto light = std::make_shared<const Lighting>(makeLighting(LightPreset::Day, *scene));
    RenderCamera cam;
    cam.eye = {2400, -2600, 1800};
    cam.target = {400, 280, 360};
    RenderSettings s;
    s.width = 64;
    s.height = 64;
    s.threads = 1;
    Renderer a(scene, light, cam, s);
    a.renderPasses(4);
    s.threads = 4;
    Renderer b(scene, light, cam, s);
    b.renderPasses(4);
    const FloatImage ia = a.radiance(), ib = b.radiance();
    ASSERT_EQ(ia.pixels.size(), ib.pixels.size());
    for (std::size_t i = 0; i < ia.pixels.size(); ++i) ASSERT_EQ(ia.pixels[i], ib.pixels[i]) << i;
    int dark = 0, bright = 0;
    for (const V3& p : ia.pixels) {
        const float y = luminance(p);
        dark += y < 0.3f ? 1 : 0;
        bright += y > 0.6f ? 1 : 0;
    }
    EXPECT_GT(dark, 50);
    EXPECT_GT(bright, 200);
    const Image8 shot = a.snapshot(ToneSettings{});
    EXPECT_EQ(shot.rgba.size(), 64u * 64u * 4u);
}

TEST(RenderPathTracer, GlassTransmitsOpaqueBlocks) {
    // Camera under a horizontal pane looking up at a uniform sky of radiance 1 (black below the
    // horizon, no floor). Clear glass transmits (1 - R) / (1 + R) with R = ((1.52 - 1) / 2.52)^2
    // = 0.0426 at normal incidence: 0.918; an opaque board transmits nothing (its lower face
    // only sees the black lower hemisphere).
    RenderCamera cam;
    cam.eye = {0, 0, 0};
    cam.target = {0, 0, 1000};
    cam.up = {0, 1, 0};
    cam.fovYDeg = 20;
    SceneOptions o;
    o.defaultFloor = false;
    RenderSettings s;
    s.width = 32;
    s.height = 32;
    const auto run = [&](domain::MaterialKind kind) {
        Renderer r(std::make_shared<const Scene>(buildScene(pane(kind), o)), uniformSky(1.0f), cam, s);
        r.renderPasses(32);
        return meanLuminance(r.radiance());
    };
    const double glass = run(domain::MaterialKind::Glass);
    EXPECT_NEAR(glass, 0.918, 0.03);
    EXPECT_LT(run(domain::MaterialKind::Particleboard), 0.02);
}

TEST(RenderRenderer, CancellationIsPrompt) {
    auto scene = std::make_shared<const Scene>(buildScene(domain::fixtures::basicCabinet(), SceneOptions{}));
    auto light = std::make_shared<const Lighting>(makeLighting(LightPreset::Evening, *scene));
    RenderCamera cam;
    cam.eye = {2400, -2600, 1800};
    cam.target = {400, 280, 360};
    RenderSettings s;
    s.width = 640;
    s.height = 360;
    s.threads = 2;
    Renderer r(scene, light, cam, s);
    r.start();
    EXPECT_TRUE(r.running());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const auto t0 = std::chrono::steady_clock::now();
    r.stop();
    const double stopSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    EXPECT_FALSE(r.running());
    EXPECT_LT(stopSeconds, 1.0);
    const int after = r.samples();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_EQ(r.samples(), after); // nothing runs after stop()

    // A blocking renderPasses() is cut short by requestStop() from another thread.
    Renderer b(scene, light, cam, s);
    std::thread stopper([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        b.requestStop();
    });
    const int done = b.renderPasses(100000);
    stopper.join();
    EXPECT_LT(done, 100000);

    // maxSamples ends a background render by itself.
    RenderSettings few = s;
    few.width = 64;
    few.height = 64;
    few.maxSamples = 3;
    Renderer c(scene, light, cam, few);
    c.start();
    for (int i = 0; i < 500 && c.running(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    EXPECT_FALSE(c.running());
    EXPECT_EQ(c.samples(), 3);
    EXPECT_GT(c.elapsedSeconds(), 0.0);
}

TEST(RenderThreadPool, EveryIndexOnceAcrossManyShortJobs) {
    // More workers than cores and jobs far shorter than a wake-up: workers regularly wake after
    // the job they were woken for has finished. Each job must still run every index exactly once
    // and nothing may run after parallelFor() returned (the counters belong to that job only).
    ThreadPool pool(16);
    EXPECT_EQ(pool.size(), 16);
    for (int job = 0; job < 3000; ++job) {
        const int count = 1 + job % 7;
        std::vector<std::atomic<int>> hits(static_cast<std::size_t>(count));
        pool.parallelFor(count, [&](int i) { hits[static_cast<std::size_t>(i)].fetch_add(1); });
        for (int i = 0; i < count; ++i) ASSERT_EQ(hits[static_cast<std::size_t>(i)].load(), 1) << job << " " << i;
    }
    pool.parallelFor(0, [](int) { FAIL(); }); // nothing to do: returns at once
}

TEST(RenderRenderer, SnapshotWhileRenderingAndAfterStop) {
    // The Render workspace computes pictures on another thread while the passes run and right
    // after stop(); the buffers are read under the renderer's lock.
    auto scene = std::make_shared<const Scene>(buildScene(domain::fixtures::basicCabinet(), SceneOptions{}));
    auto light = std::make_shared<const Lighting>(makeLighting(LightPreset::Studio, *scene));
    RenderCamera cam;
    cam.eye = {2400, -2600, 1800};
    cam.target = {400, 280, 360};
    RenderSettings s;
    s.width = 96;
    s.height = 64;
    s.threads = 4;
    for (int round = 0; round < 5; ++round) {
        auto r = std::make_shared<Renderer>(scene, light, cam, s);
        r->start();
        while (r->samples() == 0) std::this_thread::yield();
        auto shot = std::async(std::launch::async, [r] { return r->snapshot(ToneSettings{}); });
        r->stop();
        auto last = std::async(std::launch::async, [r] { return r->snapshot(ToneSettings{}); });
        r.reset(); // the tasks keep the renderer alive until they are done
        EXPECT_EQ(shot.get().rgba.size(), 96u * 64u * 4u);
        EXPECT_EQ(last.get().rgba.size(), 96u * 64u * 4u);
    }
}

TEST(RenderToneMap, AcesAndExposure) {
    EXPECT_FLOAT_EQ(acesFilm(0.0f), 0.0f);
    // ACES fit at x = 1: (2.51 + 0.03) / (2.43 + 0.59 + 0.14) = 2.54 / 3.16 = 0.80380.
    EXPECT_NEAR(acesFilm(1.0f), 0.80380f, 1e-5f);
    EXPECT_FLOAT_EQ(acesFilm(100.0f), 1.0f);
    for (float x = 0.0f; x < 10.0f; x += 0.1f) EXPECT_LE(acesFilm(x), acesFilm(x + 0.1f));
    FloatImage img{2, 1, {V3{0.18f, 0.18f, 0.18f}, V3{0, 0, 0}}};
    ToneSettings t;
    t.denoise = false;
    const Image8 a = toneMap(img, t);
    t.exposureEv = 1.0f;
    const Image8 b = toneMap(img, t);
    EXPECT_GT(b.rgba[0], a.rgba[0]);
    EXPECT_EQ(a.rgba[4], 0);
    EXPECT_EQ(a.rgba[3], 255);
    // sRGB transfer round trip.
    for (int i = 0; i <= 255; i += 15)
        EXPECT_NEAR(linearToSrgb(srgbToLinear(static_cast<float>(i) / 255.0f)) * 255.0f, static_cast<float>(i), 1e-3f);
}

TEST(RenderToneMap, DenoiseKeepsFlatAreasAndEdges) {
    // Left half radiance 0.2, right half 0.8, constant albedo/normal/depth except a depth step
    // at the same edge: the filter must not bleed across it, and flat noise-free areas stay flat.
    const int w = 32, h = 8;
    FloatImage img{w, h, std::vector<V3>(static_cast<std::size_t>(w * h))};
    GuideBuffers g;
    g.albedo = {w, h, std::vector<V3>(static_cast<std::size_t>(w * h), V3{1, 1, 1})};
    g.normal = {w, h, std::vector<V3>(static_cast<std::size_t>(w * h), V3{0, 0, 1})};
    g.depth.assign(static_cast<std::size_t>(w * h), 1000.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto i = static_cast<std::size_t>(y * w + x);
            img.pixels[i] = x < w / 2 ? V3{0.2f, 0.2f, 0.2f} : V3{0.8f, 0.8f, 0.8f};
            if (x >= w / 2) g.depth[i] = 3000.0f;
        }
    const FloatImage d = denoise(img, g, 1.0f);
    EXPECT_NEAR(d.at(2, 4).x, 0.2f, 1e-4f);
    EXPECT_NEAR(d.at(w / 2 - 1, 4).x, 0.2f, 0.01f);
    EXPECT_NEAR(d.at(w / 2, 4).x, 0.8f, 0.01f);
}
