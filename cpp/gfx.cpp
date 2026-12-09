#include "gfx.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include "rlgl.h"
#include "rng.hpp"

Gfx gfx;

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
uniform float bump; uniform float contactAO;
uniform sampler2D groundMap; uniform vec4 groundRect;
out vec4 finalColor;
const float PI = 3.14159265;
const float SUN = 2.5, AMB = 1.9;
vec3 lin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
const vec2 poisson[16] = vec2[](
    vec2(-0.94201624, -0.39906216), vec2(0.94558609, -0.76890725), vec2(-0.09418410, -0.92938870), vec2(0.34495938, 0.29387760),
    vec2(-0.91588581, 0.45771432), vec2(-0.81544232, -0.87912464), vec2(-0.38277543, 0.27676845), vec2(0.97484398, 0.75648379),
    vec2(0.44323325, -0.97511554), vec2(0.53742981, -0.47373420), vec2(-0.26496911, -0.41893023), vec2(0.79197514, 0.19090188),
    vec2(-0.24188840, 0.99706507), vec2(-0.81409955, 0.91437590), vec2(0.19984126, 0.78641367), vec2(0.14383161, -0.14100790));

float sunShadow(vec3 p, vec3 n, float ndl) {
    if (shadowOn < 0.5) return 1.0;
    vec3 wp = p + n * (0.012 + 0.045 * (1.0 - ndl));   // normal offset: no acne
    vec4 lp = lightVP * vec4(wp, 1.0);
    vec3 c = lp.xyz / lp.w * 0.5 + 0.5;
    vec2 e = min(c.xy, 1.0 - c.xy);
    float edge = smoothstep(0.0, 0.08, min(e.x, e.y));
    if (edge <= 0.0 || c.z >= 1.0) return 1.0;
    float a = hash12(gl_FragCoord.xy) * 6.2831853;
    mat2 R = mat2(cos(a), sin(a), -sin(a), cos(a));
    float sum = 0.0;
    for (int i = 0; i < 16; ++i) {
        float d = texture(shadowMap, c.xy + R * poisson[i] * (2.2 * shadowTexel)).r;
        sum += (c.z - 0.00012 > d) ? 0.0 : 1.0;
    }
    return mix(1.0, sum / 16.0, edge);
}

vec3 envColor(vec3 r, vec3 L) {
    if (space > 0.5) return vec3(0.004, 0.005, 0.012) + lin(sunColor) * pow(max(dot(r, L), 0.0), 600.0) * 40.0;
    float t = clamp(r.y * 2.2, 0.0, 1.0);
    vec3 sky = mix(lin(skyHorizon), lin(skyTop), pow(t, 0.7));
    sky += lin(sunColor) * pow(max(dot(r, L), 0.0), 300.0) * 25.0;   // the sun in glossy things
    vec3 ground = lin(skyHorizon) * vec3(0.5, 0.33, 0.24);
    return mix(ground, sky, smoothstep(-0.12, 0.04, r.y));
}

void main() {
    vec4 tex = texture(texture0, fragUV);
    vec4 base = tex * colDiffuse * fragColor;
    vec3 albedo = lin(base.rgb);
    vec3 n = normalize(fragNormal);
    if (!gl_FrontFacing) n = -n;
    if (bump > 0.0) {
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
    float sh = sunShadow(fragPos, n, ndl);
    vec3 sun = lin(sunColor) * SUN * sh;
    vec3 col = (kd * albedo + spec * PI) * ndl * sun;

    // ambient: sky above, red dust bounce below, darker in creases and near the ground
    float hemi = 0.5 + 0.5 * n.y;
    vec3 skyAmb = lin(ambient) * AMB;
    vec3 bounce = skyAmb * vec3(0.95, 0.62, 0.46) * 0.5 + lin(sunColor) * max(L.y, 0.0) * vec3(0.32, 0.17, 0.1) * (1.0 - space);
    vec3 amb = mix(bounce, skyAmb, hemi);
    float ao = 0.78 + 0.22 * hemi;
    if (contactAO > 0.5) {  // darker where things meet the ground, which follows the terrain
        float gh = groundRect.z > 0.0 ? texture(groundMap, (fragPos.xz + groundRect.xy) * groundRect.z).r * groundRect.w : 0.0;
        ao *= mix(0.5, 1.0, smoothstep(0.0, 0.6, fragPos.y - gh));
    }
    vec3 Fa = F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - ndv, 5.0);
    vec3 R = normalize(mix(reflect(-V, n), n, rough * rough));
    float horizon = clamp(1.0 + dot(reflect(-V, n), n), 0.0, 1.0);
    vec3 env = envColor(R, L) * mix(0.35, 1.0, sh);
    col += (1.0 - Fa) * (1.0 - metal) * albedo * amb * ao;
    col += Fa * env * ao * horizon * horizon * mix(0.3, 1.0, gloss);
    // dusty rim light around silhouettes
    col += pow(1.0 - ndv, 4.0) * skyAmb * 0.35 * (0.4 + 0.6 * hemi) * (1.0 - space) * (1.0 - metal);

    col = mix(col, albedo * (1.0 + 3.5 * emissive), emissive);
    // height fog, glowing toward the sun
    float dist = length(viewPos - fragPos);
    float hAvg = max(0.5 * (fragPos.y + viewPos.y), 0.0);
    float f = 1.0 - exp(-dist * fogDensity * exp(-hAvg * 0.035));
    vec3 fogC = lin(fogColor) * 1.15 + lin(sunColor) * pow(max(dot(-V, L), 0.0), 8.0) * 0.6;
    col = mix(col, fogC, clamp(f, 0.0, 1.0) * (1.0 - emissive * 0.7));
    finalColor = vec4(col, base.a);
})";

const char* kSkyFS = R"(#version 330
in vec3 fragPos; in vec2 fragUV; in vec3 fragNormal; in vec4 fragColor;
uniform sampler2D texture0;
uniform vec3 viewPos; uniform vec3 skyTop; uniform vec3 skyHorizon; uniform vec3 sunDirSky;
uniform float night; uniform float space;
out vec4 finalColor;
const float PI = 3.14159265;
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
        col = lin(nebula(d) * 0.7) + lin(stars(d)) * 2.0;
        col += vec3(1.0, 0.9, 0.75) * (pow(sd, 900.0) * 60.0 + pow(sd, 40.0) * 0.12);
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

// 13-tap downsample; the first pass keeps only the bright parts (soft knee) and tames fireflies.
const char* kDownFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform vec2 texel; uniform float prefilter;
out vec4 finalColor;
vec3 s(float x, float y) { return texture(texture0, uv + vec2(x, y) * texel).rgb; }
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

// 3x3 tent upsample, added onto the next larger level.
const char* kUpFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform vec2 texel; uniform float strength;
out vec4 finalColor;
vec3 s(float x, float y) { return texture(texture0, uv + vec2(x, y) * texel).rgb; }
void main() {
    vec3 c = s(0, 0) * 4.0 + (s(-1, 0) + s(1, 0) + s(0, -1) + s(0, 1)) * 2.0 + s(-1, -1) + s(1, -1) + s(-1, 1) + s(1, 1);
    finalColor = vec4(c / 16.0 * strength, 1.0);
})";

// Final picture: bloom, exposure, ACES filmic curve, gentle grade, vignette, dither.
const char* kPostFS = R"(#version 330
in vec2 uv; uniform sampler2D texture0; uniform sampler2D bloomTex;
uniform float bloomStrength; uniform float exposure; uniform float time;
out vec4 finalColor;
float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    vec3 c = texture(texture0, uv).rgb;
    c += texture(bloomTex, uv).rgb * bloomStrength;
    c = aces(c * exposure);
    c = pow(c, vec3(1.0 / 2.2));
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = mix(vec3(l), c, 1.08);                                    // a touch more colour
    c = mix(c, c * c * (3.0 - 2.0 * c), 0.12);                     // and contrast
    c += vec3(0.012, 0.004, -0.01) * (1.0 - l);                    // warm shadows
    vec2 d = uv - 0.5;
    c *= 1.0 - 0.42 * dot(d, d);                                   // vignette
    c += (hash12(gl_FragCoord.xy + fract(time) * 517.0) - 0.5) / 255.0;  // dither: no banding
    finalColor = vec4(c, 1.0);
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

// ---------------------------------------------------------------------------
// Procedural textures
// ---------------------------------------------------------------------------
// Tileable fBm (wraps every `period` units).
float tileNoise(float x, float y, int period, int oct) {
    float v = 0, a = 0.5f;
    int p = period;
    for (int i = 0; i < oct; ++i) {
        int ix = int(std::floor(x)), iy = int(std::floor(y));
        float fx = x - ix, fy = y - iy;
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        auto h = [&](int X, int Y) { return hash2(((X % p) + p) % p + i * 1000, ((Y % p) + p) % p); };
        float n = (h(ix, iy) * (1 - fx) + h(ix + 1, iy) * fx) * (1 - fy) + (h(ix, iy + 1) * (1 - fx) + h(ix + 1, iy + 1) * fx) * fy;
        v += a * n;
        x *= 2; y *= 2; p *= 2; a *= 0.5f;
    }
    return v;
}

Image makeImage(int w, int h, Color (*fn)(float u, float v)) {
    Image img = GenImageColor(w, h, BLACK);
    Color* px = (Color*)img.data;
    // Big textures: share the rows out between all the CPU cores.
    int n = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    std::vector<std::thread> pool;
    for (int t = 0; t < n; ++t)
        pool.emplace_back([=] {
            for (int y = t; y < h; y += n)
                for (int x = 0; x < w; ++x) px[y * w + x] = fn((x + 0.5f) / w, (y + 0.5f) / h);
        });
    for (auto& th : pool) th.join();
    return img;
}

Color sandFn(float u, float v) {
    float n = tileNoise(u * 8, v * 8, 8, 5), d = tileNoise(u * 32, v * 32, 32, 3);
    float ripple = 0.5f + 0.5f * std::sin((u + tileNoise(u * 4, v * 4, 4, 2) * 0.3f) * 2 * PI * 14);
    float k = 0.72f + n * 0.4f + d * 0.12f + ripple * 0.05f;
    if (tileNoise(u * 64, v * 64, 64, 1) > 0.86f) k *= 0.72f;  // pebbles
    return rgba(int(std::min(255.f, 172 * k)), int(std::min(255.f, 92 * k)), int(std::min(255.f, 56 * k)));
}
// Polar ice: bright frost, patches of wind-blown red dust and faint layering.
Color iceFn(float u, float v) {
    float n = tileNoise(u * 4, v * 4, 4, 5), d = tileNoise(u * 24, v * 24, 24, 3), f = tileNoise(u * 64, v * 64, 64, 2);
    float layers = 0.5f + 0.5f * std::sin((v + tileNoise(u * 3, v * 3, 3, 3) * 0.4f) * 2 * PI * 6);
    float dust = std::clamp((n - 0.52f) * 3.0f, 0.0f, 1.0f) * 0.55f + layers * 0.08f;
    float k = 0.9f + d * 0.08f + f * 0.05f;
    float r = 232 * k, g = 236 * k, b = 246 * k;
    r += (196 * k - r) * dust; g += (140 * k - g) * dust; b += (112 * k - b) * dust;
    return rgba(int(std::min(255.f, r)), int(std::min(255.f, g)), int(std::min(255.f, b)));
}
Color rockFn(float u, float v) {
    float n = tileNoise(u * 6, v * 6, 6, 6), c = tileNoise(u * 20, v * 20, 20, 2);
    float k = 0.55f + n * 0.6f;
    if (c > 0.78f) k *= 0.7f;
    return rgba(int(std::min(255.f, 150 * k)), int(std::min(255.f, 74 * k)), int(std::min(255.f, 48 * k)));
}
Color cliffFn(float u, float v) {
    float strata = 0.5f + 0.5f * std::sin(v * 2 * PI * 7 + tileNoise(u * 4, v * 4, 4, 3) * 4);
    float n = tileNoise(u * 10, v * 10, 10, 4);
    float k = (0.6f + n * 0.5f) * (0.82f + strata * 0.25f);
    return rgba(int(std::min(255.f, 165 * k)), int(std::min(255.f, 80 * k)), int(std::min(255.f, 50 * k)));
}
Color metalFn(float u, float v) {
    float k = 0.8f + tileNoise(u * 16, v * 16, 16, 2) * 0.15f;
    Color c = rgba(int(168 * k), int(170 * k), int(178 * k));
    float pu = std::fmod(u * 4, 1.0f), pv = std::fmod(v * 2, 1.0f);
    if (pu < 0.02f || pv < 0.02f) c = rgba(70, 72, 78);                                  // panel seams
    if (std::fabs(pu - 0.06f) < 0.012f && std::fabs(pv - 0.08f) < 0.025f) c = rgba(210, 212, 220);  // rivets
    if (v > 0.12f && v < 0.17f) c = rgba(214, 110, 38);                                  // orange stripe
    return c;
}
Color glassFn(float u, float v) {
    Color c = rgba(120, 200, 225, 150);
    if (std::fabs(u - v * 0.6f - 0.25f) < 0.03f) c = rgba(230, 250, 255, 200);
    if (u < 0.04f || u > 0.96f || v < 0.04f || v > 0.96f) c = rgba(130, 132, 140, 255);
    return c;
}
Color glowFn(float u, float v) {
    float d = std::hypot(u - 0.5f, v - 0.5f) * 2;
    float a = std::pow(std::max(0.0f, 1 - d), 2.2f);
    return rgba(255, 255, 255, int(a * 255));
}

}  // namespace

// ---------------------------------------------------------------------------
// Meshes
// ---------------------------------------------------------------------------
Mesh buildSphere(int rings, int slices, float (*bump)(Vector3 n, unsigned seed), unsigned seed) {
    Mesh m{};
    int vc = (rings + 1) * (slices + 1);
    m.vertexCount = vc;
    m.triangleCount = rings * slices * 2;
    m.vertices = (float*)MemAlloc(vc * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(vc * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(vc * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    std::vector<Vector3> pos(vc);
    for (int r = 0; r <= rings; ++r) {
        float v = float(r) / rings, theta = v * PI;
        for (int s = 0; s <= slices; ++s) {
            float u = float(s) / slices, phi = u * 2 * PI;
            Vector3 n{std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi)};
            float rad = bump ? bump(n, seed) : 1.0f;
            int i = r * (slices + 1) + s;
            pos[i] = Vector3Scale(n, rad);
            m.texcoords[i * 2] = 1 - u;
            m.texcoords[i * 2 + 1] = v;
        }
    }
    int t = 0;
    for (int r = 0; r < rings; ++r)
        for (int s = 0; s < slices; ++s) {
            unsigned short a = r * (slices + 1) + s, b = a + slices + 1;
            m.indices[t++] = a; m.indices[t++] = a + 1; m.indices[t++] = b;
            m.indices[t++] = b; m.indices[t++] = a + 1; m.indices[t++] = b + 1;
        }
    // normals from the (possibly bumpy) surface
    std::vector<Vector3> nrm(vc, Vector3{0, 0, 0});
    for (int i = 0; i < m.triangleCount; ++i) {
        int a = m.indices[i * 3], b = m.indices[i * 3 + 1], c = m.indices[i * 3 + 2];
        Vector3 fn = Vector3CrossProduct(Vector3Subtract(pos[b], pos[a]), Vector3Subtract(pos[c], pos[a]));
        nrm[a] = Vector3Add(nrm[a], fn); nrm[b] = Vector3Add(nrm[b], fn); nrm[c] = Vector3Add(nrm[c], fn);
    }
    for (int i = 0; i < vc; ++i) {
        Vector3 n = Vector3Normalize(nrm[i]);
        if (Vector3Length(nrm[i]) < 1e-6f) n = Vector3Normalize(pos[i]);
        if (Vector3DotProduct(n, pos[i]) < 0) n = Vector3Negate(n);
        m.vertices[i * 3] = pos[i].x; m.vertices[i * 3 + 1] = pos[i].y; m.vertices[i * 3 + 2] = pos[i].z;
        m.normals[i * 3] = n.x; m.normals[i * 3 + 1] = n.y; m.normals[i * 3 + 2] = n.z;
    }
    UploadMesh(&m, false);
    return m;
}

Mesh buildRing(float inner, float outer, int segments) {
    Mesh m{};
    m.vertexCount = (segments + 1) * 2;
    m.triangleCount = segments * 2;
    m.vertices = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    for (int s = 0; s <= segments; ++s) {
        float a = float(s) / segments * 2 * PI;
        for (int k = 0; k < 2; ++k) {
            int i = s * 2 + k;
            float r = k ? outer : inner;
            m.vertices[i * 3] = std::cos(a) * r; m.vertices[i * 3 + 1] = 0; m.vertices[i * 3 + 2] = std::sin(a) * r;
            m.normals[i * 3] = 0; m.normals[i * 3 + 1] = 1; m.normals[i * 3 + 2] = 0;
            m.texcoords[i * 2] = float(k); m.texcoords[i * 2 + 1] = 0.5f;
        }
    }
    int t = 0;
    for (int s = 0; s < segments; ++s) {
        unsigned short a = s * 2;
        m.indices[t++] = a; m.indices[t++] = a + 1; m.indices[t++] = a + 2;
        m.indices[t++] = a + 2; m.indices[t++] = a + 1; m.indices[t++] = a + 3;
    }
    UploadMesh(&m, false);
    return m;
}

Mesh buildRoundCube(float r, int n) {
    // Six subdivided faces; every point is pulled onto a rounded box.
    const Vector3 N[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    const Vector3 U[6] = {{0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    const Vector3 V[6] = {{0, 0, 1}, {0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}, {1, 0, 0}};
    int side = n + 1;
    Mesh m{};
    m.vertexCount = 6 * side * side;
    m.triangleCount = 6 * n * n * 2;
    m.vertices = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    float inner = 0.5f - r;
    int t = 0;
    for (int f = 0; f < 6; ++f)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i <= n; ++i) {
                // spread the grid so more rows sit on the rounded edges
                auto warp = [](float s) { float k = s * 2 - 1; return 0.5f * (std::sin(k * PI / 2)); };
                float su = warp(float(i) / n), sv = warp(float(j) / n);
                Vector3 p = Vector3Add(Vector3Add(Vector3Scale(N[f], 0.5f), Vector3Scale(U[f], su)), Vector3Scale(V[f], sv));
                Vector3 c{std::clamp(p.x, -inner, inner), std::clamp(p.y, -inner, inner), std::clamp(p.z, -inner, inner)};
                Vector3 d = Vector3Subtract(p, c);
                Vector3 nn = Vector3Length(d) > 1e-6f ? Vector3Normalize(d) : N[f];
                p = Vector3Add(c, Vector3Scale(nn, r));
                int k = f * side * side + j * side + i;
                m.vertices[k * 3] = p.x; m.vertices[k * 3 + 1] = p.y; m.vertices[k * 3 + 2] = p.z;
                m.normals[k * 3] = nn.x; m.normals[k * 3 + 1] = nn.y; m.normals[k * 3 + 2] = nn.z;
                m.texcoords[k * 2] = float(i) / n; m.texcoords[k * 2 + 1] = float(j) / n;
            }
    for (int f = 0; f < 6; ++f)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                unsigned short a = f * side * side + j * side + i, b = a + 1, c = a + side, d = c + 1;
                m.indices[t++] = a; m.indices[t++] = b; m.indices[t++] = d;
                m.indices[t++] = a; m.indices[t++] = d; m.indices[t++] = c;
            }
    UploadMesh(&m, false);
    return m;
}

Mesh buildLathe(const Vector2* pr, int count, int slices) {
    Mesh m{};
    int ring = slices + 1;
    m.vertexCount = count * ring;
    m.triangleCount = (count - 1) * slices * 2;
    m.vertices = (float*)MemAlloc(unsigned(m.vertexCount * 3 * sizeof(float)));
    m.normals = (float*)MemAlloc(unsigned(m.vertexCount * 3 * sizeof(float)));
    m.texcoords = (float*)MemAlloc(unsigned(m.vertexCount * 2 * sizeof(float)));
    m.indices = (unsigned short*)MemAlloc(unsigned(m.triangleCount * 3 * sizeof(unsigned short)));
    bool closed = Vector2Distance(pr[0], pr[count - 1]) < 1e-5f;
    for (int i = 0; i < count; ++i) {
        int ip = i > 0 ? i - 1 : (closed ? count - 2 : 0), in = i < count - 1 ? i + 1 : (closed ? 1 : count - 1);
        Vector2 t = Vector2Subtract(pr[in], pr[ip]);
        Vector2 nn = Vector2Normalize({t.y, -t.x});  // outward for a profile running bottom to top
        for (int s = 0; s <= slices; ++s) {
            float phi = float(s) / slices * 2 * PI, c = std::cos(phi), sn = std::sin(phi);
            int k = i * ring + s;
            m.vertices[k * 3] = pr[i].x * c; m.vertices[k * 3 + 1] = pr[i].y; m.vertices[k * 3 + 2] = pr[i].x * sn;
            m.normals[k * 3] = nn.x * c; m.normals[k * 3 + 1] = nn.y; m.normals[k * 3 + 2] = nn.x * sn;
            m.texcoords[k * 2] = float(s) / slices; m.texcoords[k * 2 + 1] = float(i) / (count - 1);
        }
    }
    int t = 0;
    for (int i = 0; i < count - 1; ++i)
        for (int s = 0; s < slices; ++s) {
            unsigned short a = (unsigned short)(i * ring + s), b = (unsigned short)(a + 1), c = (unsigned short)(a + ring),
                           d = (unsigned short)(c + 1);
            m.indices[t++] = a; m.indices[t++] = c; m.indices[t++] = b;
            m.indices[t++] = b; m.indices[t++] = c; m.indices[t++] = d;
        }
    UploadMesh(&m, false);
    return m;
}

Mesh buildTorus(float tube, int rings, int sides) {
    std::vector<Vector2> pr;
    float R = 0.5f - tube;
    for (int i = 0; i <= sides; ++i) {
        float a = -PI + float(i) / sides * 2 * PI;
        pr.push_back({R + tube * std::cos(a), tube * std::sin(a)});
    }
    pr.back() = pr.front();
    return buildLathe(pr.data(), int(pr.size()), rings);
}

namespace {
// Tapered capsule: radius 0.5 at the top, 0.4 at the bottom, gently bulged in between.
Mesh buildCapsule() {
    std::vector<Vector2> pr;
    const float rb = 0.4f, rt = 0.5f, cb = 0.2f, ct = 0.24f;
    for (int k = 0; k <= 10; ++k) {
        float a = -PI / 2 + float(k) / 10 * PI / 2;
        pr.push_back({rb * std::cos(a), -0.5f + cb + cb * std::sin(a)});
    }
    for (int k = 1; k < 10; ++k) {
        float f = float(k) / 10;
        pr.push_back({rb + (rt - rb) * f + 0.03f * std::sin(f * PI), -0.5f + cb + (1 - cb - ct) * f});
    }
    for (int k = 0; k <= 10; ++k) {
        float a = float(k) / 10 * PI / 2;
        pr.push_back({rt * std::cos(a), 0.5f - ct + ct * std::sin(a)});
    }
    pr.back().x = 0;
    return buildLathe(pr.data(), int(pr.size()), 48);
}
// Rocket bell: inside surface (facing in), lip, outside, then a cap on the throat.
Mesh buildBell() {
    std::vector<Vector2> pr;
    pr.push_back({0, 0.34f});
    for (int k = 0; k <= 12; ++k) {
        float f = float(k) / 12;
        pr.push_back({0.14f + 0.32f * std::pow(f, 1.5f), 0.32f - 0.82f * f});
    }
    for (int k = 0; k <= 12; ++k) {
        float f = 1 - float(k) / 12;
        pr.push_back({0.2f + 0.3f * std::pow(f, 1.5f), -0.5f + 0.82f * (1 - f) + (k == 0 ? 0.0f : 0.0f)});
    }
    pr.push_back({0.2f, 0.5f});
    pr.push_back({0.0f, 0.5f});
    return buildLathe(pr.data(), int(pr.size()), 40);
}

RenderTexture2D loadHdrTarget(int w, int h, bool withDepth) {
    RenderTexture2D t{};
    t.id = rlLoadFramebuffer();
    if (!t.id) return LoadRenderTexture(w, h);
    rlEnableFramebuffer(t.id);
    t.texture.id = rlLoadTexture(nullptr, w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
    t.texture.width = w; t.texture.height = h; t.texture.mipmaps = 1;
    t.texture.format = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    if (withDepth) {
        t.depth.id = rlLoadTextureDepth(w, h, true);
        t.depth.width = w; t.depth.height = h; t.depth.format = 19; t.depth.mipmaps = 1;
        rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_RENDERBUFFER, 0);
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
}  // namespace

Texture2D finishTexture(Image img, bool repeat) {
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    SetTextureFilter(t, TEXTURE_FILTER_ANISOTROPIC_16X);
    SetTextureWrap(t, repeat ? TEXTURE_WRAP_REPEAT : TEXTURE_WRAP_CLAMP);
    return t;
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------
static bool fileExists(const std::string& p) { return FileExists(p.c_str()); }

bool Gfx::init() {
    // Find the assets folder: next to the program, one level up, or the source tree.
    std::string app = GetApplicationDirectory();
    const char* env = std::getenv("MARTIAN_SEAS_ASSETS");
    std::vector<std::string> tries = {env ? env : "", app + "assets", app + "../assets", app + "../../assets", "assets", "../assets"};
#ifdef MARTIAN_SEAS_SOURCE_ASSETS
    tries.push_back(MARTIAN_SEAS_SOURCE_ASSETS);
#endif
    for (auto& t : tries)
        if (!t.empty() && fileExists(t + "/textures/mars.jpg")) { assets = t; break; }
    if (assets.empty()) {
        TraceLog(LOG_ERROR, "Martian Seas: cannot find the assets folder (set MARTIAN_SEAS_ASSETS)");
        return false;
    }

    lit = LoadShaderFromMemory(kLitVS, kLitFS);
    sky = LoadShaderFromMemory(kLitVS, kSkyFS);
    planet = LoadShaderFromMemory(kLitVS, kPlanetFS);
    depth = LoadShaderFromMemory(kDepthVS, kDepthFS);
    down = LoadShaderFromMemory(kQuadVS, kDownFS);
    up = LoadShaderFromMemory(kQuadVS, kUpFS);
    post = LoadShaderFromMemory(kQuadVS, kPostFS);
    litLocations(lit); litLocations(sky); litLocations(planet);
    lit.locs[SHADER_LOC_MAP_METALNESS] = GetShaderLocation(lit, "shadowMap");
    lit.locs[SHADER_LOC_MAP_NORMAL] = GetShaderLocation(lit, "groundMap");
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

    // Your textures
    mars = finishTexture(LoadImage(assetPath("textures/mars.jpg").c_str()), true);
    nebula = finishTexture(LoadImage(assetPath("textures/nebula.jpg").c_str()), false);
    // Generated textures
    sand = finishTexture(makeImage(2048, 2048, sandFn), true);
    rock = finishTexture(makeImage(1024, 1024, rockFn), true);
    ice = finishTexture(makeImage(1024, 1024, iceFn), true);
    cliff = finishTexture(makeImage(1024, 1024, cliffFn), true);
    metal = finishTexture(makeImage(1024, 1024, metalFn), true);
    glass = finishTexture(makeImage(512, 512, glassFn), true);
    glow = finishTexture(makeImage(256, 256, glowFn), false);
    white = finishTexture(GenImageColor(4, 4, WHITE), true);

    cube = buildRoundCube(0.12f, 14);
    cubeSoft = buildRoundCube(0.3f, 16);
    limb = buildRoundCube(0.48f, 18);
    sharpCube = GenMeshCube(1, 1, 1);
    cylinder = GenMeshCylinder(1, 1, 64);
    sphere = buildSphere(96, 192);
    sphereLow = buildSphere(32, 56);
    capsule = buildCapsule();
    torus = buildTorus(0.1f, 64, 18);
    bell = buildBell();

    mat = LoadMaterialDefault();
    mat.shader = lit;
    skyMat = LoadMaterialDefault();
    skyMat.shader = sky;
    skyMat.maps[MATERIAL_MAP_DIFFUSE].texture = nebula;
    planetMat = LoadMaterialDefault();
    planetMat.shader = planet;
    depthMat = LoadMaterialDefault();
    depthMat.shader = depth;
    mat.maps[MATERIAL_MAP_METALNESS].texture = white;
    mat.maps[MATERIAL_MAP_NORMAL].texture = white;
    setGround(Texture2D{}, 0);

    // Sun shadow map: a depth-only framebuffer.
    shadowRT.id = rlLoadFramebuffer();
    if (shadowRT.id) {
        shadowRT.texture.width = shadowRT.texture.height = shadowSize;
        shadowRT.depth.id = rlLoadTextureDepth(shadowSize, shadowSize, false);
        shadowRT.depth.width = shadowRT.depth.height = shadowSize;
        rlEnableFramebuffer(shadowRT.id);
        rlFramebufferAttach(shadowRT.id, shadowRT.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        bool ok = rlFramebufferComplete(shadowRT.id);
        rlDisableFramebuffer();
        if (!ok) {
            rlUnloadFramebuffer(shadowRT.id);
            shadowRT = RenderTexture2D{};
            shadows = false;
        }
    } else {
        shadows = false;
    }

    // Fonts are loaded big and drawn smaller, so text stays sharp at any size.
    font = LoadFontEx(assetPath("fonts/DejaVuSans.ttf").c_str(), 96, nullptr, 0);
    bold = LoadFontEx(assetPath("fonts/DejaVuSans-Bold.ttf").c_str(), 144, nullptr, 0);
    GenTextureMipmaps(&font.texture);
    GenTextureMipmaps(&bold.texture);
    SetTextureFilter(font.texture, TEXTURE_FILTER_TRILINEAR);
    SetTextureFilter(bold.texture, TEXTURE_FILTER_TRILINEAR);
    ensureTarget();
    return true;
}

void Gfx::unload() {
    UnloadRenderTexture(target);
    for (int i = 0; i < bloomLevels; ++i) UnloadRenderTexture(bloom[i]);
    if (shadowRT.id) rlUnloadFramebuffer(shadowRT.id);
    UnloadMesh(capsule); UnloadMesh(torus); UnloadMesh(bell);
    UnloadShader(depth); UnloadShader(down); UnloadShader(up); UnloadShader(post);
    for (Texture2D* t : {&mars, &nebula, &sand, &ice, &rock, &cliff, &metal, &glass, &glow, &white}) UnloadTexture(*t);
    UnloadMesh(cube); UnloadMesh(cubeSoft); UnloadMesh(limb); UnloadMesh(sharpCube); UnloadMesh(cylinder); UnloadMesh(sphere); UnloadMesh(sphereLow);
    UnloadShader(lit); UnloadShader(sky); UnloadShader(planet);
    UnloadFont(font); UnloadFont(bold);
}

// ---------------------------------------------------------------------------
// Supersampled frame
// ---------------------------------------------------------------------------
void Gfx::ensureTarget() {
    int sw = std::max(1, GetScreenWidth()), sh = std::max(1, GetScreenHeight());
    int w = std::max(1, int(sw * ssaa)), h = std::max(1, int(sh * ssaa));
    // Never above 4K-class sizes, so huge windows stay fast.
    float cap = std::min(1.0f, 4096.0f / std::max(w, h));
    w = int(w * cap); h = int(h * cap);
    if (w == targetW && h == targetH && target.id) return;
    if (target.id) UnloadRenderTexture(target);
    for (int i = 0; i < bloomLevels; ++i) UnloadRenderTexture(bloom[i]);
    target = loadHdrTarget(w, h, true);
    targetW = w; targetH = h;
    // Bloom chain: half the window, then halving again down to a few pixels.
    bloomLevels = 0;
    int bw = sw / 2, bh = sh / 2;
    while (bloomLevels < 7 && bw >= 8 && bh >= 8) {
        bloom[bloomLevels++] = loadHdrTarget(bw, bh, false);
        bw /= 2; bh /= 2;
    }
}

void Gfx::beginShadow(const SceneLight& L, Vector3 c, float radius) {
    if (!shadows || !shadowRT.id) return;
    Vector3 f = Vector3Normalize(L.sunDir);
    if (f.y > -0.12f) f = Vector3Normalize({f.x, -0.12f, f.z});  // keep sunrise shadows a sane length
    Vector3 up0 = std::fabs(f.y) > 0.99f ? Vector3{1, 0, 0} : Vector3{0, 1, 0};
    Vector3 r = Vector3Normalize(Vector3CrossProduct(f, up0)), u = Vector3CrossProduct(r, f);
    // Snap the centre to whole shadow texels so edges don't crawl as you move.
    float texel = 2 * radius / shadowSize;
    float cr = std::floor(Vector3DotProduct(c, r) / texel) * texel, cu = std::floor(Vector3DotProduct(c, u) / texel) * texel;
    c = Vector3Add(Vector3Add(Vector3Scale(r, cr), Vector3Scale(u, cu)), Vector3Scale(f, Vector3DotProduct(c, f)));
    Camera3D cam{};
    cam.position = Vector3Subtract(c, Vector3Scale(f, 150));
    cam.target = c;
    cam.up = u;
    cam.fovy = 2 * radius;
    cam.projection = CAMERA_ORTHOGRAPHIC;
    rlDrawRenderBatchActive();
    BeginTextureMode(shadowRT);
    rlClearScreenBuffers();
    rlSetClipPlanes(1, 300);
    BeginMode3D(cam);
    lightVP = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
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
    shadowReady = true;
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
    shadowReady = false;
    BeginTextureMode(target);
    ClearBackground(clear);
}

void Gfx::endScene() { EndTextureMode(); }

void Gfx::present() {
    rlDrawRenderBatchActive();
    auto pass = [](Texture2D src, RenderTexture2D& dst) {
        DrawTexturePro(src, {0, 0, float(src.width), -float(src.height)}, {0, 0, float(dst.texture.width), float(dst.texture.height)}, {0, 0}, 0,
                       WHITE);
    };
    // Bloom: bright parts are blurred down a chain of smaller images, then added back up.
    if (postFx && bloomLevels > 0) {
        Texture2D src = target.texture;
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
    Rectangle src{0, 0, float(target.texture.width), -float(target.texture.height)};
    Rectangle dst{0, 0, float(GetScreenWidth()), float(GetScreenHeight())};
    BeginShaderMode(post);
    float bs = (postFx && bloomLevels > 0) ? 0.075f : 0.0f, t = float(GetTime());
    SetShaderValueTexture(post, postBloom, bloomLevels > 0 ? bloom[0].texture : white);
    SetShaderValue(post, postBloomStrength, &bs, SHADER_UNIFORM_FLOAT);
    SetShaderValue(post, postExposure, &exposure, SHADER_UNIFORM_FLOAT);
    SetShaderValue(post, postTime, &t, SHADER_UNIFORM_FLOAT);
    DrawTexturePro(target.texture, src, dst, {0, 0}, 0, WHITE);
    EndShaderMode();
}

void Gfx::adaptQuality(float dt) {
    // If frames take too long for a few seconds, draw fewer pixels.
    if (dt > 1.0f / 40) slowTime += dt;
    else slowTime = std::max(0.0f, slowTime - dt * 0.5f);
    if (slowTime > 3 && ssaa > 1.0f) {
        ssaa = std::max(1.0f, ssaa - 0.5f);
        slowTime = 0;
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
    contactOK_ = !L.space;
    set3(planet, plSunDir, Vector3Normalize(L.sunDir));
    set3(planet, plViewPos, viewPos);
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
    mat.maps[MATERIAL_MAP_DIFFUSE].texture = white;
    mat.maps[MATERIAL_MAP_DIFFUSE].color = c;
    DrawMesh(m, mat, t);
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
    float b = tex.id == sand.id ? 0.025f : tex.id == ice.id ? 0.02f : tex.id == cliff.id ? 0.09f : tex.id == rock.id ? 0.07f : tex.id == metal.id ? 0.01f
              : tex.id == glass.id ? 0.0f : 0.04f;
    float spec = tex.id == metal.id ? 0.4f : tex.id == ice.id ? 0.45f : tex.id == glass.id ? 0.85f : 0.08f;
    float ao = (contactOK_ && tex.id != sand.id && tex.id != ice.id) ? 1.0f : 0.0f;
    setSurface(emissive, spec, b, ao);
    mat.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    mat.maps[MATERIAL_MAP_DIFFUSE].color = c;
    DrawMesh(m, mat, t);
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

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------
void Gfx::text(const std::string& s, float x, float y, float size, Color c, bool isBold) const {
    float k = ui();
    DrawTextEx(isBold ? bold : font, s.c_str(), {x * k, y * k}, size * k, size * k * 0.02f, c);
}
float Gfx::textWidth(const std::string& s, float size, bool isBold) const {
    float k = ui();
    return MeasureTextEx(isBold ? bold : font, s.c_str(), size * k, size * k * 0.02f).x / k;
}
void Gfx::textCentered(const std::string& s, float cx, float y, float size, Color c, bool isBold) const {
    text(s, cx - textWidth(s, size, isBold) / 2, y, size, c, isBold);
}
void Gfx::panel(float x, float y, float w, float h, Color c) const {
    float k = ui();
    DrawRectangleRounded({x * k, y * k, w * k, h * k}, 0.18f, 8, c);
}
