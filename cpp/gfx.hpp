#pragma once
// Graphics core: window-sized supersampled rendering, shaders, textures,
// meshes built in code, fonts and small drawing helpers.
#include <string>
#include <vector>

#include "raylib.h"
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "raymath.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// A world's air, for the physically based sky: single scattering by gas
// (Rayleigh) and dust or haze (Mie), in kilometres. Light that passes through
// more air on its way is dimmed and reddened, so sunsets, the colour of
// daylight and the haze on the horizon all follow from these numbers.
struct Atmosphere {
    bool on = false;                  // false: no air to speak of (or an old-style sky)
    float planetR = 3390, top = 60;   // planet radius and the air's depth (km)
    Vector3 rayleigh{};               // gas scattering at the ground, per km (RGB)
    float rayleighH = 8;              // its scale height (km)
    Vector3 mieScatter{}, mieAbsorb{};  // dust or haze at the ground, per km
    float mieH = 1.2f;
    Vector3 mieG{0.76f, 0.76f, 0.76f};  // how strongly the dust scatters forward, per colour
    float multi = 0.3f;               // light scattered more than once (keeps shade from going black)
    float intensity = 9;              // the sky's brightness
    Vector3 ground{0.3f, 0.2f, 0.15f};  // the ground's colour, seen below the horizon (linear)
};
Atmosphere marsAtmosphere();
// The sky's light coming from direction `dir` (unit), in linear HDR, for a viewer on the ground.
Vector3 atmoRadiance(const Atmosphere& A, Vector3 dir, Vector3 toSun);
// How much sunlight gets through the air to the ground (RGB, 0..1).
Vector3 atmoSunTransmittance(const Atmosphere& A, Vector3 toSun);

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
    float cloud = 0;   // how much of the sky high clouds cover (0 none .. 1 most); they shade the ground
    float cloudT = 0;  // seconds: moves them along
    Vector3 skySun{0, 0, 0};  // where the sun disk is drawn (defaults to sunDir)
    bool space = false;
    Atmosphere atmo;          // the physically based sky (off: the old two-colour gradient)
    float legacySky = 0;      // 0..1: blend back to the gradient (the sky burning after the doomsday blast)
    // The ground's other layers, over its base texture (sRGB colours; amounts 0..1):
    // loose gravel, bedrock on slopes and high ground, fine dust in flat hollows, frost up high.
    Vector3 gravelCol{0.36f, 0.2f, 0.13f}, bedrockCol{0.5f, 0.28f, 0.18f}, dustCol{0.78f, 0.5f, 0.33f}, frostCol{0.86f, 0.88f, 0.92f};
    Vector4 layers{0, 0, 0, 0};  // gravel, bedrock, dust, frost
    float frostAbove = 18;       // frost starts this high (m)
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
    // Surface maps that go with them: height, roughness, metalness, crevice shade (R, G, B, A).
    Texture2D sandSurf{}, iceSurf{}, rockSurf{}, cliffSurf{}, metalSurf{};
    // For the ground: gravel and bedrock patterns (height, shade, height, shade) and
    // noise (large patches, fine grain height, fine grain shade, patch mix).
    Texture2D groundLayers{}, groundNoise{};
    Texture2D surfFor(Texture2D tex) const;  // the surface map for a texture, or id 0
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
    // The quality level: 0.75 Low, 1 Standard, 1.5 High, 2 Ultra. Without TAA it is
    // how many times the window's width the scene is drawn; with TAA, see renderScale().
#if defined(__EMSCRIPTEN__)
    float ssaa = 1.0f;
    static constexpr float kMaxQuality = 1.0f;  // the browser demo: up to Standard
#else
    float ssaa = 2.0f;
    static constexpr float kMaxQuality = 2.0f;
#endif
    static float nextQuality(float q, int dir);  // one level up (dir > 0) or down, within Low..kMaxQuality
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
    float sunOn_ = 0, aoOn_ = 0, cine_ = 0, dust_ = 0, autoExp_ = 0;
    Matrix camRot_{};
    Vector3 rayColor_{};
    bool depthSaved_ = false;
    void setFabric(bool on);  // cloth shading (suits) for what is drawn next
    float menuBlur = 0;       // 0..1: present() blurs the picture (behind a menu)
    RenderTexture2D menuRT_[4]{};
    // TAA and motion blur (phase 7)
    bool taa = true;         // temporal smoothing in place of drawing at twice the size
    bool motionBlur = true;  // a short smear as the view moves
    bool taaActive() const;
    // Call right after BeginMode3D for the main view: nudges it a fraction of a pixel.
    void taaJitter(const Camera3D& cam);
    Shader taaSh{}, blurSh{};
    RenderTexture2D taaHist[2]{}, taaOut{};
    int taaIdx_ = 0, taaJit_ = 0;
    bool taaFrame_ = false, taaFresh_ = true, taaHaveVP_ = false, gunDrawn_ = false;
    Matrix taaCurVP_{}, taaPrevVP_{};
    Vector3 taaCamPrev_{};
    float taaFovPrev_ = 0;

    bool init();  // after InitWindow (each renderer has its own)
    void unload();

    // Sun shadows: draw everything that casts a shadow between these two calls
    // (gfx.draw / drawTextured skip glowing and see-through parts on their own).
    // cascade 0: the wide map; 1: a small, sharp one right around you (drawn second; the
    // Vulkan renderer has the wide one only and skips it).
    void beginShadow(const SceneLight& L, Vector3 center, float radius, int cascade = 0);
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
    // Before beginScene, once the scene's light is set: works the sky out from
    // L.atmo (when on) and sets the sun's colour, the sky and fog colours and
    // the ambient light from it. The OpenGL renderer also draws a small sky
    // texture that the sky, reflections, ambient light and haze all read.
    void updateSky(SceneLight& L);
    void renderSkyLut(const SceneLight& L);  // each renderer's own part (may do nothing)
    bool skyLutReady_ = false;
    // Ground heights for contact shading: a float texture of (size+1)^2 heights at whole units.
    void setGround(Texture2D heights, int size);
    // The ground's heightfield chunks, with its layered material (the plain texture on Vulkan).
    void drawGround(const Mesh& m, Texture2D tex);
    void setMaterialMode(float surfOn, float terrain, float grime);
    // Scorch marks: up to 16 (centre, radius) with strengths 0..1; n = 0 clears them.
    void setScorches(const Vector4* at, const float* strength, int n);
    // Up to 32 point lights: (x, y, z, radius) and (r, g, b, strength); n = 0 turns them off.
    void setPointLights(const Vector4* pos, const Vector4* col, int n);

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
    RenderTexture2D shadowRT{}, shadowNear{};
    int shadowSize = 4096, shadowNearSize = 2048;
    bool shadowReady = false, shadowNearReady = false;
    int shadowCascade_ = 0;
    Matrix lightVP{}, lightVPNear{};
    RenderTexture2D bloom[7]{};
    int bloomLevels = 0;
    Shader skyLut{};
    RenderTexture2D skyLutRT{};
    std::vector<int> lutLocs_;
    int litNearVP = -1, litNearOn = -1, litNearTexel = -1;
    std::vector<int> matLocs_;
    float curMat_[3] = {-1, -1, -1};
    int cloudLocs_[4] = {-2, -2, -2, -2};
    float night_ = 0;  // for the exposure: night stays dark
    bool groundNext_ = false;
    // Auto exposure: the frame's brightness measured small, then eased toward (ping-pong 1x1 targets).
    Shader lumSh{}, adaptSh{};
    RenderTexture2D lumRT{}, adaptRT[2]{};
    int adaptIdx_ = 0;
    bool adaptFresh_ = true;
    int lumTexel = -1, adLum = -1, adPrev = -1, adRate = -1, adFresh = -1, postAdapt = -1, postAutoOn = -1, postExpRef = -1, postExpPow = -1;
    int skyLocs_[2][3] = {{-1, -1, -1}, {-1, -1, -1}}, litSkyNight = -1, skySunCol = -1;
    void ensureTarget();
};

extern Gfx gfx;
void benchFrame(float dt);  // MARTIAN_SEAS_BENCH: frame times, from each world frame
float tune(const char* name, float def);  // MS_TUNE_<NAME> overrides def (for tuning)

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
