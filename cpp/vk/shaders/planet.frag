#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 fragPos;
layout(location = 1) in vec2 fragUV;
layout(location = 2) in vec3 fragNormal;
layout(location = 3) in vec4 fragColor;
layout(location = 0) out vec4 finalColor;
layout(set = 1, binding = 0) uniform sampler2D texture0;
#define colDiffuse P.color
#define sunDir Glob.u_sunDir.xyz
#define viewPos Glob.u_viewPos.xyz
#define atmo P.p0.x
#define emissive P.p0.y
#define atmoColor P.p1.xyz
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
}
