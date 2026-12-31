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
#define aspect mod(P.p0.w, 1000.0)
#define vivid step(999.0, P.p0.w)
#define sunUV P.p1.xy
#define sunOn P.p1.z
#define aoOn P.p1.w
#define nearFar P.p2.xy
#define tanHalf P.p2.zw
#define rayColor P.color.rgb
#define cine step(0.5, P.color.w)
#define dustAmt fract(P.color.w) * 2.0
#define camRot P.model
#define sunDirW normalize(-Glob.u_skySunDir.xyz)
#define sunColW pow(Glob.u_sunColor.rgb, vec3(2.2))
#define fogColW pow(Glob.u_fogColor.rgb, vec3(2.2))
vec2 ndcOf(vec2 p) { return vec2(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0); }  // v = 0 is the top
float hash13(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
float noise3(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash13(i), hash13(i + vec3(1, 0, 0)), f.x), mix(hash13(i + vec3(0, 1, 0)), hash13(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(hash13(i + vec3(0, 0, 1)), hash13(i + vec3(1, 0, 1)), f.x), mix(hash13(i + vec3(0, 1, 1)), hash13(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float linDepth(vec2 p) { float z = texture(depthTex, p).r * 2.0 - 1.0; return 2.0 * nearFar.x * nearFar.y / (nearFar.y + nearFar.x - z * (nearFar.y - nearFar.x)); }
vec3 viewAt(vec2 p) { float d = linDepth(p); return vec3(vec2(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0) * tanHalf * d, -d); }  // v = 0 is the top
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
    c = aces(c * exposure);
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
}
