#include <algorithm>
#include <cmath>
#include <cstring>

#include "gfx.hpp"
#include "rlgl.h"
#include "vkr.hpp"

// The Vulkan renderer for the lit scene: the same passes as the OpenGL one
// (sun shadow map, supersampled HDR scene, bloom chain, filmic post), drawn
// through vkr with the GLSL 450 shaders in vk/shaders.

namespace {
constexpr int kMaps = 12;  // raylib's MAX_MATERIAL_MAPS
int groundTex = 0;       // ground heights for contact shading
int shadowAux = 0;       // shadow map the lit shader reads this frame (0: none)

void v3(float* dst, Vector3 v) {
    dst[0] = v.x;
    dst[1] = v.y;
    dst[2] = v.z;
}

vkr::Push push(const Matrix& t, Color c) {
    vkr::Push p{};
    std::memcpy(p.model, MatrixToFloatV(t).v, sizeof(p.model));
    p.color[0] = c.r / 255.0f;
    p.color[1] = c.g / 255.0f;
    p.color[2] = c.b / 255.0f;
    p.color[3] = c.a / 255.0f;
    return p;
}

Material material(Shader s) {
    Material m{};
    m.shader = s;
    m.maps = (MaterialMap*)MemAlloc(kMaps * sizeof(MaterialMap));
    for (int i = 0; i < kMaps; ++i) {
        m.maps[i].color = WHITE;
        m.maps[i].texture.id = unsigned(vkr::white());
    }
    return m;
}

RenderTexture2D hdrTarget(int w, int h, bool depth) {
    RenderTexture2D t{};
    t.id = unsigned(vkr::createTarget(w, h, true, depth));
    t.texture = {t.id, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16};
    return t;
}
}  // namespace

bool Gfx::init() {
    if (!findAssets()) return false;
    // Shader ids name the Vulkan programs; DrawMesh picks the program from them.
    lit.id = vkr::PROG_LIT;
    sky.id = vkr::PROG_SKY;
    planet.id = vkr::PROG_PLANET;
    depth.id = vkr::PROG_DEPTH;
    down.id = vkr::PROG_DOWN;
    up.id = vkr::PROG_UP;
    post.id = vkr::PROG_POST;
    plAtmo = 1;
    plAtmoColor = 2;
    plEmissive = 3;

    loadCommon();
    mat = material(lit);
    skyMat = material(sky);
    skyMat.maps[MATERIAL_MAP_DIFFUSE].texture = nebula;
    planetMat = material(planet);
    depthMat = material(depth);

    shadowRT = RenderTexture2D{};
    shadowRT.id = unsigned(vkr::createTarget(shadowSize, shadowSize, false, true));
    shadowRT.depth = {shadowRT.id, shadowSize, shadowSize, 1, 0};
    shadowRT.texture.width = shadowRT.texture.height = shadowSize;
    setGround(Texture2D{}, 0);
    ensureTarget();
    return true;
}

void Gfx::unload() {
    vkr::destroyTexture(int(target.id));
    vkr::destroyTexture(int(sceneCopy.id));
    vkr::destroyTexture(int(sceneCopy.depth.id));
    for (int i = 0; i < bloomLevels; ++i) vkr::destroyTexture(int(bloom[i].id));
    vkr::destroyTexture(int(shadowRT.id));
    for (Material* m : {&mat, &skyMat, &planetMat, &depthMat}) MemFree(m->maps), m->maps = nullptr;
    unloadCommon();
}

// ---------------------------------------------------------------------------
// Supersampled frame
// ---------------------------------------------------------------------------
void Gfx::ensureTarget() {
    int sw = std::max(1, GetScreenWidth()), sh = std::max(1, GetScreenHeight());
    int w = std::max(1, int(sw * ssaa)), h = std::max(1, int(sh * ssaa));
    float cap = std::min(1.0f, 4096.0f / std::max(w, h));  // never above 4K-class sizes
    w = int(w * cap);
    h = int(h * cap);
    if (w == targetW && h == targetH && target.id) return;
    if (target.id) vkr::destroyTexture(int(target.id));
    if (sceneCopy.id) vkr::destroyTexture(int(sceneCopy.id)), vkr::destroyTexture(int(sceneCopy.depth.id));
    for (int i = 0; i < bloomLevels; ++i) vkr::destroyTexture(int(bloom[i].id));
    target = hdrTarget(w, h, true);
    sceneCopy = hdrTarget(w, h, false);
    sceneCopy.depth = {unsigned(vkr::createTarget(w, h, false, true)), w, h, 1, 0};
    targetW = w;
    targetH = h;
    // Bloom chain: half the window, then halving again down to a few pixels.
    bloomLevels = 0;
    int bw = sw / 2, bh = sh / 2;
    while (bloomLevels < 7 && bw >= 8 && bh >= 8) {
        bloom[bloomLevels++] = hdrTarget(bw, bh, false);
        bw /= 2;
        bh /= 2;
    }
}

void Gfx::beginShadow(const SceneLight& L, Vector3 c, float radius, int cascade) {
    if (!shadows || !shadowRT.id || cascade != 0) return;
    Vector3 f = Vector3Normalize(L.sunDir);
    if (f.y > -0.12f) f = Vector3Normalize({f.x, -0.12f, f.z});  // keep sunrise shadows a sane length
    Vector3 up0 = std::fabs(f.y) > 0.99f ? Vector3{1, 0, 0} : Vector3{0, 1, 0};
    Vector3 r = Vector3Normalize(Vector3CrossProduct(f, up0)), u = Vector3CrossProduct(r, f);
    // Snap the centre to whole shadow texels so edges don't crawl as you move.
    float texel = 2 * radius / shadowSize;
    float cr = std::floor(Vector3DotProduct(c, r) / texel) * texel, cu = std::floor(Vector3DotProduct(c, u) / texel) * texel;
    c = Vector3Add(Vector3Add(Vector3Scale(r, cr), Vector3Scale(u, cu)), Vector3Scale(f, Vector3DotProduct(c, f)));
    Matrix view = MatrixLookAt(Vector3Subtract(c, Vector3Scale(f, 150)), c, u);
    Matrix proj = MatrixOrtho(-radius, radius, -radius, radius, 1, 300);
    vkr::setTarget(int(shadowRT.id));
    vkr::clear(BLANK);
    vkr::set3D(view, proj);
    lightVP = MatrixMultiply(view, proj);
    vkr::setCull(false);
    shadowPass = true;
}

void Gfx::endShadow() {
    if (!shadowPass) return;
    vkr::setCull(true);
    vkr::setTarget(0);
    vkr::set2D();
    rlSetClipPlanes(RL_CULL_DISTANCE_NEAR, RL_CULL_DISTANCE_FAR);
    shadowPass = false;
    shadowReady = true;
}

void Gfx::beginScene(Color clear) {
    ensureTarget();  // follows window resizes
    vkr::Globals& g = vkr::globals();
    g.sunDir[3] = shadowReady ? 1.0f : 0.0f;
    if (shadowReady) {
        std::memcpy(g.lightVP, MatrixToFloatV(lightVP).v, sizeof(g.lightVP));
        g.sunColor[3] = 1.0f / shadowSize;
    }
    shadowAux = shadowReady ? int(shadowRT.id) : 0;
    vkr::setAux(shadowAux, groundTex);
    vkr::globalsChanged();
    shadowReady = false;
    vkr::setTarget(int(target.id));
    vkr::clear(clear);
}

void Gfx::endScene() {
    // The effects read depth from the copy: save it unless clearDepth() already did.
    if (fancy && !depthSaved_ && sceneCopy.id) vkr::copyTarget(int(target.id), 0, int(sceneCopy.depth.id));
    depthSaved_ = false;
    vkr::setTarget(0);
    vkr::set2D();
}

void Gfx::clearDepth() {
    if (fancy && sceneCopy.id) {  // the first-person gun clears depth: keep the scene's
        vkr::copyTarget(int(target.id), 0, int(sceneCopy.depth.id));
        depthSaved_ = true;
    }
    vkr::clearDepth();
}

// Screen-space effects: a copy of the frame and its depth feed reflections,
// and the depth feeds light shafts and ambient occlusion in present().
void Gfx::copyScene() {
    if (!fancy || !sceneCopy.id) return;
    vkr::copyTarget(int(target.id), int(sceneCopy.id), int(sceneCopy.depth.id));
}

void Gfx::drawReflective(const Mesh& m, Matrix t, Color base, int mode, float strength, float time) {
    if (shadowPass) return;
    if (!fancy || !sceneCopy.id) {
        if (mode == 0) draw(m, t, base, 0.02f, 0.9f);
        return;
    }
    vkr::Push p = push(t, base);
    p.p0[0] = float(mode);
    p.p0[1] = time;
    p.p0[2] = strength;
    p.p1[0] = nearFar_.x;
    p.p1[1] = nearFar_.y;
    vkr::setAux(int(sceneCopy.depth.id), 0);
    vkr::drawMesh(vkr::PROG_REFLECT, int(m.vaoId), p, int(sceneCopy.id));
    vkr::setAux(shadowAux, groundTex);
}

void Gfx::present() {
    benchFrame(GetFrameTime());
    vkr::flush();
    // Bloom: bright parts are blurred down a chain of smaller images, then added back up.
    if (postFx && bloomLevels > 0) {
        int src = int(target.id);
        float sw = float(targetW), sh = float(targetH);
        for (int i = 0; i < bloomLevels; ++i) {
            vkr::setTarget(int(bloom[i].id));
            float p[4] = {1.0f / sw, 1.0f / sh, i == 0 ? 1.0f : 0.0f, 0};
            vkr::fullscreen(vkr::PROG_DOWN, src, 0, p, vkr::BLEND_NONE);
            src = int(bloom[i].id);
            sw = float(bloom[i].texture.width);
            sh = float(bloom[i].texture.height);
        }
        for (int i = bloomLevels - 1; i > 0; --i) {
            vkr::setTarget(int(bloom[i - 1].id));
            float p[4] = {1.0f / bloom[i].texture.width, 1.0f / bloom[i].texture.height, 1.0f, 0};
            vkr::fullscreen(vkr::PROG_UP, int(bloom[i].id), 0, p, BLEND_ADDITIVE);
        }
    }
    vkr::setTarget(0);
    vkr::set2D();
    bool fx = fancy && sceneCopy.id;
    vkr::Push pp{};
    pp.p0[0] = (postFx && bloomLevels > 0) ? 0.075f : 0.0f;
    pp.p0[1] = exposure;
    pp.p0[2] = float(GetTime());
    pp.p0[3] = float(GetScreenWidth()) / float(std::max(1, GetScreenHeight())) + (fancy && vivid ? 1000.0f : 0.0f);  // + the Vivid look
    pp.p1[0] = sunUV_.x;
    pp.p1[1] = sunUV_.y;
    pp.p1[2] = fx ? sunOn_ : 0.0f;
    pp.p1[3] = fx ? aoOn_ : 0.0f;
    pp.p2[0] = nearFar_.x;
    pp.p2[1] = nearFar_.y;
    pp.p2[2] = tanHalf_.x;
    pp.p2[3] = tanHalf_.y;
    v3(pp.color, rayColor_);
    pp.color[3] = fx && cine_ > 0 ? 1.0f + dust_ * 0.5f : 0.0f;  // cinematic on, and how much dust
    std::memcpy(pp.model, MatrixToFloatV(camRot_).v, sizeof(pp.model));
    vkr::fullscreenEx(vkr::PROG_POST, int(target.id), bloomLevels > 0 ? int(bloom[0].id) : 0, fx ? int(sceneCopy.depth.id) : 0, pp, vkr::BLEND_NONE);
    sunOn_ = aoOn_ = cine_ = 0;  // a scene that does not call setPostView gets none of these
}

void Gfx::applyLight(const SceneLight& L, Vector3 viewPos) {
    vkr::Globals& g = vkr::globals();
    v3(g.sunDir, Vector3Normalize(L.sunDir));
    v3(g.sunColor, L.sunColor);
    v3(g.ambient, L.ambient);
    g.ambient[3] = L.fogDensity;
    v3(g.fogColor, L.fogColor);
    g.fogColor[3] = L.space ? 1.0f : 0.0f;
    v3(g.viewPos, viewPos);
    v3(g.skyTop, L.skyTop);
    v3(g.skyHorizon, L.skyHorizon);
    vkr::globalsChanged();
    contactOK_ = !L.space;
}

void Gfx::draw(const Mesh& m, Matrix t, Color c, float emissive, float specular) {
    if (shadowPass) {
        if (c.a < 250 || emissive >= 0.9f) return;  // glows and see-through things cast no shadow
        vkr::drawMesh(vkr::PROG_DEPTH, int(m.vaoId), push(t, c), 0);
        return;
    }
    vkr::Push p = push(t, c);
    p.p0[0] = emissive;
    p.p0[1] = specular;
    p.p0[2] = 0;
    p.p0[3] = contactOK_ ? 1.0f : 0.0f;
    vkr::drawMesh(vkr::PROG_LIT, int(m.vaoId), p, vkr::white());
}

void Gfx::setGround(Texture2D heights, int size) {
    vkr::Globals& g = vkr::globals();
    g.groundRect[0] = 0.5f;
    g.groundRect[1] = 0.5f;
    g.groundRect[2] = size > 0 ? 1.0f / float(size + 1) : 0.0f;
    g.groundRect[3] = 1.0f;
    vkr::globalsChanged();
    groundTex = int(heights.id);
    vkr::setAux(shadowAux, groundTex);
}

void Gfx::drawTextured(const Mesh& m, Matrix t, Texture2D tex, Color c, float emissive) {
    if (shadowPass) {
        if (c.a < 250 || tex.id == glass.id) return;
        vkr::drawMesh(vkr::PROG_DEPTH, int(m.vaoId), push(t, c), 0);
        return;
    }
    // bump height in world units, by material
    float b = (tex.id == sand.id || (alien.id && tex.id == alien.id)) ? 0.025f : tex.id == ice.id ? 0.02f : tex.id == cliff.id ? 0.09f : tex.id == rock.id ? 0.07f : tex.id == metal.id ? 0.01f
              : tex.id == glass.id ? 0.0f : 0.04f;
    float spec = tex.id == metal.id ? 0.4f : tex.id == ice.id ? 0.45f : tex.id == glass.id ? 0.85f : 0.08f;
    float ao = (contactOK_ && tex.id != sand.id && tex.id != ice.id && !(alien.id && tex.id == alien.id)) ? 1.0f : 0.0f;
    vkr::Push p = push(t, c);
    p.p0[0] = emissive;
    p.p0[1] = spec;
    p.p0[2] = b;
    p.p0[3] = ao;
    vkr::drawMesh(vkr::PROG_LIT, int(m.vaoId), p, int(tex.id));
}

// The Vulkan renderer has no sky texture yet: updateSky's colours drive its gradient sky.
void Gfx::renderSkyLut(const SceneLight&) {}
void Gfx::setMaterialMode(float, float, float) {}
void Gfx::setScorches(const Vector4*, const float*, int) {}
void Gfx::setPointLights(const Vector4*, const Vector4*, int) {}
bool Gfx::taaActive() const { return false; }
void Gfx::setFabric(bool) {}
void Gfx::taaJitter(const Camera3D&) {}
void Gfx::drawGround(const Mesh& m, Texture2D tex) {
    if (!shadowPass) drawTextured(m, MatrixIdentity(), tex);
}

void Gfx::drawSky(Vector3 cam, const SceneLight& L) {
    vkr::Globals& g = vkr::globals();
    v3(g.viewPos, cam);
    v3(g.skyTop, L.skyTop);
    g.skyTop[3] = L.night;
    v3(g.skyHorizon, L.skyHorizon);
    v3(g.skySunDir, Vector3Normalize(Vector3Length(L.skySun) > 0 ? L.skySun : L.sunDir));
    g.fogColor[3] = L.space ? 1.0f : 0.0f;
    vkr::globalsChanged();
    vkr::setDepthWrite(false);
    vkr::setCull(false);
    float r = L.space ? 5000.0f : 400.0f;
    vkr::drawMesh(vkr::PROG_SKY, int(sphere.vaoId), push(MatrixMultiply(MatrixScale(r, r, r), MatrixTranslate(cam.x, cam.y, cam.z)), WHITE),
                  int(nebula.id));
    vkr::setCull(true);
    vkr::setDepthWrite(true);
}
