#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 fragPos;
layout(location = 1) in vec2 fragUV;
layout(location = 2) in vec3 fragNormal;
layout(location = 3) in vec4 fragColor;
layout(location = 0) out vec4 finalColor;
layout(set = 1, binding = 0) uniform sampler2D texture0;
layout(set = 2, binding = 0) uniform sampler2D shadowMap;
layout(set = 2, binding = 1) uniform sampler2D groundMap;
#define colDiffuse P.color
#define sunDir Glob.u_sunDir.xyz
#define shadowOn Glob.u_sunDir.w
#define sunColor Glob.u_sunColor.rgb
#define shadowTexel Glob.u_sunColor.w
#define ambient Glob.u_ambient.rgb
#define fogDensity Glob.u_ambient.w
#define fogColor Glob.u_fogColor.rgb
#define space Glob.u_fogColor.w
#define viewPos Glob.u_viewPos.xyz
#define skyTop Glob.u_skyTop.rgb
#define skyHorizon Glob.u_skyHorizon.rgb
#define lightVP Glob.u_lightVP
#define groundRect Glob.u_groundRect
#define emissive P.p0.x
#define specular P.p0.y
#define bump P.p0.z
#define contactAO P.p0.w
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
    c.y = 1.0 - c.y;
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
}
