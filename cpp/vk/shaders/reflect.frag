#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// Reflections marched through the scene's depth (see kReflectFS in gl/gfx_gl.cpp):
// water and ice give back the rocks, bases and people around them, then the sky.
layout(location = 0) in vec3 fragPos;
layout(location = 1) in vec2 fragUV;
layout(location = 2) in vec3 fragNormal;
layout(location = 3) in vec4 fragColor;
layout(location = 0) out vec4 finalColor;
layout(set = 1, binding = 0) uniform sampler2D texture0;   // the frame so far
layout(set = 2, binding = 0) uniform sampler2D depthTex;   // and its depth
#define colDiffuse P.color
#define mode P.p0.x
#define time P.p0.y
#define strength P.p0.z
#define nearFar P.p1.xy
vec3 lin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float linDepth(float d) { float z = d * 2.0 - 1.0; return 2.0 * nearFar.x * nearFar.y / (nearFar.y + nearFar.x - z * (nearFar.y - nearFar.x)); }
vec2 project(vec3 p, out float depth) {
    vec4 c = Glob.u_viewProj * vec4(p, 1.0);
    depth = c.w;
    vec2 n = c.xy / c.w;
    return vec2(n.x * 0.5 + 0.5, 0.5 - n.y * 0.5);  // v = 0 is the top row here
}
void main() {
    vec3 N;
    vec2 q = fragPos.xz;
    if (mode < 0.5) {
        N = normalize(vec3(0.045 * sin(q.x * 1.3 + time * 1.7) + 0.03 * sin(q.y * 2.1 - time * 1.3) + 0.015 * sin((q.x + q.y) * 3.7 + time * 2.3),
                           1.0,
                           0.045 * cos(q.y * 1.1 + time * 1.5) + 0.02 * cos(q.x * 2.7 + time) + 0.015 * cos((q.x - q.y) * 4.1 - time * 2.0)));
    } else {
        N = normalize(normalize(fragNormal) + vec3((hash12(floor(q * 9.0)) - 0.5) * 0.06, 0.0, (hash12(floor(q * 9.0) + 17.0) - 0.5) * 0.06));
    }
    vec3 viewPos = Glob.u_viewPos.xyz;
    vec3 V = normalize(fragPos - viewPos);
    vec3 R = reflect(V, N);
    vec3 L = normalize(-Glob.u_skySunDir.xyz);
    vec3 sunColor = Glob.u_sunColor.rgb;
    vec3 sky = mix(lin(Glob.u_skyHorizon.rgb), lin(Glob.u_skyTop.rgb), clamp(R.y * 1.6, 0.0, 1.0)) * 1.9
             + lin(sunColor) * (pow(max(dot(R, L), 0.0), 600.0) * 30.0 + pow(max(dot(R, L), 0.0), 40.0) * 0.6);
    vec3 refl = sky;
    float stepL = 0.18 + hash12(gl_FragCoord.xy) * 0.12;
    vec3 p = fragPos + N * 0.02;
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
            vec2 e = smoothstep(0.0, 0.08, huv) * smoothstep(1.0, 0.92, huv);
            refl = mix(sky, texture(texture0, huv).rgb, e.x * e.y * (1.0 - float(i) / 36.0 * 0.5));
            break;
        }
        p = np;
        stepL *= 1.13;
    }
    float ndv = max(dot(N, -V), 0.0);
    float fres = 0.02 + 0.98 * pow(1.0 - ndv, 5.0);
    float fog = 1.0 - exp(-length(viewPos - fragPos) * Glob.u_ambient.w);
    if (mode < 0.5) {
        vec3 body = lin(colDiffuse.rgb) * (lin(Glob.u_skyHorizon.rgb) * 0.9 + lin(sunColor) * 0.5 * max(L.y, 0.0));
        vec3 col = mix(body, refl, clamp(fres * strength + 0.06, 0.0, 1.0));
        col = mix(col, lin(Glob.u_fogColor.rgb) * 1.15, fog);
        finalColor = vec4(col, mix(colDiffuse.a, 1.0, fres));
    } else {
        float level = smoothstep(0.75, 0.97, N.y);
        finalColor = vec4(refl * fres * strength * level * (1.0 - fog), 1.0);
    }
}
