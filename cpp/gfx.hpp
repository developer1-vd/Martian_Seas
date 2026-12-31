#pragma once
// Graphics core: window-sized supersampled rendering, shaders, textures,
// meshes built in code, fonts and small drawing helpers.
#include <string>

#include "raylib.h"
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "raymath.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// Lighting for one scene.
struct SceneLight {
    Vector3 sunDir{-0.4f, -0.7f, 0.3f};  // the direction sunlight travels
    Vector3 sunColor{1.0f, 0.92f, 0.82f};
    Vector3 ambient{0.35f, 0.25f, 0.22f};
    Vector3 fogColor{0.85f, 0.65f, 0.5f};
    float fogDensity = 0.02f;
    // sky
    Vector3 skyTop{0.6f, 0.42f, 0.3f}, skyHorizon{0.88f, 0.68f, 0.5f};
    float night = 0;  // 0 day .. 1 night (nebula and stars show through)
    Vector3 skySun{0, 0, 0};  // where the sun disk is drawn (defaults to sunDir)
    bool space = false;
};

struct Gfx {
    // shaders
    Shader lit{}, sky{}, planet{}, depth{}, down{}, up{}, post{};
    int litSun, litSunColor, litAmbient, litFogColor, litFogDensity, litViewPos, litEmissive, litSpecular;
    int litSkyTop, litSkyHorizon, litSpace, litLightVP, litShadowOn, litShadowTexel, litBump, litContactAO;
    int skyViewPos, skyTop, skyHorizon, skySunDir, skyNight, skySpace;
    int plSunDir, plViewPos, plAtmo, plAtmoColor, plEmissive;
    int downTexel, downPrefilter, upTexel, upStrength, postBloom, postBloomStrength, postExposure, postTime, postVivid = -1;

    // textures
    Texture2D mars{}, nebula{}, sand{}, ice{}, rock{}, metal{}, glass{}, cliff{}, glow{}, white{};
    // ground of another world: the sand pattern painted from `dark` to `light`
    Texture2D alien{};
    void makeAlienGround(Color dark, Color light);
    // meshes (unit sized; scale with matrices)
    // cube: bevelled edges; cubeSoft: well rounded (suits, tyres); limb: almost a capsule
    // capsule: tapered capsule (wider at the top); torus: thin ring (outer diameter 1);
    // bell: rocket nozzle, open at the bottom
    Mesh cube{}, cubeSoft{}, limb{}, sharpCube{}, cylinder{}, sphere{}, sphereLow{}, capsule{}, torus{}, bell{};
    Material mat{};       // lit material, colour set per draw
    Material skyMat{}, planetMat{}, depthMat{};
    Font font{}, bold{};
    // the home screen's faces: Anton (a condensed poster face, Latin only) and
    // Fira Sans Extra Condensed (with Cyrillic, so it stands in for Anton in Russian)
    Font display{}, cond{}, condBold{};

    // supersampling: the 3D scene is drawn at up to 2x the window size, in HDR
    RenderTexture2D target{};
    float ssaa = 2.0f;
    float exposure = 1.0f;
    bool postFx = true;   // bloom + filmic tone mapping (off = plain clamp)
    bool shadows = true;  // sun shadows on the Martian surface

    // Screen-space effects: light shafts, ambient occlusion and
    // ray-marched reflections, which give much of the look of ray tracing.
    bool fancy = true;
    bool cinematic = true;  // depth of field, dust, lens flares, grain (a setting)
    bool vivid = true;      // the Vivid colour style: rich colour, heat shimmer, sun streaks (a setting)
    // Before present(): the camera and sun of the frame (toSun: unit vector toward the sun).
    // dust: 0..1, how much sunlit dust drifts in the air (also turns on depth of field and lens flares).
    void setPostView(const Camera3D& cam, Vector3 toSun, Vector3 rayColor, float nearPlane, float farPlane, bool ao, float dust = 0);
    void copyScene();  // inside the 3D scene: snapshot colour and depth for reflections
    // A flat reflective surface: mode 0 water (blended over the scene), 1 glossy ice (added on top).
    void drawReflective(const Mesh& m, Matrix t, Color base, int mode, float strength, float time);
    RenderTexture2D sceneCopy{};
    Shader reflect{};
    Material reflectMat{};
    int rfViewProj = -1, rfViewPos = -1, rfNearFar = -1, rfSkyTop = -1, rfSkyHorizon = -1, rfSun = -1, rfSunColor = -1, rfMode = -1, rfTime = -1,
        rfFogColor = -1, rfFogDensity = -1, rfStrength = -1;
    int postDepth = -1, postSunUV = -1, postSunOn = -1, postRayColor = -1, postAO = -1, postNearFar = -1, postTanHalf = -1, postAspect = -1;
    int postCine = -1, postCamRot = -1, postSunDirW = -1, postSunColW = -1, postFogColW = -1, postDust = -1;
    Vector2 sunUV_{}, nearFar_{0.04f, 1500}, tanHalf_{1, 1};
    float sunOn_ = 0, aoOn_ = 0, cine_ = 0, dust_ = 0;
    Matrix camRot_{};
    Vector3 rayColor_{};
    bool depthSaved_ = false;

    bool init();  // after InitWindow (each renderer has its own)
    void unload();

    // Sun shadows: draw everything that casts a shadow between these two calls
    // (gfx.draw / drawTextured skip glowing and see-through parts on their own).
    void beginShadow(const SceneLight& L, Vector3 center, float radius);
    void endShadow();
    bool shadowPass = false;

    void beginScene(Color clear);            // start drawing the 3D scene into the big target
    void endScene();                         // finish; then call present() inside BeginDrawing
    void present();                          // bloom, tone map and draw the scene scaled to the window
    void clearDepth();                       // in the 3D scene: draw what follows over everything
    void adaptQuality(float frameSeconds);   // lower supersampling if frames are slow
    void applyLight(const SceneLight& L, Vector3 viewPos);

    // UI helpers, sizes in 1080p pixels (scaled to the window)
    float ui() const { return GetScreenHeight() / 1080.0f; }
    void text(const std::string& s, float x, float y, float size, Color c, bool isBold = false) const;
    float textWidth(const std::string& s, float size, bool isBold = false) const;
    void textCentered(const std::string& s, float cx, float y, float size, Color c, bool isBold = false) const;
    enum Face { FACE_DISPLAY, FACE_COND, FACE_COND_BOLD };
    // text in one of the home screen's faces; spacing is extra space between letters, as a share of the size
    void textFace(Face f, const std::string& s, float x, float y, float size, Color c, float spacing = 0) const;
    float textFaceWidth(Face f, const std::string& s, float size, float spacing = 0) const;
    void panel(float x, float y, float w, float h, Color c = {10, 8, 14, 190}) const;

    // draw a unit mesh with a transform and colour using the lit shader.
    // specular 0..1 is glossiness; above ~0.6 the surface turns metallic (visors, chrome).
    void draw(const Mesh& m, Matrix t, Color c, float emissive = 0, float specular = 0.2f);
    void drawTextured(const Mesh& m, Matrix t, Texture2D tex, Color c = WHITE, float emissive = 0);
    void drawSky(Vector3 camPos, const SceneLight& L);
    // Ground heights for contact shading: a float texture of (size+1)^2 heights at whole units.
    void setGround(Texture2D heights, int size);

    // shared by the renderers: find the assets, load/unload textures, meshes and fonts
    bool findAssets();
    void loadCommon();
    void unloadCommon();

    std::string assetPath(const std::string& rel) const { return assets + "/" + rel; }
    std::string assets;
private:
    int targetW = 0, targetH = 0;
    bool contactOK_ = true;
    int litGroundRect = -1;
    float cur_[4] = {-1, -1, -1, -1};
    void setSurface(float emissive, float specular, float bumpAmt, float ao);
    float slowTime = 0, fastTime = 0;
    RenderTexture2D shadowRT{};
    int shadowSize = 4096;
    bool shadowReady = false;
    Matrix lightVP{};
    RenderTexture2D bloom[7]{};
    int bloomLevels = 0;
    void ensureTarget();
};

extern Gfx gfx;

// Mesh builders
Mesh buildSphere(int rings, int slices, float (*bump)(Vector3 n, unsigned seed) = nullptr, unsigned seed = 0);
Mesh buildRing(float inner, float outer, int segments);
// A unit cube whose edges and corners are rounded with radius r (0..0.5), n steps per face side.
Mesh buildRoundCube(float r, int n);
// A surface of revolution around Y from a (radius, y) profile listed bottom to top.
Mesh buildLathe(const Vector2* profile, int count, int slices);
// A ring around Y: outer diameter 1, tube radius `tube`.
Mesh buildTorus(float tube, int rings, int sides);
Texture2D finishTexture(Image img, bool repeat);  // upload with mipmaps + anisotropic filtering

inline Matrix TRS(Vector3 t, Vector3 euler, Vector3 s) {
    return MatrixMultiply(MatrixMultiply(MatrixScale(s.x, s.y, s.z), MatrixRotateXYZ(euler)), MatrixTranslate(t.x, t.y, t.z));
}
inline Color rgba(int r, int g, int b, int a = 255) { return {(unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)a}; }
