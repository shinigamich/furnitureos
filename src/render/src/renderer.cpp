// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/renderer.hpp"

#include "thread_pool.hpp"

namespace fos::render {
namespace {
constexpr int kTile = 32;
} // namespace

void resolutionOf(ResolutionPreset preset, int& width, int& height) noexcept {
    switch (preset) {
    case ResolutionPreset::Hd: width = 1280; height = 720; return;
    case ResolutionPreset::FullHd: width = 1920; height = 1080; return;
    case ResolutionPreset::Uhd4k: width = 3840; height = 2160; return;
    }
    width = 1280;
    height = 720;
}

Renderer::Renderer(std::shared_ptr<const Scene> scene, std::shared_ptr<const Lighting> lighting, RenderCamera camera,
                   RenderSettings settings)
    : scene_(std::move(scene)), lighting_(std::move(lighting)), camera_(camera), settings_(settings) {
    settings_.width = std::clamp(settings_.width, 1, 16384);
    settings_.height = std::clamp(settings_.height, 1, 16384);
    settings_.maxBounces = std::clamp(settings_.maxBounces, 1, 64);
    int threads = settings_.threads > 0 ? settings_.threads : static_cast<int>(std::thread::hardware_concurrency());
    settings_.threads = std::clamp(threads, 1, 256);
    const auto n = static_cast<std::size_t>(settings_.width) * static_cast<std::size_t>(settings_.height);
    radianceSum_.assign(n, V3{});
    albedoSum_.assign(n, V3{});
    normalSum_.assign(n, V3{});
    depthSum_.assign(n, 0.0f);
    tileSamples_.assign(static_cast<std::size_t>(tileCount()), 0);
}

Renderer::~Renderer() { stop(); }

int Renderer::tilesX() const noexcept { return (settings_.width + kTile - 1) / kTile; }
int Renderer::tileCount() const noexcept { return tilesX() * ((settings_.height + kTile - 1) / kTile); }

double Renderer::elapsedSeconds() const noexcept {
    std::lock_guard lock(timeMutex_);
    double s = accumulatedSeconds_;
    if (timing_) s += std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime_).count();
    return s;
}

void Renderer::renderTile(int tile, int sampleIndex) {
    if (cancel_.load(std::memory_order_relaxed)) return;
    const int tx = tile % tilesX(), ty = tile / tilesX();
    const int x0 = tx * kTile, y0 = ty * kTile;
    const int x1 = std::min(x0 + kTile, settings_.width), y1 = std::min(y0 + kTile, settings_.height);
    const CameraRays cam(camera_, settings_.width, settings_.height);
    struct Px {
        V3 r, a, n;
        float d;
    };
    std::vector<Px> local(static_cast<std::size_t>((x1 - x0) * (y1 - y0)));
    std::size_t k = 0;
    for (int y = y0; y < y1; ++y) {
        if (cancel_.load(std::memory_order_relaxed)) return; // discard the partial tile
        for (int x = x0; x < x1; ++x, ++k) {
            const auto pixel = static_cast<std::uint64_t>(y) * static_cast<std::uint64_t>(settings_.width) + static_cast<std::uint64_t>(x);
            Rng rng(pixel * 0x9E3779B97F4A7C15ULL + 0x1234567ULL, static_cast<std::uint64_t>(sampleIndex));
            // Jittered pixel position; the first sample goes through the pixel centre.
            const float jx = sampleIndex == 0 ? 0.5f : rng.next(), jy = sampleIndex == 0 ? 0.5f : rng.next();
            const Ray ray = cam.ray(static_cast<float>(x) + jx, static_cast<float>(y) + jy, rng.next(), rng.next());
            const PathSample s = tracePath(*scene_, *lighting_, ray, rng, settings_.maxBounces, settings_.clampIndirect,
                                         cam.pixelAngle());
            local[k] = {s.radiance, s.albedo, s.normal, s.depth};
        }
    }
    std::lock_guard lock(bufferMutex_);
    k = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x, ++k) {
            const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(settings_.width) + static_cast<std::size_t>(x);
            radianceSum_[i] += local[k].r;
            albedoSum_[i] += local[k].a;
            normalSum_[i] += local[k].n;
            depthSum_[i] += std::min(local[k].d, 1.0e7f);
        }
    ++tileSamples_[static_cast<std::size_t>(tile)];
}

bool Renderer::runPass(int sampleIndex) {
    if (!pool_) pool_ = std::make_unique<ThreadPool>(settings_.threads);
    pool_->parallelFor(tileCount(), [&](int tile) { renderTile(tile, sampleIndex); });
    if (cancel_.load()) return false;
    samples_.fetch_add(1);
    return true;
}

int Renderer::renderPasses(int passes) {
    int done = 0;
    for (int i = 0; i < passes && !cancel_.load(); ++i) {
        if (!runPass(samples_.load())) break;
        ++done;
    }
    return done;
}

void Renderer::start() {
    if (running_.load()) return;
    if (coordinator_.joinable()) coordinator_.join();
    cancel_.store(false);
    running_.store(true);
    {
        std::lock_guard lock(timeMutex_);
        startTime_ = std::chrono::steady_clock::now();
        timing_ = true;
    }
    coordinator_ = std::thread([this] {
        while (!cancel_.load()) {
            if (settings_.maxSamples > 0 && samples_.load() >= settings_.maxSamples) break;
            if (settings_.maxSeconds > 0 && elapsedSeconds() >= settings_.maxSeconds) break;
            if (!runPass(samples_.load())) break;
        }
        {
            std::lock_guard lock(timeMutex_);
            accumulatedSeconds_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime_).count();
            timing_ = false;
        }
        running_.store(false);
    });
}

void Renderer::stop() {
    cancel_.store(true);
    if (coordinator_.joinable()) coordinator_.join();
}

FloatImage Renderer::radiance() const {
    FloatImage img{settings_.width, settings_.height, {}};
    img.pixels.resize(radianceSum_.size());
    std::lock_guard lock(bufferMutex_);
    for (int y = 0; y < settings_.height; ++y)
        for (int x = 0; x < settings_.width; ++x) {
            const int n = tileSamples_[static_cast<std::size_t>((y / kTile) * tilesX() + x / kTile)];
            const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(settings_.width) + static_cast<std::size_t>(x);
            img.pixels[i] = n > 0 ? radianceSum_[i] * (1.0f / static_cast<float>(n)) : V3{};
        }
    return img;
}

GuideBuffers Renderer::guides() const {
    GuideBuffers g;
    g.albedo = {settings_.width, settings_.height, std::vector<V3>(albedoSum_.size())};
    g.normal = {settings_.width, settings_.height, std::vector<V3>(normalSum_.size())};
    g.depth.resize(depthSum_.size());
    std::lock_guard lock(bufferMutex_);
    for (int y = 0; y < settings_.height; ++y)
        for (int x = 0; x < settings_.width; ++x) {
            const int n = tileSamples_[static_cast<std::size_t>((y / kTile) * tilesX() + x / kTile)];
            const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(settings_.width) + static_cast<std::size_t>(x);
            const float s = n > 0 ? 1.0f / static_cast<float>(n) : 0.0f;
            g.albedo.pixels[i] = albedoSum_[i] * s;
            g.normal.pixels[i] = normalSum_[i] * s;
            g.depth[i] = depthSum_[i] * s;
        }
    return g;
}

Image8 Renderer::snapshot(const ToneSettings& tone) const {
    const FloatImage r = radiance();
    ToneSettings t = tone;
    t.exposureEv += lighting_->exposureBiasEv;
    if (!tone.denoise) return toneMap(r, t);
    const GuideBuffers g = guides();
    // Strength falls with the sample count: 1 at 1 spp, ~0.35 at 64 spp, 0.25 floor.
    const float strength = std::max(0.25f, 1.0f / std::pow(static_cast<float>(std::max(1, samples())), 0.25f));
    return toneMap(r, t, &g, strength);
}

} // namespace fos::render
