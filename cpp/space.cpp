#include "i18n.hpp"
#include "space.hpp"
#include "world.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <cstdio>

#include "rng.hpp"

namespace {
constexpr float PI = 3.14159265f;

float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float len(V3 a) { return std::sqrt(dot(a, a)); }
V3 norm(V3 a) { float l = len(a); return l > 0 ? a * (1 / l) : a; }

const V3 kSunPos{-30000, 3000, 25000};

}  // namespace

std::string distStr(float d) {
    char buf[32];
    if (d >= 1000) std::snprintf(buf, sizeof buf, "%.1fk", d / 1000);
    else std::snprintf(buf, sizeof buf, "%.0f", d);
    return buf;
}

V3 Space::sunPos() { return kSunPos; }

Space::Space(uint32_t planetSeed) : seed_(planetSeed) {
    bodies_ = {
        {"Mars", BODY_MARS, {0, 0, 0}, 100},
        {"Phobos", BODY_MOON, {}, 7, 260, 0.05f, 0.3f, 0.05f},
        {"Deimos", BODY_MOON, {}, 4, 620, 0.02f, 2.1f, 0.03f},
        {"Sun", BODY_SUN, kSunPos, 1500},
        {"Black Hole", BODY_BLACKHOLE, {45000, 9000, -50000}, 600},
    };
    bodies_[0].spin = 0.01f;
    bodies_[1].seed = 11;
    bodies_[2].seed = 22;

    // Procedurally generated planets, scattered around the system.
    Rng r(planetSeed);
    int count = r.range(5, 7);
    for (int i = 0; i < count; ++i) {
        Body p;
        p.kind = BODY_PLANET;
        p.style = r.range(0, STYLE_COUNT - 1);
        p.seed = uint32_t(r.next());
        p.name = globeName(p.seed);  // the same name a surface game works out from the seed
        p.r = p.style == STYLE_GAS ? r.uni(700, 1500) : r.uni(120, 450);
        p.ring = p.style == STYLE_GAS ? r.range(0, 1) == 1 : r.range(0, 4) == 0;
        p.spin = r.uni(0.01f, 0.05f);
        float ang = (i + r.uni(0.1f, 0.9f)) / count * 2 * PI, dist = r.uni(9000, 55000);
        p.c = {std::cos(ang) * dist, r.uni(-4000, 4000), std::sin(ang) * dist};
        bodies_.push_back(p);
    }

    Rng ar(4242);
    for (int i = 0; i < 36; ++i) {
        Body b{"Asteroid", BODY_ASTEROID, {}, ar.uni(3, 14), ar.uni(1400, 2300), ar.uni(0.004f, 0.01f), ar.uni(0, 2 * PI),
               ar.uni(-0.08f, 0.08f)};
        b.seed = uint32_t(100 + i);
        bodies_.push_back(b);
    }
    reset();
}

static float sunSideAngle() { return std::atan2(kSunPos.x, kSunPos.z); }

void Space::reset() {
    float a = sunSideAngle() + 0.9f;  // mostly day side, with the sunset line in view
    pos_ = {std::sin(a) * 330, 30, std::cos(a) * 330};
    vel_ = {};
    yaw_ = a + PI;  // face Mars
    pitch_ = -0.08f;
    landed = false;
    landedOn = -1;
    moveBodies();
}

int Space::find(int kind, uint32_t seed) const {
    for (size_t i = 0; i < bodies_.size(); ++i)
        if (bodies_[i].kind == kind && (kind == BODY_MARS || bodies_[i].seed == seed)) return int(i);
    return -1;
}

void Space::launchFrom(int i) {
    reset();
    if (i <= 0 || size_t(i) >= bodies_.size()) return;  // Mars: the usual start
    const Body& b = bodies_[size_t(i)];
    V3 out = norm(sunPos() - b.c);  // start on the sunny side, looking back at the world you left
    pos_ = b.c + out * (b.r * 2.2f + 25);
    V3 to = norm(b.c - pos_);
    yaw_ = std::atan2(to.x, to.z) + 0.35f;
    pitch_ = std::asin(std::clamp(to.y, -1.0f, 1.0f));
    bodies_[size_t(i)].found = true;
}

void Space::markFound(const std::vector<std::string>& names) {
    for (auto& b : bodies_)
        if (std::find(names.begin(), names.end(), b.name) != names.end()) b.found = true;
}

void Space::moveBodies() {
    for (auto& b : bodies_) {
        if (b.orbitR <= 0) continue;
        float a = b.phase + clock_ * b.orbitSpeed;
        b.c = {std::cos(a) * b.orbitR, std::sin(a * 0.5f) * b.orbitR * b.tilt, std::sin(a) * b.orbitR};
    }
}

V3 Space::forward() const {
    return {std::sin(yaw_) * std::cos(pitch_), std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_)};
}

float Space::speed() const { return len(vel_); }

int Space::total() const {
    int n = 0;
    for (auto& b : bodies_) n += b.kind != BODY_ASTEROID;
    return n;
}

int Space::found() const {
    int n = 0;
    for (auto& b : bodies_) n += (b.kind != BODY_ASTEROID && b.found);
    return n;
}

std::vector<std::string> Space::foundNames() const {
    std::vector<std::string> out;
    for (auto& b : bodies_) if (b.kind != BODY_ASTEROID && b.found) out.push_back(b.name);
    return out;
}

std::string Space::nearestInfo() const {
    const Body* best = nullptr;
    float bd = 1e30f;
    for (auto& b : bodies_) {
        float d = len(b.c - pos_) - b.r;
        if (d < bd) { bd = d; best = &b; }
    }
    if (!best) return "";
    return best->name + " " + distStr(std::max(0.0f, bd));
}

void Space::autopilot(float dt) {
    clock_ += dt;
    moveBodies();
    float a = sunSideAngle() + 0.8f + std::sin(clock_ * 0.05f) * 0.5f;
    pos_ = {std::sin(a) * 300, 50, std::cos(a) * 300};
    V3 to = norm(V3{0, 0, 0} - pos_);
    yaw_ = std::atan2(to.x, to.z) + 0.3f;
    pitch_ = std::asin(to.y);
}

V3 Space::doomPos() const {
    float t = std::clamp(doomT, 0.0f, kDoomBlow);
    return bodies_[0].c + doomDir * (bodies_[0].r + 1 + 1.2f * t * t + 2 * t);
}

void Space::shatterMars(float since) {
    marsGone = true;
    breakT = since;
    doomT = -1;
    doomIn_ = -1;
}

void Space::stepDoom(float dt) {
    if (!doomRolled_) {  // will it happen this time?
        doomRolled_ = true;
        Rng r(seed_ ^ uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()));
        if (!marsGone && doomRate > 0 && r.uni() < (doomRate == 2 ? 0.7f : 0.2f)) doomIn_ = r.uni(40, 120);
        if (const char* e = std::getenv("MARTIAN_SEAS_DOOM")) if (!marsGone) doomIn_ = std::max(0.1f, float(std::atof(e)));
    }
    if (breakT >= 0) breakT += dt;
    if (doomIn_ > 0 && (doomIn_ -= dt) <= 0) {
        // lift off from the side of Mars you can see, a little off to one side
        V3 to = norm(pos_ - bodies_[0].c);
        V3 side = norm(V3{-to.z, 0, to.x});
        doomDir = norm(to + side * 0.5f + V3{0, 0.3f, 0});
        doomT = 0;
        say(tr("A giant rocket is lifting off from Mars!"));
    }
    if (doomT >= 0) {
        doomT += dt;
        if (doomT >= kDoomBlow) {
            shatterMars(0);
            say(tr("The rocket exploded - Mars is breaking apart!"));
        }
    }
}

void Space::steer(float dyaw, float dpitch) {
    yaw_ = std::fmod(yaw_ + dyaw, 2 * PI);
    pitch_ = std::clamp(pitch_ + dpitch, -1.5f, 1.5f);
}

void Space::update(float dt, const SpaceInput& in) {
    clock_ += dt;
    messageT -= dt;
    moveBodies();
    stepDoom(dt);
    yaw_ = std::fmod(yaw_ + in.yaw * dt * 1.4f, 2 * PI);
    pitch_ = std::clamp(pitch_ + in.pitch * dt * 1.1f, -1.5f, 1.5f);
    V3 f = forward();
    float sp = len(vel_);
    if (in.thrust != 0) vel_ = vel_ + f * (in.thrust * (25 + sp * 1.1f) * dt);
    if (in.brake) vel_ = vel_ * std::exp(-3.0f * dt);
    // Flight assist: the ship's momentum slowly swings round to where it points.
    if (in.assist) {
        float cur = len(vel_);
        V3 want = f * cur;
        float k = std::min(1.0f, 1.6f * dt);
        vel_ = vel_ + (want - vel_) * k;
    }
    sp = len(vel_);
    if (sp > 6000) vel_ = vel_ * (6000 / sp);

    // The black hole pulls you in when you get close.
    for (auto& b : bodies_) {
        if (b.kind != BODY_BLACKHOLE) continue;
        V3 to = b.c - pos_;
        float d = len(to);
        if (d < b.r * 15) vel_ = vel_ + norm(to) * (b.r * b.r * 40 / (d * d) * dt * 60);
    }
    pos_ = pos_ + vel_ * dt;

    for (auto& b : bodies_) {
        V3 to = pos_ - b.c;
        float d = len(to);
        float discover = b.kind == BODY_SUN ? b.r * 8 : b.kind == BODY_BLACKHOLE ? b.r * 20 : b.r * 4 + 30;
        if (!b.found && b.kind != BODY_ASTEROID && d < discover) {
            b.found = true;
            say(trf("Discovered: {0}", {b.name}));
        }
        bool landable = b.kind == BODY_MARS || b.kind == BODY_MOON || (b.kind == BODY_PLANET && b.style != STYLE_GAS);
        if (landable && d < b.r + 1) {
            if (b.kind == BODY_MARS && marsGone) {
                pos_ = b.c + norm(to) * (b.r + 3);
                vel_ = norm(to) * 40;
                say(tr("Mars is rubble - there is nowhere to land."));
                continue;
            }
            landed = true;
            landedOn = int(&b - &bodies_[0]);
            V3 n = norm(to);
            landLat = std::asin(std::clamp(n.y, -1.0f, 1.0f)) * 180 / PI;
            landLon = std::atan2(n.z, n.x) * 180 / PI;
            say(trf(len(vel_) > 300 ? "Hard landing on {0}!" : "Touchdown on {0}.", {b.name}));
            return;
        }
        if (b.kind == BODY_PLANET && b.style == STYLE_GAS && d < b.r + 1) {
            pos_ = b.c + norm(to) * (b.r + 4);
            vel_ = norm(to) * 120;
            say(trf("{0} is a gas giant - there's no ground to land on!", {b.name}));
            continue;
        }
        if (b.kind == BODY_SUN && d < b.r * 1.6f) {
            pos_ = b.c + norm(to) * (b.r * 1.6f);
            vel_ = norm(to) * 200;
            say(tr("Too hot! Shields pushed you back."));
        } else if (b.kind == BODY_BLACKHOLE && d < b.r) {
            say(tr("Spaghettified! The ship rebuilt you near Mars."));
            std::string m = message;
            reset();
            message = m;
            messageT = 4;
            return;
        } else if (b.kind != BODY_BLACKHOLE && b.kind != BODY_SUN && d < b.r + 1) {
            pos_ = b.c + norm(to) * (b.r + 1.5f);
            vel_ = {};
            say(trf("Bonk! You bumped into {0}.", {b.name}));
        }
    }
}
