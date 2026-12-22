// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/renderer.hpp"
#include "fos/render/surface_image.hpp"
#include "fos/render/texture.hpp"

#include <cmath>

namespace fos::render {
namespace {

constexpr float kGlassIor = 1.52f;

/// Camera rays see room geometry only where it faces the room interior from the front, so the
/// walls and the ceiling between an outside camera and the furniture are see-through.
bool acceptPrimary(const void* context, const Ray& ray, const Hit& hit) {
    const auto& sh = static_cast<const Scene*>(context)->shading[hit.triangle];
    if ((sh.flags & kFlagRoom) == 0) return true;
    return (sh.flags & kFlagInteriorFacing) != 0 && dot(ray.direction, sh.normal) < 0;
}

struct ShadowContext {
    const Scene* scene;
    V3 transmittance{1, 1, 1};
};

/// Shadow rays pass through glass (thin-pane approximation: no refraction offset), attenuated
/// by the square root of the glass tint and 8 % Fresnel loss per surface.
bool shadowVisit(void* context, const Ray&, const Hit& hit) {
    auto* c = static_cast<ShadowContext*>(context);
    const auto& app = c->scene->appearances[c->scene->shading[hit.triangle].appearance];
    if (app.finish != Finish::Glass) return false;
    c->transmittance *= V3{std::sqrt(app.albedo.x), std::sqrt(app.albedo.y), std::sqrt(app.albedo.z)} * 0.92f;
    return maxComponent(c->transmittance) > 0.01f;
}

V3 visibility(const Scene& scene, V3 origin, V3 dir, float tMax) {
    ShadowContext ctx{&scene};
    Ray r{origin, dir, 0.0f, tMax};
    if (scene.bvh.occluded(r, &shadowVisit, &ctx)) return {0, 0, 0};
    return ctx.transmittance;
}

float schlick(float f0, float cosTheta) {
    const float m = std::clamp(1.0f - cosTheta, 0.0f, 1.0f);
    const float m2 = m * m;
    return f0 + (1.0f - f0) * m2 * m2 * m;
}

V3 schlick(V3 f0, float cosTheta) {
    const float m = std::clamp(1.0f - cosTheta, 0.0f, 1.0f);
    const float m5 = m * m * m * m * m;
    return f0 + (V3{1, 1, 1} - f0) * m5;
}

/// Exact Fresnel reflectance of a dielectric; `eta` = n_incident / n_transmitted.
float fresnelDielectric(float cosI, float eta) {
    const float sin2T = eta * eta * (1.0f - cosI * cosI);
    if (sin2T >= 1.0f) return 1.0f;
    const float cosT = std::sqrt(1.0f - sin2T);
    const float rs = (eta * cosI - cosT) / (eta * cosI + cosT);
    const float rp = (cosI - eta * cosT) / (cosI + eta * cosT);
    return 0.5f * (rs * rs + rp * rp);
}

V3 reflect(V3 d, V3 n) { return d - n * (2.0f * dot(d, n)); }

/// GGX microfacet normal (slope-space sampling) with roughness alphas along the frame's t / b.
V3 sampleGgxNormal(const Onb& f, float ax, float ay, float u1, float u2) {
    const float r = std::sqrt(u2 / std::max(1.0f - u2, 1e-6f));
    const float phi = 2.0f * kPi * u1;
    return normalize(f.toWorld(normalize(V3{-ax * r * std::cos(phi), -ay * r * std::sin(phi), 1.0f})));
}

V3 cosineSample(const Onb& f, float u1, float u2) {
    const float r = std::sqrt(u1), phi = 2.0f * kPi * u2;
    return f.toWorld({r * std::cos(phi), r * std::sin(phi), std::sqrt(std::max(0.0f, 1.0f - u1))});
}

/// Front-facing area light hit by the ray before tMax.
V3 hitAreaLights(const Lighting& l, const Ray& ray, float tMax) {
    V3 out{0, 0, 0};
    float best = tMax;
    for (const AreaLight& a : l.areas) {
        const V3 n = cross(a.edgeU, a.edgeV);
        const float denom = dot(ray.direction, n);
        if (denom >= 0) continue; // back side or parallel
        const float t = dot(a.corner - ray.origin, n) / denom;
        if (!(t > 1e-3f && t < best)) continue;
        const V3 q = ray.origin + ray.direction * t - a.corner;
        const float s = dot(q, a.edgeU) / dot(a.edgeU, a.edgeU), w = dot(q, a.edgeV) / dot(a.edgeV, a.edgeV);
        if (s < 0 || s > 1 || w < 0 || w > 1) continue;
        best = t;
        out = a.radiance;
    }
    return out;
}

float coatWeight(Finish f) {
    switch (f) {
    case Finish::Lacquer: return 1.0f;
    case Finish::Melamine: return 0.7f;
    case Finish::Wood: return 0.6f;
    default: return 0.0f;
    }
}

V3 clampLum(V3 c, float limit) {
    if (limit <= 0) return c;
    const float l = luminance(c);
    return l > limit ? c * (limit / l) : c;
}

/// Direct light (sun + one area light) for a Lambertian lobe of weight `w` (= beta * albedo).
V3 directLight(const Scene& scene, const Lighting& l, V3 p, V3 n, V3 w, Rng& rng) {
    V3 out{0, 0, 0};
    const float eps = 0.02f + 2e-5f * maxComponent(vmax(p, -p));
    const V3 origin = p + n * eps;
    if (maxComponent(l.sunIrradiance) > 0 && dot(n, l.sunDirection) > -0.02f) {
        // Uniform direction in the sun cone (soft shadows).
        const float cosMax = std::cos(l.sunAngularRadius);
        const float z = 1.0f - rng.next() * (1.0f - cosMax);
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z)), phi = 2.0f * kPi * rng.next();
        const V3 dir = normalize(Onb(l.sunDirection).toWorld({r * std::cos(phi), r * std::sin(phi), z}));
        const float c = dot(n, dir);
        if (c > 0) {
            const V3 vis = visibility(scene, origin, dir, 1.0e9f);
            out += w * l.sunIrradiance * vis * (c / kPi);
        }
    } else {
        rng.next();
        rng.next();
    }
    if (!l.areas.empty()) {
        const auto k = std::min(static_cast<std::size_t>(rng.next() * static_cast<float>(l.areas.size())), l.areas.size() - 1);
        const AreaLight& a = l.areas[k];
        const V3 x = a.corner + a.edgeU * rng.next() + a.edgeV * rng.next();
        V3 d = x - origin;
        const float dist2 = dot(d, d), dist = std::sqrt(dist2);
        d = d * (1.0f / dist);
        const V3 ln = cross(a.edgeU, a.edgeV);
        const float area = length(ln);
        const float cosL = -dot(d, ln) / area, cosS = dot(n, d);
        if (cosL > 0 && cosS > 0) {
            const V3 vis = visibility(scene, origin, d, dist * 0.999f);
            const float g = cosS * cosL * area * static_cast<float>(l.areas.size()) / dist2;
            out += w * a.radiance * vis * (g / kPi);
        }
    } else {
        rng.next();
        rng.next();
        rng.next();
    }
    return out;
}

} // namespace

PathSample tracePath(const Scene& scene, const Lighting& l, const Ray& cameraRay, Rng& rng, int maxBounces,
                     float clampIndirect, float pixelSpread) {
    PathSample out;
    float travelled = 0; // path length so far, mm (ray directions are unit)
    V3 radiance{0, 0, 0}, beta{1, 1, 1};
    Ray ray = cameraRay;
    bool specular = true; // the last bounce could see light sources directly
    bool primary = true;  // still on the camera ray (or refracted through glass)
    const float sunCos = std::cos(l.sunAngularRadius);
    const float sunSolidAngle = 2.0f * kPi * (1.0f - sunCos);
    for (int depth = 0; depth <= maxBounces; ++depth) {
        const auto hit = primary ? scene.bvh.intersect(ray, &acceptPrimary, &scene) : scene.bvh.intersect(ray);
        const float tHit = hit ? hit->t : 3.0e38f;
        const float limit = depth == 0 ? 0.0f : clampIndirect;
        if (specular && !l.areas.empty()) {
            const V3 e = hitAreaLights(l, ray, tHit);
            if (maxComponent(e) > 0) {
                radiance += clampLum(beta * e, limit);
                break;
            }
        }
        if (!hit) {
            V3 sky = l.skyRadiance(ray.direction);
            if (specular && maxComponent(l.sunIrradiance) > 0 && dot(ray.direction, l.sunDirection) >= sunCos)
                sky += l.sunIrradiance / sunSolidAngle;
            radiance += clampLum(beta * sky, limit);
            break;
        }
        const TriangleShading& sh = scene.shading[hit->triangle];
        const Appearance& app = scene.appearances[sh.appearance];
        const V3 p = ray.origin + ray.direction * hit->t;
        const bool front = dot(ray.direction, sh.normal) < 0;
        const V3 n = front ? sh.normal : -sh.normal;
        const V3 wi = -ray.direction;
        const float cosI = std::max(dot(wi, n), 1e-4f);
        const float eps = 0.02f + 2e-5f * maxComponent(vmax(p, -p));
        const float u = dot(p, sh.uAxis) + sh.uOffset, v = dot(p, sh.vAxis) + sh.vOffset;
        // Procedural detail only where it can be seen (camera ray and first bounce); deeper bounces
        // use the pattern's mean (about 0.9 x base), which costs far less and looks the same.
        travelled += hit->t;
        TextureSample tex;
        if (app.image != nullptr && app.finish != Finish::Glass) {
            // Area seen by one pixel here (mean of the two axes of the slanted footprint).
            const float footprint = travelled * pixelSpread / std::sqrt(std::max(cosI, 0.1f));
            tex = {depth <= 1 ? app.image->color(u, v, footprint) : app.image->texture->mean(), app.roughness};
        } else {
            tex = depth <= 1 ? evalTexture(app.texture, app.albedo, app.roughness, u, v, sh.seed)
                             : TextureSample{app.texture == TextureKind::None ? app.albedo : app.albedo * 0.9f,
                                             app.roughness};
        }
        if (primary) {
            out.depth = hit->t;
            out.normal = n;
            out.albedo = app.finish == Finish::Glass ? V3{1, 1, 1} : tex.color;
        }

        if (app.finish == Finish::Glass) {
            const float eta = front ? 1.0f / kGlassIor : kGlassIor;
            const float f = fresnelDielectric(cosI, eta);
            if (rng.next() < f) {
                ray = {p + n * eps, reflect(ray.direction, n)};
            } else {
                const float sin2T = eta * eta * (1.0f - cosI * cosI);
                const float cosT = std::sqrt(std::max(0.0f, 1.0f - sin2T));
                const V3 t = normalize(ray.direction * eta + n * (eta * cosI - cosT));
                beta *= V3{std::sqrt(app.albedo.x), std::sqrt(app.albedo.y), std::sqrt(app.albedo.z)};
                ray = {p - n * eps, t};
            }
            specular = true;
            continue;
        }
        primary = false;

        const Onb frame(n, sh.uAxis);
        if (app.finish == Finish::Metal || app.finish == Finish::BrushedMetal) {
            const float a = std::max(tex.roughness * tex.roughness, 0.002f);
            const float ax = app.finish == Finish::BrushedMetal ? a * 0.25f : a;
            const float ay = app.finish == Finish::BrushedMetal ? std::min(1.0f, a * 2.5f) : a;
            const V3 h = sampleGgxNormal(frame, ax, ay, rng.next(), rng.next());
            const V3 wo = reflect(ray.direction, h);
            if (dot(wo, n) <= 0) break;
            beta *= schlick(tex.color, std::max(dot(wi, h), 0.0f));
            ray = {p + n * eps, wo};
            specular = true;
        } else {
            const float f = coatWeight(app.finish) * schlick(0.04f, cosI);
            if (rng.next() < f) {
                const float a = std::max(tex.roughness * tex.roughness, 0.002f);
                const V3 h = sampleGgxNormal(frame, a, a, rng.next(), rng.next());
                const V3 wo = reflect(ray.direction, h);
                if (dot(wo, n) <= 0) break;
                ray = {p + n * eps, wo};
                specular = true;
            } else {
                rng.next(); // keep the sequence length independent of the lobe
                beta *= tex.color;
                radiance += clampLum(directLight(scene, l, p, n, beta, rng), depth == 0 ? 0.0f : clampIndirect);
                ray = {p + n * eps, cosineSample(frame, rng.next(), rng.next())};
                specular = false;
            }
        }
        if (depth >= 2) {
            const float q = std::max(0.05f, 1.0f - maxComponent(beta));
            if (rng.next() < q) break;
            beta = beta * (1.0f / (1.0f - q));
        }
    }
    out.radiance = radiance;
    if (!std::isfinite(out.radiance.x) || !std::isfinite(out.radiance.y) || !std::isfinite(out.radiance.z))
        out.radiance = {0, 0, 0};
    return out;
}

} // namespace fos::render
