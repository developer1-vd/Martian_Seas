// Models built in code. Each part is a unit cube / cylinder / sphere that is
// scaled, rotated and moved into place, then lit by the scene shader.
#include "models.hpp"

#include <cmath>

namespace {

constexpr Color SUIT{236, 234, 228, 255}, SUIT_DARK{170, 170, 172, 255}, JOINT{120, 122, 128, 255};
constexpr Color VISOR{255, 190, 70, 255}, BOOT{88, 84, 80, 255}, PACK{205, 205, 200, 255};

// A part placed in a parent frame.
struct Rig {
    Matrix base;
    Matrix at(Vector3 pos, Vector3 size, Vector3 rot = {0, 0, 0}) const {
        return MatrixMultiply(TRS(pos, rot, size), base);
    }
    void box(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.25f) const {
        gfx.draw(gfx.cube, at(pos, size, rot), c, emissive, spec);
    }
    // well rounded box (padded suit parts, tyres, packs)
    void soft(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.25f) const {
        gfx.draw(gfx.cubeSoft, at(pos, size, rot), c, emissive, spec);
    }
    // nearly a capsule (arms and legs)
    void limb(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.25f) const {
        gfx.draw(gfx.limb, at(pos, size, rot), c, emissive, spec);
    }
    void ball(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.35f) const {
        gfx.draw(gfx.sphereLow, at(pos, Vector3Scale(size, 0.5f), rot), c, emissive, spec);
    }
    void ballHi(Vector3 pos, Vector3 size, Color c, float emissive = 0, float spec = 0.5f) const {
        gfx.draw(gfx.sphere, at(pos, Vector3Scale(size, 0.5f)), c, emissive, spec);
    }
    // Cylinder centred on pos, along local Y before rotation; size = (diameter, length, diameter).
    void cyl(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.3f) const {
        Matrix m = MatrixMultiply(MatrixTranslate(0, -0.5f, 0), MatrixScale(size.x * 0.5f, size.y, size.z * 0.5f));
        m = MatrixMultiply(m, MatrixRotateXYZ(rot));
        m = MatrixMultiply(m, MatrixTranslate(pos.x, pos.y, pos.z));
        gfx.draw(gfx.cylinder, MatrixMultiply(m, base), c, emissive, spec);
    }
    // A child frame (for limbs): rotate around a joint.
    Rig child(Vector3 joint, Vector3 rot) const {
        return {MatrixMultiply(MatrixMultiply(MatrixRotateXYZ(rot), MatrixTranslate(joint.x, joint.y, joint.z)), base)};
    }
};

void flame(const Rig& r, Vector3 pos, float len, float t) {
    float f = 0.85f + 0.15f * std::sin(t * 60) + 0.1f * std::sin(t * 37);
    r.ball({pos.x, pos.y - len * 0.5f * f, pos.z}, {0.07f, len * f, 0.07f}, {255, 150, 40, 255}, {0, 0, 0}, 1);
    r.ball({pos.x, pos.y - len * 0.25f * f, pos.z}, {0.045f, len * 0.5f * f, 0.045f}, {255, 240, 200, 255}, {0, 0, 0}, 1);
}

}  // namespace

// ---------------------------------------------------------------------------
// Astronaut, about 1 unit tall, feet at the origin
// ---------------------------------------------------------------------------
void drawAstronaut(const AstroPose& p, Matrix base) {
    Rig body{base};
    float t = p.time;
    float swing = std::sin(p.walk * 3.0f) * 0.75f * p.moving;
    float bob = std::fabs(std::cos(p.walk * 3.0f)) * 0.03f * p.moving;
    Color suit = SUIT;
    if (p.hurt > 0) suit = {255, 150, 140, 255};
    float lean = p.gliding ? -1.25f : 0;  // lie flat when gliding (pitch the whole body forward)
    if (p.gliding) body = body.child({0, 0.55f, 0}, {0, 0, lean});
    if (p.gliding) body = Rig{MatrixMultiply(MatrixTranslate(0, -0.55f, 0), body.base)};
    if (p.seated) body = Rig{MatrixMultiply(MatrixTranslate(0, -0.3f, 0), body.base)};
    Rig hip = body.child({0, 0.46f + bob, 0}, {0, 0, 0});

    // legs
    for (int s = -1; s <= 1; s += 2) {
        float legRot = p.seated ? 1.45f : p.gliding ? 0.0f : p.airborne ? (s < 0 ? 0.35f : -0.15f) : swing * s;
        float spread = p.gliding ? 0.18f * s : 0;
        Rig thigh = hip.child({0, 0, 0.095f * s}, {spread, 0, legRot});
        thigh.limb({0, -0.12f, 0}, {0.13f, 0.24f, 0.13f}, suit);
        float knee = p.seated ? -1.4f : p.airborne ? -0.3f : -std::fmax(0.0f, -swing * s) * 0.8f;
        Rig shin = thigh.child({0, -0.23f, 0}, {0, 0, knee});
        shin.limb({0, -0.1f, 0}, {0.12f, 0.2f, 0.12f}, suit);
        shin.soft({0, -0.025f, 0}, {0.135f, 0.04f, 0.135f}, JOINT);
        shin.soft({0.03f, -0.2f, 0}, {0.18f, 0.07f, 0.13f}, BOOT);
    }
    // torso
    hip.soft({0, 0.0f, 0}, {0.2f, 0.1f, 0.3f}, JOINT);
    hip.soft({0, 0.17f, 0}, {0.22f, 0.27f, 0.32f}, suit);
    hip.box({0.111f, 0.2f, 0}, {0.01f, 0.1f, 0.14f}, {60, 64, 70, 255});           // chest panel
    hip.box({0.117f, 0.22f, -0.04f}, {0.008f, 0.025f, 0.025f}, {90, 220, 120, 255}, {0, 0, 0}, 1);
    hip.box({0.117f, 0.22f, 0.02f}, {0.008f, 0.025f, 0.025f}, {255, 90, 60, 255}, {0, 0, 0}, 1);
    hip.soft({0, 0.27f, 0}, {0.225f, 0.05f, 0.325f}, p.team);                     // team stripe
    // life support pack + jetpack
    hip.soft({-0.17f, 0.18f, 0}, {0.13f, 0.32f, 0.28f}, PACK);
    hip.box({-0.236f, 0.2f, 0}, {0.01f, 0.18f, 0.18f}, p.team);
    for (int s = -1; s <= 1; s += 2) {
        hip.cyl({-0.2f, 0.0f, 0.08f * s}, {0.07f, 0.09f, 0.07f}, {70, 70, 75, 255});
        if (p.thrusting) flame(hip, {-0.2f, -0.05f, 0.08f * s}, 0.35f, t + s);
    }
    // wingsuit membranes
    if (p.gliding) {
        Color wing = p.team;
        wing.a = 255;
        for (int s = -1; s <= 1; s += 2) {
            hip.box({0, 0.16f, 0.32f * s}, {0.26f, 0.015f, 0.36f}, wing, {0.04f * s, 0, 0});
        }
        hip.box({0, -0.25f, 0}, {0.22f, 0.012f, 0.3f}, wing);
    }
    // arms
    float aim = p.aimPitch;
    bool aiming = p.showGun && !p.gliding;
    for (int s = -1; s <= 1; s += 2) {
        Vector3 rot;
        if (p.gliding) rot = {-1.45f * s, 0, 0.1f};                     // spread wide
        else if (aiming && s > 0) rot = {0, 0, PI / 2 + aim};            // right arm holds the gun
        else if (aiming) rot = {0.0f, 0.55f, PI / 2 + aim - 0.1f};       // left arm supports it
        else rot = {0.08f * s, 0, -swing * s * 0.8f};
        Rig upper = hip.child({0, 0.27f, 0.2f * s}, rot);
        upper.limb({0, -0.11f, 0}, {0.11f, 0.22f, 0.11f}, suit);
        upper.soft({0, 0.0f, 0}, {0.13f, 0.06f, 0.13f}, p.team);
        Rig lower = upper.child({0, -0.21f, 0}, {0, 0, aiming ? 0.0f : 0.25f});
        lower.limb({0, -0.09f, 0}, {0.1f, 0.18f, 0.1f}, suit);
        lower.soft({0, -0.19f, 0}, {0.09f, 0.06f, 0.09f}, BOOT);  // glove
        if (aiming && s > 0) {
            // hand at the end of the arm; the gun points along the arm
            Rig hand = lower.child({0, -0.2f, 0}, {0, 0, -PI / 2});
            drawGunModel(p.gun, MatrixMultiply(MatrixScale(0.55f, 0.55f, 0.55f), hand.base), t);
        }
    }
    // helmet
    Rig head = hip.child({0.0f, 0.42f, 0}, {0, 0, p.gliding ? 1.0f : aim * 0.4f});
    head.ballHi({0, 0, 0}, {0.27f, 0.27f, 0.27f}, suit, 0, 0.5f);
    head.ballHi({0.045f, 0.0f, 0}, {0.2f, 0.18f, 0.22f}, VISOR, 0.15f, 1.0f);
    head.soft({0, -0.12f, 0}, {0.2f, 0.04f, 0.2f}, JOINT);
    head.cyl({-0.05f, 0.14f, 0.09f}, {0.012f, 0.12f, 0.012f}, JOINT);  // antenna
    head.ball({-0.05f, 0.2f, 0.09f}, {0.025f, 0.025f, 0.025f}, p.team, {0, 0, 0}, 0.8f);
    if (p.shield > 0) {
        Color sh{120, 200, 255, 255};
        body.ball({0, 0.55f, 0}, {0.03f, 0.03f, 0.03f}, sh, {0, 0, 0}, 1);
    }
}

// ---------------------------------------------------------------------------
// Guns: grip at the origin, barrel along +X
// ---------------------------------------------------------------------------
void drawGunModel(int gun, Matrix base, float t, float flash) {
    const GunInfo& g = kGuns[gun];
    Rig r{base};
    Color col{g.r, g.g, g.b, 255};
    Color dark{55, 56, 62, 255}, mid{105, 106, 112, 255};
    float len = 0.35f + std::fmin(g.range, 60.0f) / 60.0f * 0.35f;  // longer reach, longer gun
    if (gun == GUN_SCATTER) len = 0.42f;
    r.box({0.0f, -0.07f, 0}, {0.06f, 0.14f, 0.05f}, dark, {0, 0, -0.25f});  // grip
    r.box({len * 0.35f, 0.02f, 0}, {len * 0.9f, 0.09f, 0.07f}, mid);       // body
    r.box({len * 0.25f, 0.075f, 0}, {len * 0.5f, 0.02f, 0.045f}, col, {0, 0, 0}, g.laser ? 0.6f : 0);
    if (gun == GUN_SCATTER) {
        for (int s = -1; s <= 1; s += 2)
            r.cyl({len * 0.85f, 0.03f, 0.022f * s}, {0.04f, len * 0.6f, 0.04f}, dark, {0, 0, -PI / 2});
    } else if (gun == GUN_BLACKHOLE) {
        r.ballHi({len * 0.85f, 0.03f, 0}, {0.16f, 0.16f, 0.16f}, {30, 10, 50, 255});
        float k = 0.5f + 0.5f * std::sin(t * 4);
        r.ball({len * 0.85f, 0.03f, 0}, {0.19f, 0.03f, 0.19f}, {160, 80, 255, 255}, {0, t * 3, 0}, 0.7f + 0.3f * k);
    } else if (gun == GUN_OWNER) {
        r.cyl({len * 0.85f, 0.03f, 0}, {0.06f, len * 0.7f, 0.06f}, {255, 215, 40, 255}, {0, 0, -PI / 2}, 0.4f, 1.0f);
        for (int i = 0; i < 3; ++i)
            r.box({len * (0.6f + i * 0.15f), 0.03f, 0}, {0.02f, 0.1f, 0.1f}, {255, 240, 160, 255}, {t * 2 + i, 0, 0}, 0.9f);
    } else if (g.laser) {
        r.cyl({len * 0.8f, 0.03f, 0}, {0.045f, len * 0.6f, 0.045f}, dark, {0, 0, -PI / 2});
        r.cyl({len * 1.1f, 0.03f, 0}, {0.03f, 0.03f, 0.03f}, col, {0, 0, -PI / 2}, 1.0f);
        for (int i = 0; i < 3; ++i) r.cyl({len * (0.62f + i * 0.13f), 0.03f, 0}, {0.06f, 0.015f, 0.06f}, col, {0, 0, -PI / 2}, 0.8f);
    } else {
        r.cyl({len * 0.8f, 0.03f, 0}, {0.035f, len * 0.6f, 0.035f}, dark, {0, 0, -PI / 2});
    }
    if (gun == GUN_RAIL || gun == GUN_ION || gun == GUN_REGOLITH)
        r.cyl({len * 0.3f, 0.1f, 0}, {0.04f, 0.16f, 0.04f}, dark, {0, 0, -PI / 2});  // scope
    if (flash > 0) {
        Color fc = col;
        r.ball({len * 1.2f, 0.03f, 0}, {0.12f, 0.12f, 0.12f}, fc, {0, 0, 0}, 1);
        r.ball({len * 1.2f, 0.03f, 0}, {0.06f, 0.06f, 0.06f}, WHITE, {0, 0, 0}, 1);
    }
}

// ---------------------------------------------------------------------------
// Vehicles, centred on the origin, facing +X
// ---------------------------------------------------------------------------
Vector3 seatOffset(int kind, int seat) {
    switch (kind) {
        case VEH_ROVER: return {-0.05f, 0.42f, seat == 0 ? -0.22f : 0.22f};
        case VEH_SUV: return {seat < 2 ? 0.25f : -0.35f, 0.5f, (seat % 2 == 0) ? -0.25f : 0.25f};
        default: return {seat == 0 ? 0.1f : -0.3f, 0.3f, 0};
    }
}

static void wheel(const Rig& r, Vector3 pos, float rad, float width, float spin, float steer) {
    Rig w = r.child(pos, {0, steer, 0});
    Rig s = w.child({0, 0, 0}, {0, 0, -spin});
    // rounded tyre: a squashed ball for the sidewalls around a cylinder core
    s.ballHi({0, 0, 0}, {rad * 2, rad * 2, width * 1.15f}, {48, 46, 44, 255}, 0, 0.1f);
    s.cyl({0, 0, 0}, {rad * 1.96f, width * 0.8f, rad * 1.96f}, {44, 42, 40, 255}, {PI / 2, 0, 0}, 0, 0.1f);
    s.cyl({0, 0, 0}, {rad * 1.2f, width * 1.18f, rad * 1.2f}, {150, 150, 155, 255}, {PI / 2, 0, 0}, 0, 0.6f);
    s.ballHi({0, 0, 0}, {rad * 0.5f, rad * 0.5f, width * 1.3f}, {110, 110, 115, 255}, 0, 0.7f);  // hub cap
    for (int i = 0; i < 8; ++i)  // tread blocks show the spin
        s.soft({0, 0, 0}, {rad * 2.06f, rad * 0.16f, width * 0.85f}, {38, 36, 34, 255}, {0, 0, i * PI / 8});
}

void drawVehicle(const Vehicle& v, Matrix base, float t, bool wrecked) {
    Rig r{base};
    const VehicleInfo& vi = kVehicles[v.kind];
    Color body{vi.r, vi.g, vi.b, 255};
    if (wrecked) body = {50, 44, 40, 255};
    Color dark{60, 62, 68, 255}, metal{150, 152, 158, 255}, glass{40, 70, 90, 255};
    float steer = v.steer * 0.45f;
    if (v.kind == VEH_ROVER) {
        r.box({0, 0.38f, 0}, {1.35f, 0.16f, 0.82f}, body);
        r.box({0, 0.3f, 0}, {1.2f, 0.06f, 0.7f}, dark);
        r.box({-0.45f, 0.52f, 0}, {0.4f, 0.14f, 0.7f}, metal);                       // battery box
        r.box({-0.45f, 0.62f, 0}, {0.5f, 0.02f, 0.9f}, {30, 40, 80, 255}, {0, 0, 0}, 0, 0.9f);  // solar panel
        for (int s = -1; s <= 1; s += 2) r.box({-0.05f, 0.5f, 0.22f * s}, {0.28f, 0.06f, 0.3f}, dark);  // seats
        r.box({-0.2f, 0.62f, 0.22f * 0}, {0.04f, 0.25f, 0.6f}, dark);               // seat backs bar
        r.cyl({0.55f, 0.6f, -0.3f}, {0.03f, 0.45f, 0.03f}, metal);                 // mast
        r.box({0.56f, 0.86f, -0.3f}, {0.1f, 0.08f, 0.16f}, body);
        r.ball({0.62f, 0.86f, -0.33f}, {0.04f, 0.04f, 0.04f}, {120, 200, 255, 255}, {0, 0, 0}, 0.9f);
        r.ball({0.35f, 0.72f, 0.3f}, {0.22f, 0.05f, 0.22f}, metal, {0, 0, 0.6f});    // antenna dish
        for (int s = -1; s <= 1; s += 2)
            for (int k = -1; k <= 1; ++k)
                wheel(r, {0.5f * k, 0.2f, 0.46f * s}, 0.2f, 0.12f, v.wheel, k == 1 ? steer : k == -1 ? -steer : 0);
        r.box({0.68f, 0.4f, 0.28f}, {0.02f, 0.05f, 0.1f}, {255, 250, 220, 255}, {0, 0, 0}, 1);
        r.box({0.68f, 0.4f, -0.28f}, {0.02f, 0.05f, 0.1f}, {255, 250, 220, 255}, {0, 0, 0}, 1);
    } else if (v.kind == VEH_SUV) {
        r.box({0, 0.5f, 0}, {1.9f, 0.45f, 1.1f}, body);
        r.box({-0.15f, 0.98f, 0}, {1.35f, 0.52f, 1.02f}, body);
        r.box({0.5f, 0.98f, 0}, {0.05f, 0.4f, 0.9f}, glass, {0, 0, 0.35f}, 0, 1.0f);          // windscreen
        for (int s = -1; s <= 1; s += 2) r.box({-0.15f, 1.0f, 0.512f * s}, {1.1f, 0.28f, 0.01f}, glass, {0, 0, 0}, 0, 1.0f);
        r.box({-0.15f, 1.26f, 0}, {1.2f, 0.04f, 0.9f}, dark);                                  // roof rack
        for (int i = 0; i < 4; ++i)
            r.box({0.3f, 1.3f, -0.3f + i * 0.2f}, {0.05f, 0.05f, 0.12f}, {255, 245, 200, 255}, {0, 0, 0}, 1);
        r.box({0.95f, 0.45f, 0}, {0.05f, 0.25f, 1.0f}, dark);                                  // bumper
        for (int s = -1; s <= 1; s += 2) {
            r.box({0.96f, 0.58f, 0.4f * s}, {0.03f, 0.08f, 0.16f}, {255, 250, 220, 255}, {0, 0, 0}, 1);
            r.box({-0.96f, 0.58f, 0.42f * s}, {0.03f, 0.07f, 0.12f}, {255, 40, 30, 255}, {0, 0, 0}, 1);
        }
        r.box({-0.98f, 0.9f, 0}, {0.06f, 0.5f, 0.5f}, metal);  // airlock hatch
        for (int s = -1; s <= 1; s += 2)
            for (int k = -1; k <= 1; k += 2) wheel(r, {0.62f * k, 0.3f, 0.58f * s}, 0.3f, 0.2f, v.wheel, k > 0 ? steer : 0);
    } else {  // Sky Skiff
        float hover = std::sin(t * 2.5f) * 0.03f;
        Rig h{MatrixMultiply(MatrixTranslate(0, hover, 0), r.base)};
        float bank = -v.steer * 0.35f;
        h = h.child({0, 0, 0}, {bank, 0, std::fmax(-0.15f, std::fmin(0.15f, v.vz * 0.04f))});
        h.ballHi({0, 0.45f, 0}, {1.9f, 0.42f, 0.8f}, body, 0, 0.6f);
        h.ballHi({0.25f, 0.62f, 0}, {0.8f, 0.3f, 0.5f}, glass, 0.05f, 1.0f);    // canopy
        for (int s = -1; s <= 1; s += 2) {
            h.box({-0.15f, 0.42f, 0.7f * s}, {0.7f, 0.05f, 0.75f}, body, {0, 0.25f * s, 0});
            h.cyl({-0.25f, 0.42f, 1.05f * s}, {0.22f, 0.6f, 0.22f}, dark, {0, 0, PI / 2});
            h.cyl({-0.56f, 0.42f, 1.05f * s}, {0.16f, 0.03f, 0.16f}, {120, 220, 255, 255}, {0, 0, PI / 2}, 1.0f);
            float thrust = std::fmin(1.0f, std::fabs(v.speed) / 6.0f + 0.25f);
            h.ball({-0.72f - thrust * 0.2f, 0.42f, 1.05f * s}, {0.4f * thrust + 0.1f, 0.1f, 0.1f}, {120, 200, 255, 255}, {0, 0, 0}, 1);
            h.cyl({0.0f, 0.2f, 0.3f * s}, {0.03f, 0.22f, 0.03f}, metal);  // landing legs
            h.box({0.0f, 0.09f, 0.3f * s}, {0.25f, 0.02f, 0.06f}, metal);
        }
        h.box({-0.8f, 0.62f, 0}, {0.3f, 0.3f, 0.03f}, body, {0, 0, -0.5f});  // tail fin
        h.ball({0.95f, 0.45f, 0}, {0.06f, 0.06f, 0.06f}, {255, 80, 60, 255}, {0, 0, 0}, 0.5f + 0.5f * std::sin(t * 5));
    }
    if (wrecked) {  // smoke puffs
        for (int i = 0; i < 4; ++i) {
            float k = std::fmod(t * 0.6f + i * 0.25f, 1.0f);
            r.ball({0.1f * i - 0.15f, 0.8f + k * 1.6f, 0.1f * std::sin(i * 2.0f + t)}, {0.3f + k * 0.5f, 0.3f + k * 0.5f, 0.3f + k * 0.5f},
                   {40, 38, 36, 255});
        }
    }
}

// ---------------------------------------------------------------------------
// Spaceship for Explore Space (about 6 units long)
// ---------------------------------------------------------------------------
void drawShip(Matrix base, float thrust, float t) {
    Rig r{base};
    Color hull{225, 226, 230, 255}, dark{70, 72, 80, 255}, trim{220, 110, 40, 255};
    r.ballHi({0, 0, 0}, {6.0f, 1.1f, 1.4f}, hull, 0, 0.7f);
    r.ballHi({1.2f, 0.4f, 0}, {2.0f, 0.7f, 0.9f}, {40, 70, 95, 255}, 0.05f, 1.0f);
    for (int s = -1; s <= 1; s += 2) {
        r.box({-0.8f, -0.1f, 1.5f * s}, {2.0f, 0.12f, 2.2f}, hull, {0, 0.35f * s, 0});
        r.box({-1.2f, -0.05f, 2.4f * s}, {0.9f, 0.14f, 0.2f}, trim, {0, 0.35f * s, 0});
        r.cyl({-1.9f, -0.1f, 0.9f * s}, {0.6f, 1.6f, 0.6f}, dark, {0, 0, PI / 2});
        float k = 0.3f + thrust * 0.7f;
        float f = 0.9f + 0.1f * std::sin(t * 50 + s);
        r.ball({-2.75f - k * 0.8f * f, -0.1f, 0.9f * s}, {1.6f * k * f + 0.2f, 0.45f, 0.45f}, {255, 140, 60, 255}, {0, 0, 0}, 1);
        r.ball({-2.7f - k * 0.4f, -0.1f, 0.9f * s}, {0.8f * k + 0.1f, 0.25f, 0.25f}, {255, 240, 200, 255}, {0, 0, 0}, 1);
        r.ball({-0.7f, -0.05f, 2.75f * s}, {0.12f, 0.12f, 0.12f}, s > 0 ? Color{60, 255, 90, 255} : Color{255, 50, 50, 255},
               {0, 0, 0}, 1);
    }
    r.box({-2.0f, 0.7f, 0}, {1.2f, 1.0f, 0.1f}, hull, {0, 0, -0.6f});
    r.box({-1.8f, 0.7f, 0}, {0.6f, 0.15f, 0.12f}, trim, {0, 0, -0.6f});
}

// ---------------------------------------------------------------------------
// Landmarks and pickups
// ---------------------------------------------------------------------------
void drawLandmark(int kind, Matrix base, float t) {
    Rig r{base};
    Color metal{170, 172, 178, 255}, dark{60, 60, 66, 255}, gold{220, 180, 70, 255};
    switch (kind) {
        case LM_BEACON: {
            r.cyl({0, 1.2f, 0}, {0.08f, 2.4f, 0.08f}, metal);
            float blink = std::fmod(t, 1.2f) < 0.4f ? 1.0f : 0.2f;
            r.ball({0, 2.5f, 0}, {0.25f, 0.25f, 0.25f}, {255, 60, 40, 255}, {0, 0, 0}, blink);
            for (int i = 0; i < 3; ++i) r.box({0, 0.05f, 0}, {1.0f, 0.06f, 0.06f}, dark, {0, i * PI / 3, 0.3f});
            break;
        }
        case LM_ROVER: {
            Vehicle v;
            v.kind = VEH_ROVER;
            drawVehicle(v, MatrixMultiply(MatrixMultiply(MatrixRotateX(0.12f), MatrixScale(1.3f, 1.3f, 1.3f)), base), t, false);
            r.box({0.3f, 0.12f, 0.6f}, {0.8f, 0.2f, 0.4f}, {165, 90, 55, 255}, {0, 0.3f, 0});  // half buried in dust
            break;
        }
        case LM_LANDER: {
            r.box({0, 1.0f, 0}, {1.4f, 0.6f, 1.4f}, gold, {0, PI / 4, 0}, 0, 0.8f);
            r.ballHi({0, 1.7f, 0}, {1.1f, 1.0f, 1.1f}, {230, 230, 235, 255});
            r.ballHi({0.35f, 1.8f, 0}, {0.35f, 0.3f, 0.5f}, {40, 70, 95, 255}, 0.05f, 1.0f);
            for (int i = 0; i < 4; ++i) {
                float a = i * PI / 2 + PI / 4;
                r.cyl({std::cos(a) * 0.95f, 0.45f, std::sin(a) * 0.95f}, {0.07f, 1.1f, 0.07f}, metal,
                      {std::sin(a) * 0.5f, 0, -std::cos(a) * 0.5f});
                r.cyl({std::cos(a) * 1.2f, 0.03f, std::sin(a) * 1.2f}, {0.35f, 0.05f, 0.35f}, metal);
            }
            r.box({0, 2.35f, 0}, {0.06f, 0.4f, 0.06f}, metal);
            r.ball({0, 2.6f, 0}, {0.1f, 0.1f, 0.1f}, {120, 255, 140, 255}, {0, 0, 0}, 0.6f + 0.4f * std::sin(t * 3));
            break;
        }
        case LM_MONOLITH:
            r.box({0, 1.5f, 0}, {0.3f, 3.0f, 1.2f}, {12, 10, 14, 255}, {0, 0, 0}, 0, 1.2f);
            r.box({0, 3.02f, 0}, {0.31f, 0.02f, 1.21f}, {255, 60, 40, 255}, {0, 0, 0}, 0.4f + 0.3f * std::sin(t));
            break;
        case LM_FLAG: {
            r.cyl({0, 1.0f, 0}, {0.05f, 2.0f, 0.05f}, metal);
            float wave = std::sin(t * 2) * 0.1f;
            r.box({0.0f, 1.75f, 0.42f}, {0.02f, 0.5f, 0.8f}, {200, 40, 40, 255}, {wave, 0, 0});
            r.box({0.01f, 1.85f, 0.2f}, {0.02f, 0.15f, 0.25f}, {240, 240, 240, 255}, {wave, 0, 0});
            r.box({0.25f, 0.02f, 0}, {0.3f, 0.02f, 0.14f}, {120, 110, 100, 255});  // a footprint
            break;
        }
        case LM_ICE:
            for (int i = 0; i < 7; ++i) {
                float a = i * 0.9f, d = 0.2f + (i % 3) * 0.25f;
                float h = 0.6f + (i * 37 % 10) * 0.12f;
                r.box({std::cos(a) * d, h * 0.45f, std::sin(a) * d}, {0.22f, h, 0.22f}, {170, 225, 255, 255},
                      {0.2f * std::sin(a), a, 0.25f * std::cos(a)}, 0.25f, 1.2f);
            }
            r.ball({0, 0.02f, 0}, {1.8f, 0.05f, 1.8f}, {120, 180, 220, 255}, {0, 0, 0}, 0.1f, 1.2f);
            break;
        case LM_DISH:
            r.cyl({0, 0.7f, 0}, {0.15f, 1.4f, 0.15f}, metal);
            r.box({0, 0.1f, 0}, {0.8f, 0.2f, 0.8f}, dark);
            r.ballHi({0.1f, 1.6f, 0}, {1.8f, 0.3f, 1.8f}, {225, 225, 230, 255}, 0, 0.6f);
            r.cyl({0.45f, 1.9f, 0}, {0.04f, 0.7f, 0.04f}, metal, {0, 0, -0.6f});
            r.ball({0.65f, 2.15f, 0}, {0.1f, 0.1f, 0.1f}, {255, 200, 60, 255}, {0, 0, 0}, 0.5f + 0.5f * std::sin(t * 6));
            break;
        case LM_SKULL: {
            Color bone{225, 215, 190, 255};
            r.ballHi({0.9f, 0.25f, 0}, {0.6f, 0.45f, 0.5f}, bone);
            r.box({0.0f, 0.12f, 0}, {1.6f, 0.08f, 0.08f}, bone);  // spine
            for (int i = 0; i < 6; ++i)
                for (int s = -1; s <= 1; s += 2)
                    r.box({0.5f - i * 0.2f, 0.25f, 0.2f * s}, {0.05f, 0.05f, 0.5f - i * 0.04f}, bone, {0.9f * s, 0, 0});
            break;
        }
        default: break;
    }
}

void drawPickup(int gun, Matrix base, float t) {
    Rig r{base};
    float bob = std::sin(t * 2.5f) * 0.05f;
    if (gun < 0) {  // medkit
        Rig m = r.child({0, 0.3f + bob, 0}, {0, t, 0});
        m.box({0, 0, 0}, {0.4f, 0.3f, 0.4f}, {240, 240, 240, 255});
        m.box({0, 0, 0}, {0.42f, 0.08f, 0.24f}, {230, 30, 40, 255}, {0, 0, 0}, 0.3f);
        m.box({0, 0, 0}, {0.24f, 0.08f, 0.42f}, {230, 30, 40, 255}, {0, 0, 0}, 0.3f);
        m.box({0, 0.0f, 0}, {0.08f, 0.32f, 0.24f}, {230, 30, 40, 255}, {0, 0, 0}, 0.3f);
        return;
    }
    const GunInfo& g = kGuns[gun];
    Color col{g.r, g.g, g.b, 255};
    r.box({0, 0.15f, 0}, {0.6f, 0.3f, 0.45f}, {95, 98, 106, 255});
    r.box({0, 0.15f, 0}, {0.62f, 0.07f, 0.47f}, col, {0, 0, 0}, 0.5f);
    Rig spin = r.child({0, 0.65f + bob, 0}, {0, t * 1.5f, 0});
    drawGunModel(gun, MatrixMultiply(MatrixTranslate(-0.2f, 0, 0), spin.base), t);
    r.ball({0, 0.32f, 0}, {0.9f, 0.02f, 0.9f}, col, {0, 0, 0}, 0.6f);
}
