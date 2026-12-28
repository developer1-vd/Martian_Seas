#pragma once
// Character animation: follows one player over time (position, facing, shots,
// hits, jumps) and turns it into an AstroPose for drawAstronaut.
// It only looks at what every client knows about a player, so remote players
// animate the same way as your own.
#include "models.hpp"
#include "world.hpp"

class Animator {
public:
    // ground: the ground height under the player. Call once per frame.
    void update(const Player& p, float ground, float dt);
    // Fill the animated part of a pose.
    void apply(AstroPose& pose) const;

    // Where a dead player lies (they stay put until they respawn).
    bool lying() const { return deadT_ >= 0 && deadT_ < kGone; }
    float deadTime() const { return deadT_; }    // seconds since going down (< 0 alive)
    float spawnTime() const { return spawnT_; }  // seconds since coming (back) in
    static constexpr float kGone = 2.9f;         // a knocked-out body has turned to light by now
    float deadX = 0, deadY = 0, deadZ = 0, deadA = 0;

private:
    bool init_ = false, wasAlive_ = false;
    float x_ = 0, y_ = 0, z_ = 0, a_ = 0;
    float vx_ = 0, vy_ = 0, vz_ = 0, speed_ = 0;
    float gait_ = 0, moving_ = 0, run_ = 0, legYaw_ = 0, lean_ = 0, bank_ = 0, turn_ = 0;
    float air_ = 0, airTime_ = 0, fallSpeed_ = 0, land_ = 0;
    float recoil_ = 0, ready_ = 1, sinceShot_ = 9, flinch_ = 0, idle_ = 0;
    float lastFlash_ = 0, lastHurt_ = 0;
    float deadT_ = -1;
    float glide_ = 0;
    float melee_ = 0;
    float spawnT_ = 99;
};
