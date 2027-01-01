#include "anim.hpp"

#include <algorithm>
#include <cmath>

namespace {
float approach(float v, float target, float dt, float tau) { return v + (target - v) * (1 - std::exp(-dt / tau)); }
float sstep(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
}  // namespace

void Animator::update(const Player& p, float ground, float dt) {
    dt = std::clamp(dt, 0.0f, 0.1f);
    if (!p.alive) {
        if (wasAlive_) { deadT_ = 0; deadX = x_; deadY = y_; deadZ = z_; deadA = a_; }
        else if (deadT_ >= 0) deadT_ += dt;
        wasAlive_ = false;
        return;
    }
    bool teleported = std::hypot(p.x - x_, p.y - y_) > 3 || std::fabs(p.z - z_) > 6;
    if (!wasAlive_) spawnT_ = 0;  // just (re)spawned: the beam-in plays
    else spawnT_ += dt;
    if (!init_ || !wasAlive_ || teleported) {
        x_ = p.x; y_ = p.y; z_ = p.z; a_ = p.a;
        vx_ = vy_ = vz_ = speed_ = 0;
        moving_ = run_ = air_ = land_ = recoil_ = flinch_ = idle_ = 0;
        lastFlash_ = p.flash; lastHurt_ = p.hurt;
        init_ = true;
    }
    wasAlive_ = true;
    deadT_ = -1;
    if (dt <= 0) return;

    // velocity from movement (smoothed: network updates arrive in steps)
    float rvx = (p.x - x_) / dt, rvy = (p.y - y_) / dt, rvz = (p.z - z_) / dt;
    x_ = p.x; y_ = p.y; z_ = p.z;
    bool seated = p.vehicle >= 0;
    if (seated) rvx = rvy = 0;
    vx_ = approach(vx_, rvx, dt, 0.09f);
    vy_ = approach(vy_, rvy, dt, 0.09f);
    vz_ = approach(vz_, rvz, dt, 0.06f);
    float speed = std::hypot(vx_, vy_);
    speed_ = speed;
    float dA = wrapAngle(p.a - a_);
    a_ = p.a;
    turn_ = approach(turn_, dA / dt, dt, 0.12f);

    // where we move, in the body's frame (+ side = to the right)
    float c = std::cos(p.a), s = std::sin(p.a);
    float fwd = vx_ * c + vy_ * s, side = -vx_ * s + vy_ * c;
    float dir = std::atan2(side, fwd);
    bool back = std::fabs(dir) > 1.95f;                      // backpedalling: legs face forward, gait runs backwards
    float legDir = back ? wrapAngle(dir - PI) : dir;
    float wantYaw = speed > 0.3f ? std::clamp(legDir, -1.15f, 1.15f) * 0.8f : 0.0f;
    legYaw_ = approach(legYaw_, wantYaw, dt, 0.12f);

    // on the ground or in the air (a little hysteresis so bumps don't count)
    bool onGround = seated || p.z <= ground + 0.04f;
    if (onGround) {
        if (air_ > 0.5f && airTime_ > 0.15f) land_ = std::max(land_, std::clamp(fallSpeed_ / 7.0f, 0.25f, 1.0f));
        airTime_ = 0;
    } else {
        airTime_ += dt;
        fallSpeed_ = std::max(0.0f, -vz_);
    }
    bool inAir = !onGround && (airTime_ > 0.1f || p.z - ground > 0.3f || p.thrusting || p.gliding);
    air_ = approach(air_, inAir ? 1.0f : 0.0f, dt, inAir ? 0.07f : 0.04f);
    land_ = std::max(0.0f, land_ - dt * 2.8f);

    // gait: the phase follows the ground covered along the legs, so feet stay planted
    float runT = sstep(1.0f, 2.5f, speed);
    run_ = approach(run_, runT, dt, 0.15f);
    float stride = 0.62f + (1.45f - 0.62f) * run_;
    float along = fwd * std::cos(legYaw_) + side * std::sin(legYaw_);  // negative when backpedalling
    float stepTurn = (speed < 0.4f && std::fabs(turn_) > 1.2f) ? std::fabs(turn_) * 0.3f : 0.0f;  // shuffle when turning on the spot
    if (air_ < 0.5f && !seated) gait_ += (along + stepTurn) / stride * 2 * PI * dt;
    if (speed < 0.05f && stepTurn == 0 && moving_ > 0.02f && air_ < 0.5f && !seated) {
        // stopping: finish the step so the feet come together instead of sliding
        float target = std::round(gait_ / PI) * PI;
        gait_ += std::clamp(target - gait_, -dt * 7, dt * 7);
    }
    gait_ = std::fmod(gait_, 2 * PI * 64);
    float movingT = (seated || air_ > 0.5f) ? 0.0f : std::max(sstep(0.05f, 0.7f, speed), stepTurn > 0 ? 0.45f : 0.0f);
    moving_ = approach(moving_, movingT, dt, 0.1f);

    // lean into the run, back when backpedalling, into turns and strafes
    float leanT = back ? -0.07f * runT : 0.17f * runT * std::clamp(fwd / 3.0f, 0.0f, 1.0f);
    lean_ = approach(lean_, seated ? 0.0f : leanT, dt, 0.18f);
    float bankT = std::clamp(-turn_ * speed * 0.035f + (side / 3.4f) * 0.08f, -0.3f, 0.3f);
    if (p.gliding) bankT = std::clamp(-turn_ * 0.25f, -0.6f, 0.6f);
    bank_ = approach(bank_, seated ? 0.0f : bankT, dt, 0.2f);

    // shots and hits
    if (p.flash > lastFlash_ + 0.01f) { recoil_ = 1; sinceShot_ = 0; }
    lastFlash_ = p.flash;
    recoil_ *= std::exp(-dt * 11);
    melee_ = p.meleeT > 0 ? std::clamp(1 - p.meleeT / 0.35f, 0.0f, 1.0f) : 0.0f;
    sinceShot_ += dt;
    float readyT = (sinceShot_ < 1.2f || run_ < 0.5f || air_ > 0.5f) ? 1.0f : 0.0f;  // gun lowered while running, up to shoot
    ready_ = approach(ready_, readyT, dt, readyT > ready_ ? 0.05f : 0.35f);
    if (p.hurt > lastHurt_ + 0.05f) flinch_ = 1;
    lastHurt_ = p.hurt;
    flinch_ = std::max(0.0f, flinch_ - dt * 4);

    idle_ = (moving_ < 0.05f && air_ < 0.1f) ? std::min(1.0f, idle_ + dt * 0.4f) : std::max(0.0f, idle_ - dt * 3);
    glide_ = approach(glide_, p.gliding ? -p.pitch : 0.0f, dt, 0.2f);
}

void Animator::apply(AstroPose& q) const {
    q.gait = gait_;
    q.moving = moving_;
    q.run = run_;
    q.legYaw = legYaw_;
    q.lean = lean_;
    q.bank = bank_;
    q.air = air_;
    q.rise = vz_;
    q.land = land_;
    q.recoil = recoil_;
    q.melee = melee_;
    q.ready = ready_;
    q.flinch = flinch_;
    q.idle = idle_;
    q.dead = deadT_;
    q.spawn = spawnT_ < 1.0f ? spawnT_ : -1.0f;
    q.glide = glide_;
}
