#pragma once
// The two 3D scenes: the surface of Mars (every combat mode and Explore Mars)
// and Explore Space. Both draw into the supersampled target in gfx.
#include <vector>

#include "gfx.hpp"
#include "space.hpp"
#include "world.hpp"
#include "anim.hpp"
#include "gunfx.hpp"

enum CamMode { CAM_FIRST, CAM_SHOULDER, CAM_CHASE, CAM_ORBIT, CAM_TOP, CAM_COUNT };
constexpr int CAM_EMOTE = 50;  // in front of you, looking back, while you emote (not in the camera cycle)
const char* camName(int mode);
enum SpaceCam { SCAM_COCKPIT, SCAM_CHASE, SCAM_ORBIT, SCAM_COUNT };
const char* spaceCamName(int mode);


// How a world looks from its surface.
struct WorldLook {
    bool alienGround = false;  // paint the ground with gfx.alien (else Mars sand or ice)
    bool iceGround = false;
    Color groundDark{}, groundLight{};
    Color rockTint{255, 255, 255, 255};
    // the ground's layers over its base texture (see SceneLight)
    Vector3 gravelCol{0.3f, 0.19f, 0.15f}, bedrockCol{0.56f, 0.32f, 0.2f}, dustCol{0.74f, 0.46f, 0.29f}, frostCol{0.86f, 0.88f, 0.92f};
    Vector4 layers{0.75f, 1.0f, 0.8f, 0.6f};
    float frostAbove = 18;
    float clouds = 0;   // high thin clouds (0 none .. 1 a lot)
    bool dustStorms = false;  // whole days of blowing dust in Explore
    Vector3 dayTop{0.52f, 0.38f, 0.29f}, dayHorizon{0.86f, 0.67f, 0.5f};
    Vector3 lowTop{0.3f, 0.22f, 0.26f}, lowHorizon{0.85f, 0.5f, 0.32f};  // sunrise and sunset
    Vector3 dayAmbient{0.42f, 0.31f, 0.26f};
    float fog = 0.011f;
    bool water = false;  // shallow seas fill the low ground
    Color mapGround{120, 62, 38, 200};
    Atmosphere atmo;  // its air, for the physically based sky (off: no air)
};
WorldLook worldLook(const Globe& g, bool ice);

// 0..1: how much of Explore's golden hour it is (the sun low, after sunrise or before sunset).
float goldenHour(const World& w);

class SurfaceView {
public:
    ~SurfaceView();
    void build(const World& w);  // after World::generate
    // yaw/pitch: where the viewer is looking (their aim)
    void render(const World& w, int viewId, int camMode, float yaw, float pitch, float time, float dt);
    Camera3D camera{};
    bool built = false;
    float orbitYaw = 0;
    Texture2D minimap{};
    int mapW = 0, mapH = 0;
    SceneLight light;
    WorldLook look;

private:
    std::vector<Mesh> ground_;
    float waterLevel_ = -1e9f;
    static constexpr int kLitWindows = kCellKinds, kDarkWindows = kCellKinds + 1, kWallMeshes = kCellKinds + 2;
    Mesh walls_[kWallMeshes]{};      // one per cell kind, then the towers' lit and dark windows
    bool hasWalls_[kWallMeshes]{};
    std::vector<Mesh> boulderMeshes_;
    struct Boulder { float x, y, rot, sx, sy, sz; int mesh; float ground = 0; };
    std::vector<Boulder> boulders_;
    struct Scorch { Vector3 at; float radius; double born; };
    std::vector<Scorch> scorches_;  // soot left where things blew up, fading over a minute and a half
    void updateScorches(const World& w);
    Mesh debris_{};  // loose rocks over the ground, one mesh
    bool hasDebris_ = false;
    Texture2D groundTex_{};
    int groundSize_ = 0;
    std::vector<Particle> particles_;
    Animator anim_[World::kMaxPlayers];
    Mesh moonMesh_[2]{};
    Texture2D moonTex_{};
    float puff_ = 0;
    bool wasAlive_[World::kMaxPlayers]{};  // to see who just went down (the death burst)
    void clear();
    void computeCamera(const World& w, int viewId, int camMode, float yaw, float pitch, float time);
    void setLight(const World& w);
    void drawPlayers(const World& w, int viewId, int camMode, float time, bool shadow);
    void drawEchoes(const World& w, float time);  // a time paradox: everyone as they were a few seconds ago
    void drawSolids(const World& w, int viewId, int camMode, float time, bool shadow);
    void drawEffects(const World& w);
    void updateParticles(const World& w, float dt, int viewId, int camMode);
    float lastFlash_[World::kMaxPlayers]{};  // to see a new shot (gun look particles)
    float heldAcc_[World::kMaxPlayers]{};
    void drawParticles();
    void drawViewModel(const World& w, int viewId, float time);
    void drawSkyBodies(const World& w, float time);
    float storm_ = 0;  // this frame's dust storm (0 .. 1)
    void drawStormDust(float time);
    // Lights and marks (phase 6): brief flashes (muzzles, hits), bullet marks, window lights
    struct Flash { Vector3 p, col; float r, k; double born; float dur; };
    std::vector<Flash> flashes_;
    struct Decal { Vector3 p, n; float size; double born; };
    std::vector<Decal> decals_;
    std::vector<Vector3> windowLights_;  // in front of the lit windows
    void shotLanded(const World& w, int gun, Vector3 end, Vector3 dir, bool onPlayer);
    void blastFx(Vector3 at, bool big);
    void gatherLights(const World& w);
    void drawDecals();
    void drawDoom(const World& w, float time);
    void drawSurvival(const World& w, float time);  // the incoming world, falling rocks, blasts
    void drawPumps(const World& w, float time);      // pumpjacks
    void drawDecor(const World& w, float time, bool shadow);  // city lamps, landing pads, farms, statues
    void drawDomes(const World& w);                  // glass domes (see-through, drawn with the glass)
    void drawCracks(const World& w, float open, int count, uint32_t seed);
};

class SpaceView {
public:
    ~SpaceView();
    void build(const Space& s);
    void render(const Space& s, int camMode, float time, bool showShip, float thrust, float dt);
    Camera3D camera{};
    bool built = false;
    float orbitYaw = 0;

private:
    std::vector<Texture2D> tex_;     // per body (0 = none)
    std::vector<Mesh> lumpy_;        // per body: moons and asteroids get their own shape
    std::vector<int> lumpyIndex_;
    struct Chunk { Vector3 dir; float speed, size, spin; int mesh; };
    std::vector<Chunk> chunks_;  // Mars, once the doomsday rocket has blown it apart
    Mesh ring_{};
    Texture2D ringTex_{}, diskTex_{}, moonTex_{};
    void clear();
};
