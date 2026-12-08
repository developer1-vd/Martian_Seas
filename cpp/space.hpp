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

struct Body {
    std::string name;
    int kind;
    V3 c;
    float r;
    float orbitR = 0, orbitSpeed = 0, phase = 0, tilt = 0;
    bool found = false;
    // procedural planets
    int style = STYLE_ROCKY;
    uint32_t seed = 0;
    bool ring = false;
    float spin = 0.02f;  // radians per second
};

class Space {
public:
    explicit Space(uint32_t planetSeed);
    void reset();
    void update(float dt, const SpaceInput& in);
    void autopilot(float dt);  // slow orbit for the menu background
    void steer(float dyaw, float dpitch);  // mouse look

    bool landed = false;  // flew into Mars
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
    static V3 sunPos();

private:
    std::vector<Body> bodies_;
    V3 pos_, vel_;
    float yaw_ = 0, pitch_ = 0, clock_ = 0;
    void say(const std::string& s) { message = s; messageT = 4; }
    void moveBodies();
};

std::string distStr(float d);
