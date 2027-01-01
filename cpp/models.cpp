// Models built in code. Each part is a unit cube / cylinder / sphere that is
// scaled, rotated and moved into place, then lit by the scene shader.
#include "models.hpp"
#include "gunlook.hpp"
#include "shop.hpp"
#include "sculpt.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>

namespace {

constexpr Color SUIT{236, 234, 228, 255}, JOINT{120, 122, 128, 255};
constexpr Color BOOT{88, 84, 80, 255}, PACK{205, 205, 200, 255};

float gGunMag = 0;  // how far the magazine is out, for drawGunModel (a gun animation)
bool gHideSuit = false;
bool gMeasure = false;  // AstroPose::measure: work out where everything is, draw nothing  // drawing an imported model: the suit is not drawn, only its frames are worked out

// A part placed in a parent frame.
struct Rig {
    Matrix base;
    Matrix at(Vector3 pos, Vector3 size, Vector3 rot = {0, 0, 0}) const {
        return MatrixMultiply(TRS(pos, rot, size), base);
    }
    void box(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.25f) const {
        if (gHideSuit) return;
        gfx.draw(gfx.cube, at(pos, size, rot), c, emissive, spec);
    }
    // well rounded box (padded suit parts, tyres, packs)
    void soft(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.25f) const {
        if (gHideSuit) return;
        gfx.draw(gfx.cubeSoft, at(pos, size, rot), c, emissive, spec);
    }
    // nearly a capsule (arms and legs)
    void limb(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.25f) const {
        if (gHideSuit) return;
        gfx.draw(gfx.limb, at(pos, size, rot), c, emissive, spec);
    }
    void ball(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.35f) const {
        if (gHideSuit) return;
        gfx.draw(gfx.sphereLow, at(pos, Vector3Scale(size, 0.5f), rot), c, emissive, spec);
    }
    void ballHi(Vector3 pos, Vector3 size, Color c, float emissive = 0, float spec = 0.5f) const {
        if (gHideSuit) return;
        gfx.draw(gfx.sphere, at(pos, Vector3Scale(size, 0.5f)), c, emissive, spec);
    }
    // tapered capsule (wider end up)
    void cap(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.25f) const {
        if (gHideSuit) return;
        gfx.draw(gfx.capsule, at(pos, size, rot), c, emissive, spec);
    }
    // ring around local Y; size = (outer diameter, tube thickness, outer diameter)
    void ring(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.45f) const {
        if (gHideSuit) return;
        gfx.draw(gfx.torus, at(pos, {size.x, size.y / 0.2f, size.z}, rot), c, emissive, spec);
    }
    // rocket bell, mouth down
    void bell(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float spec = 0.55f) const {
        if (gHideSuit) return;
        gfx.draw(gfx.bell, at(pos, size, rot), c, 0, spec);
    }
    void mesh(const Mesh& m, Color c, float spec = 0.3f) const {
        if (gHideSuit) return;
        gfx.draw(m, base, c, 0, spec);
    }
    // Cylinder centred on pos, along local Y before rotation; size = (diameter, length, diameter).
    void cyl(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.3f) const {
        if (gHideSuit) return;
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
namespace {

constexpr Color SOLE{46, 44, 43, 255}, BELT{62, 64, 70, 255}, CHROME{205, 208, 215, 255}, TANK{226, 226, 230, 255};
constexpr Color VISOR_GOLD{255, 196, 92, 255}, LAMP{255, 246, 225, 255}, SCREEN{70, 200, 235, 255};

// A hose following a curve, built once as a single smooth mesh.
Mesh buildHose(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float radius) {
    const int SEG = 24, SIDES = 12;
    auto bez = [&](float t) {
        float u = 1 - t;
        return Vector3Add(Vector3Add(Vector3Scale(p0, u * u * u), Vector3Scale(p1, 3 * u * u * t)),
                          Vector3Add(Vector3Scale(p2, 3 * u * t * t), Vector3Scale(p3, t * t * t)));
    };
    Mesh m{};
    m.vertexCount = (SEG + 1) * (SIDES + 1);
    m.triangleCount = SEG * SIDES * 2;
    m.vertices = (float*)MemAlloc(unsigned(m.vertexCount * 3 * sizeof(float)));
    m.normals = (float*)MemAlloc(unsigned(m.vertexCount * 3 * sizeof(float)));
    m.texcoords = (float*)MemAlloc(unsigned(m.vertexCount * 2 * sizeof(float)));
    m.indices = (unsigned short*)MemAlloc(unsigned(m.triangleCount * 3 * sizeof(unsigned short)));
    Vector3 prevN{0, 1, 0};
    for (int i = 0; i <= SEG; ++i) {
        float t = float(i) / SEG;
        Vector3 p = bez(t);
        Vector3 tan = Vector3Normalize(Vector3Subtract(bez(std::fmin(1.0f, t + 0.01f)), bez(std::fmax(0.0f, t - 0.01f))));
        Vector3 n = Vector3Normalize(Vector3Subtract(prevN, Vector3Scale(tan, Vector3DotProduct(prevN, tan))));  // parallel transport
        if (Vector3Length(n) < 1e-4f) n = Vector3Normalize(Vector3CrossProduct(tan, {1, 0, 0}));
        prevN = n;
        Vector3 bn = Vector3CrossProduct(tan, n);
        float ribs = 1 + 0.12f * std::fabs(std::sin(t * PI * 18));  // corrugated hose
        for (int s = 0; s <= SIDES; ++s) {
            float a = float(s) / SIDES * 2 * PI;
            Vector3 dir = Vector3Add(Vector3Scale(n, std::cos(a)), Vector3Scale(bn, std::sin(a)));
            Vector3 v = Vector3Add(p, Vector3Scale(dir, radius * ribs));
            int k = i * (SIDES + 1) + s;
            m.vertices[k * 3] = v.x; m.vertices[k * 3 + 1] = v.y; m.vertices[k * 3 + 2] = v.z;
            m.normals[k * 3] = dir.x; m.normals[k * 3 + 1] = dir.y; m.normals[k * 3 + 2] = dir.z;
            m.texcoords[k * 2] = float(s) / SIDES; m.texcoords[k * 2 + 1] = t;
        }
    }
    int t = 0;
    for (int i = 0; i < SEG; ++i)
        for (int s = 0; s < SIDES; ++s) {
            unsigned short a = (unsigned short)(i * (SIDES + 1) + s), b = (unsigned short)(a + 1), c = (unsigned short)(a + SIDES + 1),
                           d = (unsigned short)(c + 1);
            // winding: make the first triangle face along its normal
            Vector3 pa{m.vertices[a * 3], m.vertices[a * 3 + 1], m.vertices[a * 3 + 2]};
            Vector3 pb{m.vertices[b * 3], m.vertices[b * 3 + 1], m.vertices[b * 3 + 2]};
            Vector3 pc{m.vertices[c * 3], m.vertices[c * 3 + 1], m.vertices[c * 3 + 2]};
            Vector3 na{m.normals[a * 3], m.normals[a * 3 + 1], m.normals[a * 3 + 2]};
            bool flip = Vector3DotProduct(Vector3CrossProduct(Vector3Subtract(pb, pa), Vector3Subtract(pc, pa)), na) < 0;
            if (!flip) { m.indices[t++] = a; m.indices[t++] = b; m.indices[t++] = c; m.indices[t++] = b; m.indices[t++] = d; m.indices[t++] = c; }
            else { m.indices[t++] = a; m.indices[t++] = c; m.indices[t++] = b; m.indices[t++] = b; m.indices[t++] = c; m.indices[t++] = d; }
        }
    UploadMesh(&m, false);
    return m;
}

// Hoses from the chest module round to the backpack (hip frame), one per side.
const Mesh& hose(int side) {
    static Mesh h[2]{};
    static bool made = false;
    if (!made) {
        for (int k = 0; k < 2; ++k) {
            float s = k ? 1.0f : -1.0f;
            h[k] = buildHose({0.15f, 0.13f, 0.07f * s}, {0.13f, 0.06f, 0.175f * s}, {0.0f, 0.07f, 0.19f * s}, {-0.12f, 0.13f, 0.14f * s}, 0.016f);
        }
        made = true;
    }
    return h[side > 0 ? 1 : 0];
}

}  // namespace

// ---------------------------------------------------------------------------
// Sculpted astronaut parts. Each is a smooth distance-field shape meshed once at
// start-up in two levels of detail; frames match the joints used for posing.
// ---------------------------------------------------------------------------
namespace {

using namespace sdf;
constexpr Color SEAM{214, 212, 206, 255}, MODULE{72, 76, 86, 255};

inline float sq(float x) { return x * x; }
inline Vector3 rotZ(Vector3 p, float a) {
    float c = std::cos(a), s = std::sin(a);
    return {p.x * c + p.y * s, -p.x * s + p.y * c, p.z};
}
inline float ang(Vector3 p) { return std::atan2(p.z, p.x); }
// soft cloth folds: small ripples running round a limb, fading in where w > 0
inline float folds(Vector3 p, float freq, float amp, float w) {
    float a = ang(p);
    float wave = std::sin(p.y * freq + 1.2f * std::sin(a * 2 + p.y * 25));
    return amp * 0.65f * w * wave * (0.6f + 0.4f * std::sin(a * 3 + 1.0f));  // gentler, varying round the limb
}

// ---- torso, belt, chest module and backpack (hip frame) ----
float chestModule(Vector3 p) { return roundBox(rotZ(Vector3Subtract(p, {0.128f, 0.15f, 0}), -0.12f), {0, 0, 0}, {0.026f, 0.05f, 0.08f}, 0.014f); }
float tank(Vector3 p, float s) { return capsule(p, {-0.19f, 0.06f, 0.15f * s}, {-0.19f, 0.29f, 0.15f * s}, 0.037f); }
float packBody(Vector3 p) {
    float d = roundBox(p, {-0.17f, 0.18f, 0}, {0.066f, 0.158f, 0.138f}, 0.04f);
    d += ridge(p.y, 0.292f, 0.0025f, 0.0022f);  // lid seam
    for (int i = 0; i < 4; ++i)                // vents on top
        d = smax(d, -roundBox(p, {-0.17f, 0.343f, -0.075f + i * 0.05f}, {0.046f, 0.01f, 0.009f}, 0.004f), 0.004f);
    return d;
}
float torsoD(Vector3 p) {
    float d = roundBox(p, {0, 0.0f, 0}, {0.095f, 0.052f, 0.146f}, 0.045f);                 // pelvis
    d = smin(d, ellipsoid(p, {0, 0.075f, 0}, {0.1f, 0.065f, 0.148f}), 0.04f);                // waist
    d = smin(d, roundBox(p, {-0.005f, 0.19f, 0}, {0.1f, 0.105f, 0.155f}, 0.075f), 0.04f);  // upper torso
    d = smin(d, ellipsoid(p, {0.03f, 0.2f, 0}, {0.093f, 0.112f, 0.15f}), 0.03f);             // chest
    for (int s = -1; s <= 1; s += 2) d = smin(d, sphere(p, {0, 0.265f, 0.188f * s}, 0.068f), 0.045f);  // shoulders
    d = smin(d, torusY(p, {0, 0.303f, 0}, 0.086f, 0.022f), 0.025f);                           // collar
    d += folds(p, 240, 0.0022f, std::exp(-sq((p.y - 0.085f) / 0.03f)));                       // waist folds
    d -= ridge(p.y, 0.045f, 0.006f, 0.006f);                                                  // waist bearing
    d -= 0.0045f * std::clamp((0.018f - std::fabs(p.y + 0.004f)) / 0.003f, 0.0f, 1.0f);       // belt
    if (p.x > 0) d += ridge(p.z, 0, 0.0025f, 0.0014f) * std::clamp((p.y - 0.09f) / 0.02f, 0.0f, 1.0f);  // front seam
    d = smin(d, chestModule(p), 0.01f);
    float pack = packBody(p);
    for (int s = -1; s <= 1; s += 2) pack = smin(pack, tank(p, float(s)), 0.012f);
    return smin(d, pack, 0.012f);
}
Color torsoC(Vector3 p) {
    if (p.x < -0.1f) {
        for (int s = -1; s <= 1; s += 2)
            if (tank(p, float(s)) < packBody(p) - 0.002f) return {226, 226, 230, 255};
        return PACK;
    }
    if (chestModule(p) < 0.004f) return MODULE;
    if (std::fabs(p.y + 0.004f) < 0.0185f) return BELT;
    if (std::fabs(p.y - 0.045f) < 0.008f) return JOINT;
    if (torusY(p, {0, 0.303f, 0}, 0.086f, 0.022f) < 0.006f) return SEAM;
    if (p.y < 0.03f) return SEAM;
    return SUIT;
}

// ---- limbs (joint at the origin, limb running down -Y) ----
float upperArmD(Vector3 p) {
    float d = smin(sphere(p, {0, -0.005f, 0}, 0.064f), roundCone(p, {0, -0.03f, 0}, {0, -0.2f, 0}, 0.06f, 0.051f), 0.03f);
    d -= ridge(p.y, -0.045f, 0.006f, 0.007f);
    return d + folds(p, 230, 0.0018f, std::clamp((-0.11f - p.y) / 0.05f, 0.0f, 1.0f));
}
Color upperArmC(Vector3 p) { return std::fabs(p.y + 0.045f) < 0.009f ? JOINT : SUIT; }
float wristComp(Vector3 p) { return roundBox(p, {0, -0.11f, -0.048f}, {0.034f, 0.028f, 0.012f}, 0.008f); }
float foreArmD(Vector3 p, float s) {
    float d = smin(sphere(p, {0, 0, 0}, 0.056f), roundCone(p, {0, -0.02f, 0}, {0, -0.165f, 0}, 0.053f, 0.044f), 0.025f);
    for (int k = 0; k < 3; ++k) d -= ridge(p.y, 0.014f - k * 0.02f, 0.005f, 0.006f);  // elbow pleats
    d += folds(p, 260, 0.0014f, std::clamp((-0.06f - p.y) / 0.04f, 0.0f, 1.0f));
    if (s < 0) d = smin(d, wristComp(p), 0.006f);
    return d;
}
Color foreArmC(Vector3 p, float s) {
    if (s < 0 && wristComp(p) < 0.003f) return MODULE;
    return p.y > -0.04f ? SEAM : SUIT;
}
float pocket(Vector3 p, float s) { return roundBox(p, {0.0f, -0.11f, 0.068f * s}, {0.034f, 0.04f, 0.012f}, 0.008f); }
float thighD(Vector3 p, float s) {
    float d = smin(sphere(p, {0, -0.01f, 0}, 0.074f), roundCone(p, {0, -0.03f, 0}, {0, -0.22f, 0}, 0.072f, 0.06f), 0.03f);
    d += folds(p, 200, 0.0018f, std::clamp((p.y + 0.02f) / -0.06f, 0.0f, 1.0f));
    float pk = pocket(p, s) - ridge(p.y, -0.074f, 0.004f, 0.003f);  // pocket with a flap
    return smin(d, pk, 0.008f);
}
Color thighC(Vector3 p, float s) { return pocket(p, s) < 0.002f ? SEAM : SUIT; }
float bootD(Vector3 p) {
    float b = roundBox(p, {0.02f, -0.195f, 0}, {0.088f, 0.043f, 0.066f}, 0.032f);
    b = smin(b, ellipsoid(p, {0.088f, -0.208f, 0}, {0.052f, 0.036f, 0.065f}), 0.03f);  // toe cap
    return b;
}
float soleD(Vector3 p) {
    float sd = roundBox(p, {0.03f, -0.237f, 0}, {0.11f, 0.014f, 0.074f}, 0.009f);
    float w = std::clamp((-0.243f - p.y) / 0.004f, 0.0f, 1.0f);
    return sd + w * 0.0035f * std::max(0.0f, std::sin(p.x * 260));  // tread
}
// The shin ends inside the boot; the boot is its own piece hinged at the ankle.
constexpr float kAnkle = -0.17f;  // ankle joint, in the shin's frame
float shinD(Vector3 p) {
    float d = sphere(p, {0, 0, 0}, 0.066f);
    d = smin(d, roundCone(p, {0, -0.03f, 0}, {0, -0.15f, 0}, 0.064f, 0.052f), 0.03f);
    for (int k = 0; k < 3; ++k) d -= ridge(p.y, 0.02f - k * 0.022f, 0.006f, 0.007f);  // knee pleats
    d -= ridge(p.y, -0.135f, 0.007f, 0.007f);                                         // ankle seal
    d = smin(d, roundCone(p, {0, -0.15f, 0}, {0, -0.2f, 0}, 0.052f, 0.046f), 0.01f);
    return smax(d, -0.205f - p.y, 0.008f);  // closed off inside the boot
}
Color shinC(Vector3 p) {
    if (std::fabs(p.y + 0.135f) < 0.01f) return JOINT;
    if (p.y > -0.05f) return SEAM;
    return SUIT;
}
// boot frame: the ankle at the origin
float bootPartD(Vector3 q) {
    Vector3 p{q.x, q.y + kAnkle, q.z};
    float d = smin(bootD(p), roundCone(p, {0, -0.13f, 0}, {0, -0.185f, 0}, 0.059f, 0.064f), 0.02f);  // cuff round the ankle
    d -= ridge(p.y, -0.128f, 0.006f, 0.004f);                                                      // cuff lip
    return smin(d, soleD(p), 0.004f);
}
Color bootPartC(Vector3 q) {
    Vector3 p{q.x, q.y + kAnkle, q.z};
    if (p.y < -0.222f && soleD(p) < 0.003f) return SOLE;
    if (p.y > -0.137f) return JOINT;
    return BOOT;
}
// ---- glove (wrist at the origin, fingers toward -Y, thumb toward +X) ----
float gloveD(Vector3 p, bool open) {
    float d = roundBox(p, {0, -0.045f, 0}, {0.026f, 0.034f, 0.04f}, 0.018f);
    d = smin(d, capsule(p, {0, 0.0f, 0}, {0, -0.02f, 0}, 0.04f), 0.015f);
    float a1 = open ? 0.12f : 0.95f, a2 = open ? 0.12f : 1.15f;
    for (int f = 0; f < 4; ++f) {
        float z = -0.03f + f * 0.02f, l = f == 3 ? 0.8f : f == 0 ? 0.95f : 1.0f;
        Vector3 b{0.006f, -0.074f, z};
        Vector3 j{b.x + std::sin(a1) * 0.032f * l, b.y - std::cos(a1) * 0.032f * l, z};
        Vector3 t{j.x + std::sin(a1 + a2) * 0.026f * l, j.y - std::cos(a1 + a2) * 0.026f * l, z};
        d = smin(d, smin(capsule(p, b, j, 0.0105f), capsule(p, j, t, 0.0095f), 0.004f), 0.008f);
    }
    Vector3 tb{0.024f, -0.035f, -0.03f}, tj{0.046f, -0.058f, -0.042f}, tt{open ? 0.05f : 0.062f, open ? -0.085f : -0.07f, open ? -0.05f : -0.03f};
    d = smin(d, smin(capsule(p, tb, tj, 0.012f), capsule(p, tj, tt, 0.0105f), 0.004f), 0.01f);
    return d;
}
// ---- helmet (head frame, centre of the head at the origin, face toward +X) ----
// The front of the shell is carved into a shallow dish for the visor, with a
// raised rim round the opening; the visor is a separate curved lens inside it.
float visorHole(Vector3 p) { return ellipsoid(p, {0.152f, -0.012f, 0}, {0.118f, 0.104f, 0.142f}); }
float helmetShell(Vector3 p) { return ellipsoid(p, {-0.004f, 0.008f, 0}, {0.14f, 0.146f, 0.136f}); }
float lampPod(Vector3 p, float s) { return capsule(p, {0.06f, 0.104f, 0.058f * s}, {0.093f, 0.093f, 0.062f * s}, 0.012f); }
float earPod(Vector3 p, float s) {
    Vector3 q = Vector3Subtract(p, {-0.01f, -0.01f, 0.133f * s});
    float r = length2(q.x, q.y) - 0.04f, h = std::fabs(q.z) - 0.012f;  // a short rounded disc along Z
    return std::min(std::max(r, h), 0.0f) + length2(std::max(r, 0.0f), std::max(h, 0.0f)) - 0.008f;
}
float helmetCam(Vector3 p) { return roundBox(p, {-0.035f, 0.045f, -0.142f}, {0.036f, 0.017f, 0.012f}, 0.007f); }
float helmetD(Vector3 p) {
    float shell = helmetShell(p);
    float d = smax(shell, -(visorHole(p) + 0.004f), 0.012f);                                         // visor opening
    d = smin(d, smax(std::fabs(visorHole(p)) - 0.0095f, shell - 0.006f, 0.006f), 0.008f);            // raised rim
    d += ridge(p.z, 0, 0.004f, 0.0018f) * std::clamp((p.y - 0.06f) / 0.02f, 0.0f, 1.0f) * (p.x < 0.08f ? 1.0f : 0.0f);  // crest groove
    for (int s = -1; s <= 1; s += 2) {
        d = smin(d, lampPod(p, float(s)), 0.014f);
        d = smin(d, earPod(p, float(s)), 0.012f);
    }
    d = smin(d, helmetCam(p), 0.008f);
    return smin(d, torusY(p, {0, -0.112f, 0}, 0.088f, 0.02f), 0.014f);                              // neck seal
}
Color helmetC(Vector3 p) {
    if (p.y < -0.095f) return JOINT;
    if (std::fabs(visorHole(p)) < 0.011f && p.x > 0.05f) return SEAM;  // rim
    for (int s = -1; s <= 1; s += 2) {
        if (lampPod(p, float(s)) < 0.003f) return JOINT;
        if (earPod(p, float(s)) < 0.003f) return std::fabs(p.z) > 0.143f ? Color{178, 181, 188, 255} : SEAM;
    }
    if (helmetCam(p) < 0.003f) return JOINT;
    return SUIT;
}
// the visor: a curved lens filling the opening, a little behind the rim
float visorD(Vector3 p) {
    float lens = ellipsoid(p, {0.0f, 0.004f, 0}, {0.141f, 0.14f, 0.131f});  // bulges very slightly proud of the shell
    return smax(lens, visorHole(p) - 0.012f, 0.004f);                      // tucked under the rim
}

struct AstroKit {
    Mesh torso, upper, fore[2], thigh[2], shin, boot, grip, open, helmet, visor;
};
AstroKit kit[2];  // 0 fine, 1 coarse
bool kitMade = false;

void makeKit() {
    if (kitMade) return;
    for (int lod = 0; lod < 2; ++lod) {
        float c = lod == 0 ? 0.0027f : 0.0085f;  // close-up suits are fine-grained
        AstroKit& k = kit[lod];
        k.torso = mesh(torsoD, torsoC, {-0.27f, -0.11f, -0.29f}, {0.2f, 0.37f, 0.29f}, c);
        k.upper = mesh(upperArmD, upperArmC, {-0.09f, -0.25f, -0.09f}, {0.09f, 0.08f, 0.09f}, c);
        for (int si = 0; si < 2; ++si) {
            float s = si ? 1.0f : -1.0f;
            k.fore[si] = mesh([s](Vector3 p) { return foreArmD(p, s); }, [s](Vector3 p) { return foreArmC(p, s); }, {-0.08f, -0.2f, -0.08f},
                              {0.08f, 0.07f, 0.08f}, c);
            k.thigh[si] = mesh([s](Vector3 p) { return thighD(p, s); }, [s](Vector3 p) { return thighC(p, s); }, {-0.1f, -0.27f, -0.1f},
                               {0.1f, 0.08f, 0.1f}, c);
        }
        k.shin = mesh(shinD, shinC, {-0.08f, -0.22f, -0.08f}, {0.08f, 0.08f, 0.08f}, c);
        k.boot = mesh(bootPartD, bootPartC, {-0.1f, -0.095f, -0.1f}, {0.16f, 0.06f, 0.1f}, c);
        auto bootC = [](Vector3) { return BOOT; };
        k.grip = mesh([](Vector3 p) { return gloveD(p, false); }, bootC, {-0.06f, -0.14f, -0.07f}, {0.1f, 0.05f, 0.05f}, c * 0.6f);
        k.open = mesh([](Vector3 p) { return gloveD(p, true); }, bootC, {-0.06f, -0.14f, -0.07f}, {0.1f, 0.05f, 0.05f}, c * 0.6f);
        k.helmet = mesh(helmetD, helmetC, {-0.17f, -0.16f, -0.18f}, {0.17f, 0.18f, 0.18f}, c * 0.45f);
        k.visor = mesh(visorD, [](Vector3) { return WHITE; }, {0.0f, -0.14f, -0.15f}, {0.16f, 0.13f, 0.15f}, c * 0.5f);
    }
    kitMade = true;
}

void glove(const Rig& w, Color cuff, bool fine, bool open) {
    makeKit();
    w.ring({0, -0.005f, 0}, {0.1f, 0.028f, 0.1f}, cuff, {0, 0, 0}, 0, 0.5f);
    const AstroKit& k = kit[fine ? 0 : 1];
    w.mesh(open ? k.open : k.grip, WHITE, 0.28f);
}

}  // namespace

void drawGlove(Matrix base, Color cuff, bool fine) { glove(Rig{base}, cuff, fine, false); }

// ---------------------------------------------------------------------------
// The rig: angles for the legs from the gait, two-bone IK for arms that hold a gun.
// Leg angles are measured from straight down (+ swings forward); the knee bends
// back (negative); the ankle lifts the toes (positive).
// ---------------------------------------------------------------------------
namespace {

float mixf(float a, float b, float t) { return a + (b - a) * t; }
float sstep(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

constexpr float kThigh = 0.23f, kShin = 0.17f, kUpperArm = 0.21f, kForeArm = 0.215f;  // forearm: to the middle of the fist

// How far below the hip joint the lowest point of the sole is.
float legReach(float h, float k, float a) {
    float b = h + k + a;  // boot pitch, + toes up
    float sole = std::max(0.081f * std::cos(b) - 0.14f * std::sin(b), 0.081f * std::cos(b) + 0.08f * std::sin(b));
    return kThigh * std::cos(h) + kShin * std::cos(h + k) + sole;
}

struct LegAngles { float h, k, a, abd; };

LegAngles legPose(const AstroPose& p, int s) {
    float psi = p.gait + (s > 0 ? 0.0f : PI);
    float sn = std::sin(psi), cs = std::cos(psi);
    float mv = p.moving, run = p.run;
    static const WalkStyle kNormalWalk;
    const WalkStyle& W = p.body ? p.body->walk : kNormalWalk;
    float early = cs < 0 ? std::max(0.0f, std::sin(2 * (psi - PI / 2))) : 0.0f;  // weight coming onto the leg
    // walk: modest swing, the knee folds just after toe-off
    float hW = 0.42f * sn;
    float lift = std::pow(std::max(0.0f, std::cos(psi - 0.35f)), 1.5f);  // the leg coming through
    float kW = -(0.06f + 0.95f * W.knees * lift + 0.16f * early);
    hW = hW * W.stride + 0.45f * std::max(0.0f, W.knees - 1) * lift;  // high knees lift the thigh too
    // run: long reach forward, heel kicks up behind, soft knee under load
    float hR = 0.72f * sn + 0.14f;
    float kR = -(0.22f + 1.55f * std::pow(std::max(0.0f, std::cos(psi - 0.55f)), 1.2f) + 0.42f * std::max(0.0f, -cs));
    LegAngles L;
    L.h = mixf(hW, hR, run) * mv + 0.04f * (1 - mv);
    L.k = mixf(kW, kR, run) * mv - 0.09f * (1 - mv);
    L.abd = 0.035f * (1 - mv) + 0.09f * W.wide * mv;
    // ankle: flat on the ground while standing on it; heel strike and toe-off in the swing
    float stanceW = sstep(-0.2f, 0.25f, -cs);
    float toeOff = std::pow(std::max(0.0f, std::cos(psi - (1.5f * PI + 0.3f))), 4.0f);
    float swingA = 0.2f - 0.8f * toeOff;
    float flat = -(L.h + L.k) + p.slope;
    L.a = mv * mixf(swingA, flat, stanceW) + (1 - mv) * flat;

    // in the air: tuck going up, reach for the ground coming down, dangle under a jetpack
    if (p.air > 0.001f) {
        float hA, kA, aA = -0.35f;
        if (p.thrusting) {
            float sway = std::sin(p.time * 2.6f + s) * 0.06f;
            hA = (s > 0 ? -0.05f : -0.18f) + sway;
            kA = s > 0 ? -0.45f : -0.3f;
            aA = -0.55f;
        } else {
            float up = sstep(-3.0f, 2.0f, p.rise);
            float hU = s > 0 ? 0.85f : 0.15f, kU = s > 0 ? -1.35f : -0.6f;    // knee up, like a hurdler
            float hD = s > 0 ? 0.28f : -0.1f, kD = s > 0 ? -0.3f : -0.55f;    // feet reaching down
            hA = mixf(hD, hU, up);
            kA = mixf(kD, kU, up);
            aA = mixf(-0.1f, -0.4f, up);
        }
        L.h = mixf(L.h, hA, p.air);
        L.k = mixf(L.k, kA, p.air);
        L.a = mixf(L.a, aA, p.air);
        L.abd = mixf(L.abd, 0.07f, p.air);
    }
    // landing: soak it up in the knees and hips, feet flat
    if (p.crouch > 0) {  // an emote's crouch: knees bent, feet flat
        float c = p.crouch;
        L.h += 1.05f * c;
        L.k -= 1.95f * c;
        L.a = -(L.h + L.k) + p.slope;
    }
    if (p.land > 0) {
        float k = p.land;
        L.h += 0.62f * k;
        L.k -= 1.15f * k;
        L.a = mixf(L.a, -(L.h + L.k) + p.slope, std::min(1.0f, k * 2));
    }
    if (p.seated) { L.h = 1.45f; L.k = -1.4f; L.a = 0.1f; L.abd = 0.06f; }
    if (p.gliding) {  // legs trail, slightly apart, toes pointed
        L.h = -0.06f + 0.04f * std::sin(p.time * 5 + s);
        L.k = -0.12f;
        L.a = -0.7f;
        L.abd = 0.2f;
    }
    if (p.dead >= 0) {
        float buckle = std::sin(std::min(1.0f, p.dead / 0.8f) * PI);
        L.h = 0.2f + 0.5f * buckle;
        L.k = -0.25f - 1.0f * buckle;
        L.a = -0.4f;
        L.abd = 0.12f + 0.08f * s * 0.5f;
    }
    return L;
}

Matrix frameM(Vector3 X, Vector3 Y, Vector3 Z, Vector3 o) {
    Matrix m = MatrixIdentity();
    m.m0 = X.x; m.m1 = X.y; m.m2 = X.z;
    m.m4 = Y.x; m.m5 = Y.y; m.m6 = Y.z;
    m.m8 = Z.x; m.m9 = Z.y; m.m10 = Z.z;
    m.m12 = o.x; m.m13 = o.y; m.m14 = o.z;
    return m;
}

// Two-bone IK: shoulder S, fist target T, the elbow pushed toward pole.
// Gives the frames of the upper arm (at the shoulder) and the forearm (at the elbow),
// each with the bone along -Y and the elbow's bend toward +X.
void armIK(Vector3 S, Vector3 T, Vector3 pole, Matrix& upper, Matrix& fore) {
    Vector3 d = Vector3Subtract(T, S);
    float dist = std::max(Vector3Length(d), 1e-4f);
    Vector3 n = Vector3Scale(d, 1 / dist);
    dist = std::clamp(dist, 0.06f, kUpperArm + kForeArm - 0.002f);
    float ca = std::clamp((kUpperArm * kUpperArm + dist * dist - kForeArm * kForeArm) / (2 * kUpperArm * dist), -1.0f, 1.0f);
    float sa = std::sqrt(1 - ca * ca);
    Vector3 m = Vector3Subtract(pole, Vector3Scale(n, Vector3DotProduct(pole, n)));
    m = Vector3Length(m) < 1e-4f ? Vector3{0, -1, 0} : Vector3Normalize(m);
    Vector3 E = Vector3Add(S, Vector3Add(Vector3Scale(n, kUpperArm * ca), Vector3Scale(m, kUpperArm * sa)));
    Vector3 W = Vector3Add(S, Vector3Scale(n, dist));
    Vector3 d1 = Vector3Normalize(Vector3Subtract(E, S)), d2 = Vector3Normalize(Vector3Subtract(W, E));
    Vector3 Y1 = Vector3Negate(d1);
    Vector3 X1 = Vector3Subtract(m, Vector3Scale(d1, Vector3DotProduct(m, d1)));
    X1 = Vector3Negate(Vector3Normalize(X1));
    Vector3 Z1 = Vector3CrossProduct(X1, Y1);
    upper = frameM(X1, Y1, Z1, S);
    Vector3 Y2 = Vector3Negate(d2), Z2 = Z1;
    Vector3 X2 = Vector3Normalize(Vector3CrossProduct(Y2, Z2));
    Z2 = Vector3CrossProduct(X2, Y2);
    fore = frameM(X2, Y2, Z2, E);
}

// ---- emotes: a face of lit dots on the visor ----
void faceGrid(const FaceDots& f, Color c, const std::function<void(float, float, float, Color)>& put) {
    const float pitch = 0.0135f, d = 0.0105f;
    for (int y = 0; y < kFaceH; ++y)
        for (int x = 0; x < kFaceW; ++x)
            if (f[size_t(y * kFaceW + x)])  // as you look at it: x to your right is the wearer's left (-u)
                put(-(x - (kFaceW - 1) * 0.5f) * pitch, 0.005f - (y - (kFaceH - 1) * 0.5f) * pitch, d, c);
}

void drawFace(const Rig& head, const FaceDots* face, Color c, float k) {
    if (!face || k <= 0.01f) return;
    faceGrid(*face, c, [&](float u, float v, float d, Color col) {
        float a = 1 - sq((v - 0.004f) / 0.14f) - sq(u / 0.131f);  // onto the curved glass
        Vector3 at{0.141f * std::sqrt(std::max(a, 0.05f)) + 0.0035f, v, u};
        head.ball(at, {d * 0.45f, d * k, d * k}, col, {0, 0, 0}, 1.0f, 0.1f);
    });
}
}  // namespace

void faceDots(const FaceDots& f, Color c, const std::function<void(float u, float v, float d, Color c)>& dot) { faceGrid(f, c, dot); }

// ---------------------------------------------------------------------------
// Custom bodies (body.hpp): imported models and added parts
// ---------------------------------------------------------------------------
struct ImportedModel {
    Mesh mesh[BONE_COUNT]{};
    bool has[BONE_COUNT]{};
    float faceX = 0.15f, faceY = 0.97f, faceH = 0.25f;  // the front of the head, for emote faces
};

namespace {
std::map<std::string, std::unique_ptr<ImportedModel>> gModels;  // "hash/turn" -> model (nullptr: broken or not here)
std::vector<std::string> gMissing;

// Where each bone's joint is when the astronaut stands at rest (feet at 0, facing +X, right +Z).
Vector3 restJoint(int b) {
    float s = (b - BONE_ARM_L) % 2 == 0 ? -1.0f : 1.0f;
    switch (b) {
        case BONE_HEAD: return {0, 0.901f, 0};
        case BONE_ARM_L: case BONE_ARM_R: return {0, 0.751f, 0.2f * s};
        case BONE_FORE_L: case BONE_FORE_R: return {0, 0.541f, 0.2f * s};
        case BONE_LEG_L: case BONE_LEG_R: return {0, 0.481f, 0.095f * s};
        case BONE_SHIN_L: case BONE_SHIN_R: return {0, 0.251f, 0.095f * s};
        case BONE_FOOT_L: case BONE_FOOT_R: return {0, 0.081f, 0.095f * s};
        default: return {0, 0.481f, 0};
    }
}

void drawImported(const ImportedModel& m, const Matrix* bone, Matrix base, Color c, float faceK, const FaceDots* face, Color faceColor) {
    (void)base;
    for (int b = 0; b < BONE_COUNT; ++b) {
        if (!m.has[b]) continue;
        Vector3 j = restJoint(b);
        gfx.draw(m.mesh[b], MatrixMultiply(MatrixTranslate(-j.x, -j.y, -j.z), bone[b]), c, 0, 0.3f);
    }
    if (face && faceK > 0.01f) {  // an emote's face, lit just in front of the model's head
        Vector3 j = restJoint(BONE_HEAD);
        Rig head{MatrixMultiply(MatrixTranslate(m.faceX + 0.01f - j.x, m.faceY - j.y, -j.z), bone[BONE_HEAD])};
        float k = m.faceH / 0.25f;
        faceGrid(*face, faceColor, [&](float u, float v, float d, Color col) {
            head.ball({0, v * k, u * k}, {d * 0.4f * k, d * faceK * k, d * faceK * k}, col, {0, 0, 0}, 1.0f, 0.1f);
        });
    }
}

void drawParts(const CustomBody& B, const Rig& head, const Rig& hip, const AstroPose& p, float t) {
    for (int i = 0; i < PART_COUNT; ++i) {
        const BodyPart& part = B.parts[i];
        if (!part.on) continue;
        Color c{part.color[0], part.color[1], part.color[2], 255};
        float z = part.size, hk = B.head;
        switch (i) {
            case PART_HORNS:
                for (int s = -1; s <= 1; s += 2)
                    head.bell({-0.01f, 0.15f * hk, 0.085f * s * hk}, {0.055f * z, 0.15f * z, 0.055f * z}, c, {0.45f * s, 0, 0.3f}, 0.4f);
                break;
            case PART_ANTENNAE:
                for (int s = -1; s <= 1; s += 2) {
                    float wob = 0.08f * std::sin(t * 3 + s);
                    Rig a = head.child({0.0f, 0.15f * hk, 0.06f * s * hk}, {0.3f * s + wob, 0, 0.15f});
                    a.cyl({0, 0.09f * z, 0}, {0.012f, 0.18f * z, 0.012f}, {70, 72, 78, 255});
                    a.ballHi({0, 0.19f * z, 0}, {0.045f * z, 0.045f * z, 0.045f * z}, c, 0.6f);
                }
                break;
            case PART_EARS:
                for (int s = -1; s <= 1; s += 2)
                    head.bell({-0.02f, 0.15f * hk, 0.075f * s * hk}, {0.11f * z, 0.11f * z, 0.035f * z}, c, {0.35f * s, 0, 0.1f}, 0.3f);
                break;
            case PART_WINGS: {
                float flap = 0.12f * std::sin(t * (p.air > 0.5f ? 9.0f : 1.6f));
                for (int s = -1; s <= 1; s += 2) {
                    Rig w = hip.child({-0.27f, 0.25f, 0.08f * s}, {(0.55f + flap) * s, 0, -0.25f});
                    w.soft({0, 0.16f * z, 0.18f * z * s}, {0.02f, 0.34f * z, 0.42f * z}, c, {0, 0, 0}, 0, 0.4f);
                    w.soft({0, 0.0f, 0.36f * z * s}, {0.018f, 0.22f * z, 0.18f * z}, c, {-0.6f * s, 0, 0}, 0, 0.4f);
                }
                break;
            }
            case PART_TAIL: {
                Rig r = hip.child({-0.2f, 0.0f, 0}, {0, 0, -0.9f});
                float sw = 0.35f * std::sin(t * 2.2f + p.gait);
                for (int k = 0; k < 5; ++k) {
                    r = r.child({0, -0.07f * z, 0}, {sw * 0.25f, 0, -0.18f});
                    float w = (0.075f - k * 0.01f) * z;
                    r.ball({0, 0, 0}, {w, 0.09f * z, w}, c);
                }
                break;
            }
            case PART_BACKPACK:
                hip.soft({-0.34f * std::max(1.0f, z * 0.9f), 0.17f, 0}, {0.16f * z, 0.3f * z, 0.3f * z}, c, {0, 0, 0}, 0, 0.35f);
                hip.ring({-0.34f, 0.3f * z, 0}, {0.2f * z, 0.02f, 0.2f * z}, {60, 60, 66, 255}, {0, 0, 0}, 0, 0.5f);
                break;
            case PART_HALO:
                head.ring({0, (0.27f + 0.01f * std::sin(t * 2)) * hk * (B.helmet == HELMET_TALL ? 1.3f : 1.0f), 0}, {0.22f * z, 0.02f, 0.22f * z}, c,
                          {0, 0, 0}, 1.0f, 0.4f);
                break;
        }
    }
}

void uploadGeo(const ModelGeo& g, ImportedModel& m) {
    for (int b = 0; b < BONE_COUNT; ++b) {
        size_t n = g.pos[b].size() / 3;
        if (n < 3) continue;
        Mesh mesh{};
        mesh.vertexCount = int(n);
        mesh.triangleCount = int(n / 3);
        mesh.vertices = (float*)MemAlloc(unsigned(n * 3 * sizeof(float)));
        mesh.normals = (float*)MemAlloc(unsigned(n * 3 * sizeof(float)));
        mesh.texcoords = (float*)MemAlloc(unsigned(n * 2 * sizeof(float)));
        mesh.colors = (unsigned char*)MemAlloc(unsigned(n * 4));
        std::memcpy(mesh.vertices, g.pos[b].data(), n * 12);
        std::memcpy(mesh.normals, g.nrm[b].data(), n * 12);
        std::memcpy(mesh.colors, g.col[b].data(), n * 4);
        UploadMesh(&mesh, false);
        m.mesh[b] = mesh;
        m.has[b] = true;
    }
}

// A gun model: all in one piece but the magazine, scaled to a gun's length
// along +X, the grip's top at the origin.
std::unique_ptr<ImportedModel> buildGunImported(const std::string& hash, int turn) {
    std::string ext, bytes, err;
    if (!readModel(hash, ext, bytes) || ext == "clip") return nullptr;
    ModelGeo g;
    if (!parseModel(bytes, ext, turn, 1, g, err)) return nullptr;
    ModelGeo o;
    for (int b = 0; b < BONE_COUNT; ++b) {
        int to = b == BONE_MAG ? BONE_MAG : BONE_BODY;
        o.pos[to].insert(o.pos[to].end(), g.pos[b].begin(), g.pos[b].end());
        o.nrm[to].insert(o.nrm[to].end(), g.nrm[b].begin(), g.nrm[b].end());
        o.col[to].insert(o.col[to].end(), g.col[b].begin(), g.col[b].end());
    }
    Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (int b : {BONE_BODY, BONE_MAG})
        for (size_t i = 0; i + 2 < o.pos[b].size(); i += 3) {
            lo = Vector3Min(lo, {o.pos[b][i], o.pos[b][i + 1], o.pos[b][i + 2]});
            hi = Vector3Max(hi, {o.pos[b][i], o.pos[b][i + 1], o.pos[b][i + 2]});
        }
    float len = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 1e-4f});
    float k = 0.72f / len;
    Vector3 at{lo.x + (hi.x - lo.x) * 0.3f, lo.y + (hi.y - lo.y) * 0.55f, (lo.z + hi.z) / 2};
    for (int b : {BONE_BODY, BONE_MAG})
        for (size_t i = 0; i + 2 < o.pos[b].size(); i += 3) {
            o.pos[b][i] = (o.pos[b][i] - at.x) * k;
            o.pos[b][i + 1] = (o.pos[b][i + 1] - at.y) * k;
            o.pos[b][i + 2] = (o.pos[b][i + 2] - at.z) * k;
        }
    auto m = std::make_unique<ImportedModel>();
    uploadGeo(o, *m);
    return m;
}

std::unique_ptr<ImportedModel> buildImported(const std::string& hash, int turn) {
    std::string ext, bytes, err;
    if (!readModel(hash, ext, bytes) || ext == "clip") return nullptr;
    ModelGeo g;
    if (!parseModel(bytes, ext, turn, 1, g, err)) {
        TraceLog(LOG_WARNING, "model %s: %s", hash.c_str(), err.c_str());
        return nullptr;
    }
    auto m = std::make_unique<ImportedModel>();
    uploadGeo(g, *m);
    // the front of the head, for faces
    const auto& hp = g.pos[BONE_HEAD].empty() ? g.pos[BONE_BODY] : g.pos[BONE_HEAD];
    if (!hp.empty()) {
        float lo = 1e9f, hi = -1e9f, fx = -1e9f;
        for (size_t i = 0; i + 2 < hp.size(); i += 3) lo = std::min(lo, hp[i + 1]), hi = std::max(hi, hp[i + 1]), fx = std::max(fx, hp[i]);
        if (g.pos[BONE_HEAD].empty()) lo = std::max(lo, hi - 0.25f);
        m->faceX = fx, m->faceY = (lo + hi) / 2, m->faceH = std::clamp(hi - lo, 0.08f, 0.5f);
    }
    return m;
}
}  // namespace

const ImportedModel* importedModel(const std::string& hash, int turn, bool gun) {
    std::string key = hash + "/" + std::to_string(turn) + (gun ? "/gun" : "");
    auto it = gModels.find(key);
    if (it != gModels.end()) return it->second.get();
    if (modelPath(hash).empty()) {  // not here: the game asks for it (and we look again later)
        if (std::find(gMissing.begin(), gMissing.end(), hash) == gMissing.end() && gMissing.size() < 16) gMissing.push_back(hash);
        return nullptr;
    }
    auto m = gun ? buildGunImported(hash, turn) : buildImported(hash, turn);
    const ImportedModel* r = m.get();
    gModels[key] = std::move(m);
    return r;
}

std::vector<std::string> missingModels() {
    std::vector<std::string> out;
    out.swap(gMissing);
    return out;
}

void forgetImportedModel(const std::string& hash) {
    for (auto it = gModels.begin(); it != gModels.end();) {
        if (it->first.compare(0, hash.size(), hash) == 0) {
            if (it->second)
                for (int b = 0; b < BONE_COUNT; ++b) if (it->second->has[b]) UnloadMesh(it->second->mesh[b]);
            it = gModels.erase(it);
        } else {
            ++it;
        }
    }
}

void drawAstronaut(const AstroPose& pose, Matrix baseIn) {
    struct Cloth {
        Cloth() { gfx.setFabric(true); }
        ~Cloth() { gfx.setFabric(false); }
    } cloth;
    AstroPose p = pose;
    static const CustomBody kPlain;
    const CustomBody& B = p.body ? *p.body : kPlain;
    const ImportedModel* model = p.body && !B.model.empty() ? importedModel(B.model, B.modelTurn) : nullptr;
    Matrix base = B.height != 1 ? MatrixMultiply(MatrixScale(B.height, B.height, B.height), baseIn) : baseIn;
    Matrix bone[BONE_COUNT];  // where each part of the body is, for an imported model
    for (auto& m : bone) m = base;
    struct HideSuit {  // an imported model takes the suit's place
        ~HideSuit() { gHideSuit = false; gMeasure = false; }
        bool measuring = false;
        HideSuit(bool on, bool m) : measuring(m) { gMeasure = m; gHideSuit = on || m; }
    } hideSuit(model != nullptr, pose.measure);
    Matrix gunAt = base;  // where the gun is drawn (for boneOut)
    float drop = 0;  // beaming in: down from above, landing with a squash
    if (p.spawn >= 0 && p.dead < 0) {
        float a = p.spawn, f = 1 - sstep(0.0f, 0.5f, a);
        drop = 1.4f * f * f;
        if (a < 0.5f) p.air = std::max(p.air, 1.0f), p.rise = -3;
        p.land = std::max(p.land, std::sin(std::clamp((a - 0.45f) / 0.45f, 0.0f, 1.0f) * PI) * 0.9f);
    }
    if (p.dead >= 0) p.flinch = std::max(p.flinch, 1 - p.dead / 0.4f);  // the hit jolts the body back first
    const CustomEmote* emote = p.dead < 0 ? p.emote : nullptr;
    const float ek = emote ? std::clamp(p.emoteK, 0.0f, 1.0f) : 0.0f;
    const EmotePose ep = emote ? emotePoseAt(*emote, p.emoteAge) : EmotePose();
    // An emote made in the Animator plays its clip in place of its poses.
    const AnimClip* emoteClip = emote && !emote->clip.empty() ? clipFor(emote->clip) : nullptr;
    const float epk = emoteClip ? 0.0f : ek;  // how much of the simple poses shows
    if (emote) {
        p.idle *= 1 - ek;
        p.crouch = std::max(p.crouch, ep.crouch * epk * (1 - p.air));
        if (emote->dance && p.moving < 0.3f && !emoteClip) {  // dancing feet, in time with the poses
            p.gait = p.emoteAge * PI / std::max(0.1f, emote->beat);
            p.moving = std::max(p.moving, 0.4f * ek);
            p.run = 0;
        }
    }
    const WalkStyle& W = B.walk;
    if (p.moving > 0.01f && !p.gliding && !p.seated) {  // a walk of your own
        p.gait *= W.tempo;
        if (W.robot) {  // eight jerky moves a stride
            const float q = PI / 4;
            float f = p.gait / q, i = std::floor(f);
            p.gait = (i + sstep(0.55f, 1.0f, f - i)) * q;
        }
        p.crouch = std::max(p.crouch, W.crouch * p.moving * (1 - p.run * 0.5f) * (1 - p.air));
    }
    // Animator clips: a keyframed walk, an emote, a gun's animation. cv: the
    // channel's value, cw: how much of it shows (0: the game's own animation).
    float cv[CH_COUNT] = {}, cw[CH_COUNT] = {};
    auto addClip = [&](const AnimClip* c, float at, float w, bool gunOnly) {
        if (!c || w <= 0.001f) return;
        for (int ch = gunOnly ? CH_GUN_X : 0; ch < CH_COUNT; ++ch) {
            if (!c->has(ch)) continue;
            float v = c->value(ch, at);
            cv[ch] = cw[ch] > 0 ? mixf(cv[ch], v, w) : v;
            cw[ch] = std::max(cw[ch], w);
        }
    };
    if (!B.walkClip.empty() && p.moving > 0.01f && !p.gliding && !p.seated) {
        if (const AnimClip* wc = clipFor(B.walkClip)) {
            float ph = p.gait / (2 * PI);
            addClip(wc, (ph - std::floor(ph)) * wc->length, p.moving * (1 - p.air) * (1 - ek), false);
        }
    }
    addClip(emoteClip, p.emoteAge, ek, false);
    addClip(p.gunClip, p.gunClipT, p.gunClip ? 1.0f : 0.0f, false);
    addClip(p.clip, p.clipT, p.clip ? p.clipK : 0.0f, false);
    auto C = [&](int ch, float base) { return cw[ch] > 0 ? mixf(base, cv[ch], cw[ch]) : base; };
    makeKit();
    const AstroKit& K = kit[p.lod];
    float t = p.time;
    bool fine = p.fine;
    auto dye = [&](Color c) {  // reddened while hurt
        if (p.hurt > 0) c = {(unsigned char)std::min(255, c.r * 255 / 230), (unsigned char)(c.g * 160 / 255), (unsigned char)(c.b * 150 / 255), 255};
        c.a = 255;
        return c;
    };
    Color tint = dye(p.suit);
    Color acc = p.accent.a ? dye(p.accent) : tint;  // a design's second colour
    const float shine = p.suitShine;
    auto on = [&](int part) { return !(p.hidden & part); };  // parts the player switched off are skipped
    const bool design = on(256);
    const int style = design ? p.style : 0;

    // ---- root: the whole body. Gliding lies it flat; dying topples it backwards ----
    Rig root{drop > 0 ? MatrixMultiply(MatrixTranslate(0, drop, 0), base) : base};
    if (p.gliding) {
        float pitch = 1.25f + std::clamp(p.glide, -0.6f, 0.9f) * 0.6f;
        root = root.child({0, 0.55f, 0}, {p.bank, 0, -pitch}).child({0, -0.55f, 0}, {0, 0, 0});
    }
    if (emote && emote->spin != 0) root = root.child({0, 0, 0}, {0, 2 * PI * emote->spin * p.emoteAge * epk, 0});  // spinning
    if (cw[CH_SPIN] > 0) root = root.child({0, 0, 0}, {0, cv[CH_SPIN] * cw[CH_SPIN], 0});
    if (p.seated) root = Rig{MatrixMultiply(MatrixTranslate(0, -0.3f, 0), root.base)};
    if (p.dead >= 0) {
        float k = sstep(0.0f, 0.75f, p.dead);
        float fall = 1.4f * k + 0.08f * std::sin(std::min(1.0f, std::max(0.0f, p.dead - 0.75f) / 0.4f) * PI);  // a little bounce
        float sink = std::max(0.0f, p.dead - 3.0f) * 0.22f;
        float stagger = 0.25f * sstep(0.0f, 0.35f, p.dead);  // a step back as the hit lands
        root = root.child({-0.1f - stagger, 0.13f * k - sink, 0}, {0, 0.5f * k, fall}).child({0.1f, 0, 0}, {0, 0, 0});  // twists as it falls
    }

    // ---- legs first: the hip sits where the lower foot touches the ground ----
    LegAngles leg[2] = {legPose(p, -1), legPose(p, 1)};
    for (int side = 0; side < 2; ++side) {  // a clip's legs
        const int o = side ? CH_THIGH_R - CH_THIGH_L : 0;
        leg[side].h = C(CH_THIGH_L + o, leg[side].h);
        leg[side].abd = C(CH_SPLAY_L + o, leg[side].abd);
        leg[side].k = C(CH_KNEE_L + o, leg[side].k);
        leg[side].a = C(CH_ANKLE_L + o, leg[side].a);
    }
    float hipY = std::max(legReach(leg[0].h, leg[0].k, leg[0].a), legReach(leg[1].h, leg[1].k, leg[1].a)) * B.legs;
    // Foot planting: each foot finds the ground under it. The hip drops to the
    // lower one (a little), the leg over higher ground bends to meet it.
    float plantK = (p.ground && p.dead < 0 && !p.seated && !p.gliding && !model) ? (1 - p.air) : 0.0f;
    if (plantK > 0.01f) {
        float up[2];
        float baseY = base.m13, scale = std::max(0.2f, B.height);
        for (int side = 0; side < 2; ++side) {
            const LegAngles& L = leg[side];
            float s = side ? 1.0f : -1.0f;
            float f = (kThigh * std::sin(L.h) + kShin * std::sin(L.h + L.k)) * B.legs;  // ankle ahead of the hip
            float yaw = -p.legYaw;
            Vector3 local{f * std::cos(yaw), 0, 0.095f * s - f * std::sin(yaw)};
            Vector3 wpos = Vector3Transform(local, base);
            float g = (p.ground(wpos.x, wpos.z) - baseY) / scale;
            up[side] = (g > 0.45f || g < -0.6f) ? 0.0f : std::clamp(g, -0.3f, 0.3f);  // a wall or a drop: not ground to stand on
        }
        float drop = std::min(0.0f, std::min(up[0], up[1]));
        hipY += drop * plantK;
        for (int side = 0; side < 2; ++side) {
            float d = (up[side] - drop) * plantK / B.legs;  // how much shorter this leg must be
            if (d < 0.003f) continue;
            LegAngles& L = leg[side];
            float fx = kThigh * std::sin(L.h) + kShin * std::sin(L.h + L.k);
            float fy = kThigh * std::cos(L.h) + kShin * std::cos(L.h + L.k) - d;
            float D = std::clamp(std::hypot(fx, fy), 0.12f, kThigh + kShin - 1e-4f);
            float ck = std::clamp((D * D - kThigh * kThigh - kShin * kShin) / (2 * kThigh * kShin), -1.0f, 1.0f);
            float k = -std::acos(ck);
            float h = std::atan2(fx, fy) - std::atan2(kShin * std::sin(k), kThigh + kShin * std::cos(k));
            L.a += (L.h + L.k) - (h + k);  // the boot keeps its angle to the ground
            L.h = h;
            L.k = k;
        }
    }
    float mv = p.moving;
    hipY += p.run * mv * 0.08f * std::max(0.0f, -std::cos(2 * p.gait));  // bounding flight on a run, in low gravity
    hipY += 0.004f * std::sin(t * 1.7f) * (1 - mv);                       // breathing
    hipY += 0.022f * (W.bounce - 1) * mv * (1 - p.air) * std::fabs(std::sin(p.gait));  // a bouncy walk
    if (p.seated) hipY = 0.46f;
    float shiftZ = (-0.014f * W.sway * std::cos(p.gait) * mv * (1 - p.run) + 0.012f * std::sin(t * 0.45f) * p.idle) * (1 - p.air);
    float lean = p.lean - 0.32f * p.flinch + 0.22f * p.land + W.lean * mv * (1 - p.air);
    float twist = p.showGun ? 0.0f : -0.07f * W.sway * std::sin(p.gait) * mv;  // shoulders swing against the hips
    float roll = p.bank + 0.03f * W.sway * std::cos(p.gait) * mv * (1 - p.run) * (1 - p.air);
    if (emote) {
        float still = epk * (1 - std::min(1.0f, pose.moving * 2)) * (1 - p.air);  // the hop only standing
        lean = mixf(lean, ep.lean, epk);
        roll += ep.sway * epk;
        twist += ep.twist * epk;
        hipY += ep.hop * still;
    }
    lean = C(CH_LEAN, lean);
    roll = C(CH_SWAY, roll);
    twist = C(CH_TWIST, twist);
    hipY += cv[CH_HOP] * cw[CH_HOP];
    Rig hipL = Rig{MatrixIdentity()}.child({0, hipY, shiftZ}, {roll, twist, -lean});
    Rig hip{MatrixMultiply(hipL.base, root.base)};

    for (int s = -1; s <= 1; s += 2) {
        const LegAngles& L = leg[s > 0 ? 1 : 0];
        Rig thigh = hip.child({0, 0, 0.095f * s}, {0, -p.legYaw * (p.gliding || p.seated ? 0.0f : 1.0f), 0})
                        .child({0, 0, 0}, {-(L.abd + roll * 0.0f) * s, 0, L.h + lean});
        if (B.legs != 1) thigh = Rig{MatrixMultiply(MatrixScale(1, B.legs, 1), thigh.base)};
        const int side = s > 0 ? 1 : 0;
        bone[BONE_LEG_L + side] = thigh.base;
        thigh.mesh(K.thigh[s > 0 ? 1 : 0], tint, shine);
        if (fine && on(64)) thigh.soft({0.0f, -0.074f, 0.081f * s}, {0.07f, 0.01f, 0.008f}, p.team);  // pocket trim
        if (style == STYLE_SCOUT) thigh.soft({0.0f, -kThigh * 0.5f, 0.088f * s}, {0.024f, kThigh * 0.85f, 0.006f}, acc, {0, 0, 0}, 0, 0.5f);  // racing stripe
        Rig shin = thigh.child({0, -kThigh, 0}, {0, 0, L.k});
        bone[BONE_SHIN_L + side] = shin.base;
        shin.mesh(K.shin, acc, shine);
        if (style == STYLE_ARMOR) shin.soft({0.052f, -kShin * 0.45f, 0}, {0.022f, kShin * 0.62f, 0.075f}, tint, {0, 0, 0}, 0, 0.6f);  // shin guard
        if (style == STYLE_HEAVY) shin.ballHi({0.045f, -0.01f, 0}, {0.07f, 0.075f, 0.085f}, acc, 0, 0.5f);                          // knee pad
        Rig boot = shin.child({0, -kShin, 0}, {0, 0, L.a});
        bone[BONE_FOOT_L + side] = boot.base;
        boot.mesh(K.boot, acc, shine);
        if (on(64)) boot.ring({0.02f, -0.008f, 0}, {0.2f, 0.012f, 0.15f}, p.team, {0, 0, 0}, 0, 0.4f);  // boot strap
        if (fine && on(128)) boot.soft({0.0f, -0.008f, 0.074f * s}, {0.03f, 0.02f, 0.006f}, CHROME, {0, 0, 0}, 0, 0.92f);  // buckle
    }

    // ---- torso and backpack: one sculpted piece ----
    bone[BONE_BODY] = hip.base;
    const Rig torso{B.build != 1 ? MatrixMultiply(MatrixScale(B.build, 1, B.build), hip.base) : hip.base};
    torso.mesh(K.torso, tint, shine);
    if (on(128)) torso.soft({0.11f, -0.004f, 0}, {0.012f, 0.04f, 0.058f}, CHROME, {0, 0, 0}, 0, 0.92f);  // belt buckle
    torso.ring({0, 0.312f, 0}, {0.2f, 0.035f, 0.2f}, CHROME, {0, 0, 0}, 0, 0.9f);                 // helmet ring
    if (on(4)) torso.box({0.156f, 0.165f, 0.0f}, {0.004f, 0.042f, 0.09f}, SCREEN, {0, 0, -0.12f}, 0.7f);  // chest display
    torso.soft({-0.237f, 0.2f, 0}, {0.012f, 0.15f, 0.15f}, p.team);                             // backpack panel
    // ---- design pieces ----
    if (style == STYLE_ARMOR) {
        torso.soft({0.158f, 0.215f, 0}, {0.045f, 0.13f, 0.27f}, acc, {0, 0, -0.1f}, 0, 0.6f);   // chest plate
        torso.soft({0.135f, 0.07f, 0}, {0.04f, 0.07f, 0.2f}, acc, {0, 0, 0.05f}, 0, 0.6f);      // belly plate
        torso.soft({0.02f, 0.0f, 0}, {0.27f, 0.035f, 0.3f}, acc, {0, 0, 0}, 0, 0.5f);           // armoured belt
    } else if (style == STYLE_SCOUT) {
        for (int s = -1; s <= 1; s += 2)
            torso.soft({0.155f, 0.13f, 0.055f * s}, {0.008f, 0.3f, 0.026f}, acc, {0, 0, -0.06f}, 0, 0.5f);  // racing stripes
    } else if (style == STYLE_HEAVY) {
        torso.cyl({-0.29f, 0.17f, 0}, {0.13f, 0.3f, 0.13f}, acc, {0, 0, 0}, 0, 0.6f);          // big centre tank
        torso.ring({-0.29f, 0.3f, 0}, {0.14f, 0.02f, 0.14f}, CHROME, {0, 0, 0}, 0, 0.9f);
        torso.ring({0, 0.29f, 0}, {0.3f, 0.05f, 0.3f}, acc, {0, 0, 0}, 0, 0.5f);               // armoured collar
    } else if (style == STYLE_COMMANDER) {
        float flap = -(0.1f + 0.35f * p.moving * (0.4f + p.run) + 0.45f * p.air + 0.04f * std::sin(t * 1.3f));
        if (p.gliding || p.seated) flap = -0.05f;
        torso.child({-0.3f, 0.29f, 0}, {0, 0, flap}).soft({0, -0.37f, 0}, {0.014f, 0.74f, 0.44f}, acc, {0, 0, 0}, 0, 0.15f);  // cape
        torso.soft({0.152f, 0.2f, 0}, {0.012f, 0.03f, 0.24f}, p.visor, {0, 0, -0.1f}, 0, 0.9f);  // gold sash
    }
    if (fine && on(4)) {
        torso.cyl({0.158f, 0.122f, -0.05f}, {0.026f, 0.012f, 0.026f}, {210, 70, 55, 255}, {0, 0, PI / 2 - 0.12f}, 0.2f, 0.6f);  // dials
        torso.cyl({0.158f, 0.122f, 0.0f}, {0.022f, 0.012f, 0.022f}, CHROME, {0, 0, PI / 2 - 0.12f}, 0, 0.85f);
        torso.cyl({0.158f, 0.122f, 0.05f}, {0.026f, 0.012f, 0.026f}, {240, 190, 60, 255}, {0, 0, PI / 2 - 0.12f}, 0.2f, 0.6f);
        torso.box({0.118f, 0.245f, -0.06f}, {0.006f, 0.016f, 0.016f}, {90, 220, 120, 255}, {0, 0, 0}, 1);  // status lights
        torso.box({0.118f, 0.245f, -0.035f}, {0.006f, 0.016f, 0.016f}, {255, 90, 60, 255}, {0, 0, 0}, 1);
        for (int s = -1; s <= 1; s += 2) torso.mesh(hose(s), {58, 60, 66, 255}, 0.35f);
    }
    if (fine && on(128)) torso.ballHi({0.105f, 0.21f, 0.085f}, {0.012f, 0.05f, 0.05f}, p.team, 0, 0.3f);  // mission patch
    for (int s = -1; s <= 1; s += 2) {
        if (fine && on(64)) {
            torso.ring({-0.19f, 0.25f, 0.15f * s}, {0.08f, 0.012f, 0.08f}, p.team, {0, 0, 0}, 0, 0.4f);  // tank bands
            torso.ring({-0.19f, 0.09f, 0.15f * s}, {0.08f, 0.012f, 0.08f}, p.team, {0, 0, 0}, 0, 0.4f);
        }
        if (on(2)) {
            torso.cyl({-0.2f, 0.035f, 0.08f * s}, {0.05f, 0.04f, 0.05f}, {70, 70, 75, 255}, {0, 0, 0}, 0, 0.5f);
            torso.bell({-0.2f, -0.02f, 0.08f * s}, {0.085f, 0.08f, 0.085f}, {95, 92, 96, 255});
        }
        if (p.thrusting) {
            torso.ball({-0.2f, -0.05f, 0.08f * s}, {0.06f, 0.02f, 0.06f}, {255, 210, 140, 255}, {0, 0, 0}, 1);  // glowing throat
            gHideSuit = gMeasure;  // the jetpack's flames show on any body
            flame(torso, {-0.2f, -0.06f, 0.08f * s}, 0.38f, t + s);
            gHideSuit = model != nullptr || gMeasure;
        }
    }

    // ---- wingsuit membranes ----
    if (p.gliding) {
        Color wing = p.team;
        wing.a = 255;
        for (int s = -1; s <= 1; s += 2) {
            hip.soft({0, 0.16f, 0.32f * s}, {0.26f, 0.015f, 0.36f}, wing, {0.04f * s, 0, 0});
            if (fine)
                for (int r = 0; r < 3; ++r)  // ribs
                    hip.cyl({0.08f - r * 0.08f, 0.168f, 0.32f * s}, {0.012f, 0.34f, 0.012f}, SEAM, {PI / 2 + 0.04f * s, 0, 0});
        }
        hip.soft({0, -0.25f, 0}, {0.22f, 0.012f, 0.3f}, wing);
    }

    // ---- arms ----
    auto shoulderPad = [&](const Rig& upper, int s) {
        if (!on(8)) return;
        if (style == STYLE_ARMOR || style == STYLE_HEAVY)
            upper.ballHi({0, 0.03f, 0.02f * s}, {0.21f, 0.1f, 0.21f}, acc, 0, 0.6f);  // big armoured pads
        else if (style == STYLE_COMMANDER)
            upper.ballHi({0, 0.025f, 0.015f * s}, {0.18f, 0.075f, 0.18f}, p.visor, 0, 0.9f);  // gold epaulettes
        else
            upper.ballHi({0, 0.02f, 0.012f * s}, {0.16f, 0.07f, 0.16f}, p.team, 0, 0.35f);
    };
    bool aiming = p.showGun && !p.gliding && p.dead < 0 && ek < 0.05f;  // an emote puts the gun away
    if (aiming) {
        // The gun lives in an aim frame at the chest that follows only the aim (not the
        // body's lean), so it stays on target while the legs run. Both fists hold it.
        float jab = p.melee > 0 ? std::sin(PI * p.melee) : 0.0f;  // the gun thrust forward and back
        float aimP = p.aimPitch - (1 - p.ready) * 0.6f + p.recoil * 0.22f - 0.25f * jab;
        Vector3 chest = Vector3Transform({0, 0.27f, 0}, hipL.base);
        float bobY = (0.012f * std::sin(2 * p.gait) * (0.4f + p.run) * mv) * (1 - p.air) + 0.003f * std::sin(t * 1.7f);
        float swayZ = 0.012f * std::sin(p.gait) * mv + 0.006f * std::sin(t * 0.45f) * p.idle;
        Matrix gunM = MatrixMultiply(MatrixTranslate(0.23f - 0.06f * p.recoil - 0.04f * (1 - p.ready) + 0.2f * jab, -0.005f + bobY + 0.05f * jab, 0.07f + swayZ),
                                     MatrixMultiply(MatrixRotateZ(aimP), MatrixTranslate(chest.x, chest.y, chest.z)));
        if (cw[CH_GUN_X] + cw[CH_GUN_Y] + cw[CH_GUN_Z] + cw[CH_GUN_PITCH] + cw[CH_GUN_YAW] + cw[CH_GUN_ROLL] > 0) {  // a gun animation; the hands follow
            Matrix turn = MatrixMultiply(MatrixMultiply(MatrixRotateX(cv[CH_GUN_ROLL] * cw[CH_GUN_ROLL]), MatrixRotateY(cv[CH_GUN_YAW] * cw[CH_GUN_YAW])),
                                         MatrixRotateZ(cv[CH_GUN_PITCH] * cw[CH_GUN_PITCH]));
            gunM = MatrixMultiply(MatrixMultiply(turn, MatrixTranslate(cv[CH_GUN_X] * cw[CH_GUN_X], cv[CH_GUN_Y] * cw[CH_GUN_Y], cv[CH_GUN_Z] * cw[CH_GUN_Z])), gunM);
        }
        gGunMag = cv[CH_MAG] * cw[CH_MAG];
        Vector3 fist[2] = {Vector3Transform({0.115f, 0.012f, -0.03f}, gunM), Vector3Transform({0, 0, 0}, gunM)};
        for (int s = -1; s <= 1; s += 2) {
            Vector3 S = Vector3Transform({0, 0.27f, 0.2f * s * B.build}, hipL.base);
            Matrix um, fm;
            armIK(S, fist[s > 0 ? 1 : 0], Vector3Normalize({-0.25f, -1.0f, 0.6f * s}), um, fm);
            Rig upper{MatrixMultiply(um, root.base)};
            bone[BONE_ARM_L + (s > 0 ? 1 : 0)] = upper.base;
            upper.mesh(K.upper, tint, shine);
            shoulderPad(upper, s);
            Rig lower{MatrixMultiply(fm, root.base)};
            bone[BONE_FORE_L + (s > 0 ? 1 : 0)] = lower.base;
            lower.mesh(K.fore[s > 0 ? 1 : 0], acc, shine);
            if (fine && s < 0 && on(4)) lower.box({0.0f, -0.11f, -0.0605f}, {0.05f, 0.04f, 0.003f}, SCREEN, {0, 0, 0}, 0.75f);  // wrist screen
            glove(lower.child({0, -0.165f, 0}, {0, 0.5f * s, 0}), p.team, fine, false);
        }
        gHideSuit = gMeasure;
        gunAt = MatrixMultiply(MatrixScale(0.55f, 0.55f, 0.55f), MatrixMultiply(gunM, root.base));
        if (!gMeasure) drawGunModel(p.gun, gunAt, t, 0, p.gunSkin, p.gunLook);
        gGunMag = 0;
        gHideSuit = model != nullptr || gMeasure;
    } else {
        for (int s = -1; s <= 1; s += 2) {
            // arms swing against the legs: the right arm goes forward with the left leg
            float amp = mv * mixf(0.42f, 0.85f, p.run) * W.swing;
            float swing = -std::sin(p.gait + (s > 0 ? 0.0f : PI)) * amp;
            float flex = swing + 0.12f * p.run * mv;
            float abd = 0.1f + 0.04f * std::sin(t * 0.8f + s) * p.idle;
            float elbow = 0.2f + mv * mixf(0.12f, 1.35f, p.run) + 0.3f * std::max(0.0f, swing);
            if (W.arms == ARMS_FORWARD) {  // arms out in front, a little sway
                flex = mixf(flex, 1.45f + 0.08f * std::sin(p.gait + s), mv);
                elbow = mixf(elbow, 0.12f, mv);
                abd = mixf(abd, 0.02f, mv);
            } else if (W.arms == ARMS_BEHIND) {  // hands clasped behind the back
                flex = mixf(flex, -0.45f, mv);
                elbow = mixf(elbow, 1.7f, mv);
                abd = mixf(abd, 0.3f, mv);
            }
            // in the air: arms out for balance (up when rising, wider when falling)
            float up = sstep(-3.0f, 2.0f, p.rise);
            flex = mixf(flex, mixf(0.15f, 1.25f, up) + 0.12f * std::sin(t * 3 + s), p.air * (p.thrusting ? 0.3f : 1.0f));
            abd = mixf(abd, mixf(1.1f, 0.3f, up), p.air * (p.thrusting ? 0.5f : 1.0f));
            elbow = mixf(elbow, mixf(0.35f, 0.7f, up), p.air);
            flex -= 0.35f * p.land;
            abd += 0.35f * p.flinch;
            flex += 0.5f * p.flinch;
            if (p.driving) { flex = 0.95f; abd = 0.04f; elbow = 0.75f; }
            bool openHand = p.gliding || p.air > 0.5f || p.dead >= 0;
            if (emote) {
                int side = s > 0 ? 1 : 0;
                flex = mixf(flex, ep.raise[side] - lean, epk);  // emote arms ignore the lean
                abd = mixf(abd, ep.out[side], epk);
                elbow = mixf(elbow, ep.bend[side], epk);
                if (epk > 0.5f) openHand = ep.open[side];
            }
            {  // a clip's arms
                int side = s > 0 ? 1 : 0, o = side ? CH_RAISE_R - CH_RAISE_L : 0;
                if (cw[CH_RAISE_L + o] > 0) flex = mixf(flex, cv[CH_RAISE_L + o] - lean, cw[CH_RAISE_L + o]);
                abd = C(CH_OUT_L + o, abd);
                elbow = C(CH_BEND_L + o, elbow);
                if (cw[CH_HAND_L + o] > 0.5f) openHand = cv[CH_HAND_L + o] > 0.5f;
            }
            if (p.dead >= 0) {
                float k = sstep(0.0f, 0.75f, p.dead);
                flex = mixf(flex, 2.7f + 0.15f * s, k);
                abd = mixf(abd, 0.75f, k);
                elbow = mixf(elbow, 0.6f, k);
            }
            Vector3 rot = {-abd * s, 0, flex + lean};
            if (p.gliding) rot = {-1.45f * s, 0, 0.1f + 0.04f * std::sin(t * 6 + s)};  // spread wide to hold the wing
            Rig upper = hip.child({0, 0.27f, 0.2f * s * B.build}, rot);
            if (B.arms != 1) upper = Rig{MatrixMultiply(MatrixScale(1, B.arms, 1), upper.base)};
            Rig lower = upper.child({0, -0.21f, 0}, {0, 0, p.gliding ? 0.0f : elbow});
            bone[BONE_ARM_L + (s > 0 ? 1 : 0)] = upper.base;
            bone[BONE_FORE_L + (s > 0 ? 1 : 0)] = lower.base;
            upper.mesh(K.upper, tint, shine);
            shoulderPad(upper, s);
            lower.mesh(K.fore[s > 0 ? 1 : 0], acc, shine);
            if (fine && s < 0 && on(4)) lower.box({0.0f, -0.11f, -0.0605f}, {0.05f, 0.04f, 0.003f}, SCREEN, {0, 0, 0}, 0.75f);  // wrist screen
            glove(lower.child({0, -0.165f, 0}, {0, 0, 0}), p.team, fine, openHand);
        }
        if (emote && p.showGun && !p.gliding && !model)  // the gun slung on the back
            drawGunModel(p.gun, MatrixMultiply(MatrixScale(0.5f, 0.5f, 0.5f), hip.child({-0.27f, 0.2f, 0}, {0.9f, PI / 2, 0}).base), t, 0, p.gunSkin, p.gunLook);
    }

    // ---- helmet: looks along the aim and stays level while the body leans ----
    float look = p.gliding ? 1.0f : p.aimPitch * 0.5f + lean * 0.7f + 0.3f * p.flinch;
    if (p.dead >= 0) look = 0.35f;
    float headYaw = 0.3f * std::sin(t * 0.23f) * p.idle * (aiming ? 0.3f : 1.0f);
    float headRoll = 0;
    if (emote) {  // the head joins in, and faces the way the body does
        look = mixf(look, ep.nod + lean * 0.3f, epk);
        headYaw = mixf(headYaw, ep.turn, epk);
        headRoll = ep.tilt * epk;
    }
    if (cw[CH_NOD] > 0) look = mixf(look, cv[CH_NOD] + lean * 0.3f, cw[CH_NOD]);
    headYaw = C(CH_TURN, headYaw);
    headRoll = C(CH_TILT, headRoll);
    Rig head = hip.child({0.0f, 0.42f, 0}, {headRoll, headYaw, look});
    bone[BONE_HEAD] = head.base;
    const Rig headPlain = head;  // for parts: the size of the helmet, not its shape
    {
        Vector3 hs{B.head, B.head, B.head};
        if (B.helmet == HELMET_TALL) hs.y *= 1.3f;
        else if (B.helmet == HELMET_WIDE) hs.x *= 1.12f, hs.y *= 0.9f, hs.z *= 1.28f;
        if (hs.x != 1 || hs.y != 1 || hs.z != 1) head = Rig{MatrixMultiply(MatrixScale(hs.x, hs.y, hs.z), head.base)};
    }
    if (B.helmet == HELMET_ROBOT) {  // a box head: the visor shows as a screen at the front
        head.soft({-0.025f, 0.07f, 0}, {0.25f, 0.27f, 0.29f}, tint, {0, 0, 0}, 0, 0.55f);
        head.soft({0.1f, 0.07f, 0}, {0.012f, 0.17f, 0.22f}, {20, 24, 32, 255}, {0, 0, 0}, 0, 0.9f);
        for (int s = -1; s <= 1; s += 2) head.cyl({-0.02f, 0.08f, 0.15f * s}, {0.07f, 0.02f, 0.07f}, acc, {PI / 2, 0, 0}, 0, 0.6f);  // bolts
    } else {
        head.mesh(K.helmet, tint, 0.62f);                                  // glossy shell
    }
    float faceK = p.face ? std::clamp(p.faceK, 0.0f, 1.0f) : 0.0f;
    if (!fine) faceK = 0;
    auto screen = [&](Color c) {  // a lit face darkens the glass behind it, like a screen
        Color dark{14, 18, 28, 255};
        float m = faceK * 0.75f;
        return Color{(unsigned char)(c.r + (dark.r - c.r) * m), (unsigned char)(c.g + (dark.g - c.g) * m), (unsigned char)(c.b + (dark.b - c.b) * m), 255};
    };
    if (B.helmet == HELMET_ROBOT) {
        // the face on the screen, flat
        if (p.face && faceK > 0.01f)
            faceGrid(*p.face, p.faceColor, [&](float u, float v, float d, Color col) {
                head.ball({0.108f, v * 0.85f + 0.07f, u * 0.95f}, {d * 0.4f, d * faceK, d * faceK}, col, {0, 0, 0}, 1.0f, 0.1f);
            });
    } else {
        if (on(1)) head.mesh(K.visor, screen(p.visor.r == 214 && p.visor.g == 160 ? VISOR_GOLD : p.visor), 1.0f);  // visor (mirror)
        else head.mesh(K.visor, screen({26, 32, 44, 255}), 0.95f);                 // clear glass
        drawFace(head, p.face, p.faceColor, faceK);
    }
    if (on(32))
        for (int s = -1; s <= 1; s += 2)
            head.ball({0.1045f, 0.092f, 0.062f * s}, {0.005f, 0.019f, 0.019f}, LAMP, {0, 0, -0.35f}, 1);  // lamp lenses
    if (style == STYLE_SCOUT) head.soft({-0.03f, 0.175f, 0}, {0.22f, 0.05f, 0.014f}, acc, {0, 0, 0.15f}, 0, 0.6f);  // helmet fin
    if (style == STYLE_COMMANDER) head.soft({-0.01f, 0.168f, 0}, {0.17f, 0.03f, 0.028f}, p.visor, {0, 0, 0.1f}, 0, 0.9f);  // crest
    if (style == STYLE_ARMOR)
        for (int s = -1; s <= 1; s += 2) head.soft({-0.02f, 0.02f, 0.15f * s}, {0.12f, 0.08f, 0.012f}, acc, {0, 0, 0}, 0, 0.6f);  // cheek guards
    if (fine) {
        if (on(32)) head.cyl({-0.035f, 0.045f, -0.155f}, {0.018f, 0.006f, 0.018f}, {20, 20, 24, 255}, {PI / 2, 0, 0}, 0, 0.95f);  // camera lens
        if (on(16)) {
            head.cyl({-0.06f, 0.13f, 0.08f}, {0.01f, 0.12f, 0.01f}, JOINT);  // antenna
            head.ball({-0.06f, 0.19f, 0.08f}, {0.022f, 0.022f, 0.022f}, p.team, {0, 0, 0}, 0.8f);
        }
        if (on(64))
            for (int s = -1; s <= 1; s += 2) head.ring({-0.01f, -0.01f, 0.147f * s}, {0.06f, 0.008f, 0.06f}, p.team, {PI / 2, 0, 0}, 0, 0.4f);  // ear rings
    }
    bone[BONE_MAG] = bone[BONE_BODY];  // a "mag" piece on a body goes with the body
    if (p.boneOut) {  // for the Animator: where each part is, and the gun
        for (int b = 0; b < BONE_COUNT; ++b) p.boneOut[b] = bone[b];
        p.boneOut[BONE_COUNT] = gunAt;
        p.boneOut[BONE_COUNT + 1] = root.base;
    }
    if (gMeasure) return;
    gHideSuit = false;
    if (model) drawImported(*model, bone, base, dye(WHITE), p.dead >= 0 ? 0 : faceK, p.face, p.faceColor);
    if (p.body) drawParts(B, headPlain, hip, p, t);
    if (p.shield > 0) {
        Color sh{120, 200, 255, 255};
        root.ball({0, 0.55f, 0}, {0.03f, 0.03f, 0.03f}, sh, {0, 0, 0}, 1);
    }
}

// ---------------------------------------------------------------------------
// Guns: grip at the origin, barrel along +X
// ---------------------------------------------------------------------------
namespace {
// A gun look from the Gun maker: a kit of parts, or an imported model.
void drawGunLook(const GunLook& L, int gun, Matrix base, float t, float flash) {
    const bool small = isSecondary(gun);
    Rig r{MatrixMultiply(MatrixScale(L.size, L.size, L.size), base)};
    Color M{L.main[0], L.main[1], L.main[2], 255}, D{L.dark[0], L.dark[1], L.dark[2], 255}, Lt{L.light[0], L.light[1], L.light[2], 255};
    const float glow = L.glow;
    const float mag = gGunMag;
    if (!L.model.empty()) {  // an imported model
        if (const ImportedModel* m = importedModel(L.model, L.modelTurn, true)) {
            Matrix sm = MatrixMultiply(MatrixScale(small ? 0.62f : 1.0f, small ? 0.62f : 1.0f, small ? 0.62f : 1.0f), r.base);
            if (m->has[BONE_BODY]) gfx.draw(m->mesh[BONE_BODY], sm, WHITE, 0, 0.35f);
            if (m->has[BONE_MAG]) gfx.draw(m->mesh[BONE_MAG], MatrixMultiply(MatrixTranslate(-mag * 0.3f, -mag, 0), sm), WHITE, 0, 0.35f);
            if (flash > 0) r.ball({small ? 0.32f : 0.55f, 0.03f, 0}, {0.1f, 0.1f, 0.1f}, Lt, {0, 0, 0}, 1);
            return;
        }
    }
    const float k = small ? 0.62f : 1.0f;
    const float len = 0.5f * L.bodyLen * k, bl = 0.26f * L.barrelLen * k;
    const float x0 = len * 0.8f, x1 = x0 + bl, by = 0.035f;  // barrel start, tip, height
    // body
    switch (L.body) {
        case GB_ROUND: r.cyl({len * 0.35f, 0.02f, 0}, {0.1f, len * 0.95f, 0.1f}, M, {0, 0, -PI / 2}, 0, 0.5f); break;
        case GB_SLEEK:
            r.soft({len * 0.38f, 0.02f, 0}, {len, 0.07f, 0.05f}, M, {0, 0, 0}, 0, 0.6f);
            r.box({len * 0.38f, 0.058f, 0}, {len * 0.8f, 0.012f, 0.03f}, Lt, {0, 0, 0}, glow);
            break;
        case GB_CHUNKY:
            r.box({len * 0.35f, 0.02f, 0}, {len * 0.95f, 0.13f, 0.1f}, M);
            for (int s = -1; s <= 1; s += 2) r.box({len * 0.4f, 0.02f, 0.052f * s}, {len * 0.6f, 0.07f, 0.01f}, D);
            r.box({len * 0.35f, 0.09f, 0}, {len * 0.5f, 0.02f, 0.05f}, Lt, {0, 0, 0}, glow);
            break;
        case GB_RETRO:
            r.ballHi({len * 0.35f, 0.02f, 0}, {len * 0.95f, 0.13f, 0.11f}, M, 0, 0.7f);
            for (int i = 0; i < 3; ++i) r.ring({len * (0.15f + i * 0.2f), 0.02f, 0}, {0.13f, 0.012f, 0.13f}, Lt, {0, 0, -PI / 2}, glow);
            break;
        default:
            r.box({len * 0.35f, 0.02f, 0}, {len * 0.9f, 0.09f, 0.07f}, M);
            r.box({len * 0.3f, 0.075f, 0}, {len * 0.6f, 0.02f, 0.045f}, Lt, {0, 0, 0}, glow);
            break;
    }
    // barrel
    auto tube = [&](float z, float yy, float rad, Color c) { r.cyl({(x0 + x1) / 2, yy, z}, {rad, bl, rad}, c, {0, 0, -PI / 2}, 0, 0.5f); };
    switch (L.barrel) {
        case GBR_DOUBLE: tube(-0.022f, by, 0.035f, D), tube(0.022f, by, 0.035f, D); break;
        case GBR_TRIPLE: tube(-0.024f, by - 0.01f, 0.03f, D), tube(0.024f, by - 0.01f, 0.03f, D), tube(0, by + 0.03f, 0.03f, D); break;
        case GBR_WIDE: tube(0, by, 0.075f, D); break;
        case GBR_COIL:
            tube(0, by, 0.03f, D);
            for (int i = 0; i < 5; ++i) r.ring({x0 + bl * (0.1f + i * 0.2f), by, 0}, {0.075f, 0.014f, 0.075f}, Lt, {0, 0, -PI / 2}, glow + 0.2f);
            break;
        case GBR_ROTARY: {
            float spin = t * (flash > 0 ? 30.0f : 2.0f);
            for (int i = 0; i < 6; ++i) {
                float a = spin + i * PI / 3;
                tube(0.03f * std::cos(a), by + 0.03f * std::sin(a), 0.022f, D);
            }
            r.ring({x0 + bl * 0.15f, by, 0}, {0.1f, 0.03f, 0.1f}, M, {0, 0, -PI / 2});
            r.ring({x1 - 0.02f, by, 0}, {0.1f, 0.02f, 0.1f}, M, {0, 0, -PI / 2});
            break;
        }
        default: tube(0, by, 0.04f, D); break;
    }
    // muzzle
    switch (L.muzzle) {
        case GMZ_BRAKE: r.box({x1 + 0.03f, by, 0}, {0.06f, 0.05f, 0.06f}, D); break;
        case GMZ_SILENCER: r.cyl({x1 + 0.07f, by, 0}, {0.07f, 0.14f, 0.07f}, D, {0, 0, -PI / 2}, 0, 0.4f); break;
        case GMZ_RING: r.ring({x1, by, 0}, {0.09f, 0.02f, 0.09f}, Lt, {0, 0, -PI / 2}, glow + 0.4f); break;
        case GMZ_FLARED: r.cyl({x1 + 0.02f, by, 0}, {0.1f, 0.05f, 0.1f}, M, {0, 0, -PI / 2}, 0, 0.6f); break;
        default: break;
    }
    // stock
    if (!small) switch (L.stock) {
        case GS_SHORT: r.box({-0.1f, 0.0f, 0}, {0.16f, 0.075f, 0.05f}, D, {0, 0, 0.05f}); break;
        case GS_LONG: r.box({-0.18f, -0.015f, 0}, {0.3f, 0.085f, 0.05f}, D, {0, 0, 0.08f}); r.box({-0.32f, -0.03f, 0}, {0.03f, 0.13f, 0.055f}, M); break;
        case GS_FRAME:
            r.box({-0.14f, 0.035f, 0}, {0.26f, 0.018f, 0.02f}, D);
            r.box({-0.14f, -0.035f, 0}, {0.26f, 0.018f, 0.02f}, D, {0, 0, 0.12f});
            r.box({-0.27f, -0.005f, 0}, {0.02f, 0.11f, 0.04f}, D);
            break;
        default: break;
    }
    // grip
    r.box({0.0f, -0.075f, 0}, {0.06f, 0.15f, 0.05f}, D, {0, 0, L.grip == GG_STRAIGHT ? 0.0f : -0.3f});
    if (L.grip == GG_FOREGRIP) r.box({x0 * 0.85f, -0.05f, 0}, {0.04f, 0.11f, 0.04f}, D);
    // sight
    switch (L.sight) {
        case GSI_DOT:
            r.box({len * 0.45f, 0.085f, 0}, {0.05f, 0.035f, 0.035f}, D);
            r.ball({len * 0.45f, 0.09f, 0}, {0.014f, 0.014f, 0.014f}, {255, 40, 40, 255}, {0, 0, 0}, 1);
            break;
        case GSI_SCOPE:
            r.cyl({len * 0.45f, 0.1f, 0}, {0.05f, len * 0.55f, 0.05f}, D, {0, 0, -PI / 2}, 0, 0.5f);
            r.cyl({len * 0.45f + len * 0.28f, 0.1f, 0}, {0.045f, 0.01f, 0.045f}, Lt, {0, 0, -PI / 2}, 0.6f);
            break;
        case GSI_LASER:
            r.box({x0 * 0.9f, -0.02f, 0.035f}, {0.06f, 0.025f, 0.025f}, D);
            r.ball({x0 * 0.9f + 0.035f, -0.02f, 0.035f}, {0.012f, 0.012f, 0.012f}, {255, 40, 40, 255}, {0, 0, 0}, 1);
            break;
        case GSI_HOLO:
            r.box({len * 0.45f, 0.08f, 0}, {0.03f, 0.02f, 0.04f}, D);
            r.ring({len * 0.47f, 0.12f, 0}, {0.06f, 0.008f, 0.06f}, Lt, {0, 0, -PI / 2}, 0.8f);
            break;
        default: break;
    }
    // magazine (a Reload animation slides it out)
    {
        Rig mr = r.child({-mag * 0.3f, -mag, 0}, {0, 0, 0});
        float mx = small ? 0.0f : len * 0.42f;
        switch (L.mag) {
            case GM_BOX: mr.box({mx, -0.07f, 0}, {0.06f, 0.1f, 0.045f}, D, {0, 0, small ? -0.3f : -0.1f}); break;
            case GM_DRUM: mr.cyl({mx, -0.08f, 0}, {0.13f, 0.06f, 0.13f}, D, {PI / 2, 0, 0}, 0, 0.5f); break;
            case GM_LONG: mr.box({mx + 0.02f, -0.11f, 0}, {0.05f, 0.18f, 0.04f}, D, {0, 0, -0.25f}); break;
            case GM_CELLS:
                for (int i = 0; i < 3; ++i) mr.cyl({mx - 0.04f + i * 0.04f, -0.06f, 0}, {0.03f, 0.08f, 0.03f}, Lt, {0, 0, 0}, glow + 0.3f);
                break;
            default: break;
        }
    }
    // extra
    switch (L.extra) {
        case GX_BLADE: r.box({x1 + 0.06f, by - 0.045f, 0}, {0.16f, 0.025f, 0.008f}, {210, 215, 225, 255}, {0, 0, -0.08f}, 0, 0.9f); break;
        case GX_FINS:
            for (int s = -1; s <= 1; s += 2) r.box({len * 0.2f, 0.07f, 0.04f * s}, {0.12f, 0.05f, 0.008f}, Lt, {0.5f * s, 0, 0.4f}, glow);
            break;
        case GX_SPIKES:
            for (int i = 0; i < 4; ++i) r.box({len * (0.1f + i * 0.2f), 0.085f, 0}, {0.025f, 0.05f, 0.025f}, D, {0, PI / 4, 0});
            break;
        case GX_ANTENNA:
            r.cyl({-0.02f, 0.14f, 0.03f}, {0.008f, 0.2f, 0.008f}, D);
            r.ball({-0.02f, 0.24f, 0.03f}, {0.025f, 0.025f, 0.025f}, Lt, {0, 0, 0}, 0.4f + 0.6f * (0.5f + 0.5f * std::sin(t * 6)));
            break;
        default: break;
    }
    float tip = x1 + (L.muzzle == GMZ_SILENCER ? 0.14f : 0.03f);
    if (flash > 0) {
        float fsz = L.muzzle == GMZ_SILENCER ? 0.5f : 1.0f;
        r.ball({tip + 0.04f, by, 0}, {0.12f * fsz, 0.12f * fsz, 0.12f * fsz}, Lt, {0, 0, 0}, 1);
        r.ball({tip + 0.04f, by, 0}, {0.06f * fsz, 0.06f * fsz, 0.06f * fsz}, WHITE, {0, 0, 0}, 1);
    }
}
}  // namespace

const AnimClip* gunClipNow(const GunLook* look, int anim, float t) {
    if (!look || anim < 0 || anim >= GA_COUNT || look->anim[anim].empty()) return nullptr;
    const AnimClip* c = clipFor(look->anim[anim]);
    if (!c || (!c->loop && t > c->length) || (c->loop && t > 10)) return nullptr;
    return c;
}

Matrix gunClipMatrix(const AnimClip* c, float t) {
    if (!c) return MatrixIdentity();
    Matrix turn = MatrixMultiply(MatrixMultiply(MatrixRotateX(c->value(CH_GUN_ROLL, t)), MatrixRotateY(c->value(CH_GUN_YAW, t))),
                                 MatrixRotateZ(c->value(CH_GUN_PITCH, t)));
    return MatrixMultiply(turn, MatrixTranslate(c->value(CH_GUN_X, t), c->value(CH_GUN_Y, t), c->value(CH_GUN_Z, t)));
}

void setGunMag(float out) { gGunMag = out; }

void drawGunModel(int gun, Matrix base, float t, float flash, int skin, const GunLook* look) {
    if (gMeasure) return;
    if (look) {
        drawGunLook(*look, gunShape(gun), base, t, flash);
        return;
    }
    const GunInfo& g = kGuns[gun];
    gun = gunShape(gun);  // a custom gun is shaped like the gun it was made from
    Rig r{base};
    Color col{g.r, g.g, g.b, 255};
    Color dark{55, 56, 62, 255}, mid{105, 106, 112, 255};
    float glow = g.laser ? 0.6f : 0;
    if (const ShopItem* sk = gunSkinItem(skin)) {  // a weapon skin from the shop
        mid = {sk->r, sk->g, sk->b, 255};
        dark = {(unsigned char)(sk->r * 0.55f), (unsigned char)(sk->g * 0.55f), (unsigned char)(sk->b * 0.55f), 255};
        col = {sk->ar, sk->ag, sk->ab, 255};
        glow = std::max(glow, sk->shine);
    }
    const bool small = isSecondary(gun);
    float len = 0.35f + std::fmin(g.range, 60.0f) / 60.0f * 0.35f;  // longer reach, longer gun
    if (gun == GUN_SCATTER) len = 0.42f;
    if (small) {  // pistols: short, with a chunky grip
        len = gun == GUN_REVOLVER ? 0.34f : gun == GUN_HANDCANNON ? 0.4f : 0.26f;
        r.box({0.0f, -0.08f, 0}, {0.065f, 0.16f, 0.05f}, dark, {0, 0, -0.3f});
        r.box({len * 0.4f, 0.02f, 0}, {len * 0.95f, 0.085f, 0.06f}, mid);
        r.box({len * 0.35f, 0.07f, 0}, {len * 0.7f, 0.016f, 0.04f}, col, {0, 0, 0}, glow);
        if (gun == GUN_REVOLVER) r.cyl({len * 0.25f, 0.02f, 0}, {0.08f, 0.07f, 0.08f}, dark, {0, 0, -PI / 2}, 0, 0.6f);  // cylinder
        if (gun == GUN_FLARE) r.cyl({len * 0.95f, 0.02f, 0}, {0.07f, 0.1f, 0.07f}, col, {0, 0, -PI / 2}, 0.5f);     // wide muzzle
        else r.cyl({len * 0.95f, 0.025f, 0}, {0.03f, 0.12f, 0.03f}, dark, {0, 0, -PI / 2});
        if (gun == GUN_AUTOPISTOL) r.box({0.02f, -0.2f, 0}, {0.04f, 0.12f, 0.035f}, dark, {0, 0, -0.3f});            // long magazine
        if (gun == GUN_HANDCANNON) {  // a heavy barrel with a vented top
            r.cyl({len * 0.7f, 0.03f, 0}, {0.07f, len * 0.75f, 0.07f}, dark, {0, 0, -PI / 2}, 0, 0.6f);
            for (int i = 0; i < 4; ++i) r.box({len * (0.45f + i * 0.12f), 0.075f, 0}, {0.03f, 0.02f, 0.05f}, col, {0, 0, 0}, glow);
        }
        if (gun == GUN_SPARK) {  // glowing coils round the emitter
            for (int i = 0; i < 3; ++i)
                r.cyl({len * (0.55f + i * 0.14f), 0.025f, 0}, {0.07f, 0.014f, 0.07f}, col, {0, 0, -PI / 2}, 0.9f);
            r.ball({len * 1.0f, 0.025f, 0}, {0.04f, 0.04f, 0.04f}, {255, 250, 220, 255}, {0, 0, 0}, 1);
        }
        if (flash > 0) {
            r.ball({len * 1.15f, 0.03f, 0}, {0.1f, 0.1f, 0.1f}, {g.r, g.g, g.b, 255}, {0, 0, 0}, 1);
            r.ball({len * 1.15f, 0.03f, 0}, {0.05f, 0.05f, 0.05f}, WHITE, {0, 0, 0}, 1);
        }
        return;
    }
    r.box({0.0f, -0.07f, 0}, {0.06f, 0.14f, 0.05f}, dark, {0, 0, -0.25f});  // grip
    r.box({len * 0.35f, 0.02f, 0}, {len * 0.9f, 0.09f, 0.07f}, mid);       // body
    r.box({len * 0.25f, 0.075f, 0}, {len * 0.5f, 0.02f, 0.045f}, col, {0, 0, 0}, glow);
    if (gun == GUN_SCATTER) {
        for (int s = -1; s <= 1; s += 2)
            r.cyl({len * 0.85f, 0.03f, 0.022f * s}, {0.04f, len * 0.6f, 0.04f}, dark, {0, 0, -PI / 2});
    } else if (gun == GUN_BLACKHOLE) {
        r.ballHi({len * 0.85f, 0.03f, 0}, {0.16f, 0.16f, 0.16f}, {30, 10, 50, 255});
        float k = 0.5f + 0.5f * std::sin(t * 4);
        r.ball({len * 0.85f, 0.03f, 0}, {0.19f, 0.03f, 0.19f}, {160, 80, 255, 255}, {0, t * 3, 0}, 0.7f + 0.3f * k);
    } else if (gun == GUN_MINIGUN) {  // six barrels round a hub, spinning while it fires
        float spin = t * (flash > 0 ? 30.0f : 1.5f);
        for (int i = 0; i < 6; ++i) {
            float a = spin + i * PI / 3;
            r.cyl({len * 0.75f, 0.03f + 0.035f * std::cos(a), 0.035f * std::sin(a)}, {0.022f, len * 0.75f, 0.022f}, dark, {0, 0, -PI / 2}, 0, 0.7f);
        }
        r.cyl({len * 0.5f, 0.03f, 0}, {0.1f, 0.03f, 0.1f}, mid, {0, 0, -PI / 2}, 0, 0.6f);
        r.cyl({len * 1.05f, 0.03f, 0}, {0.1f, 0.03f, 0.1f}, mid, {0, 0, -PI / 2}, 0, 0.6f);
        r.soft({len * 0.15f, -0.1f, 0.05f}, {0.14f, 0.1f, 0.08f}, col);  // ammo drum
    } else if (gun == GUN_ROCKET) {  // a fat tube with a warhead peeking out
        r.cyl({len * 0.55f, 0.06f, 0}, {0.13f, len * 1.15f, 0.13f}, col, {0, 0, -PI / 2}, 0, 0.4f);
        r.cyl({len * 1.12f, 0.06f, 0}, {0.15f, 0.05f, 0.15f}, dark, {0, 0, -PI / 2});
        r.cyl({-len * 0.02f, 0.06f, 0}, {0.15f, 0.05f, 0.15f}, dark, {0, 0, -PI / 2});
        r.ballHi({len * 1.08f, 0.06f, 0}, {0.1f, 0.08f, 0.08f}, {200, 200, 205, 255}, 0, 0.6f);
        r.box({len * 0.4f, 0.16f, 0}, {0.1f, 0.05f, 0.03f}, dark);  // sight
    } else if (gun == GUN_SNIPER) {  // a long thin barrel, a big scope and a folded bipod
        r.cyl({len * 0.95f, 0.03f, 0}, {0.03f, len * 1.0f, 0.03f}, dark, {0, 0, -PI / 2}, 0, 0.6f);
        r.cyl({len * 1.42f, 0.03f, 0}, {0.05f, 0.08f, 0.05f}, dark, {0, 0, -PI / 2});  // muzzle brake
        r.cyl({len * 0.3f, 0.12f, 0}, {0.06f, 0.3f, 0.06f}, dark, {0, 0, -PI / 2}, 0, 0.7f);
        r.cyl({len * 0.46f, 0.12f, 0}, {0.05f, 0.005f, 0.05f}, {120, 200, 255, 255}, {0, 0, -PI / 2}, 0.8f);  // lens
        for (int sd = -1; sd <= 1; sd += 2) r.box({len * 0.8f, -0.04f, 0.025f * sd}, {0.18f, 0.015f, 0.015f}, dark, {0, 0, 0.15f});
        r.box({-len * 0.2f, -0.01f, 0}, {0.16f, 0.07f, 0.05f}, mid);  // stock
    } else if (gun == GUN_GRAVITON) {  // a glowing core in a cage, and a short wide mouth
        float k = 0.5f + 0.5f * std::sin(t * 5);
        r.ballHi({len * 0.55f, 0.05f, 0}, {0.12f, 0.12f, 0.12f}, col, 0.5f + 0.5f * k);
        for (int i = 0; i < 4; ++i)
            r.box({len * 0.55f, 0.05f, 0}, {0.02f, 0.18f, 0.02f}, dark, {i * PI / 4, 0, 0});
        r.cyl({len * 0.95f, 0.04f, 0}, {0.11f, len * 0.35f, 0.11f}, dark, {0, 0, -PI / 2});
        r.cyl({len * 1.12f, 0.04f, 0}, {0.08f, 0.02f, 0.08f}, col, {0, 0, -PI / 2}, 0.9f);
    } else if (gun == GUN_ARC) {  // a forked emitter between two glowing coils
        for (int sd = -1; sd <= 1; sd += 2)
            r.box({len * 0.95f, 0.03f + 0.04f * sd, 0}, {len * 0.4f, 0.02f, 0.02f}, dark, {0, 0, 0.12f * sd});
        for (int i = 0; i < 4; ++i)
            r.cyl({len * (0.5f + i * 0.1f), 0.03f, 0}, {0.1f, 0.018f, 0.1f}, col, {0, 0, -PI / 2}, 0.6f + 0.4f * std::sin(t * 9 + i));
        r.ball({len * 1.12f, 0.03f, 0}, {0.05f, 0.05f, 0.05f}, {230, 220, 255, 255}, {0, 0, 0}, 1);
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
    if (gun == GUN_RAIL || gun == GUN_ION || gun == GUN_REGOLITH || gun == GUN_BURST)
        r.cyl({len * 0.3f, 0.1f, 0}, {0.04f, 0.16f, 0.04f}, dark, {0, 0, -PI / 2});  // scope
    if (gun == GUN_BURST) {  // a long curved magazine and a muzzle brake
        r.box({len * 0.3f, -0.1f, 0}, {0.06f, 0.16f, 0.045f}, dark, {0, 0, 0.25f});
        r.cyl({len * 1.15f, 0.03f, 0}, {0.05f, 0.06f, 0.05f}, col, {0, 0, -PI / 2}, 0.2f);
    }
    if (gun == GUN_CRYO) {  // two frosty tanks on the sides
        for (int sd = -1; sd <= 1; sd += 2)
            r.ballHi({len * 0.3f, 0.02f, 0.07f * sd}, {0.2f, 0.07f, 0.07f}, {200, 240, 255, 255}, 0.35f, 0.9f);
    }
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

void drawRoverBot(Matrix base, float turretYaw, float wheelSpin, float flash, float hpFrac, Color accent, float t) {
    Rig r{base};
    Color shell{205, 208, 214, 255}, dark{55, 57, 63, 255}, metal{150, 152, 158, 255};
    // chassis on six small wheels, like a little Mars rover
    r.soft({0, 0.3f, 0}, {0.78f, 0.16f, 0.5f}, shell, {0, 0, 0}, 0, 0.45f);
    r.box({0, 0.23f, 0}, {0.7f, 0.05f, 0.44f}, dark);
    r.box({0, 0.39f, 0}, {0.6f, 0.03f, 0.46f}, accent, {0, 0, 0}, 0.15f, 0.5f);  // owner's colour stripe
    for (int s = -1; s <= 1; s += 2) {
        for (int k = -1; k <= 1; ++k) {
            Rig w = r.child({0.27f * k, 0.12f, 0.29f * s}, {0, 0, -wheelSpin});
            w.cyl({0, 0, 0}, {0.22f, 0.09f, 0.22f}, {44, 42, 40, 255}, {PI / 2, 0, 0}, 0, 0.1f);
            w.cyl({0, 0, 0}, {0.11f, 0.1f, 0.11f}, metal, {PI / 2, 0, 0}, 0, 0.6f);
            w.box({0, 0, 0}, {0.2f, 0.03f, 0.1f}, {34, 32, 30, 255});  // a tread bar shows the spin
        }
        r.box({0, 0.2f, 0.27f * s}, {0.62f, 0.03f, 0.03f}, metal);  // rocker arm
    }
    // status light: green when healthy, red when nearly gone
    Color lamp = hpFrac > 0.5f ? Color{90, 255, 120, 255} : hpFrac > 0.25f ? Color{255, 210, 70, 255} : Color{255, 70, 50, 255};
    float blink = hpFrac > 0.25f ? 1.0f : (std::fmod(t * 6, 1.0f) < 0.5f ? 1.0f : 0.2f);
    r.ball({-0.33f, 0.44f, 0.16f}, {0.06f, 0.06f, 0.06f}, lamp, {0, 0, 0}, blink);
    // antenna
    r.cyl({-0.3f, 0.55f, -0.16f}, {0.015f, 0.26f, 0.015f}, metal);
    r.ball({-0.3f, 0.69f, -0.16f}, {0.04f, 0.04f, 0.04f}, accent, {0, 0, 0}, 0.8f);
    // turret: a dome with a laser barrel and a sensor eye
    Rig tu = r.child({0.04f, 0.45f, 0}, {0, -turretYaw, 0});
    tu.ballHi({0, 0, 0}, {0.32f, 0.22f, 0.32f}, shell, 0, 0.6f);
    tu.ring({0, 0.0f, 0}, {0.33f, 0.03f, 0.33f}, dark);
    tu.cyl({0.24f, 0.07f, 0}, {0.06f, 0.3f, 0.06f}, dark, {0, 0, -PI / 2});
    tu.cyl({0.4f, 0.07f, 0}, {0.075f, 0.05f, 0.075f}, metal, {0, 0, -PI / 2}, 0, 0.7f);
    tu.ball({0.13f, 0.1f, 0.09f}, {0.07f, 0.07f, 0.04f}, {120, 220, 255, 255}, {0, 0, 0}, 0.9f);  // eye
    if (flash > 0) {
        tu.ball({0.47f, 0.07f, 0}, {0.14f, 0.14f, 0.14f}, {120, 255, 150, 255}, {0, 0, 0}, 1);
        tu.ball({0.47f, 0.07f, 0}, {0.06f, 0.06f, 0.06f}, WHITE, {0, 0, 0}, 1);
    }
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

void drawDrop(int kind, Matrix base, float t, float fade) {
    Rig r{base};
    float bob = std::sin(t * 3.0f) * 0.04f, s = 0.75f * std::min(1.0f, fade);
    Rig m = r.child({0, 0.2f + bob, 0}, {0, t * 1.4f, 0});
    if (kind == DROP_PART) {  // a gun part, for kitbashing: a barrel piece and a bracket, glowing
        m.cyl({0, 0.02f * s, 0}, {0.07f * s, 0.34f * s, 0.07f * s}, {150, 155, 165, 255}, {0, 0, 1.5708f}, 0.6f, 0.9f);
        m.box({0, -0.03f * s, 0}, {0.16f * s, 0.1f * s, 0.13f * s}, {58, 60, 68, 255}, {0, 0, 0}, 0.2f);
        m.box({0.12f * s, 0.06f * s, 0}, {0.05f * s, 0.05f * s, 0.15f * s}, {90, 210, 255, 255}, {0, 0, 0}, 0.9f);
        r.ball({0, 0.02f, 0}, {0.5f * s, 0.01f, 0.5f * s}, {90, 210, 255, 255}, {0, 0, 0}, 0.7f);
        return;
    }
    if (kind == DROP_HEALTH) {  // a small field kit
        m.soft({0, 0, 0}, {0.3f * s, 0.2f * s, 0.22f * s}, {236, 236, 232, 255});
        m.box({0, 0, 0}, {0.31f * s, 0.06f * s, 0.12f * s}, {230, 40, 45, 255}, {0, 0, 0}, 0.5f);
        m.box({0, 0, 0}, {0.12f * s, 0.06f * s, 0.23f * s}, {230, 40, 45, 255}, {0, 0, 0}, 0.5f);
        m.box({0, 0.11f * s, 0}, {0.1f * s, 0.03f * s, 0.05f * s}, {60, 60, 66, 255});  // handle
    } else {  // an ammo box
        m.soft({0, 0, 0}, {0.32f * s, 0.18f * s, 0.2f * s}, {86, 96, 70, 255});
        m.box({0, 0.0f, 0}, {0.33f * s, 0.05f * s, 0.21f * s}, {240, 196, 70, 255}, {0, 0, 0}, 0.5f);
        for (int i = -1; i <= 1; ++i)
            m.cyl({0.05f * i * s, 0.14f * s, 0}, {0.03f * s, 0.1f * s, 0.03f * s}, {220, 170, 70, 255}, {0, 0, 0}, 0.2f, 0.8f);  // rounds
    }
    r.ball({0, 0.02f, 0}, {0.5f * s, 0.01f, 0.5f * s}, kind == DROP_HEALTH ? Color{255, 80, 80, 255} : Color{255, 210, 90, 255}, {0, 0, 0}, 0.6f);
}

void drawPiece(Matrix base, Color c, float fade) {
    Rig r{base};
    float h = World::kPieceHeight * std::min(1.0f, fade);
    const Color dark{52, 54, 60, 255}, steel{150, 152, 160, 255};
    r.box({0, h * 0.5f, 0}, {0.92f, h, 0.18f}, c, {0, 0, 0}, 0.1f);              // the plate
    r.box({0, h * 0.5f, 0.1f}, {0.96f, 0.08f, 0.04f}, dark);                      // bands
    r.box({0, h * 0.85f, 0.1f}, {0.96f, 0.08f, 0.04f}, dark);
    r.box({0, h * 0.15f, 0.1f}, {0.96f, 0.08f, 0.04f}, dark);
    for (int s = -1; s <= 1; s += 2) {
        r.box({0.44f * s, h * 0.5f, 0}, {0.08f, h + 0.04f, 0.26f}, steel, {0, 0, 0}, 0, 0.6f);  // posts
        r.box({0.44f * s, 0.25f, -0.32f}, {0.06f, 0.06f, 0.6f}, steel, {0.7f, 0, 0}, 0, 0.6f);   // struts
    }
    r.box({0, h * 0.7f, 0.11f}, {0.3f, 0.06f, 0.02f}, {255, 200, 80, 255}, {0, 0, 0}, 0.8f);  // a light strip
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
