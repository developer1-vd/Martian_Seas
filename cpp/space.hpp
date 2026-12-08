#pragma once
// Explore Space: fly a ship around Mars, its moons, and further out.
#include <string>
#include <vector>

#include "terminal.hpp"

struct V3 {
    float x = 0, y = 0, z = 0;
    V3 operator+(V3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(V3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(float k) const { return {x * k, y * k, z * k}; }
};

struct SpaceInput { float thrust = 0, yaw = 0, pitch = 0; bool brake = false; };

struct Body {
    std::string name;
    int kind;
    V3 c;
    float r;
    float orbitR = 0, orbitSpeed = 0, phase = 0, tilt = 0;
    bool found = false;
};

class Space {
public:
    Space();
    void reset();
    void update(float dt, const SpaceInput& in);
    void autopilot(float dt);  // slow orbit for the menu background
    void render(Canvas& c, std::vector<TextSpan>& labels, bool showLabels) const;

    bool landed = false;   // flew into Mars
    std::string message;
    float messageT = 0;
    float speed() const;
    int found() const;
    std::vector<std::string> foundNames() const;
    int total() const { return int(bodies_.size()) - asteroidCount_; }
    std::string nearestInfo() const;

private:
    std::vector<Body> bodies_;
    int asteroidCount_ = 0;
    V3 pos_, vel_;
    float yaw_ = 0, pitch_ = 0, clock_ = 0;
    void say(const std::string& s) { message = s; messageT = 4; }
    void moveBodies();
};
