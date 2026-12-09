#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexTexCoord;
layout(location = 2) in vec3 vertexNormal;
layout(location = 3) in vec4 vertexColor;
layout(location = 0) out vec3 fragPos;
layout(location = 1) out vec2 fragUV;
layout(location = 2) out vec3 fragNormal;
layout(location = 3) out vec4 fragColor;
void main() {
    vec4 wp = P.model * vec4(vertexPosition, 1.0);
    fragPos = wp.xyz;
    fragUV = vertexTexCoord;
    fragNormal = normalize(transpose(inverse(mat3(P.model))) * vertexNormal);
    fragColor = vertexColor;
    gl_Position = Glob.u_viewProj * wp;
}
