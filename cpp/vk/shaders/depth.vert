#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 vertexPosition;
void main() { gl_Position = Glob.u_viewProj * (P.model * vec4(vertexPosition, 1.0)); }
