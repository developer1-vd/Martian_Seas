#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 finalColor;
layout(set = 1, binding = 0) uniform sampler2D texture0;
#define texel P.p0.xy
#define prefilter P.p0.z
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
}
