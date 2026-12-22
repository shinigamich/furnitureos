// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/render/camera.hpp"
#include "fos/render/image.hpp"
#include "fos/render/lighting.hpp"
#include "fos/render/scene.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>

/// Progressive multithreaded CPU path tracer.
///
/// THREADS AND OWNERSHIP: a Renderer owns one coordinator thread (start()) that runs passes; each
/// pass renders one sample per pixel, split into 32 x 32 pixel tiles that the worker threads of
/// its own pool take in order from an atomic counter. The scene and lighting are immutable and
/// shared read-only (std::shared_ptr<const ...>). The accumulation buffers are written only by
/// the workers (disjoint tiles) and read under a mutex by snapshot() between passes. Every sample
/// uses a random sequence seeded by (pixel, sample index), so the image does not depend on the
/// number of threads or their timing. No global state.
namespace fos::render {

class ThreadPool;

struct RenderSettings {
    int width = 1280, height = 720;
    int maxSamples = 0;       ///< Stop after this many samples per pixel; 0 = until stop().
    double maxSeconds = 0.0;  ///< Stop after this time; 0 = no limit.
    int maxBounces = 5;       ///< Path length limit (Russian roulette from bounce 2).
    int threads = 0;          ///< Worker threads; 0 = std::thread::hardware_concurrency().
    float clampIndirect = 20.0f; ///< Luminance clamp of indirect contributions (fireflies); 0 = off.
};

/// Resolution presets (width x height).
enum class ResolutionPreset { Hd, FullHd, Uhd4k };
void resolutionOf(ResolutionPreset preset, int& width, int& height) noexcept;

class Renderer {
public:
    Renderer(std::shared_ptr<const Scene> scene, std::shared_ptr<const Lighting> lighting, RenderCamera camera,
             RenderSettings settings);
    ~Renderer(); ///< Stops and joins all threads.
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// Starts rendering in the background (no-op while running). Passes continue until
    /// maxSamples / maxSeconds is reached or stop() is called.
    void start();
    /// Requests cancellation and waits until the threads have finished (at most one tile per
    /// worker after the request). Safe to call repeatedly.
    void stop();
    /// Requests cancellation without waiting.
    void requestStop() noexcept { cancel_.store(true); }
    bool running() const noexcept { return running_.load(); }

    /// Renders `passes` samples per pixel on the calling thread's pool (blocking). Returns the
    /// number of completed passes (fewer when cancelled through requestStop() from elsewhere).
    int renderPasses(int passes);

    int samples() const noexcept { return samples_.load(); }
    double elapsedSeconds() const noexcept;
    const RenderSettings& settings() const noexcept { return settings_; }

    /// Average radiance so far (linear) and the guide buffers.
    FloatImage radiance() const;
    GuideBuffers guides() const;
    /// Tone-mapped picture of the current state (denoise strength falls with the sample count).
    Image8 snapshot(const ToneSettings& tone) const;

private:
    bool runPass(int sampleIndex);
    void renderTile(int tile, int sampleIndex);
    int tilesX() const noexcept;
    int tileCount() const noexcept;

    std::shared_ptr<const Scene> scene_;
    std::shared_ptr<const Lighting> lighting_;
    RenderCamera camera_;
    RenderSettings settings_;
    std::unique_ptr<ThreadPool> pool_;
    std::thread coordinator_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> running_{false};
    std::atomic<int> samples_{0};
    std::chrono::steady_clock::time_point startTime_{};
    double accumulatedSeconds_ = 0.0;   ///< Time of finished runs (guarded by timeMutex_).
    bool timing_ = false;
    mutable std::mutex timeMutex_;
    mutable std::mutex bufferMutex_; ///< Guards the accumulation buffers below.
    std::vector<V3> radianceSum_, albedoSum_, normalSum_;
    std::vector<float> depthSum_;
    std::vector<int> tileSamples_;   ///< Completed samples per tile.
};

/// One path-traced radiance estimate along `ray` (exposed for tests). `primary` = the ray
/// comes from the camera (room walls are seen only from the inside).
struct PathSample {
    V3 radiance;
    V3 albedo{1, 1, 1};
    V3 normal{0, 0, 0};
    float depth = 1.0e9f;
};
PathSample tracePath(const Scene& scene, const Lighting& lighting, const Ray& ray, Rng& rng, int maxBounces,
                     float clampIndirect, float pixelSpread = 0.0f); ///< pixelSpread: CameraRays::pixelAngle(),
                                                              ///< used to filter pictures (0 = no filtering).

} // namespace fos::render
