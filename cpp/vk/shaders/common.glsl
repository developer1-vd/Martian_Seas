// Shared by every shader: per-pass values (set 0) and per-draw values (push constants).
layout(set = 0, binding = 0) uniform Globals {
    mat4 u_viewProj;
    mat4 u_lightVP;
    vec4 u_sunDir;      // w: shadows on
    vec4 u_sunColor;    // w: one shadow-map texel
    vec4 u_ambient;     // w: fog density
    vec4 u_fogColor;    // w: space (1) or a planet's surface (0)
    vec4 u_viewPos;
    vec4 u_skyTop;      // w: night
    vec4 u_skyHorizon;
    vec4 u_skySunDir;
    vec4 u_groundRect;
} Glob;

layout(push_constant) uniform Push {
    mat4 model;
    vec4 color;
    vec4 p0;
    vec4 p1;
    vec4 p2;
} P;
