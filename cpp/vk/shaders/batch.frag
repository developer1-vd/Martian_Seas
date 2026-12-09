#version 450
layout(set = 1, binding = 0) uniform sampler2D texture0;
layout(location = 0) in vec2 fragUV;
layout(location = 1) in vec4 fragColor;
layout(location = 0) out vec4 finalColor;
void main() { finalColor = texture(texture0, fragUV) * fragColor; }
