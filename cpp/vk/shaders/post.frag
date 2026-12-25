#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 finalColor;
layout(set = 1, binding = 0) uniform sampler2D texture0;
layout(set = 2, binding = 0) uniform sampler2D bloomTex;
#define bloomStrength P.p0.x
#define exposure P.p0.y
#define time P.p0.z
float hash12(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    vec3 c = texture(texture0, uv).rgb;
    vec2 px = vec2(abs(dFdx(uv.x)), abs(dFdy(uv.y)));                // one screen pixel
    vec3 nb = texture(texture0, uv + vec2(px.x, 0.0)).rgb + texture(texture0, uv - vec2(px.x, 0.0)).rgb
            + texture(texture0, uv + vec2(0.0, px.y)).rgb + texture(texture0, uv - vec2(0.0, px.y)).rgb;
    c = max(c + (c - nb * 0.25) * 0.35, vec3(0.0));                  // crisp edges and fine detail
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
