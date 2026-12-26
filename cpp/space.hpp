#pragma once
// Explore Space: the flight simulation (drawing lives in scene_space.cpp).
// Mars, Phobos and Deimos, the Sun, a black hole far away, and a handful of
// planets generated at random every time you launch.
#include <cstdint>
#include <string>
#include <vector>

struct V3 {
    float x = 0, y = 0, z = 0;
    V3 operator+(V3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(V3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(float k) const { return {x * k, y * k, z * k}; }
};

struct SpaceInput { float thrust = 0, yaw = 0, pitch = 0; bool brake = false, assist = true; };

enum BodyKind { BODY_MARS, BODY_MOON, BODY_SUN, BODY_PLANET, BODY_ASTEROID, BODY_BLACKHOLE };
enum PlanetStyle { STYLE_ROCKY, STYLE_GAS, STYLE_ICE, STYLE_LAVA, STYLE_OCEAN, STYLE_COUNT };
// Kinds of star: our Sun, and the ones the other systems have.
enum StarKind { STAR_SOL, STAR_RED_DWARF, STAR_BLUE_GIANT, STAR_BINARY, STAR_WHITE_DWARF, STAR_NEUTRON, STAR_KINDS };

// A star system you can warp to. Sol (Mars, its moons, the black hole) is
// always first; the others are generated from the trip's seed.
struct StarSystem {
    std::string name;
    int kind = STAR_SOL;
    uint32_t seed = 0;
    float star[3] = {1.15f, 1.08f, 0.98f};  // starlight
    float sky[3] = {1, 1, 1};               // the nebula's tint
    const char* blurb() const;              // what kind of star (English; tr() it)
};
std::vector<StarSystem> starSystems(uint32_t tripSeed);  // Sol, then 5 others

struct Body {
    std::string name;
    int kind;
    V3 c;
    float r;
    float orbitR = 0, orbitSpeed = 0, phase = 0, tilt = 0;
    bool found = false;
    float col[3] = {1, 0.96f, 0.84f};  // stars: their colour
    int star = STAR_SOL;               // stars: their kind
    // procedural planets
    int style = STYLE_ROCKY;
    uint32_t seed = 0;
    bool ring = false;
    float spin = 0.02f;  // radians per second
};

class Space {
public:
    explicit Space(uint32_t planetSeed, int system = 0);
    int system() const { return system_; }
    const StarSystem& info() const { return info_; }
    void reset();
    void update(float dt, const SpaceInput& in);
    void autopilot(float dt);  // slow orbit for the menu background
    void steer(float dyaw, float dpitch);  // mouse look

    bool landed = false;  // flew into a world you can stand on
    int landedOn = -1;    // which body
    float landLat = 0, landLon = 0;  // where on it (degrees)
    bool marsGone = false;           // blown apart by the doomsday rocket
    // The doomsday rocket, seen from space: it climbs out of Mars and blows up.
    static constexpr float kDoomBlow = 12;
    int doomRate = 1;                // 0 never, 1 sometimes, 2 often
    float doomT = -1;                // seconds since lift-off (-1: none)
    float breakT = -1;               // seconds since Mars broke apart (-1: still whole)
    V3 doomDir{0, 1, 0};             // where on Mars it lifted off
    V3 doomPos() const;              // where the rocket is
    void shatterMars(float since);   // Mars is rubble, and has been for `since` seconds
    void launchFrom(int body);       // start next to this body (one you took off from)
    int find(int kind, uint32_t seed) const;  // a body by kind and seed (-1: none)
    void markFound(const std::vector<std::string>& names);
    std::string message;
    float messageT = 0;

    float speed() const;
    int found() const;
    std::vector<std::string> foundNames() const;
    int total() const;
    std::string nearestInfo() const;

    const std::vector<Body>& bodies() const { return bodies_; }
    V3 pos() const { return pos_; }
    V3 forward() const;
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    float clock() const { return clock_; }
    V3 sunPos() const;  // the main star

private:
    std::vector<Body> bodies_;
    uint32_t seed_ = 0;
    int system_ = 0;
    StarSystem info_;
    int start_ = -1;  // where you arrive in another system
    bool doomRolled_ = false;
    float doomIn_ = -1;
    void stepDoom(float dt);
    V3 pos_, vel_;
    float yaw_ = 0, pitch_ = 0, clock_ = 0;
    void say(const std::string& s) { message = s; messageT = 4; }
    void moveBodies();
};

std::string distStr(float d);
