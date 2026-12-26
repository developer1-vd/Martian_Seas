#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 finalColor;
layout(set = 1, binding = 0) uniform sampler2D texture0;
layout(set = 2, binding = 0) uniform sampler2D bloomTex;
layout(set = 2, binding = 1) uniform sampler2D depthTex;
#define bloomStrength P.p0.x
#define exposure P.p0.y
#define time P.p0.z
#define aspect P.p0.w
#define sunUV P.p1.xy
#define sunOn P.p1.z
#define aoOn P.p1.w
#define nearFar P.p2.xy
#define tanHalf P.p2.zw
#define rayColor P.color.rgb
float linDepth(vec2 p) { float z = texture(depthTex, p).r * 2.0 - 1.0; return 2.0 * nearFar.x * nearFar.y / (nearFar.y + nearFar.x - z * (nearFar.y - nearFar.x)); }
vec3 viewAt(vec2 p) { float d = linDepth(p); return vec3(vec2(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0) * tanHalf * d, -d); }  // v = 0 is the top
float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    vec3 c = texture(texture0, uv).rgb;
    vec2 px = vec2(abs(dFdx(uv.x)), abs(dFdy(uv.y)));                // one screen pixel
    vec3 n1 = texture(texture0, uv + vec2(px.x, 0.0)).rgb, n2 = texture(texture0, uv - vec2(px.x, 0.0)).rgb;
    vec3 n3 = texture(texture0, uv + vec2(0.0, px.y)).rgb, n4 = texture(texture0, uv - vec2(0.0, px.y)).rgb;
    vec3 lo = min(c, min(min(n1, n2), min(n3, n4))), hi = max(c, max(max(n1, n2), max(n3, n4)));
    // crisp edges and fine detail, kept within the neighbours so edges get no halos
    c = clamp(c + (c - (n1 + n2 + n3 + n4) * 0.25) * 0.35, lo, hi);
    // Ambient occlusion and light shafts from the depth buffer (as in the OpenGL version)
    if (aoOn > 0.5) {
        float d0 = texture(depthTex, uv).r;
        if (d0 < 0.9999) {
            vec3 Pv = viewAt(uv);
            vec3 N = normalize(cross(dFdx(Pv), dFdy(Pv)));
            if (dot(N, Pv) > 0.0) N = -N;  // facing the camera
            float R = 0.55, occ = 0.0;
            float rad = R / (-Pv.z * tanHalf.y * 2.0);
            float rot = hash12(gl_FragCoord.xy) * 6.2831853;
            for (int i = 0; i < 12; ++i) {
                float t = (float(i) + 0.5) / 12.0;
                float a = rot + float(i) * 2.39996;
                vec2 o = vec2(cos(a), sin(a) * aspect) * rad * t;
                vec3 Sv = viewAt(uv + o) - Pv;
                float l = length(Sv);
                occ += max(0.0, dot(N, Sv / max(l, 1e-4)) - 0.15) * (1.0 - smoothstep(R * 0.6, R * 1.6, l));
            }
            float ao = clamp(1.0 - occ / 12.0 * 1.6, 0.0, 1.0);
            c *= mix(1.0, ao, smoothstep(nearFar.y * 0.25, nearFar.y * 0.05, -Pv.z));
        }
    }
    if (sunOn > 0.0) {
        vec2 toSun = sunUV - uv;
        float jitter = hash12(gl_FragCoord.xy + fract(time) * 91.0);
        float acc = 0.0, w = 1.0;
        for (int i = 0; i < 40; ++i) {
            vec2 q = uv + toSun * ((float(i) + jitter) / 40.0);
            if (q.x < 0.0 || q.y < 0.0 || q.x > 1.0 || q.y > 1.0) { w *= 0.96; continue; }
            acc += step(0.99999, texture(depthTex, q).r) * w;
            w *= 0.96;
        }
        vec2 dd = toSun * vec2(aspect, 1.0);
        c += rayColor * (acc / 22.0) * exp(-dot(dd, dd) * 2.2) * sunOn;
    }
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
}
