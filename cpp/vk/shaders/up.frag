#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 finalColor;
layout(set = 1, binding = 0) uniform sampler2D texture0;
#define texel P.p0.xy
#define strength P.p0.z
vec3 s(float x, float y) { return texture(texture0, uv + vec2(x, y) * texel).rgb; }
void main() {
    vec3 c = s(0, 0) * 4.0 + (s(-1, 0) + s(1, 0) + s(0, -1) + s(0, 1)) * 2.0 + s(-1, -1) + s(1, -1) + s(-1, 1) + s(1, 1);
    finalColor = vec4(c / 16.0 * strength, 1.0);
}
