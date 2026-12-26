#pragma once
// The Vulkan renderer core: device, swapchain, frames in flight, textures,
// meshes, render targets, pipelines and a batch for 2D shapes and billboards.
// raylib_vk.cpp builds raylib's drawing calls on top of it and gfx_vk.cpp the
// game's lit 3D scene, so the rest of the game runs unchanged.
//
// Conventions follow OpenGL (and so raylib): matrices are raylib's, the
// viewport is flipped (negative height) so y points up in clip space and front
// faces wind counter-clockwise, and depth is remapped from -1..1 to 0..1.
#include <cstdint>

#include "raylib.h"

struct GLFWwindow;

namespace vkr {

enum Prog : int { PROG_BATCH = 1, PROG_LIT, PROG_SKY, PROG_PLANET, PROG_DEPTH, PROG_DOWN, PROG_UP, PROG_POST, PROG_REFLECT, PROG_COUNT };
enum TexFmt { FMT_RGBA8, FMT_R16F };
constexpr int BLEND_NONE = 100;  // next to raylib's BLEND_* modes

// Per-pass values, std140 (see shaders/common.glsl).
struct Globals {
    float viewProj[16];
    float lightVP[16];
    float sunDir[4], sunColor[4], ambient[4], fogColor[4], viewPos[4], skyTop[4], skyHorizon[4], skySunDir[4], groundRect[4];
};
// Per-draw values (push constants, 128 bytes).
struct Push {
    float model[16];
    float color[4];
    float p0[4], p1[4], p2[4];
};

bool init(GLFWwindow* win, bool vsync);
void shutdown();
void windowResized();
const char* deviceName();

// Textures: id 0 means none (drawn as white). Pixels are tightly packed rows.
int createTexture(int w, int h, TexFmt fmt, const void* pixels);
// A render target: colour (RGBA16F) and/or depth (D32). Its id is also the
// texture to sample afterwards (the colour, or the depth for a depth-only one).
int createTarget(int w, int h, bool color, bool depth);
void destroyTexture(int id);
void setSampler(int id, int filter, int wrap);  // raylib TEXTURE_FILTER_* / TEXTURE_WRAP_*
void useMipmaps(int id);                         // mipmaps exist from the start; this turns them on
int mipLevels(int id);
int white();

int createMesh(const Mesh& m);
void destroyMesh(int id);

// Drawing state
Globals& globals();
void globalsChanged();
void setScreenSize(int w, int h);  // the window in screen units (2D coordinates)
void setTarget(int id);            // 0 = the window
int target();
int targetWidth();
int targetHeight();
void set2D();
void set3D(Matrix view, Matrix proj);
bool in3D();
void setBlend(int mode);
void setCull(bool on);
void setDepthWrite(bool on);
void setScissor(bool on, int x, int y, int w, int h);  // in screen units
void setAux(int aux0, int aux1);  // textures the 3D programs read: shadow map, ground heights

void clear(Color c);
void clearDepth();
void drawMesh(Prog p, int meshId, const Push& push, int tex);
void fullscreen(Prog p, int tex, int aux0, const float p0[4], int blend);
// The same with every per-draw value and both extra textures.
void fullscreenEx(Prog p, int tex, int aux0, int aux1, const Push& push, int blend);
// Copy the frame so far out of a colour target with depth: its colour into
// dstColor (a colour target of the same size, or 0 for none) and its depth into
// dstDepth (a depth-only target of the same size, or 0), which can then be sampled.
void copyTarget(int src, int dstColor, int dstDepth);

struct Vtx {
    float x, y, z, u, v;
    unsigned char c[4];
};
Vtx* triangles(int tex, int vertexCount);  // room in the batch for this many vertices
void flush();

void endFrame();  // submit and present
}  // namespace vkr
