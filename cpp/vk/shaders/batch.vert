#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexTexCoord;
layout(location = 3) in vec4 vertexColor;
layout(location = 0) out vec2 fragUV;
layout(location = 1) out vec4 fragColor;
void main() {
    fragUV = vertexTexCoord;
    fragColor = vertexColor;
    gl_Position = Glob.u_viewProj * vec4(vertexPosition, 1.0);
}
