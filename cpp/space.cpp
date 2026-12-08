#include "space.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "rng.hpp"

namespace {
constexpr float PI = 3.14159265f;
constexpr float FOV = 1.2f;

enum Kind { MARS, MOON, SUN, EARTH, JUPITER, ASTEROID, BLACKHOLE };

float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float len(V3 a) { return std::sqrt(dot(a, a)); }
V3 norm(V3 a) { float l = len(a); return l > 0 ? a * (1 / l) : a; }

std::string distStr(float d) {
    char buf[32];
    if (d >= 1000) std::snprintf(buf, sizeof buf, "%.1fk", d / 1000);
    else std::snprintf(buf, sizeof buf, "%.0f", d);
    return buf;
}

const V3 kSunPos{-30000, 3000, 25000};
}  // namespace

Space::Space() {
    bodies_ = {
        {"Mars", MARS, {0, 0, 0}, 100},
        {"Phobos", MOON, {}, 7, 260, 0.05f, 0.3f, 0.05f},
        {"Deimos", MOON, {}, 4, 620, 0.02f, 2.1f, 0.03f},
        {"Sun", SUN, kSunPos, 1500},
        {"Earth", EARTH, {14000, -800, 22000}, 110},
        {"Jupiter", JUPITER, {-60000, -4000, -45000}, 1300},
        {"Black Hole", BLACKHOLE, {45000, 9000, -50000}, 600},
    };
    Rng r(4242);
    asteroidCount_ = 36;
    for (int i = 0; i < asteroidCount_; ++i) {
        Body b{"Asteroid", ASTEROID, {}, r.uni(3, 14), r.uni(1400, 2300), r.uni(0.004f, 0.01f), r.uni(0, 2 * PI),
               r.uni(-0.08f, 0.08f)};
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
    moveBodies();
}

void Space::moveBodies() {
    for (auto& b : bodies_) {
        if (b.orbitR <= 0) continue;
        float a = b.phase + clock_ * b.orbitSpeed;
        b.c = {std::cos(a) * b.orbitR, std::sin(a * 0.5f) * b.orbitR * b.tilt, std::sin(a) * b.orbitR};
    }
}

float Space::speed() const { return len(vel_); }

int Space::found() const {
    int n = 0;
    for (auto& b : bodies_) n += (b.kind != ASTEROID && b.found);
    return n;
}

std::vector<std::string> Space::foundNames() const {
    std::vector<std::string> out;
    for (auto& b : bodies_) if (b.kind != ASTEROID && b.found) out.push_back(b.name);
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
    pos_ = {std::sin(a) * 320, 60, std::cos(a) * 320};
    V3 to = norm(V3{0, 0, 0} - pos_);
    yaw_ = std::atan2(to.x, to.z) + 0.35f;
    pitch_ = std::asin(to.y);
}

void Space::update(float dt, const SpaceInput& in) {
    clock_ += dt;
    messageT -= dt;
    moveBodies();
    yaw_ = std::fmod(yaw_ + in.yaw * dt * 1.4f, 2 * PI);
    pitch_ = std::clamp(pitch_ + in.pitch * dt * 1.1f, -1.5f, 1.5f);
    V3 f{std::sin(yaw_) * std::cos(pitch_), std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_)};
    float sp = len(vel_);
    if (in.thrust != 0) vel_ = vel_ + f * (in.thrust * (25 + sp * 1.1f) * dt);
    if (in.brake) vel_ = vel_ * std::exp(-3.0f * dt);
    sp = len(vel_);
    if (sp > 6000) vel_ = vel_ * (6000 / sp);

    // The black hole pulls you in when you get close.
    for (auto& b : bodies_) {
        if (b.kind != BLACKHOLE) continue;
        V3 to = b.c - pos_;
        float d = len(to);
        if (d < b.r * 15) vel_ = vel_ + norm(to) * (b.r * b.r * 40 / (d * d) * dt * 60);
    }
    pos_ = pos_ + vel_ * dt;

    for (auto& b : bodies_) {
        V3 to = pos_ - b.c;
        float d = len(to);
        float discover = b.kind == SUN ? b.r * 8 : b.kind == BLACKHOLE ? b.r * 20 : b.r * 4 + 30;
        if (!b.found && b.kind != ASTEROID && d < discover) {
            b.found = true;
            say("Discovered: " + b.name);
        }
        if (b.kind == MARS && d < b.r + 1) {
            landed = true;
            say(len(vel_) > 300 ? "Hard landing on Mars!" : "Touchdown on Mars.");
            return;
        }
        if (b.kind == SUN && d < b.r * 1.6f) {
            pos_ = b.c + norm(to) * (b.r * 1.6f);
            vel_ = norm(to) * 200;
            say("Too hot! Shields pushed you back.");
        } else if (b.kind == BLACKHOLE && d < b.r) {
            say("Spaghettified! The ship rebuilt you near Mars.");
            std::string m = message;
            reset();
            message = m;
            messageT = 4;
            return;
        } else if (b.kind != BLACKHOLE && b.kind != SUN && d < b.r + 1) {
            pos_ = b.c + norm(to) * (b.r + 1.5f);
            vel_ = {};
            say("Bonk! You bumped into " + b.name + ".");
        }
    }
}

static RGB surface(const Body& b, V3 n, float spin) {
    // Rotate the normal around the Y axis to spin the planet.
    float cs = std::cos(spin), sn = std::sin(spin);
    V3 m{n.x * cs - n.z * sn, n.y, n.x * sn + n.z * cs};
    float lat = std::asin(std::clamp(m.y, -1.0f, 1.0f)), lon = std::atan2(m.z, m.x);
    switch (b.kind) {
        case MARS: {
            float k = std::sin(lon * 3 + std::sin(lat * 4) * 1.5f) * 0.5f + std::sin(lon * 7 + lat * 5) * 0.25f +
                      std::sin(lat * 9 - lon * 2) * 0.2f;
            RGB c{188, 92, 52};
            if (k > 0.35f) c = mix(c, RGB{105, 55, 38}, std::min(1.0f, (k - 0.35f) * 3));
            if (k < -0.4f) c = mix(c, RGB{218, 150, 100}, std::min(1.0f, (-0.4f - k) * 3));
            if (std::fabs(lat + 0.15f - 0.06f * std::sin(lon * 6)) < 0.03f && lon > -0.5f && lon < 0.9f) c = {90, 45, 30};
            float om = std::hypot(lat - 0.3f, lon + 1.8f);
            if (om < 0.13f) c = mix(RGB{215, 140, 95}, RGB{150, 80, 50}, om / 0.13f);
            if (std::fabs(lat) > 1.22f) c = {240, 235, 230};
            return c;
        }
        case EARTH: {
            float land = std::sin(lon * 2 + std::sin(lat * 3) * 2) + std::sin(lat * 5 + lon) * 0.5f;
            RGB c = land > 0.6f ? RGB{80, 120, 60} : RGB{30, 70, 160};
            float cloud = std::sin(lon * 5 + lat * 7 + spin * 3) * std::sin(lat * 11 - lon * 3);
            if (cloud > 0.45f) c = mix(c, RGB{240, 240, 245}, 0.8f);
            if (std::fabs(lat) > 1.25f) c = {235, 240, 245};
            return c;
        }
        case JUPITER: {
            float band = std::sin(lat * 14 + std::sin(lon * 3) * 0.3f);
            RGB c = mix(RGB{210, 180, 140}, RGB{160, 110, 80}, band * 0.5f + 0.5f);
            if (std::hypot((lat + 0.35f) * 2, lon - 1.0f) < 0.25f) c = {200, 90, 60};
            return c;
        }
        case SUN: return {255, 236, 190};
        default: {  // moons, asteroids
            float h = hash3(int(lat * 18), int(lon * 18), int(b.r * 10));
            RGB c{128, 112, 100};
            if (h > 0.82f) c = {90, 80, 72};
            return scale(c, 0.85f + 0.3f * std::sin(lat * 7 + lon * 5) * 0.5f);
        }
    }
}

void Space::render(Canvas& c, std::vector<TextSpan>& labels, bool showLabels) const {
    const int W = c.w, H = c.h;
    V3 f{std::sin(yaw_) * std::cos(pitch_), std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_)};
    V3 r = norm(cross(V3{0, 1, 0}, f));
    V3 u = cross(f, r);
    float tanHalf = std::tan(FOV / 2);
    const Body* bh = nullptr;
    for (auto& b : bodies_) if (b.kind == BLACKHOLE) bh = &b;
    V3 sunDirView = norm(kSunPos - pos_);

    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float sx = ((x + 0.5f) / W * 2 - 1) * tanHalf;
            float sy = (H / 2.0f - y - 0.5f) / (W / 2.0f) * tanHalf;
            V3 d = norm(f + r * sx + u * sy);

            float best = 1e30f;
            const Body* hit = nullptr;
            for (auto& b : bodies_) {
                if (b.kind == BLACKHOLE) continue;
                V3 oc = pos_ - b.c;
                float bb = dot(oc, d), cc = dot(oc, oc) - b.r * b.r;
                float disc = bb * bb - cc;
                if (disc <= 0) continue;
                float t = -bb - std::sqrt(disc);
                if (t > 0 && t < best) { best = t; hit = &b; }
            }

            // Black hole: shadow, glowing ring, bent starlight.
            V3 starDir = d;
            RGB bhGlow{};
            bool inShadow = false;
            if (bh) {
                V3 to = bh->c - pos_;
                float tc = dot(to, d);
                if (tc > 0 && tc < best) {
                    float b2 = std::sqrt(std::max(0.0f, dot(to, to) - tc * tc));
                    float rr = bh->r;
                    if (b2 < rr) inShadow = true;
                    float ring = std::exp(-std::pow((b2 - rr * 1.5f) / (rr * 0.22f), 2.0f)) +
                                 std::exp(-(b2 - rr) / (rr * 0.6f)) * 0.35f;
                    if (b2 >= rr) bhGlow = scale(RGB{255, 160, 70}, std::min(1.2f, ring));
                    if (b2 < rr * 8 && b2 >= rr) {
                        V3 perp = norm(d * tc - to);
                        starDir = norm(d + perp * (rr * 1.5f / b2) * 0.4f);
                    }
                }
            }

            RGB col;
            if (inShadow) {
                col = {0, 0, 0};
            } else if (hit) {
                V3 p = pos_ + d * best;
                V3 n = norm(p - hit->c);
                if (hit->kind == SUN) {
                    col = scale(surface(*hit, n, 0), 0.75f + 0.25f * -dot(n, d));
                } else {
                    V3 ls = norm(kSunPos - hit->c);
                    float light = std::max(0.0f, dot(n, ls));
                    float spin = clock_ * (hit->kind == MARS ? 0.03f : 0.1f);
                    col = scale(surface(*hit, n, spin), 0.06f + 0.94f * light);
                    if (hit->kind == EARTH && light < 0.05f && hash3(int(n.x * 60), int(n.y * 60), int(n.z * 60)) > 0.93f)
                        col = {230, 200, 120};  // city lights
                }
            } else {
                // stars
                float h = hash3(int(std::floor(starDir.x * 140)), int(std::floor(starDir.y * 140)), int(std::floor(starDir.z * 140)));
                col = {2, 2, 6};
                if (h > 0.996f) {
                    float k = (h - 0.996f) * 250;
                    col = scale(h > 0.9993f ? RGB{255, 220, 200} : RGB{220, 225, 255}, 0.4f + 0.6f * k);
                }
                // faint milky band
                float band = std::exp(-std::pow(starDir.y * 4 + starDir.x * 1.5f, 2.0f));
                col = add(col, scale(RGB{30, 25, 40}, band * 0.6f));
            }

            // Atmosphere rims
            for (auto& b : bodies_) {
                if (b.kind != MARS && b.kind != EARTH) continue;
                V3 to = b.c - pos_;
                float tc = dot(to, d);
                if (tc <= 0 || (hit && hit != &b && best < tc)) continue;
                float b2 = std::sqrt(std::max(0.0f, dot(to, to) - tc * tc));
                float edge = (b2 - b.r * 0.97f) / (b.r * 0.08f);
                if (edge > 0 && edge < 1) {
                    RGB haze = b.kind == MARS ? RGB{230, 150, 120} : RGB{110, 160, 255};
                    float lit = std::max(0.15f, dot(norm(d * tc - to), norm(kSunPos - b.c)) * 0.5f + 0.5f);
                    col = add(col, scale(haze, (1 - edge) * 0.5f * lit));
                }
            }

            // Sun glare
            float cs = dot(d, sunDirView);
            if (cs > 0.98f) col = add(col, scale(RGB{255, 230, 180}, std::pow((cs - 0.98f) / 0.02f, 6.0f) * 0.7f));
            col = add(col, bhGlow);
            c.set(x, y, col);
        }
    }

    // Crosshair
    for (int k = 2; k <= 3; ++k) {
        RGB w{200, 230, 255};
        c.set(W / 2 + k, H / 2, w); c.set(W / 2 - k, H / 2, w); c.set(W / 2, H / 2 + k, w); c.set(W / 2, H / 2 - k, w);
    }

    if (!showLabels) return;
    for (auto& b : bodies_) {
        if (b.kind == ASTEROID) continue;
        V3 to = b.c - pos_;
        float z = dot(to, f);
        if (z <= 0) continue;
        float px = (dot(to, r) / z / tanHalf + 1) * W / 2;
        float py = H / 2.0f - dot(to, u) / z / tanHalf * W / 2;
        float rad = b.r / z / tanHalf * W / 2;
        if (px < -rad || px > W + rad || py < -rad || py > H + rad) continue;
        std::string name = (b.kind == BLACKHOLE && !b.found) ? "???" : b.name;
        std::string text = name + " " + distStr(std::max(0.0f, len(to) - b.r));
        int row = int((py + std::max(rad, 1.0f) + 2) / 2);
        int col = int(px) - int(text.size()) / 2;
        if (row >= 0 && row < (H + 1) / 2)
            labels.push_back({row, std::clamp(col, 0, std::max(0, W - int(text.size()))), text,
                              b.found ? RGB{255, 220, 120} : RGB{180, 190, 210}});
        if (rad < 1.5f) c.set(int(px), int(py), b.kind == BLACKHOLE ? RGB{255, 160, 70} : RGB{255, 255, 255});
    }
}
