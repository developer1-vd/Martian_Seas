#include "gfx.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "rlgl.h"

// The OpenGL 3.3 renderer (through raylib).

#if defined(__EMSCRIPTEN__)
#include <GLES3/gl3.h>
#else
#if defined(_WIN32)
#define MS_GLAPI __stdcall
#else
#define MS_GLAPI
#endif
extern "C" void MS_GLAPI glClear(unsigned int mask);
#endif

namespace {

// ---------------------------------------------------------------------------
// Shaders
// ---------------------------------------------------------------------------
const char* kLitVS = R"(#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor;
uniform mat4 mvp; uniform mat4 matModel; uniform mat4 matNormal;
out vec3 fragPos; out vec2 fragUV; out vec3 fragNormal; out vec4 fragColor;
void main() {
    fragPos = vec3(matModel * vec4(vertexPosition, 1.0));
    fragUV = vertexTexCoord;
    fragNormal = normalize(vec3(matNormal * vec4(vertexNormal, 0.0)));
    fragColor = vertexColor;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
})";

// Physically based lighting in linear light: GGX specular with Fresnel, sky
// reflections, soft sun shadows (16-tap rotated Poisson PCF), hemispheric sky and
// red-dust bounce light, contact shadowing near the ground, texture-driven bump
// detail and height fog lit by the sun. Output is HDR; present() tone maps it.
const char* kLitFS = R"(#version 330
in vec3 fragPos; in vec2 fragUV; in vec3 fragNormal; in vec4 fragColor;
uniform sampler2D texture0; uniform sampler2D shadowMap; uniform vec4 colDiffuse;
uniform vec3 sunDir; uniform vec3 sunColor; uniform vec3 ambient;
uniform vec3 fogColor; uniform float fogDensity; uniform vec3 viewPos;
uniform float emissive; uniform float specular;
uniform vec3 skyTop; uniform vec3 skyHorizon; uniform float space;
uniform mat4 lightVP; uniform float shadowOn; uniform float shadowTexel;
uniform sampler2D shadowNear; uniform mat4 lightVPNear; uniform float shadowNearOn; uniform float shadowNearTexel;
uniform float bump; uniform float contactAO;
uniform sampler2D groundMap; uniform vec4 groundRect; uniform float skyNight; uniform float ambK;
// Materials: the surface map (height, roughness, metalness, crevice shade) and, for the ground,
// its layers (gravel, bedrock, dust, frost) and noise to break up tiling.
uniform sampler2D surfMap; uniform sampler2D layerMap; uniform sampler2D noiseMap;
uniform float surfOn; uniform float terrain; uniform float detailOn;
// Clouds: thin water-ice streaks high over the land (a layer 1.5 km up), drifting.
uniform float cloudK; uniform float cloudT;
float cHash(vec2 p) { p = fract(p * vec2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
float cNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(cHash(i), cHash(i + vec2(1.0, 0.0)), f.x), mix(cHash(i + vec2(0.0, 1.0)), cHash(i + vec2(1.0, 1.0)), f.x), f.y);
}
float cloudAt(vec2 q) {  // q: metres on the cloud layer; 0 clear .. 1 thick
    vec2 p = q * vec2(0.0011, 0.0052) + vec2(cloudT * 0.003, cloudT * 0.0008);  // long streaks along the wind
    p.x += 0.9 * cNoise(p * vec2(0.6, 0.25) + 5.0);                                   // bent and frayed
    float n = 0.5 * cNoise(p) + 0.25 * cNoise(p * 2.03 + 7.1) + 0.125 * cNoise(p * vec2(4.1, 6.0) + 3.3) + 0.0625 * cNoise(p * vec2(8.3, 14.0) + 1.7);
    float lo = 0.74 - cloudK * 0.3;
    return smoothstep(lo, lo + 0.3, n) * (0.55 + 0.45 * cNoise(p * 3.0 + 9.0));
}
float cloudShade(vec3 p) {
    if (cloudK <= 0.0) return 1.0;
    vec3 ts = normalize(-sunDir);
    if (ts.y < 0.05) return 1.0;
    return 1.0 - 0.6 * cloudAt(p.xz + ts.xz * (1500.0 - p.y) / ts.y);
}
uniform vec3 gravelCol; uniform vec3 bedrockCol; uniform vec3 dustCol; uniform vec3 frostCol;
uniform vec4 layers; uniform float frostAbove;
// Buildings gather dust at their feet and in streaks; blasts leave scorch marks (xyz, radius; strength).
uniform float fabric; uniform float grime; uniform vec4 scorch[16]; uniform float scorchK[16]; uniform float scorchN;
out vec4 finalColor;
const float PI = 3.14159265;
// The sky texture (see kSkyLutFS): the light from direction d; lod blurs it (ambient, rough reflections).
uniform sampler2D skyLut; uniform float skyOn; uniform vec3 toSunSky; uniform float legacySky;
vec2 lutUV(vec3 d) {
    float el = asin(clamp(d.y, -1.0, 1.0));
    vec2 h = d.xz, sn = toSunSky.xz;
    float az = (dot(h, h) > 1e-8 && dot(sn, sn) > 1e-8) ? acos(clamp(dot(normalize(h), normalize(sn)), -1.0, 1.0)) : 0.0;
    float e = sqrt(abs(el) / 1.5707963) * sign(el);
    return vec2(az / 3.14159265, 0.5 + 0.5 * e);
}
vec3 skyL(vec3 d, float lod) { return textureLod(skyLut, lutUV(d), lod).rgb; }

const float SUN = 2.5, AMB = 1.9;
vec3 lin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
// Point lights: flashes, blasts, jets, windows (xyz, radius; rgb, strength).
uniform vec4 ptPos[32]; uniform vec4 ptCol[32]; uniform float ptN;
vec3 pointLit(vec3 p, vec3 n, vec3 diffuse, float rough) {
    vec3 sum = vec3(0.0);
    vec3 V = normalize(viewPos - p);
    float shin = mix(96.0, 6.0, rough);
    for (int i = 0; i < 32; ++i) {
        if (float(i) >= ptN) break;
        vec3 d = ptPos[i].xyz - p;
        float r = ptPos[i].w, dd = dot(d, d);
        if (dd > r * r) continue;
        vec3 L = d * inversesqrt(max(dd, 1e-4));
        float fall = 1.0 - dd / (r * r);
        float att = fall * fall / (1.0 + dd * 0.6);
        float nl = max(dot(n, L), 0.0);
        vec3 H = normalize(L + V);
        float sp = pow(max(dot(n, H), 0.0), shin) * (shin + 2.0) / 8.0 * 0.06;
        sum += lin(ptCol[i].rgb) * ptCol[i].a * att * nl * (diffuse + sp);
    }
    return sum;
}
float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
const vec2 poisson[16] = vec2[](
    vec2(-0.94201624, -0.39906216), vec2(0.94558609, -0.76890725), vec2(-0.09418410, -0.92938870), vec2(0.34495938, 0.29387760),
    vec2(-0.91588581, 0.45771432), vec2(-0.81544232, -0.87912464), vec2(-0.38277543, 0.27676845), vec2(0.97484398, 0.75648379),
    vec2(0.44323325, -0.97511554), vec2(0.53742981, -0.47373420), vec2(-0.26496911, -0.41893023), vec2(0.79197514, 0.19090188),
    vec2(-0.24188840, 0.99706507), vec2(-0.81409955, 0.91437590), vec2(0.19984126, 0.78641367), vec2(0.14383161, -0.14100790));

// One shadow map: 1 lit .. 0 in shadow, and how far inside the map p is (0 at its edge).
float shadowIn(sampler2D map, mat4 vp, float texel, float bias, vec3 wp, out float edge) {
    vec4 lp = vp * vec4(wp, 1.0);
    vec3 c = lp.xyz / lp.w * 0.5 + 0.5;
    vec2 e = min(c.xy, 1.0 - c.xy);
    edge = smoothstep(0.0, 0.08, min(e.x, e.y));
    if (edge <= 0.0 || c.z >= 1.0) { edge = 0.0; return 1.0; }
    float a = hash12(gl_FragCoord.xy) * 6.2831853;
    mat2 R = mat2(cos(a), sin(a), -sin(a), cos(a));
    float sum = 0.0;
    for (int i = 0; i < 16; ++i) {
        float d = texture(map, c.xy + R * poisson[i] * (2.2 * texel)).r;
        sum += (c.z - bias > d) ? 0.0 : 1.0;
    }
    return sum / 16.0;
}
// Sun shadows: a small sharp map right around you, inside a wide one that reaches far.
float sunShadow(vec3 p, vec3 n, float ndl) {
    if (shadowOn < 0.5) return 1.0;
    float edgeF, edgeN = 0.0;
    float far = shadowIn(shadowMap, lightVP, shadowTexel, 0.00012, p + n * (0.012 + 0.045 * (1.0 - ndl)), edgeF);
    float s = mix(1.0, far, edgeF);
    if (shadowNearOn > 0.5) {
        float nearS = shadowIn(shadowNear, lightVPNear, shadowNearTexel, 0.0004, p + n * (0.004 + 0.012 * (1.0 - ndl)), edgeN);
        s = mix(s, nearS, edgeN);
    }
    return s;
}

// A height map's slope at uv, as height change per screen pixel (dh.x along x, dh.y along y);
// returns the map's texel there. ch picks the height channel.
vec4 hGrad(sampler2D m, vec4 ch, vec2 uv, vec2 dux, vec2 duy, out vec2 dh) {
    vec2 sz = vec2(textureSize(m, 0));
    float fp = max(length(dux * sz), length(duy * sz));
    vec2 e = vec2(max(1.0, fp)) / sz;   // step a texel, or the pixel's footprint when far
    vec4 c = textureGrad(m, uv, dux, duy);
    float h = dot(c, ch);
    float hu = dot(textureGrad(m, uv + vec2(e.x, 0.0), dux, duy), ch);
    float hv = dot(textureGrad(m, uv + vec2(0.0, e.y), dux, duy), ch);
    vec2 g = vec2(hu - h, hv - h) / e;
    dh = vec2(dot(g, dux), dot(g, duy));
    return c;
}
// Tilt the normal by a height's screen-space slope (no tangents needed).
vec3 bumpN(vec3 n, vec2 dh) {
    vec3 dpx = dFdx(fragPos), dpy = dFdy(fragPos);
    vec3 r1 = cross(dpy, n), r2 = cross(n, dpx);
    float det = dot(dpx, r1);
    if (abs(det) < 1e-12) return n;
    vec3 g = sign(det) * (dh.x * r1 + dh.y * r2);
    return normalize(abs(det) * n - g);
}
// The ground: its base texture in two differently scaled and turned copies mixed in
// patches (no visible repeats), large colour patches, fine grain close up, then gravel,
// bedrock on slopes and high ground, dust in flat hollows and frost on the heights.
// Returns the sRGB colour; sets roughness, crevice shade and the height slope.
vec3 groundMaterial(vec3 ng, float dist, out float rough, out float cav, out vec2 dh) {
    vec2 p = fragPos.xz, px = dFdx(p), py = dFdy(p);
    float ypx = dFdx(fragPos.y), ypy = dFdy(fragPos.y);
    const vec4 R_ = vec4(1.0, 0.0, 0.0, 0.0), G_ = vec4(0.0, 1.0, 0.0, 0.0), B_ = vec4(0.0, 0.0, 1.0, 0.0);
    vec4 big = textureGrad(noiseMap, p / 90.0, px / 90.0, py / 90.0);
    vec4 mid = textureGrad(noiseMap, p / 23.0 + 0.31, px / 23.0, py / 23.0);
    mat2 rot = mat2(0.8, 0.6, -0.6, 0.8);
    vec2 uA = p / 3.0, uB = rot * p / 4.3 + vec2(0.37, 0.71);
    vec2 aX = px / 3.0, aY = py / 3.0, bX = rot * px / 4.3, bY = rot * py / 4.3;
    vec2 gA, gB;
    vec4 sA = hGrad(surfMap, R_, uA, aX, aY, gA), sB = hGrad(surfMap, R_, uB, bX, bY, gB);
    vec3 cA = textureGrad(texture0, uA, aX, aY).rgb, cB = textureGrad(texture0, uB, bX, bY).rgb;
    // narrow, height-led seams: each spot shows one crisp copy (a wide mix would wash out the contrast)
    float w = smoothstep(0.46, 0.54, mid.a + (sB.r - sA.r) * 0.3);
    vec3 col = mix(cA, cB, w);
    vec4 sf = mix(sA, sB, w);
    float h = sf.r;
    dh = mix(gA, gB, w) * bump;
    rough = sf.g; cav = sf.a;
    col *= 0.8 + 0.4 * big.r;                                       // large lighter and darker patches
    col = mix(col, col * vec3(1.06, 0.97, 0.9), smoothstep(0.55, 0.8, mid.r));
    if (detailOn < 0.5) return col;
    float near = 1.0 - smoothstep(5.0, 16.0, dist);
    if (near > 0.0) {                                               // fine grain under your feet
        vec2 gG;
        vec4 g = hGrad(noiseMap, G_, p / 2.0, px / 2.0, py / 2.0, gG);
        dh += gG * 0.008 * near;
        col *= mix(1.0, 0.78 + 0.44 * g.b, near);
    }
    if (layers.x > 0.0) {                                           // a few pebbles everywhere
        // warped, so the stones come out irregular rather than round
        vec2 warp = (textureGrad(noiseMap, p / 2.6 + 0.4, px / 2.6, py / 2.6).ga - 0.5) * 0.012;
        vec2 gP, uP = rot * p / 2.2 + 0.13 + warp;
        vec4 L = hGrad(layerMap, R_, uP, rot * px / 2.2, rot * py / 2.2, gP);
        // only about one stone in eight, each its own shade
        float pick = fract(L.g * 13.7), size = fract(L.g * 3.1) * 0.2;
        float wP = smoothstep(0.58 + size, 0.66 + size, L.r) * (1.0 - smoothstep(0.08, 0.1, pick)) * (1.0 - smoothstep(20.0, 40.0, dist));
        col = mix(col, gravelCol * (0.6 + 0.7 * fract(L.g * 5.3)), wP);
        dh = mix(dh, gP * 0.03, wP); rough = mix(rough, 0.7, wP);
        h = mix(h, L.r, wP);
    }
    if (layers.x > 0.0) {                                           // gravel, the stones poking out first
        float mask = layers.x * smoothstep(0.4, 0.6, big.a) * (0.6 + 0.4 * ng.y);
        vec2 gG;
        vec4 L = hGrad(layerMap, R_, p / 3.0, px / 3.0, py / 3.0, gG);
        float wG = clamp((mask - (1.0 - L.r) * 0.6) * 5.0, 0.0, 1.0);
        col = mix(col, gravelCol * (0.6 + 0.8 * L.g), wG);
        dh = mix(dh, gG * 0.04, wG); rough = mix(rough, 0.78, wG); cav = mix(cav, 0.6 + 0.4 * L.r, wG);
        h = mix(h, L.r, wG);
    }
    if (layers.y > 0.0) {                                           // bedrock: steep ground and the heights
        float slope = 1.0 - ng.y;
        float mask = layers.y * max(smoothstep(0.16, 0.38, slope), smoothstep(9.0, 24.0, fragPos.y) * smoothstep(0.45, 0.7, mid.r));
        if (mask > 0.0) {
            // strata follow the contours: the pattern climbs with height
            vec2 uR = vec2(p.x / 6.0, p.y / 6.0 + fragPos.y * 0.3);
            vec2 rX = vec2(px.x / 6.0, px.y / 6.0 + ypx * 0.3), rY = vec2(py.x / 6.0, py.y / 6.0 + ypy * 0.3);
            vec2 gR;
            vec4 L = hGrad(layerMap, B_, uR, rX, rY, gR);
            float wR = clamp((mask - (1.0 - L.b) * 0.5) * 4.0, 0.0, 1.0);
            col = mix(col, bedrockCol * (0.55 + 0.6 * L.a), wR);
            dh = mix(dh, gR * 0.07, wR); rough = mix(rough, 0.74, wR); cav = mix(cav, 0.55 + 0.45 * L.a, wR);
            h = mix(h, L.b, wR);
        }
    }
    if (layers.z > 0.0) {                                           // soft dust settling in flat hollows
        float mask = layers.z * smoothstep(0.9, 0.985, ng.y) * smoothstep(0.5, 0.78, 1.0 - mid.r);
        float wD = clamp((mask - h * 0.6) * 1.6, 0.0, 1.0) * 0.85;
        col = mix(col, dustCol * (0.92 + 0.16 * big.g), wD);
        dh *= 1.0 - 0.85 * wD; rough = mix(rough, 0.95, wD); cav = mix(cav, 1.0, wD);
    }
    if (layers.w > 0.0) {                                           // frost on the heights
        float mask = layers.w * smoothstep(frostAbove, frostAbove + 6.0, fragPos.y) * smoothstep(0.55, 0.9, ng.y) * smoothstep(0.35, 0.6, big.r);
        float wF = clamp((mask - (1.0 - h) * 0.4) * 3.0, 0.0, 1.0);
        col = mix(col, frostCol * (0.9 + 0.1 * h), wF);
        dh *= 1.0 - 0.6 * wF; rough = mix(rough, 0.32, wF); cav = mix(cav, 1.0, wF);
    }
    return col;
}

vec3 envColor(vec3 r, vec3 L, float rough) {
    if (skyOn > 0.5 && space < 0.5) {
        vec3 e = skyL(r, rough * 6.0) + lin(sunColor) * pow(max(dot(r, L), 0.0), 300.0) * 25.0 * (1.0 - rough);
        if (legacySky <= 0.0) return e;
        vec3 t = clamp(r.y * 2.2, 0.0, 1.0) * vec3(1.0);
        return mix(e, mix(lin(skyHorizon), lin(skyTop), pow(t, vec3(0.7))), legacySky);
    }
    if (space > 0.5) return vec3(0.004, 0.005, 0.012) + lin(sunColor) * pow(max(dot(r, L), 0.0), 600.0) * 40.0;
    float t = clamp(r.y * 2.2, 0.0, 1.0);
    vec3 sky = mix(lin(skyHorizon), lin(skyTop), pow(t, 0.7));
    sky += lin(sunColor) * pow(max(dot(r, L), 0.0), 300.0) * 25.0;   // the sun in glossy things
    vec3 ground = lin(skyHorizon) * vec3(0.5, 0.33, 0.24);
    return mix(ground, sky, smoothstep(-0.12, 0.04, r.y));
}

void main() {
    vec4 tex = texture(texture0, fragUV);
    vec3 n = normalize(fragNormal);
    if (!gl_FrontFacing) n = -n;
    float camDist = length(viewPos - fragPos);
    float matRough = -1.0, matMetal = 0.0, cav = 1.0;
    if (terrain > 0.5) {
        vec2 dh;
        tex.rgb = groundMaterial(n, camDist, matRough, cav, dh);
        n = bumpN(n, dh * 0.5);
    } else if (surfOn > 0.5) {
        vec2 dh, ux = dFdx(fragUV), uy = dFdy(fragUV);
        vec4 sf = hGrad(surfMap, vec4(1.0, 0.0, 0.0, 0.0), fragUV, ux, uy, dh);
        matRough = sf.g; matMetal = sf.b; cav = sf.a;
        if (bump > 0.0) n = bumpN(n, dh * bump);
    }
    vec4 base = tex * colDiffuse * fragColor;
    vec3 albedo = lin(base.rgb);
    if (grime > 0.5) {
        // red dust kicked up against the foot of the wall, and streaks where it has run down
        float gh = groundRect.z > 0.0 ? texture(groundMap, (fragPos.xz + groundRect.xy) * groundRect.z).r * groundRect.w : 0.0;
        float rag = texture(noiseMap, fragPos.xz * 0.37 + fragPos.y * 0.21).r;
        float splash = 1.0 - smoothstep(0.0, 0.5 + 0.35 * rag, fragPos.y - gh);
        float along = dot(fragPos.xz, normalize(vec2(-n.z, n.x) + 1e-5));
        float streak = smoothstep(0.56, 0.74, texture(noiseMap, vec2(along * 4.0, fragPos.y * 0.2)).r)
                     * smoothstep(0.35, 0.6, texture(noiseMap, vec2(along * 0.15, 0.37)).a);
        float g = clamp(splash * 0.75 + streak * 0.35 * (1.0 - abs(n.y)), 0.0, 0.85);
        albedo = mix(albedo, lin(dustCol) * 0.7, g);
        if (matRough >= 0.0) { matRough = mix(matRough, 0.92, g); matMetal *= 1.0 - g; }
    }
    if (scorchN > 0.5) {  // soot round where things blew up, ragged at the edge
        float burn = 0.0, rag = texture(noiseMap, fragPos.xz * 0.45).r;
        for (int i = 0; i < 16; ++i) {
            if (float(i) >= scorchN) break;
            float d = length(fragPos - scorch[i].xyz) / scorch[i].w;
            burn = max(burn, scorchK[i] * (1.0 - smoothstep(0.3, 1.0, d + (rag - 0.5) * 0.5)));
        }
        albedo *= 1.0 - 0.82 * burn;
        if (matRough >= 0.0) matRough = mix(matRough, 0.95, burn);
        cav *= 1.0 - 0.3 * burn;
    }
    if (bump > 0.0 && matRough < 0.0) {
        // bump detail from the texture's brightness (screen-space derivatives, no tangents needed)
        float h = dot(tex.rgb, vec3(0.3, 0.59, 0.11)) * bump;
        vec3 dpx = dFdx(fragPos), dpy = dFdy(fragPos);
        float dhx = dFdx(h), dhy = dFdy(h);
        vec3 r1 = cross(dpy, n), r2 = cross(n, dpx);
        float det = dot(dpx, r1);
        vec3 g = sign(det) * (dhx * r1 + dhy * r2);
        vec3 nb = normalize(abs(det) * n - g);
        if (abs(det) > 1e-12) n = nb;
    }
    vec3 L = normalize(-sunDir);
    vec3 V = normalize(viewPos - fragPos);
    vec3 H = normalize(L + V);
    float ndl = max(dot(n, L), 0.0), ndv = max(dot(n, V), 1e-3), ndh = max(dot(n, H), 0.0), vdh = max(dot(V, H), 0.0);
    float gloss = clamp(specular, 0.0, 1.0);
    float rough = mix(0.92, 0.1, gloss);
    float metal = smoothstep(0.62, 0.95, specular);
    if (matRough >= 0.0) {  // from the material's maps
        rough = clamp(matRough, 0.06, 1.0);
        metal = matMetal;
        gloss = clamp((0.92 - rough) / 0.82, 0.0, 1.0);
    }
    vec3 F0 = mix(vec3(0.04), albedo, metal);
    // GGX / Smith / Schlick
    float a = rough * rough, a2 = a * a;
    float dd = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * dd * dd);
    float k = (rough + 1.0) * (rough + 1.0) / 8.0;
    float G = (ndl / (ndl * (1.0 - k) + k)) * (ndv / (ndv * (1.0 - k) + k));
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - vdh, 5.0);
    vec3 spec = D * G * F / (4.0 * ndl * ndv + 1e-4);
    vec3 kd = (1.0 - F) * (1.0 - metal);
    float sh = sunShadow(fragPos, n, ndl) * cloudShade(fragPos);
    vec3 sun = lin(sunColor) * SUN * sh;
    vec3 col = (kd * albedo + spec * PI) * ndl * sun;
    if (ptN > 0.5) col += pointLit(fragPos, n, kd * albedo, rough) * 3.0;
    if (fabric > 0.5) {  // suit cloth: light wraps softly round folds, a velvety sheen where it turns away
        float fw = (1.0 - metal) * (1.0 - smoothstep(0.35, 0.6, gloss));
        float wrap = max((dot(n, L) + 0.4) / 1.4, 0.0) - ndl;
        float sheen = pow(1.0 - ndv, 4.0) * (0.3 + 0.7 * max(dot(n, L) + 0.25, 0.0));
        col += (kd * albedo * wrap * 0.3 + mix(albedo, vec3(1.0), 0.5) * sheen * 0.22) * sun * fw;
    }

    // ambient: sky above, red dust bounce below, darker in creases and near the ground
    float hemi = 0.5 + 0.5 * n.y;
    vec3 skyAmb = lin(ambient) * AMB;
    vec3 bounce = skyAmb * vec3(0.95, 0.62, 0.46) * 0.5 + lin(sunColor) * max(L.y, 0.0) * vec3(0.32, 0.17, 0.1) * (1.0 - space);
    vec3 amb = mix(bounce, skyAmb, hemi);
    if (skyOn > 0.5 && space < 0.5) {
        // The sky's own light: blurred sky texture round the normal (leaning up: the sky side),
        // the sunlit ground bouncing from below, moonlight and starlight at night.
        vec3 skyN = skyL(normalize(n + vec3(0.0, 0.7, 0.0)), 6.0), skyUp = skyL(vec3(0.0, 1.0, 0.0), 7.0);
        vec3 gnd = skyUp * vec3(0.9, 0.62, 0.45) * 0.45 + lin(sunColor) * max(L.y, 0.0) * vec3(0.3, 0.16, 0.09);
        vec3 a2 = (mix(gnd, skyN * 1.15, hemi)) * ambK + skyAmb * skyNight;
        amb = mix(a2, amb, legacySky);
    }
    float ao = (0.78 + 0.22 * hemi) * mix(1.0, cav, 0.85);
    if (contactAO > 0.5) {  // darker where things meet the ground, which follows the terrain
        float gh = groundRect.z > 0.0 ? texture(groundMap, (fragPos.xz + groundRect.xy) * groundRect.z).r * groundRect.w : 0.0;
        ao *= mix(0.5, 1.0, smoothstep(0.0, 0.6, fragPos.y - gh));
    }
    vec3 Fa = F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - ndv, 5.0);
    vec3 R = normalize(mix(reflect(-V, n), n, rough * rough));
    float horizon = clamp(1.0 + dot(reflect(-V, n), n), 0.0, 1.0);
    vec3 env = envColor(R, L, rough) * mix(0.35, 1.0, sh);
    col += (1.0 - Fa) * (1.0 - metal) * albedo * amb * ao;
    col += Fa * env * ao * horizon * horizon * mix(0.3, 1.0, gloss);
    // dusty rim light around silhouettes
    col += pow(1.0 - ndv, 4.0) * skyAmb * 0.35 * (0.4 + 0.6 * hemi) * (1.0 - space) * (1.0 - metal);

    col = mix(col, albedo * (1.0 + 3.5 * emissive), emissive);
    // height fog, glowing toward the sun
    float dist = camDist;
    float hAvg = max(0.5 * (fragPos.y + viewPos.y), 0.0);
    float f = 1.0 - exp(-dist * fogDensity * exp(-hAvg * 0.035));
    vec3 fogC = lin(fogColor) * 1.15 + lin(sunColor) * pow(max(dot(-V, L), 0.0), 8.0) * 0.6;
    if (skyOn > 0.5 && space < 0.5) {  // aerial perspective: far things fade into the sky behind them
        vec3 hd = normalize(vec3(-V.x, clamp(-V.y, 0.015, 0.25), -V.z));
        fogC = mix(skyL(hd, 1.5) + lin(fogColor) * 0.6 * skyNight, fogC, legacySky);
    }
    col = mix(col, fogC, clamp(f, 0.0, 1.0) * (1.0 - emissive * 0.7));
    finalColor = vec4(col, base.a);
})";

const char* kSkyFS = R"(#version 330
in vec3 fragPos; in vec2 fragUV; in vec3 fragNormal; in vec4 fragColor;
uniform sampler2D texture0;
uniform vec3 viewPos; uniform vec3 skyTop; uniform vec3 skyHorizon; uniform vec3 sunDirSky;
uniform float night; uniform float space; uniform vec3 sunCol;
out vec4 finalColor;
// Clouds: thin water-ice streaks high over the land (a layer 1.5 km up), drifting.
uniform float cloudK; uniform float cloudT;
float cHash(vec2 p) { p = fract(p * vec2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
float cNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(cHash(i), cHash(i + vec2(1.0, 0.0)), f.x), mix(cHash(i + vec2(0.0, 1.0)), cHash(i + vec2(1.0, 1.0)), f.x), f.y);
}
float cloudAt(vec2 q) {  // q: metres on the cloud layer; 0 clear .. 1 thick
    vec2 p = q * vec2(0.0011, 0.0052) + vec2(cloudT * 0.003, cloudT * 0.0008);  // long streaks along the wind
    p.x += 0.9 * cNoise(p * vec2(0.6, 0.25) + 5.0);                                   // bent and frayed
    float n = 0.5 * cNoise(p) + 0.25 * cNoise(p * 2.03 + 7.1) + 0.125 * cNoise(p * vec2(4.1, 6.0) + 3.3) + 0.0625 * cNoise(p * vec2(8.3, 14.0) + 1.7);
    float lo = 0.74 - cloudK * 0.3;
    return smoothstep(lo, lo + 0.3, n) * (0.55 + 0.45 * cNoise(p * 3.0 + 9.0));
}

const float PI = 3.14159265;
// The sky texture (see kSkyLutFS): the light from direction d; lod blurs it (ambient, rough reflections).
uniform sampler2D skyLut; uniform float skyOn; uniform vec3 toSunSky; uniform float legacySky;
vec2 lutUV(vec3 d) {
    float el = asin(clamp(d.y, -1.0, 1.0));
    vec2 h = d.xz, sn = toSunSky.xz;
    float az = (dot(h, h) > 1e-8 && dot(sn, sn) > 1e-8) ? acos(clamp(dot(normalize(h), normalize(sn)), -1.0, 1.0)) : 0.0;
    float e = sqrt(abs(el) / 1.5707963) * sign(el);
    return vec2(az / 3.14159265, 0.5 + 0.5 * e);
}
vec3 skyL(vec3 d, float lod) { return textureLod(skyLut, lutUV(d), lod).rgb; }

vec3 lin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
float hash(vec3 p) { p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
vec3 stars(vec3 d) {
    vec3 p = d * 350.0, c = floor(p);
    float h = hash(c);
    if (h < 0.965) return vec3(0.0);
    vec3 o = vec3(hash(c + 1.7), hash(c + 3.1), hash(c + 5.3));
    float r = length(p - (c + 0.2 + o * 0.6));
    float b = smoothstep(0.35, 0.0, r) * (h - 0.965) * 28.0;
    return b * mix(vec3(0.75, 0.85, 1.0), vec3(1.0, 0.85, 0.7), o.x);
}
vec3 nebula(vec3 d) {
    float u = atan(d.z, d.x) / (2.0 * PI) + 0.5;
    u = abs(fract(u) * 2.0 - 1.0);             // mirrored, so there is no seam
    float v = 0.5 - asin(clamp(d.y, -1.0, 1.0)) / PI;
    vec3 c = texture(texture0, vec2(u, clamp((v - 0.12) / 0.76, 0.0, 1.0))).rgb;
    float pole = smoothstep(0.0, 0.3, 1.0 - abs(d.y));
    return mix(vec3(0.015, 0.02, 0.045), c, pole);
}
void main() {
    vec3 d = normalize(fragPos - viewPos);
    vec3 toSun = normalize(-sunDirSky);
    float sd = max(dot(d, toSun), 0.0);
    vec3 col;
    if (space > 0.5) {
        // skyTop: the system's nebula tint; skyHorizon: its star's glow
        col = lin(nebula(d) * 0.7) * skyTop + lin(stars(d)) * 2.0;
        col += skyHorizon * (pow(sd, 900.0) * 60.0 + pow(sd, 40.0) * 0.12);
    } else {
        float t = clamp(d.y * 2.2, 0.0, 1.0);
        col = lin(mix(skyHorizon, skyTop, pow(t, 0.7)));
        // Martian sunsets glow blue around the sun
        col += lin(vec3(0.35, 0.45, 0.7)) * pow(sd, 12.0) * 0.7 * (1.0 - night);
        col += vec3(1.0, 0.85, 0.7) * pow(sd, 120.0) * 1.2 * (1.0 - night);              // halo
        col += vec3(1.0, 0.97, 0.9) * smoothstep(0.9993, 0.9997, sd) * 40.0 * (1.0 - night * 0.8);  // the sun itself
        vec3 nightSky = lin(nebula(d) * 0.6) + lin(stars(d)) * 2.0;
        col = mix(col, nightSky * smoothstep(-0.05, 0.15, d.y) + col * 0.15, night);
        if (d.y < 0.0) col = mix(col, lin(skyHorizon * 0.8), clamp(-d.y * 6.0, 0.0, 1.0));
        if (skyOn > 0.5) {
            // The physically based sky, the sun's disk (in the colour of the light that gets through)
            // with a soft glow at its edge, and the stars coming out as it gets dark.
            vec3 ph = skyL(d, 0.0);
            vec3 sc = lin(sunCol);
            ph += sc * smoothstep(0.99955, 0.9997, sd) * 60.0 * (1.0 - night * 0.8);
            ph += sc * pow(sd, 400.0) * 1.5 * (1.0 - night);
            vec3 nightSky = lin(nebula(d) * 0.6) + lin(stars(d)) * 2.0;
            ph += nightSky * smoothstep(-0.05, 0.15, d.y) * night;
            col = mix(ph, col, legacySky);
        }
        if (cloudK > 0.0 && d.y > 0.0) {
            vec3 cp = viewPos + d * (1500.0 - viewPos.y) / max(d.y, 0.02);
            float c = cloudAt(cp.xz) * smoothstep(0.015, 0.16, d.y);
            // lit from the sun behind them (a bright silver edge), from the sky around them, and dim at night
            vec3 amb = skyOn > 0.5 ? mix(skyL(vec3(0.0, 1.0, 0.0), 4.0), lin(skyTop), legacySky) : lin(skyTop);
            vec3 cc = (amb * 0.7 + lin(sunCol) * (0.4 + 1.6 * pow(sd, 6.0))) * (1.0 - night * 0.97);
            col = mix(col, cc, c * mix(0.6, 0.85, night));  // at night they just blot out stars
        }
    }
    finalColor = vec4(col, 1.0);
})";

const char* kPlanetFS = R"(#version 330
in vec3 fragPos; in vec2 fragUV; in vec3 fragNormal; in vec4 fragColor;
uniform sampler2D texture0; uniform vec4 colDiffuse;
uniform vec3 sunDir; uniform vec3 viewPos; uniform float atmo; uniform vec3 atmoColor; uniform float emissive;
out vec4 finalColor;
vec3 lin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
void main() {
    vec3 n = normalize(fragNormal);
    vec4 tex = texture(texture0, fragUV) * colDiffuse;
    vec3 albedo = lin(tex.rgb);
    vec3 L = normalize(-sunDir), V = normalize(viewPos - fragPos);
    float nl = dot(n, L);
    float light = smoothstep(-0.12, 0.35, nl);
    vec3 col = albedo * (0.004 + 2.2 * light);
    float rim = pow(1.0 - max(dot(n, V), 0.0), 3.0);
    col += lin(atmoColor) * 1.6 * rim * atmo * smoothstep(-0.3, 0.4, nl);
    col = mix(col, albedo * 2.5, emissive);
    finalColor = vec4(col, 1.0);
})";

// The sky texture: the light of the whole sky worked out by single scattering
// (gas and dust, as in gfx_common.cpp's atmoRadiance), once a frame, 256x128.
// Across: the angle round from the sun (0..180 degrees; the sky is the same on
// both sides). Up: the height above the horizon, packed closer near the horizon
// where the colour changes fastest.
const char* kSkyLutFS = R"(#version 330
uniform vec3 toSunS; uniform vec3 bR; uniform float hR; uniform vec3 bMs; uniform vec3 bMa; uniform float hM; uniform vec3 gM;
uniform float Rp; uniform float Rt; uniform float multi; uniform float intensity; uniform vec3 groundAlb; uniform vec2 lutSize;
out vec4 finalColor;
const float PI = 3.14159265;
vec2 raySphere(vec3 o, vec3 d, float r) { float b = dot(o, d), c = dot(o, o) - r * r, h = b * b - c; if (h < 0.0) return vec2(-1.0); h = sqrt(h); return vec2(-b - h, -b + h); }
vec3 hg(float c, vec3 g) { return (1.0 - g * g) / (4.0 * PI * pow(max(vec3(1e-4), 1.0 + g * g - 2.0 * g * c), vec3(1.5))); }
vec3 ext(float r, float m) { return exp(-(bR * r + (bMs + bMa) * m)); }
vec3 sunT(vec3 p, vec3 s) {
    if (raySphere(p, s, Rp).x > 0.0) return vec3(0.0);
    float tl = raySphere(p, s, Rt).y, dl = tl / 6.0, r = 0.0, m = 0.0;
    for (int j = 0; j < 6; ++j) { float h = length(p + s * (dl * (float(j) + 0.5))) - Rp; r += exp(-h / hR) * dl; m += exp(-h / hM) * dl; }
    return ext(r, m);
}
void main() {
    vec2 uv = gl_FragCoord.xy / lutSize;
    float az = uv.x * PI, e = uv.y * 2.0 - 1.0, el = sign(e) * e * e * PI * 0.5;
    vec3 d = vec3(cos(el) * cos(az), sin(el), cos(el) * sin(az));
    vec3 s = normalize(toSunS);
    vec3 o = vec3(0.0, Rp + 0.05, 0.0);
    float tmax = raySphere(o, d, Rt).y, g0 = raySphere(o, d, Rp).x;
    bool ground = g0 > 0.0;
    if (ground) tmax = g0;
    const int N = 24;
    float ds = tmax / float(N), odR = 0.0, odM = 0.0, c = dot(d, s);
    float pr = 3.0 / (16.0 * PI) * (1.0 + c * c);
    vec3 pm = hg(c, gM);
    float up = clamp((s.y + 0.1) * 3.0, 0.0, 1.0);
    vec3 msT = ext(0.0, hM * 0.6);
    vec3 L = vec3(0.0);
    for (int i = 0; i < N; ++i) {
        vec3 p = o + d * (ds * (float(i) + 0.5));
        float h = length(p) - Rp, dR = exp(-h / hR), dM = exp(-h / hM);
        vec3 Tv = ext(odR + dR * ds * 0.5, odM + dM * ds * 0.5);
        odR += dR * ds; odM += dM * ds;
        vec3 sc = bR * dR * pr + bMs * dM * pm;
        vec3 ms = (bR * dR + bMs * dM) * multi / (4.0 * PI) * up;
        L += Tv * (sunT(p, s) * sc + ms * msT) * ds;
    }
    if (ground) L += ext(odR, odM) * sunT(o, s) * groundAlb * max(s.y, 0.0) / PI;
    finalColor = vec4(L * intensity, 1.0);
})";

// Shadow pass: depth only.
const char* kDepthVS = R"(#version 330
in vec3 vertexPosition; uniform mat4 mvp;
void main() { gl_Position = mvp * vec4(vertexPosition, 1.0); })";
const char* kDepthFS = R"(#version 330
out vec4 finalColor;
void main() { finalColor = vec4(1.0); })";

// Full-screen passes (bloom and the final picture).
const char* kQuadVS = R"(#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor; uniform mat4 mvp;
out vec2 uv;
void main() { uv = vertexTexCoord; gl_Position = mvp * vec4(vertexPosition, 1.0); })";

// Temporal smoothing (TAA): each frame is drawn a fraction of a pixel off from the
// last; blended with the frames before it (lined up for the camera's movement,
// and kept within the colours around each pixel so nothing smears), edges come
// out smooth. The gun in your hands moves with you: it is never moved back.
const char* kTaaFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform sampler2D histTex; uniform sampler2D depthTex; uniform sampler2D nearTex;
uniform mat4 invVP; uniform mat4 prevVP; uniform vec2 texel; uniform float fresh; uniform float gunOn;
out vec4 finalColor;
vec2 reproject(vec2 p) {
    if (gunOn > 0.5 && texture(nearTex, p).r < 1.0) return p;
    float d = texture(depthTex, p).r;
    vec4 w = invVP * vec4(p * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    w /= w.w;
    vec4 c = prevVP * vec4(w.xyz, 1.0);
    return c.xy / c.w * 0.5 + 0.5;
}
vec3 tm(vec3 c) { return c / (1.0 + max(c.r, max(c.g, c.b))); }     // weigh bright and dark alike
vec3 itm(vec3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), 1e-3); }
void main() {
    vec3 c = tm(texture(texture0, uv).rgb);
    vec3 m1 = c, m2 = c * c;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            if (x == 0 && y == 0) continue;
            vec3 s = tm(texture(texture0, uv + vec2(x, y) * texel).rgb);
            m1 += s; m2 += s * s;
        }
    m1 /= 9.0; m2 /= 9.0;
    vec3 sd = sqrt(max(m2 - m1 * m1, 0.0));
    vec3 lo = m1 - 1.25 * sd, hi = m1 + 1.25 * sd;
    vec2 p = reproject(uv);
    bool off = p.x < 0.0 || p.y < 0.0 || p.x > 1.0 || p.y > 1.0;
    vec3 h = clamp(tm(texture(histTex, p).rgb), lo, hi);
    float a = (fresh > 0.5 || off) ? 1.0 : 0.1;
    finalColor = vec4(itm(mix(h, c, a)), 1.0);
})";

// Motion blur: a short smear along how the view is moving (camera only; the gun
// in your hands stays sharp).
const char* kBlurFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform sampler2D depthTex; uniform sampler2D nearTex;
uniform mat4 invVP; uniform mat4 prevVP; uniform vec2 texel; uniform float gunOn; uniform float shutter;
out vec4 finalColor;
void main() {
    vec3 c = texture(texture0, uv).rgb;
    if (gunOn > 0.5 && texture(nearTex, uv).r < 1.0) { finalColor = vec4(c, 1.0); return; }
    float d = texture(depthTex, uv).r;
    vec4 w = invVP * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    w /= w.w;
    vec4 pc = prevVP * vec4(w.xyz, 1.0);
    vec2 v = (uv - (pc.xy / pc.w * 0.5 + 0.5)) * shutter;
    float len = length(v);
    if (len > 0.03) v *= 0.03 / len;                  // a big jump (turning fast) stays readable
    if (length(v / texel) < 1.5) { finalColor = vec4(c, 1.0); return; }
    vec3 sum = c; float n = 1.0;
    for (int i = 1; i <= 6; ++i) {
        float t = float(i) / 6.0 - 0.5;
        vec2 q = uv + v * t;
        if (gunOn > 0.5 && texture(nearTex, q).r < 1.0) continue;  // don't smear the gun into the view
        sum += texture(texture0, q).rgb; n += 1.0;
    }
    finalColor = vec4(sum / n, 1.0);
})";

// 13-tap downsample; the first pass keeps only the bright parts (soft knee) and tames fireflies.
const char* kDownFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform vec2 texel; uniform float prefilter;
out vec4 finalColor;
vec3 s(int x, int y) { return texture(texture0, uv + vec2(x, y) * texel).rgb; }
void main() {
    vec3 c = s(0, 0) * 0.125;
    c += (s(-2, 2) + s(2, 2) + s(-2, -2) + s(2, -2)) * 0.03125;
    c += (s(0, 2) + s(-2, 0) + s(2, 0) + s(0, -2)) * 0.0625;
    c += (s(-1, 1) + s(1, 1) + s(-1, -1) + s(1, -1)) * 0.125;
    if (prefilter > 0.5) {
        float br = max(c.r, max(c.g, c.b));
        float knee = 0.6, th = 1.1;
        float soft = clamp(br - th + knee, 0.0, 2.0 * knee);
        soft = soft * soft / (4.0 * knee + 1e-4);
        c *= max(soft, br - th) / max(br, 1e-4);
        c = min(c, vec3(40.0));
    }
    finalColor = vec4(c, 1.0);
})";

// Auto exposure, step 1: the frame's log brightness, centre-weighted (weight in green).
const char* kLumFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform vec2 texel;
out vec4 finalColor;
void main() {
    vec3 c = (texture(texture0, uv + texel * vec2(-0.25, -0.25)).rgb + texture(texture0, uv + texel * vec2(0.25, -0.25)).rgb +
              texture(texture0, uv + texel * vec2(-0.25, 0.25)).rgb + texture(texture0, uv + texel * vec2(0.25, 0.25)).rgb) * 0.25;
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    vec2 d = (uv - 0.5) * vec2(1.6, 1.0);
    float w = 0.25 + exp(-dot(d, d) * 5.0);
    finalColor = vec4(log(max(l, 1e-4)) * w, w, 0.0, 1.0);
})";

// Auto exposure, step 2: ease the measured brightness toward the new one, like an eye adjusting.
const char* kAdaptFS = R"(#version 330
in vec2 uv; uniform sampler2D lumTex; uniform sampler2D prevTex; uniform float rate; uniform float fresh;
out vec4 finalColor;
void main() {
    vec2 m = textureLod(lumTex, vec2(0.5), 8.0).rg;
    float target = m.x / max(m.y, 1e-4);
    float prev = texture(prevTex, vec2(0.5)).r;
    float v = fresh > 0.5 ? target : prev + (target - prev) * rate;
    finalColor = vec4(v, 0.0, 0.0, 1.0);
})";

// 3x3 tent upsample, added onto the next larger level.
const char* kUpFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform vec2 texel; uniform float strength;
out vec4 finalColor;
vec3 s(int x, int y) { return texture(texture0, uv + vec2(x, y) * texel).rgb; }
void main() {
    vec3 c = s(0, 0) * 4.0 + (s(-1, 0) + s(1, 0) + s(0, -1) + s(0, 1)) * 2.0 + s(-1, -1) + s(1, -1) + s(-1, 1) + s(1, 1);
    finalColor = vec4(c / 16.0 * strength, 1.0);
})";

// Final picture: bloom, exposure, ACES filmic curve, gentle grade, vignette, dither.
const char* kPostFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform sampler2D bloomTex; uniform sampler2D depthTex;
uniform float bloomStrength; uniform float exposure; uniform float time; uniform float vivid; uniform float expMax;
uniform vec2 sunUV; uniform float sunOn; uniform vec3 rayColor;   // light shafts
uniform float aoOn; uniform vec2 nearFar; uniform vec2 tanHalf; uniform float aspect;
uniform float cine; uniform mat4 camRot; uniform vec3 sunDirW; uniform vec3 sunColW; uniform vec3 fogColW; uniform float dustAmt;
uniform sampler2D adaptTex; uniform float autoOn; uniform float expRef; uniform float expPow;
vec2 ndcOf(vec2 p) { return p * 2.0 - 1.0; }
float hash13(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
float noise3(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash13(i), hash13(i + vec3(1, 0, 0)), f.x), mix(hash13(i + vec3(0, 1, 0)), hash13(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(hash13(i + vec3(0, 0, 1)), hash13(i + vec3(1, 0, 1)), f.x), mix(hash13(i + vec3(0, 1, 1)), hash13(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
out vec4 finalColor;
float linDepth(vec2 p) { float z = texture(depthTex, p).r * 2.0 - 1.0; return 2.0 * nearFar.x * nearFar.y / (nearFar.y + nearFar.x - z * (nearFar.y - nearFar.x)); }
vec3 viewAt(vec2 p) { float d = linDepth(p); return vec3((p * 2.0 - 1.0) * tanHalf * d, -d); }
float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    // Vivid: hot air shimmers over the distant ground in daylight
    vec2 uvS = uv;
    if (vivid > 0.5) {
        float dz = texture(depthTex, uv).r;
        float far = smoothstep(30.0, 110.0, linDepth(uv)) * (1.0 - step(0.99999, dz));
        uvS += vec2(sin(uv.y * 260.0 + time * 5.0 + sin(uv.x * 37.0 + time * 1.7) * 2.0), 0.4 * cos(uv.x * 190.0 - time * 3.6)) * 0.0007 * far;
    }
    vec3 c = texture(texture0, uvS).rgb;
    if (cine > 0.5) {  // a hint of lens fringing toward the corners
        vec2 ca = (uv - 0.5) * dot(uv - 0.5, uv - 0.5) * 0.012;
        c.r = texture(texture0, uv + ca).r;
        c.b = texture(texture0, uv - ca).b;
    }
    vec2 px = vec2(abs(dFdx(uv.x)), abs(dFdy(uv.y)));                // one screen pixel
    vec3 n1 = texture(texture0, uv + vec2(px.x, 0.0)).rgb, n2 = texture(texture0, uv - vec2(px.x, 0.0)).rgb;
    vec3 n3 = texture(texture0, uv + vec2(0.0, px.y)).rgb, n4 = texture(texture0, uv - vec2(0.0, px.y)).rgb;
    vec3 lo = min(c, min(min(n1, n2), min(n3, n4))), hi = max(c, max(max(n1, n2), max(n3, n4)));
    // crisp edges and fine detail, kept within the neighbours so edges get no halos
    c = clamp(c + (c - (n1 + n2 + n3 + n4) * 0.25) * (vivid > 0.5 ? 0.55 : 0.35), lo, hi);
    // Ambient occlusion from the depth buffer: corners, creases and the ground
    // under things get the soft shadow that bounced light would leave.
    if (aoOn > 0.5) {
        float d0 = texture(depthTex, uv).r;
        if (d0 < 0.9999) {
            vec3 P = viewAt(uv);
            vec3 N = normalize(cross(dFdx(P), dFdy(P)));
            if (dot(N, P) > 0.0) N = -N;  // facing the camera
            float R = 0.55, occ = 0.0;
            float rad = R / (-P.z * tanHalf.y * 2.0);               // the radius on screen (0..1 units)
            float rot = hash12(gl_FragCoord.xy) * 6.2831853;
            for (int i = 0; i < 12; ++i) {
                float t = (float(i) + 0.5) / 12.0;
                float a = rot + float(i) * 2.39996;                  // golden angle spiral
                vec2 o = vec2(cos(a), sin(a) * aspect) * rad * t;
                vec3 S = viewAt(uv + o) - P;
                float l = length(S);
                occ += max(0.0, dot(N, S / max(l, 1e-4)) - 0.15) * (1.0 - smoothstep(R * 0.6, R * 1.6, l));
            }
            float ao = clamp(1.0 - occ / 12.0 * 1.6, 0.0, 1.0);
            c *= mix(1.0, ao, smoothstep(nearFar.y * 0.25, nearFar.y * 0.05, -P.z));  // fades out far away
        }
    }
    // Light shafts: march toward the sun over the depth buffer; open sky lets
    // sunlight through the dusty air, terrain and buildings cast it into rays.
    if (sunOn > 0.0) {
        vec2 toSun = sunUV - uv;
        float jitter = hash12(gl_FragCoord.xy + fract(time) * 91.0);
        float acc = 0.0, w = 1.0;
        for (int i = 0; i < 40; ++i) {
            vec2 p = uv + toSun * ((float(i) + jitter) / 40.0);
            if (p.x < 0.0 || p.y < 0.0 || p.x > 1.0 || p.y > 1.0) { w *= 0.96; continue; }
            acc += step(0.99999, texture(depthTex, p).r) * w;
            w *= 0.96;
        }
        acc /= 22.0;
        vec2 dd = toSun * vec2(aspect, 1.0);
        float near = exp(-dot(dd, dd) * 2.2);
        c += rayColor * acc * near * sunOn;
    }
    // Depth of field: what you look at stays sharp; the far distance softens.
    if (cine > 0.5) {
        float dc = linDepth(vec2(0.5));
        float dp = linDepth(uv);
        float coc = smoothstep(max(dc * 2.5, 25.0), max(dc * 6.0, 25.0) + 120.0, dp) * 4.0;
        if (coc > 0.3) {
            vec2 px2 = vec2(abs(dFdx(uv.x)), abs(dFdy(uv.y)));
            vec3 acc = c;
            float wsum = 1.0;
            float rot = hash12(gl_FragCoord.yx) * 6.2831853;
            for (int i = 0; i < 12; ++i) {
                float t = sqrt((float(i) + 0.5) / 12.0);
                float a = rot + float(i) * 2.39996;
                vec2 q = uv + vec2(cos(a), sin(a)) * px2 * coc * t * 2.0;
                float w = step(dc * 2.0, linDepth(q));  // only blur with other far things: no halos round near ones
                acc += texture(texture0, q).rgb * w;
                wsum += w;
            }
            c = acc / wsum;
        }
    }
    // Volumetric dust: sunlit dust drifting in the air between you and what you see,
    // brighter looking toward the sun, thinner higher up.
    if (cine > 0.5) {
        vec2 n = ndcOf(uv);
        vec3 dirV = normalize(vec3(n * tanHalf, -1.0));
        vec3 dir = mat3(camRot) * dirV;
        vec3 cam = camRot[3].xyz;
        float dist = min(linDepth(uv) / -dirV.z * 1.0, 70.0);
        float cosT = dot(dir, sunDirW);
        float g = 0.55;
        float phase = (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * cosT, 1.5) * 0.08 + 0.05;
        vec3 sunL = sunColW * 2.5, ambL = fogColW * 0.9;
        float T = 1.0;
        vec3 L = vec3(0.0);
        float stepL = dist / 8.0;
        float jit = hash12(gl_FragCoord.xy + fract(time * 7.0) * 13.0);
        vec3 wind = vec3(time * 0.9, time * 0.05, time * 0.4);
        for (int i = 0; i < 8; ++i) {
            vec3 p = cam + dir * (stepL * (float(i) + jit));
            float d = noise3(p * 0.07 + wind * 0.07) * 0.65 + noise3(p * 0.19 - wind * 0.12) * 0.35;
            d = max(d - 0.38, 0.0) * 0.06 * exp(-max(p.y, 0.0) * 0.05) * dustAmt;  // per metre
            float a = 1.0 - exp(-d * stepL);
            L += T * a * (sunL * phase + ambL * 0.12);
            T *= 1.0 - a;
        }
        c = c * T + L;
    }
    c += texture(bloomTex, uv).rgb * bloomStrength;
    if (cine > 0.5) {  // lens flares: ghosts of bright lights mirrored through the centre, and a halo
        vec2 g = (vec2(0.5) - uv);
        vec3 fl = vec3(0.0);
        for (int i = 1; i < 5; ++i) {
            vec2 q = fract(uv + g * float(i) * 0.42);
            float w = pow(1.0 - length(vec2(0.5) - q) / 0.7071, 6.0);
            vec3 tint = vec3(0.6 + 0.4 * sin(float(i) * 1.7), 0.6 + 0.4 * sin(float(i) * 1.7 + 2.1), 0.6 + 0.4 * sin(float(i) * 1.7 + 4.2));
            fl += texture(bloomTex, q).rgb * w * tint;
        }
        vec2 hv = normalize(g + 1e-5) * 0.32;
        float hw = pow(1.0 - length(vec2(0.5) - fract(uv + hv)) / 0.7071, 5.0);
        fl += texture(bloomTex, fract(uv + hv)).rgb * hw * vec3(0.8, 0.9, 1.0);
        c += fl * bloomStrength * 0.35;
    }
    if (vivid > 0.5) {  // sun streaks: bright lights smear sideways, as through a wide lens
        vec3 st = vec3(0.0);
        for (int i = 1; i <= 6; ++i) {
            float o = float(i) * 0.03, w = 1.0 - float(i) / 7.0;
            st += max(texture(bloomTex, uv + vec2(o, 0.0)).rgb + texture(bloomTex, uv - vec2(o, 0.0)).rgb - 1.2, 0.0) * w * w;  // only the brightest lights
        }
        c += st * vec3(0.6, 0.78, 1.0) * bloomStrength * 0.35;
    }
    float ex = exposure;
    if (autoOn > 0.5) ex *= clamp(exp((expRef - texture(adaptTex, vec2(0.5)).r) * expPow), 0.4, expMax);  // the eye adjusting (night stays dark)
    c = aces(c * ex);
    c = pow(c, vec3(1.0 / 2.2));
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = mix(vec3(l), c, 1.08);                                    // a touch more colour
    c = mix(c, c * c * (3.0 - 2.0 * c), 0.12);                     // and contrast
    c += vec3(0.012, 0.004, -0.01) * (1.0 - l);                    // warm shadows
    if (cine > 0.5) {  // filmic split toning: cool deep shadows, warm highlights, and fine grain
        c *= mix(vec3(0.95, 0.99, 1.05), vec3(1.0), smoothstep(0.0, 0.35, l));
        c *= mix(vec3(1.0), vec3(1.04, 1.01, 0.96), smoothstep(0.55, 1.0, l));
        c += (hash12(gl_FragCoord.xy * 1.37 + fract(time * 24.0) * 311.0) - 0.5) * 0.022 * (1.0 - l * 0.7);
    }
    if (vivid > 0.5) {  // Vivid: rich colour, punchy contrast, teal shadows and golden sunlit highlights
        float lv = dot(c, vec3(0.2126, 0.7152, 0.0722));
        c = mix(vec3(lv), c, 1.18);
        c = mix(c, c * c * (3.0 - 2.0 * c), 0.2);
        c *= mix(vec3(0.9, 1.0, 1.07), vec3(1.0), smoothstep(0.02, 0.45, lv));
        c *= mix(vec3(1.0), vec3(1.07, 1.01, 0.92), smoothstep(0.45, 1.0, lv));
        c = clamp(c, 0.0, 1.0);
    }
    vec2 d = uv - 0.5;
    c *= 1.0 - (vivid > 0.5 ? 0.26 : 0.42) * dot(d, d);            // vignette
    c += (hash12(gl_FragCoord.xy + fract(time) * 517.0) - 0.5) / 255.0;  // dither: no banding
    finalColor = vec4(c, 1.0);
})";

// Reflections, marched through the scene's depth: water and ice show the actual
// rocks, buildings and people around them, then the sky where the ray escapes.
const char* kReflectFS = R"(#version 330
in vec3 fragPos; in vec2 fragUV; in vec3 fragNormal; in vec4 fragColor;
uniform sampler2D texture0; uniform sampler2D depthTex; uniform sampler2D noiseMap; uniform vec4 colDiffuse;
uniform mat4 viewProj; uniform vec3 viewPos; uniform vec2 nearFar;
uniform vec3 skyTop; uniform vec3 skyHorizon; uniform vec3 sunDir; uniform vec3 sunColor;
uniform vec3 fogColor; uniform float fogDensity;
uniform float mode; uniform float time; uniform float strength;
out vec4 finalColor;
vec3 lin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float linDepth(float d) { float z = d * 2.0 - 1.0; return 2.0 * nearFar.x * nearFar.y / (nearFar.y + nearFar.x - z * (nearFar.y - nearFar.x)); }
vec2 project(vec3 p, out float depth) { vec4 c = viewProj * vec4(p, 1.0); depth = c.w; return c.xy / c.w * 0.5 + 0.5; }
// Wind waves: trains of different lengths from roughly one direction, with sharper
// crests (Gerstner-like); returns the height and, in g, its slope.
float waves(vec2 q, out vec2 g) {
    float h = 0.0; g = vec2(0.0);
    for (int i = 0; i < 6; ++i) {
        float fi = float(i);
        float a = 0.6 + fi * 1.7;                       // direction, spread round the wind
        vec2 d = vec2(cos(a * 0.37 + 0.3), sin(a * 0.37 + 0.3));
        float wl = 9.0 * pow(0.62, fi);                  // wavelength, metres
        float k = 6.2832 / wl, amp = wl * 0.012;
        float ph = dot(d, q) * k + time * sqrt(9.8 * 0.38 * k) + fi * 1.3;  // Mars gravity
        float s = sin(ph), c = cos(ph);
        float crest = 1.0 - abs(s);                      // peaks sharpen
        h += amp * (s * 0.7 + 0.3 * (1.0 - crest * crest));
        g += d * amp * k * c * (0.7 + 0.6 * sign(s) * crest);
    }
    return h;
}
void main() {
    vec3 N = vec3(0.0, 1.0, 0.0);
    vec2 q = fragPos.xz;
    vec3 V = normalize(fragPos - viewPos);
    float dist = length(viewPos - fragPos);
    float crestH = 0.0;
    if (mode < 0.5) {  // water: waves, then fine ripples drifting over them, calmer far away
        vec2 g;
        crestH = waves(q, g);
        vec2 r1 = textureGrad(noiseMap, q * 0.31 + vec2(time * 0.021, time * 0.013), dFdx(q * 0.31), dFdy(q * 0.31)).ga - 0.5;
        vec2 r2 = textureGrad(noiseMap, q * 0.73 - vec2(time * 0.017, -time * 0.029), dFdx(q * 0.73), dFdy(q * 0.73)).ga - 0.5;
        float calm = 1.0 / (1.0 + dist * 0.02);
        g += (r1 * 0.34 + r2 * 0.22) * calm;
        N = normalize(vec3(-g.x, 1.0, -g.y));
    } else {           // ice: the ground's own slope, with frosty grain
        N = normalize(normalize(fragNormal) + vec3((hash12(floor(q * 9.0)) - 0.5) * 0.06, 0.0, (hash12(floor(q * 9.0) + 17.0) - 0.5) * 0.06));
    }
    vec3 R = reflect(V, N);
    if (R.y < 0.02) R = normalize(vec3(R.x, 0.02, R.z));  // no reflecting the underside of the sea
    vec3 L = normalize(-sunDir);
    vec3 sky = mix(lin(skyHorizon), lin(skyTop), clamp(R.y * 1.6, 0.0, 1.0)) * 1.9;
    float glint = pow(max(dot(R, L), 0.0), 900.0) * 60.0 + pow(max(dot(R, L), 0.0), 60.0) * 0.5;
    vec3 refl = sky;
    // march the reflected ray: steps grow with distance, then a binary search pins the hit
    float stepL = 0.18 + hash12(gl_FragCoord.xy) * 0.12;
    vec3 p = fragPos + N * 0.02;
    bool hit = false;
    for (int i = 0; i < 36; ++i) {
        vec3 np = p + R * stepL;
        float rd;
        vec2 uv = project(np, rd);
        if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0 || rd < nearFar.x) break;
        float sd = linDepth(texture(depthTex, uv).r);
        if (rd > sd && rd - sd < stepL * 1.5 + 0.25) {
            vec3 a = p, b = np;
            for (int k = 0; k < 6; ++k) {
                vec3 m = 0.5 * (a + b);
                float md;
                vec2 muv = project(m, md);
                if (md > linDepth(texture(depthTex, muv).r)) b = m; else a = m;
            }
            float hd;
            vec2 huv = project(b, hd);
            vec2 e = smoothstep(0.0, 0.08, huv) * smoothstep(1.0, 0.92, huv);  // fade near the screen edges
            float k = e.x * e.y * (1.0 - float(i) / 36.0 * 0.5);
            refl = mix(sky, texture(texture0, huv).rgb, k);
            hit = k > 0.5;
            break;
        }
        p = np;
        stepL *= 1.13;
    }
    if (!hit) refl += lin(sunColor) * glint;  // the sun's glitter, unless something stands in the way
    float ndv = max(dot(N, -V), 0.0);
    float fres = 0.02 + 0.98 * pow(1.0 - ndv, 5.0);
    float fog = 1.0 - exp(-dist * fogDensity);
    vec2 screen = gl_FragCoord.xy / vec2(textureSize(depthTex, 0));
    float here = linDepth(gl_FragCoord.z);
    if (mode < 0.5) {
        // what lies under the water: the scene behind, bent by the waves
        float floorD = linDepth(texture(depthTex, screen).r);
        float thick = max(floorD - here, 0.0);                 // water the eye looks through
        vec2 ruv = screen + N.xz * 0.1 * clamp(thick * 0.5, 0.0, 1.0) / (1.0 + here * 0.05);
        float rD = linDepth(texture(depthTex, ruv).r);
        if (rD < here) { ruv = screen; rD = floorD; }           // don't pull in things above the water
        float t = max(rD - here, 0.0);
        float deep = t * max(-V.y, 0.08);                       // roughly how far down the floor is
        vec3 tint = lin(colDiffuse.rgb);
        vec3 absorb = (vec3(1.0) - tint) * 1.1 + vec3(0.05);
        vec3 lightIn = lin(skyHorizon) * 0.9 + lin(sunColor) * 0.5 * max(L.y, 0.0);
        vec3 body = tint * lightIn * 0.55;                      // light scattered back from deep water
        vec3 fall = exp(-absorb * t * 0.9);
        vec3 under = texture(texture0, ruv).rgb * fall + body * (vec3(1.0) - fall);
        // light gathered by the waves onto the shallow floor
        float caus = pow(textureGrad(noiseMap, q * 0.45 + N.xz * 2.0 + time * 0.03, dFdx(q * 0.45), dFdy(q * 0.45)).r, 4.0);
        under += lin(sunColor) * caus * 0.5 * exp(-deep * 2.0) * max(L.y, 0.0) * fall.g;
        vec3 col = mix(under, refl, clamp(fres * strength, 0.0, 1.0) * smoothstep(0.0, 0.03, deep));
        col *= 1.0 - 0.25 * (1.0 - smoothstep(0.0, 0.2, deep)) * smoothstep(0.0, 0.01, deep);  // wet, darker sand under the thin edge
        // foam: lapping bands at the shore, a little on the highest crests
        float fn = textureGrad(noiseMap, q * 0.9 + vec2(time * 0.05, 0.0), dFdx(q * 0.9), dFdy(q * 0.9)).r;
        float fn2 = textureGrad(noiseMap, q * 2.3 - vec2(0.0, time * 0.04), dFdx(q * 2.3), dFdy(q * 2.3)).g;
        float shore = (1.0 - smoothstep(0.0, 0.12, deep)) * smoothstep(0.6, 0.85, 0.5 + 0.5 * sin(deep * 70.0 - time * 1.8 + fn * 6.0));
        shore *= smoothstep(0.0, 0.015, deep);  // a film of water at the very edge is just wet sand
        float crest = smoothstep(0.1, 0.16, crestH) * smoothstep(0.5, 0.75, fn);
        float foam = clamp((shore * 0.6 + crest * 0.4) * smoothstep(0.55, 0.8, fn2 * 0.6 + fn * 0.6), 0.0, 1.0);
        col = mix(col, lightIn * 0.95 + lin(sunColor) * 0.15, foam * (1.0 - fog));
        col = mix(col, lin(fogColor) * 1.15, fog);
        finalColor = vec4(col, 1.0);
    } else {
        float level = smoothstep(0.75, 0.97, N.y);  // only the level ice is polished
        vec3 col = refl * fres * strength * level * (1.0 - fog);
        // ice with depth: cracks and trapped bubbles seen down inside it, shifting as you move
        vec2 dir = V.xz / max(-V.y, 0.2);
        float inner = 0.0;
        for (int l = 0; l < 2; ++l) {
            float dd = l == 0 ? 0.25 : 0.7;
            vec2 iq = (q + dir * dd) * (l == 0 ? 0.35 : 0.22) + float(l) * 0.37;
            float n = textureGrad(noiseMap, iq, dFdx(iq), dFdy(iq)).r;
            float crack = 1.0 - smoothstep(0.0, 0.025 + 0.02 * float(l), abs(n - 0.5));
            vec2 bq = (q + dir * dd) * 3.0;
            float bub = step(0.985, hash12(floor(bq) + float(l) * 41.0)) * (1.0 - smoothstep(0.15, 0.35, length(fract(bq) - 0.5)));
            inner += (crack * 0.5 + bub * 0.6) * (l == 0 ? 1.0 : 0.55);
        }
        vec3 iceLight = lin(skyHorizon) * 0.6 + lin(sunColor) * 0.4 * max(L.y, 0.0);
        col += iceLight * vec3(0.55, 0.8, 1.0) * inner * 0.35 * strength * level * (1.0 - fog) * (1.0 - fres);
        finalColor = vec4(col, 1.0);
    }
})";

void litLocations(Shader& s) {
    s.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(s, "mvp");
    s.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(s, "matModel");
    s.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(s, "matNormal");
    s.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(s, "colDiffuse");
    s.locs[SHADER_LOC_MAP_DIFFUSE] = GetShaderLocation(s, "texture0");
}

void set3(Shader s, int loc, Vector3 v) { SetShaderValue(s, loc, &v, SHADER_UNIFORM_VEC3); }
void set1(Shader s, int loc, float v) { SetShaderValue(s, loc, &v, SHADER_UNIFORM_FLOAT); }

RenderTexture2D loadHdrTarget(int w, int h, bool withDepth) {
    RenderTexture2D t{};
    t.id = rlLoadFramebuffer();
    if (!t.id) return LoadRenderTexture(w, h);
    rlEnableFramebuffer(t.id);
#if defined(__EMSCRIPTEN__)
    // raylib asks WebGL 2 for half floats the WebGL 1 way, which it refuses: do it here.
    glGenTextures(1, &t.texture.id);
    glBindTexture(GL_TEXTURE_2D, t.texture.id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
#else
    t.texture.id = rlLoadTexture(nullptr, w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
#endif
    t.texture.width = w; t.texture.height = h; t.texture.mipmaps = 1;
    t.texture.format = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    if (withDepth) {  // a depth texture, so the effects in present() can read it
#if defined(__EMSCRIPTEN__)
        glGenTextures(1, &t.depth.id);
        glBindTexture(GL_TEXTURE_2D, t.depth.id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
#else
        t.depth.id = rlLoadTextureDepth(w, h, false);
#endif
        t.depth.width = w; t.depth.height = h; t.depth.format = 19; t.depth.mipmaps = 1;
        rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
    }
    bool ok = rlFramebufferComplete(t.id);
    rlDisableFramebuffer();
    if (!ok) {  // no float targets here: fall back to an ordinary one
        UnloadRenderTexture(t);
        t = LoadRenderTexture(w, h);
    }
    SetTextureFilter(t.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(t.texture, TEXTURE_WRAP_CLAMP);
    return t;
}
RenderTexture2D loadShadowTarget(int size) {
    RenderTexture2D t{};
    t.id = rlLoadFramebuffer();
    if (!t.id) return t;
    t.texture.width = t.texture.height = size;
#if defined(__EMSCRIPTEN__)
    // WebGL 2 wants a sized depth format, which raylib does not ask for.
    glGenTextures(1, &t.depth.id);
    glBindTexture(GL_TEXTURE_2D, t.depth.id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
#else
    t.depth.id = rlLoadTextureDepth(size, size, false);
#endif
    t.depth.width = t.depth.height = size;
    rlEnableFramebuffer(t.id);
    rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
    bool ok = rlFramebufferComplete(t.id);
    rlDisableFramebuffer();
    if (!ok) {
        rlUnloadFramebuffer(t.id);
        t = RenderTexture2D{};
    }
    return t;
}
// The shaders are GLSL 3.30; a browser (WebGL 2) wants GLSL ES 3.00 instead.
Shader loadShader(const char* vs, const char* fs) {
#if defined(__EMSCRIPTEN__)
    auto es = [](const char* src) {
        std::string s(src);
        const std::string from = "#version 330";
        if (s.compare(0, from.size(), from) == 0)
            s.replace(0, from.size(), "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;");
        return s;
    };
    std::string v = es(vs), f = es(fs);
    return LoadShaderFromMemory(v.c_str(), f.c_str());
#else
    return LoadShaderFromMemory(vs, fs);
#endif
}
}  // namespace

bool Gfx::init() {
    if (!findAssets()) return false;
    lit = loadShader(kLitVS, kLitFS);
    sky = loadShader(kLitVS, kSkyFS);
    planet = loadShader(kLitVS, kPlanetFS);
    depth = loadShader(kDepthVS, kDepthFS);
    down = loadShader(kQuadVS, kDownFS);
    up = loadShader(kQuadVS, kUpFS);
    post = loadShader(kQuadVS, kPostFS);
    reflect = loadShader(kLitVS, kReflectFS);
    reflect.locs[SHADER_LOC_MAP_NORMAL] = GetShaderLocation(reflect, "noiseMap");
    skyLut = loadShader(kQuadVS, kSkyLutFS);
    lumSh = loadShader(kQuadVS, kLumFS);
    adaptSh = loadShader(kQuadVS, kAdaptFS);
    taaSh = loadShader(kQuadVS, kTaaFS);
    blurSh = loadShader(kQuadVS, kBlurFS);
    lumTexel = GetShaderLocation(lumSh, "texel");
    adLum = GetShaderLocation(adaptSh, "lumTex"); adPrev = GetShaderLocation(adaptSh, "prevTex");
    adRate = GetShaderLocation(adaptSh, "rate"); adFresh = GetShaderLocation(adaptSh, "fresh");
    postAdapt = GetShaderLocation(post, "adaptTex"); postAutoOn = GetShaderLocation(post, "autoOn");
    postExpRef = GetShaderLocation(post, "expRef"); postExpPow = GetShaderLocation(post, "expPow");
    litLocations(lit); litLocations(sky); litLocations(planet); litLocations(reflect);
    reflect.locs[SHADER_LOC_MAP_SPECULAR] = GetShaderLocation(reflect, "depthTex");
    rfViewProj = GetShaderLocation(reflect, "viewProj"); rfViewPos = GetShaderLocation(reflect, "viewPos");
    rfNearFar = GetShaderLocation(reflect, "nearFar"); rfSkyTop = GetShaderLocation(reflect, "skyTop");
    rfSkyHorizon = GetShaderLocation(reflect, "skyHorizon"); rfSun = GetShaderLocation(reflect, "sunDir");
    rfSunColor = GetShaderLocation(reflect, "sunColor"); rfMode = GetShaderLocation(reflect, "mode");
    rfTime = GetShaderLocation(reflect, "time"); rfFogColor = GetShaderLocation(reflect, "fogColor");
    rfFogDensity = GetShaderLocation(reflect, "fogDensity"); rfStrength = GetShaderLocation(reflect, "strength");
    postDepth = GetShaderLocation(post, "depthTex"); postSunUV = GetShaderLocation(post, "sunUV");
    postSunOn = GetShaderLocation(post, "sunOn"); postRayColor = GetShaderLocation(post, "rayColor");
    postAO = GetShaderLocation(post, "aoOn"); postNearFar = GetShaderLocation(post, "nearFar");
    postTanHalf = GetShaderLocation(post, "tanHalf"); postAspect = GetShaderLocation(post, "aspect");
    postVivid = GetShaderLocation(post, "vivid");
    postCine = GetShaderLocation(post, "cine"); postCamRot = GetShaderLocation(post, "camRot");
    postSunDirW = GetShaderLocation(post, "sunDirW"); postSunColW = GetShaderLocation(post, "sunColW");
    postFogColW = GetShaderLocation(post, "fogColW"); postDust = GetShaderLocation(post, "dustAmt");
    lit.locs[SHADER_LOC_MAP_METALNESS] = GetShaderLocation(lit, "shadowMap");
    lit.locs[SHADER_LOC_MAP_ROUGHNESS] = GetShaderLocation(lit, "shadowNear");
    litNearVP = GetShaderLocation(lit, "lightVPNear"); litNearOn = GetShaderLocation(lit, "shadowNearOn");
    litNearTexel = GetShaderLocation(lit, "shadowNearTexel");
    lit.locs[SHADER_LOC_MAP_NORMAL] = GetShaderLocation(lit, "groundMap");
    lit.locs[SHADER_LOC_MAP_EMISSION] = GetShaderLocation(lit, "surfMap");
    lit.locs[SHADER_LOC_MAP_HEIGHT] = GetShaderLocation(lit, "layerMap");
    lit.locs[SHADER_LOC_MAP_BRDF] = GetShaderLocation(lit, "noiseMap");
    for (const char* n : {"surfOn", "terrain", "detailOn", "gravelCol", "bedrockCol", "dustCol", "frostCol", "layers", "frostAbove", "grime",
                          "scorch", "scorchK", "scorchN"})
        matLocs_.push_back(GetShaderLocation(lit, n));
    lit.locs[SHADER_LOC_MAP_OCCLUSION] = GetShaderLocation(lit, "skyLut");
    sky.locs[SHADER_LOC_MAP_OCCLUSION] = GetShaderLocation(sky, "skyLut");
    for (Shader* sh : {&lit, &sky}) {
        skyLocs_[sh == &sky][0] = GetShaderLocation(*sh, "skyOn");
        skyLocs_[sh == &sky][1] = GetShaderLocation(*sh, "toSunSky");
        skyLocs_[sh == &sky][2] = GetShaderLocation(*sh, "legacySky");
    }
    litSkyNight = GetShaderLocation(lit, "skyNight");
    {
        int loc = GetShaderLocation(lit, "ambK");
        float k = tune("AMB", 0.85f);
        SetShaderValue(lit, loc, &k, SHADER_UNIFORM_FLOAT);
    }
    skySunCol = GetShaderLocation(sky, "sunCol");
    for (const char* n : {"toSunS", "bR", "hR", "bMs", "bMa", "hM", "gM", "Rp", "Rt", "multi", "intensity", "groundAlb", "lutSize"})
        lutLocs_.push_back(GetShaderLocation(skyLut, n));
    litGroundRect = GetShaderLocation(lit, "groundRect");
    litSkyTop = GetShaderLocation(lit, "skyTop"); litSkyHorizon = GetShaderLocation(lit, "skyHorizon");
    litSpace = GetShaderLocation(lit, "space"); litLightVP = GetShaderLocation(lit, "lightVP");
    litShadowOn = GetShaderLocation(lit, "shadowOn"); litShadowTexel = GetShaderLocation(lit, "shadowTexel");
    litBump = GetShaderLocation(lit, "bump"); litContactAO = GetShaderLocation(lit, "contactAO");
    downTexel = GetShaderLocation(down, "texel"); downPrefilter = GetShaderLocation(down, "prefilter");
    upTexel = GetShaderLocation(up, "texel"); upStrength = GetShaderLocation(up, "strength");
    postBloom = GetShaderLocation(post, "bloomTex"); postBloomStrength = GetShaderLocation(post, "bloomStrength");
    postExposure = GetShaderLocation(post, "exposure"); postTime = GetShaderLocation(post, "time");
    litSun = GetShaderLocation(lit, "sunDir"); litSunColor = GetShaderLocation(lit, "sunColor");
    litAmbient = GetShaderLocation(lit, "ambient"); litFogColor = GetShaderLocation(lit, "fogColor");
    litFogDensity = GetShaderLocation(lit, "fogDensity"); litViewPos = GetShaderLocation(lit, "viewPos");
    litEmissive = GetShaderLocation(lit, "emissive"); litSpecular = GetShaderLocation(lit, "specular");
    skyViewPos = GetShaderLocation(sky, "viewPos"); skyTop = GetShaderLocation(sky, "skyTop");
    skyHorizon = GetShaderLocation(sky, "skyHorizon"); skySunDir = GetShaderLocation(sky, "sunDirSky");
    skyNight = GetShaderLocation(sky, "night"); skySpace = GetShaderLocation(sky, "space");
    plSunDir = GetShaderLocation(planet, "sunDir"); plViewPos = GetShaderLocation(planet, "viewPos");
    plAtmo = GetShaderLocation(planet, "atmo"); plAtmoColor = GetShaderLocation(planet, "atmoColor");
    plEmissive = GetShaderLocation(planet, "emissive");

    loadCommon();
    mat = LoadMaterialDefault();
    mat.shader = lit;
    skyMat = LoadMaterialDefault();
    skyMat.shader = sky;
    skyMat.maps[MATERIAL_MAP_DIFFUSE].texture = nebula;
    planetMat = LoadMaterialDefault();
    planetMat.shader = planet;
    depthMat = LoadMaterialDefault();
    depthMat.shader = depth;
    reflectMat = LoadMaterialDefault();
    reflectMat.shader = reflect;
    mat.maps[MATERIAL_MAP_METALNESS].texture = white;
    mat.maps[MATERIAL_MAP_NORMAL].texture = white;
    mat.maps[MATERIAL_MAP_EMISSION].texture = white;
    mat.maps[MATERIAL_MAP_HEIGHT].texture = groundLayers;
    mat.maps[MATERIAL_MAP_BRDF].texture = groundNoise;
    setGround(Texture2D{}, 0);
    // The sky texture, with mipmaps (blurred copies for ambient light and rough reflections).
    skyLutRT = loadHdrTarget(256, 128, false);
    rlGenTextureMipmaps(skyLutRT.texture.id, 256, 128, skyLutRT.texture.format, &skyLutRT.texture.mipmaps);
    rlTextureParameters(skyLutRT.texture.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_MIP_LINEAR);
    mat.maps[MATERIAL_MAP_OCCLUSION].texture = skyLutRT.texture;
    lumRT = loadHdrTarget(64, 32, false);
    rlGenTextureMipmaps(lumRT.texture.id, 64, 32, lumRT.texture.format, &lumRT.texture.mipmaps);
    rlTextureParameters(lumRT.texture.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_MIP_LINEAR);
    for (auto& a : adaptRT) a = loadHdrTarget(1, 1, false);
    skyMat.maps[MATERIAL_MAP_OCCLUSION].texture = skyLutRT.texture;

    // Sun shadow maps: depth-only framebuffers, a wide one and a sharp one close by.
    shadowRT = loadShadowTarget(shadowSize);
    shadowNear = loadShadowTarget(shadowNearSize);
    if (!shadowRT.id) shadows = false;
    mat.maps[MATERIAL_MAP_ROUGHNESS].texture = white;

    ensureTarget();
    return true;
}
void Gfx::unload() {
    UnloadRenderTexture(target);
    for (int i = 0; i < bloomLevels; ++i) UnloadRenderTexture(bloom[i]);
    if (shadowRT.id) rlUnloadFramebuffer(shadowRT.id);
    if (shadowNear.id) rlUnloadFramebuffer(shadowNear.id);
    UnloadShader(depth); UnloadShader(down); UnloadShader(up); UnloadShader(post); UnloadShader(reflect);
    if (sceneCopy.id) UnloadRenderTexture(sceneCopy);
    UnloadShader(lit); UnloadShader(sky); UnloadShader(planet); UnloadShader(skyLut); UnloadShader(lumSh); UnloadShader(adaptSh);
    if (lumRT.id) UnloadRenderTexture(lumRT);
    for (auto& a : adaptRT)
        if (a.id) UnloadRenderTexture(a);
    if (skyLutRT.id) UnloadRenderTexture(skyLutRT);
    unloadCommon();
}

// ---------------------------------------------------------------------------
// Supersampled frame
// ---------------------------------------------------------------------------
void Gfx::ensureTarget() {
    int sw = std::max(1, GetScreenWidth()), sh = std::max(1, GetScreenHeight());
    // TAA smooths the edges, so far fewer pixels are needed: Low 0.75, Standard 1, High 1.25, Ultra 1.5
    float scale = taaActive() ? (ssaa >= 2 ? 1.5f : ssaa >= 1.5f ? 1.25f : ssaa >= 1 ? 1.0f : 0.75f) : ssaa;
    int w = std::max(1, int(sw * scale)), h = std::max(1, int(sh * scale));
    // Never above 4K-class sizes, so huge windows stay fast.
    float cap = std::min(1.0f, 4096.0f / std::max(w, h));
    w = int(w * cap); h = int(h * cap);
    if (w == targetW && h == targetH && target.id) return;
    if (target.id) UnloadRenderTexture(target);
    if (sceneCopy.id) UnloadRenderTexture(sceneCopy);
    for (int i = 0; i < bloomLevels; ++i) UnloadRenderTexture(bloom[i]);
    target = loadHdrTarget(w, h, true);
    sceneCopy = loadHdrTarget(w, h, true);
    for (auto* rt : {&taaHist[0], &taaHist[1], &taaOut}) {
        if (rt->id) UnloadRenderTexture(*rt);
        *rt = loadHdrTarget(w, h, false);
    }
    taaFresh_ = true;
    targetW = w; targetH = h;
    // Bloom chain: half the window, then halving again down to a few pixels.
    bloomLevels = 0;
    int bw = sw / 2, bh = sh / 2;
    while (bloomLevels < 7 && bw >= 8 && bh >= 8) {
        bloom[bloomLevels++] = loadHdrTarget(bw, bh, false);
        bw /= 2; bh /= 2;
    }
}

void Gfx::beginShadow(const SceneLight& L, Vector3 c, float radius, int cascade) {
    RenderTexture2D& rt = cascade ? shadowNear : shadowRT;
    int size = cascade ? shadowNearSize : shadowSize;
    if (!shadows || !rt.id) return;
    shadowCascade_ = cascade;
    Vector3 f = Vector3Normalize(L.sunDir);
    if (f.y > -0.12f) f = Vector3Normalize({f.x, -0.12f, f.z});  // keep sunrise shadows a sane length
    Vector3 up0 = std::fabs(f.y) > 0.99f ? Vector3{1, 0, 0} : Vector3{0, 1, 0};
    Vector3 r = Vector3Normalize(Vector3CrossProduct(f, up0)), u = Vector3CrossProduct(r, f);
    // Snap the centre to whole shadow texels so edges don't crawl as you move.
    float texel = 2 * radius / size;
    float cr = std::floor(Vector3DotProduct(c, r) / texel) * texel, cu = std::floor(Vector3DotProduct(c, u) / texel) * texel;
    c = Vector3Add(Vector3Add(Vector3Scale(r, cr), Vector3Scale(u, cu)), Vector3Scale(f, Vector3DotProduct(c, f)));
    Camera3D cam{};
    cam.position = Vector3Subtract(c, Vector3Scale(f, 150));
    cam.target = c;
    cam.up = u;
    cam.fovy = 2 * radius;
    cam.projection = CAMERA_ORTHOGRAPHIC;
    rlDrawRenderBatchActive();
    BeginTextureMode(rt);
    rlClearScreenBuffers();
    rlSetClipPlanes(1, 300);
    BeginMode3D(cam);
    (cascade ? lightVPNear : lightVP) = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
    rlDisableBackfaceCulling();
    shadowPass = true;
}

void Gfx::endShadow() {
    if (!shadowPass) return;
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    EndMode3D();
    EndTextureMode();
    rlSetClipPlanes(RL_CULL_DISTANCE_NEAR, RL_CULL_DISTANCE_FAR);  // back to the defaults
    shadowPass = false;
    (shadowCascade_ ? shadowNearReady : shadowReady) = true;
}

bool Gfx::taaActive() const { return taa && fancy && postFx && taaSh.id > 0 && blurSh.id > 0; }

void Gfx::taaJitter(const Camera3D& cam) {
    if (!taaActive() || shadowPass) return;
    Matrix view = rlGetMatrixModelview(), proj = rlGetMatrixProjection();
    Matrix vp = MatrixMultiply(view, proj);
    if (!taaFrame_) {
        // a jump (respawn, a new view) starts the history afresh
        if (!taaHaveVP_ || Vector3Distance(cam.position, taaCamPrev_) > 4 || std::fabs(cam.fovy - taaFovPrev_) > 2) taaFresh_ = true;
        taaPrevVP_ = taaHaveVP_ ? taaCurVP_ : vp;
        taaCurVP_ = vp;
        taaCamPrev_ = cam.position;
        taaFovPrev_ = cam.fovy;
        taaHaveVP_ = true;
    }
    taaFrame_ = true;
    // Halton (2, 3): eight offsets spread evenly over a pixel
    static const float hx[8] = {0.5f, 0.25f, 0.75f, 0.125f, 0.625f, 0.375f, 0.875f, 0.0625f};
    static const float hy[8] = {0.333f, 0.667f, 0.111f, 0.444f, 0.778f, 0.222f, 0.556f, 0.889f};
    taaJit_ = (taaJit_ + 1) % 8;
    proj.m8 += (hx[taaJit_] - 0.5f) * 2.0f / float(std::max(1, targetW));
    proj.m9 += (hy[taaJit_] - 0.5f) * 2.0f / float(std::max(1, targetH));
    rlSetMatrixProjection(proj);
}

void Gfx::beginScene(Color clear) {
    ensureTarget();  // follows window resizes
    float on = shadowReady ? 1.0f : 0.0f;
    SetShaderValue(lit, litShadowOn, &on, SHADER_UNIFORM_FLOAT);
    if (shadowReady) {
        SetShaderValueMatrix(lit, litLightVP, lightVP);
        float tx = 1.0f / shadowSize;
        SetShaderValue(lit, litShadowTexel, &tx, SHADER_UNIFORM_FLOAT);
        mat.maps[MATERIAL_MAP_METALNESS].texture = Texture2D{shadowRT.depth.id, shadowSize, shadowSize, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE};
    } else {
        mat.maps[MATERIAL_MAP_METALNESS].texture = white;
    }
    float nearOn = shadowReady && shadowNearReady ? 1.0f : 0.0f;
    SetShaderValue(lit, litNearOn, &nearOn, SHADER_UNIFORM_FLOAT);
    if (nearOn > 0) {
        SetShaderValueMatrix(lit, litNearVP, lightVPNear);
        float tx = 1.0f / shadowNearSize;
        SetShaderValue(lit, litNearTexel, &tx, SHADER_UNIFORM_FLOAT);
        mat.maps[MATERIAL_MAP_ROUGHNESS].texture = Texture2D{shadowNear.depth.id, shadowNearSize, shadowNearSize, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE};
    } else {
        mat.maps[MATERIAL_MAP_ROUGHNESS].texture = white;
    }
    shadowReady = shadowNearReady = false;
    BeginTextureMode(target);
    ClearBackground(clear);
}

// Copy the frame's colour and/or depth into sceneCopy (masks: 0x4000 colour, 0x100 depth).
static void blitToCopy(unsigned int from, unsigned int to, int w, int h, int mask) {
    rlDrawRenderBatchActive();
#if defined(__EMSCRIPTEN__)
    glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GLbitfield(mask), GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, from);
#else
    rlBindFramebuffer(RL_READ_FRAMEBUFFER, from);
    rlBindFramebuffer(RL_DRAW_FRAMEBUFFER, to);
    rlBlitFramebuffer(0, 0, w, h, 0, 0, w, h, mask);
    rlBindFramebuffer(0x8D40, from);  // GL_FRAMEBUFFER
#endif
}

void Gfx::copyScene() {
    if (!fancy || !sceneCopy.id || !target.depth.id) return;
    blitToCopy(target.id, sceneCopy.id, target.texture.width, target.texture.height, 0x4000 | 0x100);
}

void Gfx::endScene() {
    // The effects read depth from the copy: save it unless clearDepth() already did
    // (the first-person gun clears depth before it is drawn).
    if (fancy && !depthSaved_ && sceneCopy.id) blitToCopy(target.id, sceneCopy.id, target.texture.width, target.texture.height, 0x100);
    gunDrawn_ = depthSaved_;
    depthSaved_ = false;
    EndTextureMode();
}

void Gfx::clearDepth() {
    if (fancy && sceneCopy.id) {
        blitToCopy(target.id, sceneCopy.id, target.texture.width, target.texture.height, 0x100);
        depthSaved_ = true;
    }
    rlDrawRenderBatchActive();
    glClear(0x00000100);  // GL_DEPTH_BUFFER_BIT
}

void Gfx::drawReflective(const Mesh& m, Matrix t, Color base, int mode, float strength, float time) {
    if (shadowPass) return;
    if (!fancy || !sceneCopy.id) {
        if (mode == 0) draw(m, t, base, 0.02f, 0.9f);
        return;
    }
    Matrix vp = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
    SetShaderValueMatrix(reflect, rfViewProj, vp);
    SetShaderValue(reflect, rfNearFar, &nearFar_, SHADER_UNIFORM_VEC2);
    float md = float(mode);
    set1(reflect, rfMode, md);
    set1(reflect, rfTime, time);
    set1(reflect, rfStrength, strength);
    reflectMat.maps[MATERIAL_MAP_DIFFUSE].texture = sceneCopy.texture;
    reflectMat.maps[MATERIAL_MAP_DIFFUSE].color = base;
    reflectMat.maps[MATERIAL_MAP_NORMAL].texture = groundNoise;
    reflectMat.maps[MATERIAL_MAP_SPECULAR].texture = Texture2D{sceneCopy.depth.id, sceneCopy.depth.width, sceneCopy.depth.height, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE};
    DrawMesh(m, reflectMat, t);
}

void Gfx::present() {
    benchFrame(GetFrameTime());
    setPointLights(nullptr, nullptr, 0);  // each frame sets its own
    rlDrawRenderBatchActive();
    auto pass = [](Texture2D src, RenderTexture2D& dst) {
        DrawTexturePro(src, {0, 0, float(src.width), -float(src.height)}, {0, 0, float(dst.texture.width), float(dst.texture.height)}, {0, 0}, 0,
                       WHITE);
    };
    // TAA, then motion blur: everything after reads `scene`.
    Texture2D scene = target.texture;
    if (taaFrame_ && taaActive() && taaHist[0].id && taaHist[1].id && taaOut.id && sceneCopy.depth.id) {
        Matrix inv = MatrixInvert(taaCurVP_);
        Vector2 tx{1.0f / target.texture.width, 1.0f / target.texture.height};
        float fr = taaFresh_ ? 1.0f : 0.0f, gun = gunDrawn_ ? 1.0f : 0.0f;
        Texture2D depth{sceneCopy.depth.id, sceneCopy.depth.width, sceneCopy.depth.height, 1, 19};
        Texture2D nearD{target.depth.id, target.depth.width, target.depth.height, 1, 19};
        static int L[9] = {-2};
        if (L[0] == -2) {
            const char* n[9] = {"histTex", "depthTex", "nearTex", "invVP", "prevVP", "texel", "fresh", "gunOn", "shutter"};
            for (int i = 0; i < 9; ++i) L[i] = GetShaderLocation(i == 8 ? blurSh : taaSh, n[i]);
        }
        int next = 1 - taaIdx_;
        BeginTextureMode(taaHist[next]);
        BeginShaderMode(taaSh);
        SetShaderValueTexture(taaSh, L[0], taaHist[taaIdx_].texture);
        SetShaderValueTexture(taaSh, L[1], depth);
        SetShaderValueTexture(taaSh, L[2], nearD);
        SetShaderValueMatrix(taaSh, L[3], inv);
        SetShaderValueMatrix(taaSh, L[4], taaPrevVP_);
        SetShaderValue(taaSh, L[5], &tx, SHADER_UNIFORM_VEC2);
        SetShaderValue(taaSh, L[6], &fr, SHADER_UNIFORM_FLOAT);
        SetShaderValue(taaSh, L[7], &gun, SHADER_UNIFORM_FLOAT);
        pass(target.texture, taaHist[next]);
        EndShaderMode();
        EndTextureMode();
        taaIdx_ = next;
        scene = taaHist[next].texture;
        bool still = true;  // the view didn't move: no blur pass at all
        for (int i = 0; i < 16 && still; ++i) still = std::fabs(MatrixToFloat(taaCurVP_)[i] - MatrixToFloat(taaPrevVP_)[i]) < 1e-5f;
        if (motionBlur && !taaFresh_ && !still) {
            static int B[7] = {-2};
            if (B[0] == -2) {
                const char* n[7] = {"depthTex", "nearTex", "invVP", "prevVP", "texel", "gunOn", "shutter"};
                for (int i = 0; i < 7; ++i) B[i] = GetShaderLocation(blurSh, n[i]);
            }
            // half a frame's movement, so it stays a hint of speed (shorter at high frame rates)
            float sh = 0.5f;
            BeginTextureMode(taaOut);
            BeginShaderMode(blurSh);
            SetShaderValueTexture(blurSh, B[0], depth);
            SetShaderValueTexture(blurSh, B[1], nearD);
            SetShaderValueMatrix(blurSh, B[2], inv);
            SetShaderValueMatrix(blurSh, B[3], taaPrevVP_);
            SetShaderValue(blurSh, B[4], &tx, SHADER_UNIFORM_VEC2);
            SetShaderValue(blurSh, B[5], &gun, SHADER_UNIFORM_FLOAT);
            SetShaderValue(blurSh, B[6], &sh, SHADER_UNIFORM_FLOAT);
            pass(scene, taaOut);
            EndShaderMode();
            EndTextureMode();
            scene = taaOut.texture;
        }
        taaFresh_ = false;
    } else {
        taaFresh_ = true;  // the next scene with TAA starts afresh
    }
    taaFrame_ = false;
    // Bloom: bright parts are blurred down a chain of smaller images, then added back up.
    if (postFx && bloomLevels > 0) {
        Texture2D src = scene;
        for (int i = 0; i < bloomLevels; ++i) {
            BeginTextureMode(bloom[i]);
            BeginShaderMode(down);
            Vector2 tx{1.0f / src.width, 1.0f / src.height};
            float pre = i == 0 ? 1.0f : 0.0f;
            SetShaderValue(down, downTexel, &tx, SHADER_UNIFORM_VEC2);
            SetShaderValue(down, downPrefilter, &pre, SHADER_UNIFORM_FLOAT);
            pass(src, bloom[i]);
            EndShaderMode();
            EndTextureMode();
            src = bloom[i].texture;
        }
        for (int i = bloomLevels - 1; i > 0; --i) {
            BeginTextureMode(bloom[i - 1]);
            BeginBlendMode(BLEND_ADDITIVE);
            BeginShaderMode(up);
            Vector2 tx{1.0f / bloom[i].texture.width, 1.0f / bloom[i].texture.height};
            float st = 1.0f;
            SetShaderValue(up, upTexel, &tx, SHADER_UNIFORM_VEC2);
            SetShaderValue(up, upStrength, &st, SHADER_UNIFORM_FLOAT);
            pass(bloom[i].texture, bloom[i - 1]);
            EndShaderMode();
            EndBlendMode();
            EndTextureMode();
        }
    }
    // Auto exposure: measure this frame, then ease toward it.
    bool meter = autoExp_ > 0.5f && lumRT.id && adaptRT[0].id && adaptRT[1].id;
    if (meter) {
        BeginTextureMode(lumRT);
        BeginShaderMode(lumSh);
        Vector2 tx{1.0f / 64, 1.0f / 32};
        SetShaderValue(lumSh, lumTexel, &tx, SHADER_UNIFORM_VEC2);
        pass(scene, lumRT);
        EndShaderMode();
        EndTextureMode();
        int mips = 1;
        rlGenTextureMipmaps(lumRT.texture.id, 64, 32, lumRT.texture.format, &mips);
        int next = 1 - adaptIdx_;
        BeginTextureMode(adaptRT[next]);
        BeginShaderMode(adaptSh);
        static const float speed = tune("ADAPT", 1.3f);
        float rate = 1 - std::exp(-std::min(GetFrameTime(), 0.1f) * speed), fr = adaptFresh_ ? 1.0f : 0.0f;
        SetShaderValue(adaptSh, adRate, &rate, SHADER_UNIFORM_FLOAT);
        SetShaderValue(adaptSh, adFresh, &fr, SHADER_UNIFORM_FLOAT);
        SetShaderValueTexture(adaptSh, adLum, lumRT.texture);
        SetShaderValueTexture(adaptSh, adPrev, adaptRT[adaptIdx_].texture);
        DrawRectangle(0, 0, 1, 1, WHITE);
        EndShaderMode();
        EndTextureMode();
        adaptIdx_ = next;
        adaptFresh_ = false;
    }
    Rectangle src{0, 0, float(target.texture.width), -float(target.texture.height)};
    Rectangle dst{0, 0, float(GetScreenWidth()), float(GetScreenHeight())};
    // Behind a menu: the finished picture goes to a texture first, to be blurred.
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    bool blurMenu = menuBlur > 0.01f && sw >= 64 && sh >= 64;
    if (blurMenu && (menuRT_[0].texture.width != sw || menuRT_[0].texture.height != sh || !menuRT_[0].id)) {
        for (auto& r : menuRT_) if (r.id) UnloadRenderTexture(r);
        for (int i = 0; i < 4; ++i) {
            menuRT_[i] = LoadRenderTexture(std::max(1, sw >> i), std::max(1, sh >> i));
            SetTextureFilter(menuRT_[i].texture, TEXTURE_FILTER_BILINEAR);
        }
    }
    // (before the post shader's textures are bound: starting a texture pass unbinds them)
    if (blurMenu) {
        BeginTextureMode(menuRT_[0]);
        ClearBackground(BLACK);
    }
    BeginShaderMode(post);
    {
        static const float ref = tune("EXPREF", -1.6f), pw = tune("EXPPOW", 0.85f);
        float on = meter ? 1.0f : 0.0f;
        SetShaderValue(post, postAutoOn, &on, SHADER_UNIFORM_FLOAT);
        SetShaderValue(post, postExpRef, &ref, SHADER_UNIFORM_FLOAT);
        SetShaderValue(post, postExpPow, &pw, SHADER_UNIFORM_FLOAT);
        static int maxLoc = GetShaderLocation(post, "expMax");
        float mx = 3.5f + (1.3f - 3.5f) * night_;
        SetShaderValue(post, maxLoc, &mx, SHADER_UNIFORM_FLOAT);
        SetShaderValueTexture(post, postAdapt, adaptRT[adaptIdx_].id ? adaptRT[adaptIdx_].texture : white);
    }
    float bs = (postFx && bloomLevels > 0) ? 0.075f : 0.0f, t = float(GetTime());
    SetShaderValueTexture(post, postBloom, bloomLevels > 0 ? bloom[0].texture : white);
    SetShaderValue(post, postBloomStrength, &bs, SHADER_UNIFORM_FLOAT);
    SetShaderValue(post, postExposure, &exposure, SHADER_UNIFORM_FLOAT);
    SetShaderValue(post, postTime, &t, SHADER_UNIFORM_FLOAT);
    bool fx = fancy && sceneCopy.id && sceneCopy.depth.id;
    SetShaderValueTexture(post, postDepth, fx ? Texture2D{sceneCopy.depth.id, sceneCopy.depth.width, sceneCopy.depth.height, 1, 19} : white);
    float sOn = fx ? sunOn_ : 0.0f, aOn = fx ? aoOn_ : 0.0f, asp = float(GetScreenWidth()) / float(std::max(1, GetScreenHeight()));
    SetShaderValue(post, postSunOn, &sOn, SHADER_UNIFORM_FLOAT);
    SetShaderValue(post, postAO, &aOn, SHADER_UNIFORM_FLOAT);
    Vector2 sunGL{sunUV_.x, 1 - sunUV_.y};  // OpenGL textures count rows from the bottom
    SetShaderValue(post, postSunUV, &sunGL, SHADER_UNIFORM_VEC2);
    SetShaderValue(post, postRayColor, &rayColor_, SHADER_UNIFORM_VEC3);
    SetShaderValue(post, postNearFar, &nearFar_, SHADER_UNIFORM_VEC2);
    SetShaderValue(post, postTanHalf, &tanHalf_, SHADER_UNIFORM_VEC2);
    SetShaderValue(post, postAspect, &asp, SHADER_UNIFORM_FLOAT);
    float cn = fx ? cine_ : 0.0f, vv = fancy && vivid ? 1.0f : 0.0f;
    SetShaderValue(post, postCine, &cn, SHADER_UNIFORM_FLOAT);
    SetShaderValue(post, postVivid, &vv, SHADER_UNIFORM_FLOAT);
    SetShaderValue(post, postDust, &dust_, SHADER_UNIFORM_FLOAT);
    SetShaderValueMatrix(post, postCamRot, camRot_);
    DrawTexturePro(scene, src, dst, {0, 0}, 0, WHITE);
    sunOn_ = aoOn_ = cine_ = 0;  // a scene that does not call setPostView gets none of these
    skyLutReady_ = false;          // nor the physically based sky without updateSky
    if (!meter) adaptFresh_ = true;  // and the next world scene starts measured afresh
    autoExp_ = 0;
    EndShaderMode();
    if (blurMenu) {
        EndTextureMode();
        for (int i = 1; i < 4; ++i) {  // halve three times, softening each time
            BeginTextureMode(menuRT_[i]);
            BeginShaderMode(down);
            Vector2 tx{1.0f / menuRT_[i - 1].texture.width, 1.0f / menuRT_[i - 1].texture.height};
            float pre = 0;
            SetShaderValue(down, downTexel, &tx, SHADER_UNIFORM_VEC2);
            SetShaderValue(down, downPrefilter, &pre, SHADER_UNIFORM_FLOAT);
            pass(menuRT_[i - 1].texture, menuRT_[i]);
            EndShaderMode();
            EndTextureMode();
        }
        float k = std::clamp(menuBlur, 0.0f, 1.0f);
        Texture2D b = menuRT_[3].texture, s0 = menuRT_[0].texture;
        DrawTexturePro(b, {0, 0, float(b.width), -float(b.height)}, dst, {0, 0}, 0, WHITE);
        DrawTexturePro(s0, {0, 0, float(s0.width), -float(s0.height)}, dst, {0, 0}, 0, Fade(WHITE, 1 - k));
        DrawRectangle(0, 0, sw, sh, {6, 5, 10, (unsigned char)(90 * k)});  // a little darker, for the menu to read
    }
}

void Gfx::applyLight(const SceneLight& L, Vector3 viewPos) {
    set3(lit, litSun, Vector3Normalize(L.sunDir));
    set3(lit, litSunColor, L.sunColor);
    set3(lit, litAmbient, L.ambient);
    set3(lit, litFogColor, L.fogColor);
    set1(lit, litFogDensity, L.fogDensity);
    set3(lit, litViewPos, viewPos);
    set3(lit, litSkyTop, L.skyTop);
    set3(lit, litSkyHorizon, L.skyHorizon);
    set1(lit, litSpace, L.space ? 1.0f : 0.0f);
    {
        bool on = skyLutReady_ && L.atmo.on && !L.space;
        Vector3 toSun = Vector3Normalize(Vector3Negate(Vector3Length(L.skySun) > 0 ? L.skySun : L.sunDir));
        for (int k = 0; k < 2; ++k) {
            Shader sh = k ? sky : lit;
            set1(sh, skyLocs_[k][0], on ? 1.0f : 0.0f);
            set3(sh, skyLocs_[k][1], toSun);
            set1(sh, skyLocs_[k][2], L.legacySky);
        }
        set1(lit, litSkyNight, L.night);
        night_ = L.space ? 0.0f : L.night;
        if (cloudLocs_[0] == -2) {
            cloudLocs_[0] = GetShaderLocation(lit, "cloudK"); cloudLocs_[1] = GetShaderLocation(lit, "cloudT");
            cloudLocs_[2] = GetShaderLocation(sky, "cloudK"); cloudLocs_[3] = GetShaderLocation(sky, "cloudT");
        }
        float ck = L.space ? 0.0f : L.cloud;
        set1(lit, cloudLocs_[0], fancy ? ck : 0.0f); set1(lit, cloudLocs_[1], L.cloudT);
        set1(sky, cloudLocs_[2], ck); set1(sky, cloudLocs_[3], L.cloudT);
        set3(sky, skySunCol, L.sunColor);
    }
    contactOK_ = !L.space;
    set3(lit, matLocs_[3], L.gravelCol);
    set3(lit, matLocs_[4], L.bedrockCol);
    set3(lit, matLocs_[5], L.dustCol);
    set3(lit, matLocs_[6], L.frostCol);
    SetShaderValue(lit, matLocs_[7], &L.layers, SHADER_UNIFORM_VEC4);
    set1(lit, matLocs_[8], L.frostAbove);
    set1(lit, matLocs_[2], fancy ? 1.0f : 0.0f);
    set3(planet, plSunDir, Vector3Normalize(L.sunDir));
    set3(planet, plViewPos, viewPos);
    set3(post, postSunDirW, Vector3Normalize(Vector3Negate(Vector3Length(L.skySun) > 0 ? L.skySun : L.sunDir)));
    set3(post, postSunColW, Vector3{std::pow(L.sunColor.x, 2.2f), std::pow(L.sunColor.y, 2.2f), std::pow(L.sunColor.z, 2.2f)});
    set3(post, postFogColW, Vector3{std::pow(L.fogColor.x, 2.2f), std::pow(L.fogColor.y, 2.2f), std::pow(L.fogColor.z, 2.2f)});
    set3(reflect, rfViewPos, viewPos);
    set3(reflect, rfSkyTop, L.skyTop);
    set3(reflect, rfSkyHorizon, L.skyHorizon);
    set3(reflect, rfSun, Vector3Normalize(Vector3Length(L.skySun) > 0 ? L.skySun : L.sunDir));
    set3(reflect, rfSunColor, L.sunColor);
    set3(reflect, rfFogColor, L.fogColor);
    set1(reflect, rfFogDensity, L.fogDensity);
}

void Gfx::setSurface(float emissive, float specular, float bumpAmt, float ao) {
    // Uniforms only change when they need to: models make many small draws.
    if (emissive != cur_[0]) { set1(lit, litEmissive, emissive); cur_[0] = emissive; }
    if (specular != cur_[1]) { set1(lit, litSpecular, specular); cur_[1] = specular; }
    if (bumpAmt != cur_[2]) { set1(lit, litBump, bumpAmt); cur_[2] = bumpAmt; }
    if (ao != cur_[3]) { set1(lit, litContactAO, ao); cur_[3] = ao; }
}

void Gfx::draw(const Mesh& m, Matrix t, Color c, float emissive, float specular) {
    if (shadowPass) {
        if (c.a < 250 || emissive >= 0.9f) return;  // glows and see-through things cast no shadow
        DrawMesh(m, depthMat, t);
        return;
    }
    setSurface(emissive, specular, 0, contactOK_ ? 1.0f : 0.0f);
    setMaterialMode(0, 0, 0);
    mat.maps[MATERIAL_MAP_DIFFUSE].texture = white;
    mat.maps[MATERIAL_MAP_DIFFUSE].color = c;
    DrawMesh(m, mat, t);
}

void Gfx::setMaterialMode(float surfOn, float terrain, float grime) {
    if (matLocs_.size() < 13) return;
    if (surfOn != curMat_[0]) { set1(lit, matLocs_[0], surfOn); curMat_[0] = surfOn; }
    if (terrain != curMat_[1]) { set1(lit, matLocs_[1], terrain); curMat_[1] = terrain; }
    if (grime != curMat_[2]) { set1(lit, matLocs_[9], grime); curMat_[2] = grime; }
}

void Gfx::setFabric(bool on) {
    static int loc = -2;
    if (loc == -2) loc = GetShaderLocation(lit, "fabric");
    if (loc >= 0 && !shadowPass) set1(lit, loc, on ? 1.0f : 0.0f);
}

void Gfx::setPointLights(const Vector4* pos, const Vector4* col, int n) {
    static int locP = -2, locC, locN;
    if (locP == -2) locP = GetShaderLocation(lit, "ptPos"), locC = GetShaderLocation(lit, "ptCol"), locN = GetShaderLocation(lit, "ptN");
    n = fancy ? std::clamp(n, 0, 32) : 0;
    if (n > 0) {
        SetShaderValueV(lit, locP, pos, SHADER_UNIFORM_VEC4, n);
        SetShaderValueV(lit, locC, col, SHADER_UNIFORM_VEC4, n);
    }
    set1(lit, locN, float(n));
}

void Gfx::setScorches(const Vector4* at, const float* strength, int n) {
    if (matLocs_.size() < 13) return;
    n = std::clamp(n, 0, 16);
    if (n > 0) {
        SetShaderValueV(lit, matLocs_[10], at, SHADER_UNIFORM_VEC4, n);
        SetShaderValueV(lit, matLocs_[11], strength, SHADER_UNIFORM_FLOAT, n);
    }
    set1(lit, matLocs_[12], float(n));
}

void Gfx::drawGround(const Mesh& m, Texture2D tex) {
    if (shadowPass) return;
    groundNext_ = true;
    drawTextured(m, MatrixIdentity(), tex);
    groundNext_ = false;
}

void Gfx::setGround(Texture2D heights, int size) {
    float r[4] = {0.5f, 0.5f, size > 0 ? 1.0f / float(size + 1) : 0.0f, 1.0f};
    mat.maps[MATERIAL_MAP_NORMAL].texture = heights.id ? heights : white;
    SetShaderValue(lit, litGroundRect, r, SHADER_UNIFORM_VEC4);
}

void Gfx::drawTextured(const Mesh& m, Matrix t, Texture2D tex, Color c, float emissive) {
    if (shadowPass) {
        if (c.a < 250 || tex.id == glass.id) return;
        DrawMesh(m, depthMat, t);
        return;
    }
    // bump height in world units, by material
    float b = (tex.id == sand.id || (alien.id && tex.id == alien.id)) ? 0.025f : tex.id == ice.id ? 0.02f : tex.id == cliff.id ? 0.09f : tex.id == rock.id ? 0.07f : tex.id == metal.id ? 0.01f
              : tex.id == glass.id ? 0.0f : 0.04f;
    float spec = tex.id == metal.id ? 0.4f : tex.id == ice.id ? 0.45f : tex.id == glass.id ? 0.85f : 0.08f;
    float ao = (contactOK_ && tex.id != sand.id && tex.id != ice.id && !(alien.id && tex.id == alien.id)) ? 1.0f : 0.0f;
    setSurface(emissive, spec, b, ao);
    Texture2D sf = surfFor(tex);
    setMaterialMode(sf.id ? 1.0f : 0.0f, groundNext_ && sf.id ? 1.0f : 0.0f, tex.id == metal.id && contactOK_ ? 1.0f : 0.0f);
    mat.maps[MATERIAL_MAP_EMISSION].texture = sf.id ? sf : white;
    mat.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    mat.maps[MATERIAL_MAP_DIFFUSE].color = c;
    DrawMesh(m, mat, t);
}

void Gfx::renderSkyLut(const SceneLight& L) {
    if (!skyLutRT.id || lutLocs_.size() < 13) return;
    const Atmosphere& A = L.atmo;
    Vector3 toSun = Vector3Normalize(Vector3Negate(Vector3Length(L.skySun) > 0 ? L.skySun : L.sunDir));
    // the sky texture works in the sun's own frame: the sun straight along +x, tilted up
    float el = std::asin(std::clamp(toSun.y, -1.0f, 1.0f));
    Vector3 sunF{std::cos(el), std::sin(el), 0};
    auto s3 = [&](int i, Vector3 v) { SetShaderValue(skyLut, lutLocs_[size_t(i)], &v, SHADER_UNIFORM_VEC3); };
    auto s1 = [&](int i, float v) { SetShaderValue(skyLut, lutLocs_[size_t(i)], &v, SHADER_UNIFORM_FLOAT); };
    s3(0, sunF); s3(1, A.rayleigh); s1(2, A.rayleighH); s3(3, A.mieScatter); s3(4, A.mieAbsorb); s1(5, A.mieH); s3(6, A.mieG);
    s1(7, A.planetR); s1(8, A.planetR + A.top); s1(9, A.multi); s1(10, A.intensity); s3(11, A.ground);
    Vector2 sz{256, 128};
    SetShaderValue(skyLut, lutLocs_[12], &sz, SHADER_UNIFORM_VEC2);
    rlDrawRenderBatchActive();
    BeginTextureMode(skyLutRT);
    BeginShaderMode(skyLut);
    DrawRectangle(0, 0, 256, 128, WHITE);
    EndShaderMode();
    EndTextureMode();
    int mips = 1;
    rlGenTextureMipmaps(skyLutRT.texture.id, 256, 128, skyLutRT.texture.format, &mips);
    skyLutReady_ = true;
}

void Gfx::drawSky(Vector3 cam, const SceneLight& L) {
    set3(sky, skyViewPos, cam);
    set3(sky, skyTop, L.skyTop);
    set3(sky, skyHorizon, L.skyHorizon);
    set3(sky, skySunDir, Vector3Normalize(Vector3Length(L.skySun) > 0 ? L.skySun : L.sunDir));
    set1(sky, skyNight, L.night);
    set1(sky, skySpace, L.space ? 1.0f : 0.0f);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    float r = L.space ? 5000.0f : 400.0f;
    DrawMesh(sphere, skyMat, MatrixMultiply(MatrixScale(r, r, r), MatrixTranslate(cam.x, cam.y, cam.z)));
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

