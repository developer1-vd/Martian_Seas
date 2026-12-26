#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 fragPos;
layout(location = 1) in vec2 fragUV;
layout(location = 2) in vec3 fragNormal;
layout(location = 3) in vec4 fragColor;
layout(location = 0) out vec4 finalColor;
layout(set = 1, binding = 0) uniform sampler2D texture0;
#define viewPos Glob.u_viewPos.xyz
#define skyTop Glob.u_skyTop.rgb
#define skyHorizon Glob.u_skyHorizon.rgb
#define sunDirSky Glob.u_skySunDir.xyz
#define night Glob.u_skyTop.w
#define space Glob.u_fogColor.w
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
    }
    finalColor = vec4(col, 1.0);
}
