// SPDX-License-Identifier: AGPL-3.0-only
#include "gl_shaders.hpp"

namespace fos::viewport::detail {

// Per-part state lives in an RGBA8 texture (texel i = part i): rgb = material colour,
// a = flags (bit 0 visible, bit 1 selected, bit 2 hovered). Geometry never changes on selection.
const char* const kMeshVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in float aPart;
layout(location = 3) in vec3 aSurfColor;
layout(location = 4) in vec2 aUv;
layout(location = 5) in vec3 aGrain;
layout(location = 6) in float aKind;
layout(location = 7) in float aTex;
uniform mat4 uView;
uniform mat4 uProj;
uniform sampler2D uState;
uniform vec3 uHighlight;
uniform vec4 uClip;
uniform int uRealistic;
out vec3 vNormal;
out vec3 vColor;
out vec3 vViewPos;
out vec2 vUv;
out vec3 vGrain;
flat out int vSel;
flat out int vHov;
flat out int vKind;
flat out int vTex;
void main() {
    int i = int(aPart + 0.5);
    vec4 s = texelFetch(uState, ivec2(i % 1024, i / 1024), 0);
    int flags = int(s.a * 255.0 + 0.5);
    vSel = (flags >> 1) & 1;
    vHov = (flags >> 2) & 1;
    vColor = vSel == 1 ? uHighlight : (uRealistic == 1 ? aSurfColor : s.rgb);
    vNormal = mat3(uView) * aNormal;
    vGrain = mat3(uView) * aGrain;
    // Per-part offset so neighbouring boards do not show identical grain.
    float seed = fract(float(i) * 0.6180339887) * 100.0;
    vUv = aUv + vec2(seed * 7.0, seed * 3.0);
    vKind = int(aKind + 0.5);
    vTex = int(floor(aTex + 0.5));
    vec4 vp = uView * vec4(aPos, 1.0);
    vViewPos = vp.xyz;
    if ((flags & 1) == 0) { gl_ClipDistance[0] = 1.0; gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
    gl_ClipDistance[0] = dot(vec4(aPos, 1.0), uClip);
    gl_Position = uProj * vp;
}
)";

// Realistic mode: procedural wood grain (value noise, bands across the grain direction u),
// particleboard speckle on raw edges, optional image texture. Every procedural term fades out
// as its period approaches the pixel footprint (fwidth, in mm) so distant boards show no moire.
const char* const kMeshFs = R"(#version 330 core
in vec3 vNormal;
in vec3 vColor;
in vec3 vViewPos;
in vec2 vUv;
in vec3 vGrain;
flat in int vSel;
flat in int vHov;
flat in int vKind;
flat in int vTex;
uniform vec3 uLightDir;
uniform int uRealistic;
uniform sampler2DArray uTex;
uniform int uTexLayer[16];
uniform float uTexAspect[16];
uniform float uTexTile;
uniform float uAlpha;      // < 1: X-ray
uniform int uFlat;         // 1: hidden-line fill (uFlatColor, unlit)
uniform vec3 uFlatColor;
uniform vec3 uHover;
out vec4 fragColor;
float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 w = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), w.x), mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), w.x), w.y);
}
void main() {
    vec3 n = normalize(vNormal);
    float d = max(dot(n, uLightDir), 0.0);
    // Derivatives outside any branch (well-defined for the whole quad).
    vec2 fw = max(fwidth(vUv), vec2(1e-4));
    float tile = uTexTile;
    int t = clamp(vTex, 0, 15);
    vec2 tc = vec2(vUv.x / tile, vUv.y / (tile * uTexAspect[t]));
    vec2 tdx = dFdx(tc), tdy = dFdy(tc);
    if (uFlat == 1) {
        fragColor = vec4(vSel == 1 ? mix(uFlatColor, vColor, 0.35) : (vHov == 1 ? mix(uFlatColor, uHover, 0.25) : uFlatColor), 1.0);
        return;
    }
    vec3 hovered = (vHov == 1 && vSel == 0) ? mix(vColor, uHover, 0.35) : vColor;
    if (uRealistic == 0 || vSel == 1) {
        float k = vSel == 1 ? 0.85 + 0.15 * d : 0.40 + 0.60 * d;
        fragColor = vec4(hovered * k, uAlpha);
        return;
    }
    vec3 base = hovered;
    bool grain = dot(vGrain, vGrain) > 0.25;
    if (vKind == 2) {
        // Raw edge: particleboard chips (speckle ~1 mm and ~0.3 mm).
        float sp = vnoise(vUv * 1.1) * 0.6 + vnoise(vUv * 3.3 + 17.0) * 0.4;
        float amp = 0.30 * (1.0 - smoothstep(0.25, 0.9, max(fw.x, fw.y)));
        base *= 1.0 + amp * (sp - 0.5);
    } else if (vKind == 0 && vTex >= 0 && uTexLayer[t] >= 0) {
        base = textureGrad(uTex, vec3(tc, float(uTexLayer[t])), tdx, tdy).rgb;
    } else if (grain) {
        // Bands across the grain (~9 mm apart, wobbling along it), fine pores, slow tone drift.
        float wob = vnoise(vec2(vUv.x * 0.002, vUv.y * 0.012)) * 14.0 + vnoise(vec2(vUv.x * 0.012, vUv.y * 0.05)) * 2.5;
        float b = 0.5 + 0.5 * sin(6.2831853 * (vUv.y + wob) / 9.0);
        b = b * b * b;
        float bandAmp = 0.10 * (1.0 - smoothstep(0.6, 1.8, fw.y));
        // Long streaks (~20 mm across, ~300 mm along): the grain read from a distance.
        float streak = vnoise(vec2(vUv.x * 0.0035, vUv.y * 0.05)) + 0.5 * vnoise(vec2(vUv.x * 0.007, vUv.y * 0.11));
        base *= 1.0 + 0.09 * (1.0 - smoothstep(3.0, 9.0, fw.y)) * (streak / 1.5 - 0.5);
        float pores = vnoise(vec2(vUv.x * 0.05, vUv.y * 1.6));
        float poreAmp = 0.05 * (1.0 - smoothstep(0.12, 0.45, fw.y));
        float tone = vnoise(vec2(vUv.x * 0.0015, vUv.y * 0.006));
        base *= 1.0 - bandAmp * (b - 0.25) - poreAmp * (pores - 0.5) + 0.06 * (tone - 0.5);
    }
    vec3 v = normalize(-vViewPos);
    vec3 h = normalize(uLightDir + v);
    float spec;
    if (grain && vKind != 2) {
        // Anisotropic sheen along the grain (Kajiya-Kay).
        vec3 tg = normalize(vGrain - n * dot(vGrain, n) + vec3(1e-6));
        float th = dot(tg, h);
        spec = 0.06 * pow(sqrt(max(1.0 - th * th, 0.0)), 48.0) * d;
    } else {
        spec = (vKind == 2 ? 0.0 : 0.05) * pow(max(dot(n, h), 0.0), 40.0);
    }
    // Key light plus a weak fill from the viewer so faces turned away from the key stay readable.
    float fill = max(dot(n, v), 0.0);
    fragColor = vec4(base * (0.36 + 0.46 * d + 0.22 * fill) + vec3(spec), uAlpha);
}
)";

const char* const kLineVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in float aPart;
uniform mat4 uView;
uniform mat4 uProj;
uniform sampler2D uState;
uniform vec3 uHighlight;
uniform vec3 uEdgeColor;
uniform vec4 uClip;
out vec3 vColor;
void main() {
    int i = int(aPart + 0.5);
    vec4 s = texelFetch(uState, ivec2(i % 1024, i / 1024), 0);
    int flags = int(s.a * 255.0 + 0.5);
    vColor = ((flags >> 1) & 1) == 1 ? uHighlight * 0.75 : uEdgeColor;
    if ((flags & 1) == 0) { gl_ClipDistance[0] = 1.0; gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
    gl_ClipDistance[0] = dot(vec4(aPos, 1.0), uClip);
    gl_Position = uProj * uView * vec4(aPos, 1.0);
}
)";

const char* const kColorVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aColor;
uniform mat4 uMvp;
out vec3 vColor;
void main() { vColor = aColor; gl_Position = uMvp * vec4(aPos, 1.0); }
)";

const char* const kColorFs = R"(#version 330 core
in vec3 vColor;
out vec4 fragColor;
void main() { fragColor = vec4(vColor, 1.0); }
)";


// Ground shadow: every visible part flattened onto z = uShadowZ (vertical light), one flat
// translucent colour; overlapping shadow areas are blended once via the stencil buffer.
const char* const kShadowVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 2) in float aPart;
uniform mat4 uMvp;
uniform sampler2D uState;
uniform float uShadowZ;
void main() {
    int i = int(aPart + 0.5);
    vec4 s = texelFetch(uState, ivec2(i % 1024, i / 1024), 0);
    int flags = int(s.a * 255.0 + 0.5);
    if ((flags & 1) == 0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
    gl_Position = uMvp * vec4(aPos.xy, uShadowZ, 1.0);
}
)";

const char* const kShadowFs = R"(#version 330 core
uniform vec4 uColor;
out vec4 fragColor;
void main() { fragColor = uColor; }
)";

} // namespace fos::viewport::detail
