// Models built in code. Each part is a unit cube / cylinder / sphere that is
// scaled, rotated and moved into place, then lit by the scene shader.
#include "models.hpp"
#include "shop.hpp"
#include "sculpt.hpp"

#include <cmath>

namespace {

constexpr Color SUIT{236, 234, 228, 255}, JOINT{120, 122, 128, 255};
constexpr Color BOOT{88, 84, 80, 255}, PACK{205, 205, 200, 255};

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
    // tapered capsule (wider end up)
    void cap(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.25f) const {
        gfx.draw(gfx.capsule, at(pos, size, rot), c, emissive, spec);
    }
    // ring around local Y; size = (outer diameter, tube thickness, outer diameter)
    void ring(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float emissive = 0, float spec = 0.45f) const {
        gfx.draw(gfx.torus, at(pos, {size.x, size.y / 0.2f, size.z}, rot), c, emissive, spec);
    }
    // rocket bell, mouth down
    void bell(Vector3 pos, Vector3 size, Color c, Vector3 rot = {0, 0, 0}, float spec = 0.55f) const {
        gfx.draw(gfx.bell, at(pos, size, rot), c, 0, spec);
    }
    void mesh(const Mesh& m, Color c, float spec = 0.3f) const { gfx.draw(m, base, c, 0, spec); }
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
    float early = cs < 0 ? std::max(0.0f, std::sin(2 * (psi - PI / 2))) : 0.0f;  // weight coming onto the leg
    // walk: modest swing, the knee folds just after toe-off
    float hW = 0.42f * sn;
    float kW = -(0.06f + 0.95f * std::pow(std::max(0.0f, std::cos(psi - 0.35f)), 1.5f) + 0.16f * early);
    // run: long reach forward, heel kicks up behind, soft knee under load
    float hR = 0.72f * sn + 0.14f;
    float kR = -(0.22f + 1.55f * std::pow(std::max(0.0f, std::cos(psi - 0.55f)), 1.2f) + 0.42f * std::max(0.0f, -cs));
    LegAngles L;
    L.h = mixf(hW, hR, run) * mv + 0.04f * (1 - mv);
    L.k = mixf(kW, kR, run) * mv - 0.09f * (1 - mv);
    L.abd = 0.035f * (1 - mv);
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

// ---- emotes ----
struct ArmTarget {
    float flex, abd, elbow, w;  // w: 0 leaves the arm alone
    bool open;                  // open hand
    bool ik = false;            // place the wrist at hand (hip frame, +Z the arm's own side) instead
    Vector3 hand{0, 0, 0}, pole{0, 0, 0};
};
ArmTarget emoteArm(int e, int s, float t) {
    bool right = s > 0;
    const ArmTarget hip{0, 0, 0, 1, false, true, {0.0f, 0.03f, 0.2f}, {-0.5f, 0.2f, 1}};  // fist on the hip
    switch (e) {
        case EMOTE_SERIOUS: return hip;  // hands on hips, head on one side
        case EMOTE_HAPPY:
            if (right) return {2.1f, 1.05f + 0.3f * std::sin(t * 9), 0.55f, 1, true};  // a wave, out to the side
            return {0, 0, 0, 0, false};
        case EMOTE_MAD:
            if (right) return {2.0f + 0.18f * std::sin(t * 16), 0.75f, 1.25f, 1, false};  // shaking a fist, off to the side
            return hip;
        case EMOTE_SUS:
            if (right) return {1.5f + 0.06f * std::sin(t * 10), 0.12f, 0.05f, 1, false};  // pointing right at you
            return hip;
        case EMOTE_GG: {  // clapping
            float gap = 0.015f + 0.045f * (0.5f + 0.5f * std::sin(t * 13));
            return {0, 0, 0, 1, true, true, {0.25f, 0.2f, gap}, {0, -1, 0.8f}};
        }
        case EMOTE_COOL: return {1.0f + 0.75f * std::sin(t * 5.5f + (right ? 0.0f : PI)), 0.35f, 1.55f, 1, false};  // dancing
        case EMOTE_GOOFY:  // floppy arms flailing every which way
            return {0.6f + 0.9f * std::sin(t * 7.3f + s * 1.7f), 1.1f + 0.7f * std::sin(t * 5.1f + s), 0.8f + 0.7f * std::sin(t * 9.0f + s * 2), 1, true};
        case EMOTE_POINT:
            if (right) return {1.5f, 0.15f + 0.3f * std::sin(t * 1.4f), 0.04f, 1, false};  // pointing, sweeping slowly
            return {0, 0, 0, 0, false};
        case EMOTE_GOODGAME:
            if (right) return {0.9f, 0.6f, 1.7f, 1, false};  // a thumbs up by the shoulder
            return {0, 0, 0, 0, false};
        case EMOTE_VICTORY: return {0.35f, 2.45f + 0.35f * std::sin(t * 9 + (right ? 0.0f : PI)), 0.3f, 1, false};  // fists pumping up
        case EMOTE_LOSS: return {0.3f * std::sin(t * 2.5f + (right ? 0.0f : PI)), 0.04f, 0.1f, 1, true};         // arms dangling
        case EMOTE_SLEEP: return {0.08f, 0.05f, 0.12f, 1, true};                                                  // limp
        case EMOTE_WAVE:  // the classic: a straight arm swinging big over the head
            if (right) return {2.75f, 0.25f + 0.55f * std::sin(t * 5), 0.2f + 0.15f * std::sin(t * 5 + 1), 1, true};
            return {0, 0, 0, 0, false};
        case EMOTE_HANDUP:  // one hand stuck straight up, and that's it
            if (right) return {2.95f, 0.1f, 0.0f, 1, true};
            return {0.0f, 0.06f, 0.05f, 1, true};
        case EMOTE_LOOK: return {0.0f, 0.08f, 0.1f, 1, false};  // arms at the sides, waiting at the kerb
        case EMOTE_TSPIN: return {0.0f, PI / 2, 0.0f, 1, true};  // arms straight out
        case EMOTE_SHOCK: {  // arms flung out, trembling
            float tr = 0.08f * std::sin(t * 37 + s);
            return {0.7f + tr, 1.15f + tr, 0.5f, 1, true};
        }
        case EMOTE_GIGGLE:
            if (right) return {0, 0, 0, 1, true, true, {0.2f, 0.33f + 0.008f * std::sin(t * 18), 0.03f}, {0.2f, -1, 0.7f}};  // hand at the mouth
            return {0, 0, 0, 1, false, true, {0.14f, 0.12f, 0.06f}, {0, -1, 0.8f}};                                    // arm across the belly
        case EMOTE_OMG:  // hands on the helmet
            return {0, 0, 0, 1, true, true, {0.03f, 0.5f, 0.15f}, {0.4f, 0.6f, 1}};
    }
    return {0, 0, 0, 0, false};
}

// A face drawn in light on the visor. (u, v): across and up on the glass, in metres.
struct VisorFace {
    const std::function<void(float, float, float, Color)>& put;
    Color c;
    void dot(float u, float v, float d, Color col) const { put(u, v, d, col); }
    void dot(float u, float v, float d) const { put(u, v, d, c); }
    void line(float u0, float v0, float u1, float v1, float d) const {
        int n = std::max(1, int(std::hypot(u1 - u0, v1 - v0) / (d * 0.4f)));
        for (int i = 0; i <= n; ++i) dot(u0 + (u1 - u0) * i / n, v0 + (v1 - v0) * i / n, d);
    }
    void arc(float cu, float cv, float ru, float rv, float a0, float a1, float d) const {
        int n = std::max(2, int(std::fabs(a1 - a0) * std::max(ru, rv) / (d * 0.4f)));
        for (int i = 0; i <= n; ++i) {
            float a = a0 + (a1 - a0) * i / n;
            dot(cu + ru * std::cos(a), cv + rv * std::sin(a), d);
        }
    }
    // a filled half-oval opening downward: a laughing mouth
    void openMouth(float cv, float w, float hgt, float d) const {
        for (float v = 0; v <= hgt; v += d * 0.5f) {
            float half = w * std::sqrt(std::max(0.0f, 1 - sq(v / hgt)));
            line(-half, cv - v, half, cv - v, d);
        }
    }
};

// Letters as strokes in a box (x0, y0 bottom left, screen x to the right).
void letter(const VisorFace& f, char ch, float x0, float y0, float w, float h, float d) {
    auto L = [&](float ax, float ay, float bx, float by) { f.line(-(x0 + ax * w), y0 + ay * h, -(x0 + bx * w), y0 + by * h, d); };
    switch (ch) {
        case 'S': L(1, 1, 0, 1); L(0, 1, 0, 0.5f); L(0, 0.5f, 1, 0.5f); L(1, 0.5f, 1, 0); L(1, 0, 0, 0); break;
        case 'U': L(0, 1, 0, 0); L(0, 0, 1, 0); L(1, 0, 1, 1); break;
        case 'G': L(1, 1, 0, 1); L(0, 1, 0, 0); L(0, 0, 1, 0); L(1, 0, 1, 0.45f); L(1, 0.45f, 0.5f, 0.45f); break;
        case '!': L(0.5f, 1, 0.5f, 0.3f); f.dot(-(x0 + 0.5f * w), y0, d * 1.2f); break;
        case 'Z': L(0, 1, 1, 1); L(1, 1, 0, 0); L(0, 0, 1, 0); break;
        case 'L': L(0, 1, 0, 0); L(0, 0, 1, 0); break;
    }
}

void faceShapes(int face, float t, const std::function<void(float, float, float, Color)>& put) {
    if (face <= FACE_NONE || face >= FACE_COUNT) return;
    Color cyan{140, 235, 255, 255}, red{255, 80, 55, 255};
    VisorFace f{put, face == FACE_MAD || face == FACE_SUS ? red : cyan};
    const float d = 0.0085f;
    // Drawn as you see it from the front: x to your right (the wearer's left), y up.
    auto P = [&](float x, float y) { return Vector2{-x, y}; };
    auto outline = [&](std::initializer_list<Vector2> pts, float w) {  // a closed shape through the points
        std::vector<Vector2> v(pts);
        for (size_t i = 0; i < v.size(); ++i) {
            Vector2 a = P(v[i].x, v[i].y), b = P(v[(i + 1) % v.size()].x, v[(i + 1) % v.size()].y);
            f.line(a.x, a.y, b.x, b.y, w);
        }
    };
    auto blob = [&](float cx, float cy, float rx, float ry, float top) {  // a filled oval, cut flat above y = top
        for (float y = cy - ry; y <= std::min(cy + ry, top); y += d * 0.5f) {
            float half = rx * std::sqrt(std::max(0.0f, 1 - sq((y - cy) / ry)));
            f.line(-(cx - half), y, -(cx + half), y, d);
        }
    };
    switch (face) {
        case FACE_SERIOUS: {  // one flat, unimpressed eye: the lid comes down over the pupil
            outline({{-0.06f, 0.03f}, {-0.03f, 0.04f}, {0.01f, 0.038f}, {0.042f, 0.024f}, {0.064f, -0.004f}, {0.04f, -0.03f},
                     {0.0f, -0.044f}, {-0.04f, -0.04f}, {-0.062f, -0.02f}, {-0.062f, 0.01f}},
                    d * 1.2f);
            float look = 0.006f * std::sin(t * 0.9f);
            blob(-0.012f + look, 0.012f, 0.03f, 0.016f, 0.03f);
            break;
        }
        case FACE_HAPPY: {  // one round eye looking up, with a lid line above
            float bob = 0.004f * std::sin(t * 6);
            f.arc(0, -0.004f + bob, 0.056f, 0.046f, 0, 2 * PI, d * 1.2f);
            f.arc(-0.004f, 0.0f + bob, 0.062f, 0.06f, PI * 0.42f, PI * 0.95f, d * 1.2f);  // the lid's crease (screen left)
            blob(0.008f, 0.012f + bob, 0.025f, 0.02f, 1);
            break;
        }
        case FACE_MAD: {  // one eye under a heavy flat brow
            float j = 0.0015f * std::sin(t * 30);
            outline({{-0.056f, 0.048f}, {0.05f, 0.044f}, {0.062f, 0.012f}, {0.04f, -0.03f}, {0.0f, -0.042f}, {-0.04f, -0.03f}, {-0.058f, 0.0f}},
                    d * 1.2f);
            f.line(-(-0.068f), 0.062f + j, -(0.036f), 0.068f + j, d * 1.8f);  // the brow bar
            f.line(-(0.036f), 0.068f + j, -(0.056f), 0.06f + j, d * 1.8f);
            blob(0.004f, 0.012f, 0.032f, 0.028f, 0.038f);
            break;
        }
        case FACE_SUS: {  // a pointed shape round "SUS!"
            outline({{-0.068f, 0.012f}, {-0.02f, 0.042f}, {0.04f, 0.044f}, {0.066f, 0.026f}, {0.056f, -0.012f}, {0.02f, -0.042f},
                     {-0.026f, -0.042f}, {-0.058f, -0.016f}},
                    d * 1.2f);
            float w = 0.018f, h = 0.03f, x = -0.045f, y = -0.016f + 0.002f * std::sin(t * 8);
            letter(f, 'S', x, y, w, h, d * 0.8f);
            letter(f, 'U', x + 0.025f, y, w, h, d * 0.8f);
            letter(f, 'S', x + 0.05f, y, w, h, d * 0.8f);
            letter(f, '!', x + 0.068f, y, w, h, d * 0.8f);
            break;
        }
        case FACE_GG: {  // "GG" between two lines across the visor
            f.line(0.085f, 0.03f, -0.085f, 0.03f, d);
            f.line(0.08f, -0.032f, -0.09f, -0.03f, d);
            float w = 0.03f, h = 0.044f;
            letter(f, 'G', -0.036f, -0.021f, w, h, d);
            letter(f, 'G', 0.008f, -0.021f, w, h, d);
            break;
        }
        case FACE_COOL: {  // a glowing band across the visor, with a glint running along it
            for (float y = -0.014f; y <= 0.014f; y += d * 0.5f) f.line(0.092f, y, -0.092f, y, d);
            f.line(0.096f, 0.024f, -0.096f, 0.024f, d * 0.6f);
            float gx = -0.09f + std::fmod(t * 0.12f, 0.24f);
            if (gx < 0.09f)
                for (int i = 0; i <= 6; ++i) f.dot(-(gx + 0.002f * i), -0.012f + 0.004f * i, d, WHITE);
            break;
        }
        case FACE_GOOFY: {  // one huge eye and one tiny one, pupils rolling, tongue out
            float r = t * 5;
            f.arc(-0.03f, 0.008f, 0.034f, 0.034f, 0, 2 * PI, d * 1.1f);
            blob(-0.03f + 0.016f * std::cos(r), 0.008f + 0.016f * std::sin(r), 0.01f, 0.01f, 1);
            f.arc(0.04f, 0.022f, 0.016f, 0.016f, 0, 2 * PI, d);
            blob(0.04f + 0.006f * std::cos(-r * 1.3f), 0.022f + 0.006f * std::sin(-r * 1.3f), 0.005f, 0.005f, 1);
            for (int i = 0; i <= 10; ++i) f.dot(-(-0.03f + i * 0.007f), -0.038f + 0.004f * std::sin(i * 1.2f + t * 6), d);  // wobbly mouth
            f.arc(-0.004f, -0.046f, 0.012f, 0.016f, PI, 2 * PI, d);  // tongue
            break;
        }
        case FACE_POINT: {  // an eye looking hard to the side, and an arrow the same way
            float sw = 0.012f * std::sin(t * 1.4f);
            outline({{-0.056f, 0.02f}, {-0.02f, 0.044f}, {0.03f, 0.042f}, {0.06f, 0.016f}, {0.03f, -0.014f}, {-0.02f, -0.016f}}, d * 1.1f);
            blob(-0.028f + sw, 0.014f, 0.017f, 0.017f, 1);
            f.line(-(0.03f), -0.04f, -(-0.05f), -0.04f, d);  // the arrow points where the arm does
            f.line(-(-0.05f), -0.04f, -(-0.034f), -0.03f, d);
            f.line(-(-0.05f), -0.04f, -(-0.034f), -0.05f, d);
            break;
        }
        case FACE_GOODGAME: {  // a tick in a ring, nodding
            float nod = 0.004f * std::sin(t * 5);
            f.arc(0, nod, 0.05f, 0.05f, 0, 2 * PI, d * 1.1f);
            f.line(-(-0.026f), 0.0f + nod, -(-0.006f), -0.022f + nod, d * 1.3f);
            f.line(-(-0.006f), -0.022f + nod, -(0.03f), 0.026f + nod, d * 1.3f);
            break;
        }
        case FACE_VICTORY: {  // a spinning star with sparkles
            float a0 = t * 2.5f, cy = 0.002f;
            std::vector<Vector2> star;
            for (int i = 0; i < 10; ++i) {
                float a = a0 + i * PI / 5, r = i % 2 ? 0.02f : 0.048f;
                star.push_back({r * std::cos(a), cy + r * std::sin(a)});
            }
            for (size_t i = 0; i < star.size(); ++i) {
                Vector2 a = star[i], b = star[(i + 1) % star.size()];
                f.line(-a.x, a.y, -b.x, b.y, d * 1.1f);
            }
            for (int i = 0; i < 3; ++i) {
                float ph = std::fmod(t * 1.5f + i / 3.0f, 1.0f), x = (i - 1) * 0.06f, y = 0.045f - 0.02f * float(i % 2);
                f.dot(-x, y, d * (1.6f - ph), WHITE);
            }
            break;
        }
        case FACE_LOSS: {  // a big "L" and a droopy eye with a tear
            letter(f, 'L', -0.06f, -0.03f, 0.03f, 0.06f, d * 1.3f);
            f.arc(0.03f, 0.018f, 0.022f, 0.012f, PI + 0.2f, 2 * PI - 0.2f, d);  // a half-shut eye
            f.line(-(0.012f), 0.03f, -(0.048f), 0.022f, d);                   // a droopy lid
            float ph = std::fmod(t * 0.6f, 1.0f);
            f.dot(-(0.032f), 0.0f - ph * 0.05f, d * 1.2f * (1 - 0.4f * ph), {90, 160, 255, 255});
            break;
        }
        case FACE_LOOK: {  // one eye, the pupil going left, right, left
            float side = std::sin(t * 2.2f);
            f.arc(0, 0.0f, 0.056f, 0.036f, 0, 2 * PI, d * 1.2f);
            blob(side * 0.03f, 0.0f, 0.016f, 0.016f, 1);
            break;
        }
        case FACE_TSPIN: {  // a dizzy spiral that winds faster
            float a0 = -t * 6;
            for (float a = 0; a < 5.5f * PI; a += 0.22f) {
                float r = 0.004f + a * 0.0029f;
                f.dot(r * std::cos(a + a0), r * std::sin(a + a0) * 0.9f, d);
            }
            break;
        }
        case FACE_SHOCK: {  // a wide eye, a tiny pupil, and spikes all round
            float pulse = 1 + 0.08f * std::sin(t * 20);
            f.arc(0, 0.0f, 0.04f, 0.038f, 0, 2 * PI, d * 1.2f);
            f.dot(0.002f * std::sin(t * 40), 0.0f, d * 1.1f);
            for (int i = 0; i < 8; ++i) {
                float a = i * PI / 4 + 0.2f;
                f.line(std::cos(a) * 0.05f, std::sin(a) * 0.048f, std::cos(a) * 0.066f * pulse, std::sin(a) * 0.062f * pulse, d);
            }
            break;
        }
        case FACE_GIGGLE: {  // the eye squeezed into a sly arch >:)
            float sh = 0.002f * std::sin(t * 18);
            outline({{-0.064f, 0.004f}, {-0.04f, 0.03f}, {-0.01f, 0.042f}, {0.03f, 0.04f}, {0.058f, 0.016f}, {0.054f, -0.018f},
                     {0.02f, -0.04f}, {-0.03f, -0.036f}},
                    d * 1.2f);
            f.arc(-0.002f, 0.046f, 0.022f, 0.01f, 0.2f, PI - 0.2f, d);  // the little bump on top
            for (float w = 0; w <= 0.012f; w += d * 0.5f)                // a thick arch
                f.arc(0.0f, -0.016f + sh, 0.03f - w * 0.5f, 0.026f - w, 0.25f, PI - 0.1f, d);
            break;
        }
        case FACE_WAVE: {  // a big closed smiling eye, ^
            f.arc(0, -0.02f, 0.055f, 0.05f, 0.15f, PI - 0.15f, d * 1.4f);
            break;
        }
        case FACE_HANDUP: {  // a blank stare that doesn't move at all
            f.arc(0, 0.0f, 0.05f, 0.04f, 0, 2 * PI, d * 1.2f);
            f.dot(0, 0.0f, d * 1.4f);
            break;
        }
        case FACE_OMG: {  // a huge eye, the pupil shaking, and "!!"
            float jx = 0.004f * std::sin(t * 41), jy = 0.003f * std::sin(t * 33);
            f.arc(-0.012f + jx, 0.002f + jy, 0.052f, 0.05f, 0, 2 * PI, d * 1.2f);
            blob(-0.012f + jx * 2.5f, 0.002f + jy * 2.5f, 0.008f, 0.008f, 1);
            letter(f, '!', 0.05f + jx, -0.03f + jy, 0.012f, 0.06f, d);
            letter(f, '!', 0.066f + jx, -0.03f + jy, 0.012f, 0.06f, d);
            break;
        }
        case FACE_SLEEP: {  // a shut eye and Zs drifting up
            f.arc(-0.025f, 0.0f, 0.03f, 0.018f, PI + 0.15f, 2 * PI - 0.15f, d * 1.1f);
            for (int i = 0; i < 3; ++i)
                f.line(-(-0.04f + i * 0.015f), -0.016f, -(-0.044f + i * 0.019f), -0.026f, d * 0.8f);  // lashes
            for (int i = 0; i < 3; ++i) {
                float ph = std::fmod(t * 0.35f + i / 3.0f, 1.0f), sz = 0.012f + 0.012f * ph;
                letter(f, 'Z', 0.012f + ph * 0.04f, -0.02f + ph * 0.07f, sz, sz, d * 0.7f);
            }
            break;
        }
    }
}

void drawFace(const Rig& head, int face, float k, float t) {
    if (k <= 0.01f) return;
    faceShapes(face, t, [&](float u, float v, float d, Color col) {
        float a = 1 - sq((v - 0.004f) / 0.14f) - sq(u / 0.131f);  // onto the curved glass
        Vector3 at{0.141f * std::sqrt(std::max(a, 0.05f)) + 0.0035f, v, u};
        head.ball(at, {d * 0.45f, d * k, d * k}, col, {0, 0, 0}, 1.0f, 0.1f);
    });
}

// What floats round the head during some emotes (head frame).
void emoteExtras(const Rig& head, int e, float k, float t) {
    if (k <= 0.05f) return;
    if (e == EMOTE_MAD) {
        for (int s = -1; s <= 1; s += 2)
            for (int i = 0; i < 3; ++i) {  // steam from the ears
                float ph = std::fmod(t * 1.6f + i / 3.0f + (s > 0 ? 0.5f : 0.0f), 1.0f), r = (0.02f + 0.05f * ph) * k;
                head.ball({-0.01f, 0.02f + ph * 0.16f, s * (0.17f + ph * 0.12f)}, {r, r, r}, {235, 235, 240, 255}, {0, 0, 0}, 0.35f);
            }
    } else if (e == EMOTE_GG) {
        static const Color kConfetti[] = {{255, 90, 90, 255}, {255, 220, 80, 255}, {90, 220, 120, 255}, {90, 170, 255, 255}, {220, 120, 255, 255}};
        for (int i = 0; i < 14; ++i) {  // confetti drifting down
            float ph = std::fmod(t * 0.45f + i * 0.137f, 1.0f);
            float a = i * 2.39f;
            head.box({0.25f * std::cos(a) * (0.6f + 0.4f * ph), 0.55f - ph * 0.9f, 0.25f * std::sin(a) * (0.6f + 0.4f * ph)},
                     {0.022f * k, 0.004f, 0.014f * k}, kConfetti[i % 5], {t * 3 + i, t * 2 + i, 0}, 0.7f);
        }
    }
}

}  // namespace

void faceDots(int face, float t, const std::function<void(float u, float v, float d, Color c)>& dot) { faceShapes(face, t, dot); }

void drawAstronaut(const AstroPose& pose, Matrix base) {
    AstroPose p = pose;
    float drop = 0;  // beaming in: down from above, landing with a squash
    if (p.spawn >= 0 && p.dead < 0) {
        float a = p.spawn, f = 1 - sstep(0.0f, 0.5f, a);
        drop = 1.4f * f * f;
        if (a < 0.5f) p.air = std::max(p.air, 1.0f), p.rise = -3;
        p.land = std::max(p.land, std::sin(std::clamp((a - 0.45f) / 0.45f, 0.0f, 1.0f) * PI) * 0.9f);
    }
    if (p.dead >= 0) p.flinch = std::max(p.flinch, 1 - p.dead / 0.4f);  // the hit jolts the body back first
    const int emote = p.dead < 0 && p.emote > 0 && p.emote < EMOTE_COUNT ? p.emote : 0;
    const float ek = emote ? std::clamp(p.emoteK, 0.0f, 1.0f) : 0.0f;
    if (emote == EMOTE_HANDUP) p.idle *= 1 - ek;  // standing dead still
    if ((emote == EMOTE_COOL || emote == EMOTE_GOOFY || emote == EMOTE_LOSS) && p.moving < 0.3f) {  // dancing feet
        p.gait = p.time * (emote == EMOTE_LOSS ? 2.5f : emote == EMOTE_GOOFY ? 7.0f : 5.5f);
        p.moving = std::max(p.moving, 0.4f * ek);
        p.run = 0;
    }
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
    if (emote == EMOTE_TSPIN) {  // spinning, a little faster every second
        float a = pose.emoteAge;
        root = root.child({0, 0, 0}, {0, (2.0f * a + 1.4f * a * a) * ek, 0});
    }
    if (emote == EMOTE_VICTORY) root = root.child({0, 0, 0}, {0, std::sin(p.time * 1.6f) * 2.2f * ek, 0});  // twirling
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
    float hipY = std::max(legReach(leg[0].h, leg[0].k, leg[0].a), legReach(leg[1].h, leg[1].k, leg[1].a));
    float mv = p.moving;
    hipY += p.run * mv * 0.08f * std::max(0.0f, -std::cos(2 * p.gait));  // bounding flight on a run, in low gravity
    hipY += 0.004f * std::sin(t * 1.7f) * (1 - mv);                       // breathing
    if (p.seated) hipY = 0.46f;
    float shiftZ = (-0.014f * std::cos(p.gait) * mv * (1 - p.run) + 0.012f * std::sin(t * 0.45f) * p.idle) * (1 - p.air);
    float lean = p.lean - 0.32f * p.flinch + 0.22f * p.land;
    float twist = p.showGun ? 0.0f : -0.07f * std::sin(p.gait) * mv;      // shoulders swing against the hips
    float roll = p.bank + 0.03f * std::cos(p.gait) * mv * (1 - p.run) * (1 - p.air);
    if (emote) {
        float still = ek * (1 - std::min(1.0f, pose.moving * 2)) * (1 - p.air);  // the big moves only standing
        switch (emote) {
            case EMOTE_SERIOUS: lean -= 0.06f * ek; break;
            case EMOTE_HAPPY: hipY += 0.03f * std::max(0.0f, std::sin(t * 6)) * still; break;
            case EMOTE_MAD: lean += 0.12f * ek; hipY += 0.025f * std::max(0.0f, std::sin(t * 9)) * still; break;
            case EMOTE_SUS: lean += 0.12f * ek; break;
            case EMOTE_GG: hipY += 0.02f * std::max(0.0f, std::sin(t * 6.5f)) * still; break;
            case EMOTE_GOOFY:
                roll += 0.18f * std::sin(t * 6.3f) * ek;
                hipY += 0.04f * std::fabs(std::sin(t * 7)) * still;
                break;
            case EMOTE_GOODGAME: lean -= 0.04f * ek; break;
            case EMOTE_VICTORY: hipY += 0.08f * std::max(0.0f, std::sin(t * 9)) * still; break;
            case EMOTE_LOSS: lean += 0.3f * ek; roll += 0.08f * std::sin(t * 1.5f) * ek; break;
            case EMOTE_SLEEP: lean += 0.12f * ek; hipY += 0.006f * std::sin(t * 1.4f) * ek; break;
            case EMOTE_WAVE: roll += 0.05f * std::sin(t * 5) * ek; break;
            case EMOTE_LOOK: lean *= 1 - ek; break;
            case EMOTE_SHOCK: {  // jumps back at the start, then stands rigid
                float a = pose.emoteAge;
                lean -= (0.22f + 0.15f * std::max(0.0f, 1 - a / 0.4f)) * ek;
                hipY += 0.12f * std::sin(std::clamp(a / 0.35f, 0.0f, 1.0f) * PI) * still;
                break;
            }
            case EMOTE_GIGGLE: lean += (0.12f + 0.03f * std::sin(t * 18)) * ek; roll += 0.03f * std::sin(t * 18) * ek; break;  // shoulders shaking
            case EMOTE_TSPIN: lean *= 1 - ek; roll *= 1 - ek; break;
            case EMOTE_HANDUP: lean *= 1 - ek; roll *= 1 - ek; hipY -= 0.004f * std::sin(t * 1.7f) * ek; break;  // not even breathing
            case EMOTE_OMG:
                lean -= 0.15f * ek;
                hipY += 0.13f * std::fabs(std::sin(t * 8)) * still;  // jumping about
                twist += 0.3f * std::sin(t * 4.3f) * ek;
                break;
            case EMOTE_COOL:
                roll += 0.12f * std::sin(t * 5.5f) * ek;
                twist += 0.25f * std::sin(t * 2.75f) * ek;
                hipY += 0.03f * std::fabs(std::sin(t * 5.5f)) * still;
                break;
        }
    }
    Rig hipL = Rig{MatrixIdentity()}.child({0, hipY, shiftZ}, {roll, twist, -lean});
    Rig hip{MatrixMultiply(hipL.base, root.base)};

    for (int s = -1; s <= 1; s += 2) {
        const LegAngles& L = leg[s > 0 ? 1 : 0];
        Rig thigh = hip.child({0, 0, 0.095f * s}, {0, -p.legYaw * (p.gliding || p.seated ? 0.0f : 1.0f), 0})
                        .child({0, 0, 0}, {-(L.abd + roll * 0.0f) * s, 0, L.h + lean});
        thigh.mesh(K.thigh[s > 0 ? 1 : 0], tint, shine);
        if (fine && on(64)) thigh.soft({0.0f, -0.074f, 0.081f * s}, {0.07f, 0.01f, 0.008f}, p.team);  // pocket trim
        if (style == STYLE_SCOUT) thigh.soft({0.0f, -kThigh * 0.5f, 0.088f * s}, {0.024f, kThigh * 0.85f, 0.006f}, acc, {0, 0, 0}, 0, 0.5f);  // racing stripe
        Rig shin = thigh.child({0, -kThigh, 0}, {0, 0, L.k});
        shin.mesh(K.shin, acc, shine);
        if (style == STYLE_ARMOR) shin.soft({0.052f, -kShin * 0.45f, 0}, {0.022f, kShin * 0.62f, 0.075f}, tint, {0, 0, 0}, 0, 0.6f);  // shin guard
        if (style == STYLE_HEAVY) shin.ballHi({0.045f, -0.01f, 0}, {0.07f, 0.075f, 0.085f}, acc, 0, 0.5f);                          // knee pad
        Rig boot = shin.child({0, -kShin, 0}, {0, 0, L.a});
        boot.mesh(K.boot, acc, shine);
        if (on(64)) boot.ring({0.02f, -0.008f, 0}, {0.2f, 0.012f, 0.15f}, p.team, {0, 0, 0}, 0, 0.4f);  // boot strap
        if (fine && on(128)) boot.soft({0.0f, -0.008f, 0.074f * s}, {0.03f, 0.02f, 0.006f}, CHROME, {0, 0, 0}, 0, 0.92f);  // buckle
    }

    // ---- torso and backpack: one sculpted piece ----
    hip.mesh(K.torso, tint, shine);
    if (on(128)) hip.soft({0.11f, -0.004f, 0}, {0.012f, 0.04f, 0.058f}, CHROME, {0, 0, 0}, 0, 0.92f);  // belt buckle
    hip.ring({0, 0.312f, 0}, {0.2f, 0.035f, 0.2f}, CHROME, {0, 0, 0}, 0, 0.9f);                 // helmet ring
    if (on(4)) hip.box({0.156f, 0.165f, 0.0f}, {0.004f, 0.042f, 0.09f}, SCREEN, {0, 0, -0.12f}, 0.7f);  // chest display
    hip.soft({-0.237f, 0.2f, 0}, {0.012f, 0.15f, 0.15f}, p.team);                             // backpack panel
    // ---- design pieces ----
    if (style == STYLE_ARMOR) {
        hip.soft({0.158f, 0.215f, 0}, {0.045f, 0.13f, 0.27f}, acc, {0, 0, -0.1f}, 0, 0.6f);   // chest plate
        hip.soft({0.135f, 0.07f, 0}, {0.04f, 0.07f, 0.2f}, acc, {0, 0, 0.05f}, 0, 0.6f);      // belly plate
        hip.soft({0.02f, 0.0f, 0}, {0.27f, 0.035f, 0.3f}, acc, {0, 0, 0}, 0, 0.5f);           // armoured belt
    } else if (style == STYLE_SCOUT) {
        for (int s = -1; s <= 1; s += 2)
            hip.soft({0.155f, 0.13f, 0.055f * s}, {0.008f, 0.3f, 0.026f}, acc, {0, 0, -0.06f}, 0, 0.5f);  // racing stripes
    } else if (style == STYLE_HEAVY) {
        hip.cyl({-0.29f, 0.17f, 0}, {0.13f, 0.3f, 0.13f}, acc, {0, 0, 0}, 0, 0.6f);          // big centre tank
        hip.ring({-0.29f, 0.3f, 0}, {0.14f, 0.02f, 0.14f}, CHROME, {0, 0, 0}, 0, 0.9f);
        hip.ring({0, 0.29f, 0}, {0.3f, 0.05f, 0.3f}, acc, {0, 0, 0}, 0, 0.5f);               // armoured collar
    } else if (style == STYLE_COMMANDER) {
        float flap = -(0.1f + 0.35f * p.moving * (0.4f + p.run) + 0.45f * p.air + 0.04f * std::sin(t * 1.3f));
        if (p.gliding || p.seated) flap = -0.05f;
        hip.child({-0.3f, 0.29f, 0}, {0, 0, flap}).soft({0, -0.37f, 0}, {0.014f, 0.74f, 0.44f}, acc, {0, 0, 0}, 0, 0.15f);  // cape
        hip.soft({0.152f, 0.2f, 0}, {0.012f, 0.03f, 0.24f}, p.visor, {0, 0, -0.1f}, 0, 0.9f);  // gold sash
    }
    if (fine && on(4)) {
        hip.cyl({0.158f, 0.122f, -0.05f}, {0.026f, 0.012f, 0.026f}, {210, 70, 55, 255}, {0, 0, PI / 2 - 0.12f}, 0.2f, 0.6f);  // dials
        hip.cyl({0.158f, 0.122f, 0.0f}, {0.022f, 0.012f, 0.022f}, CHROME, {0, 0, PI / 2 - 0.12f}, 0, 0.85f);
        hip.cyl({0.158f, 0.122f, 0.05f}, {0.026f, 0.012f, 0.026f}, {240, 190, 60, 255}, {0, 0, PI / 2 - 0.12f}, 0.2f, 0.6f);
        hip.box({0.118f, 0.245f, -0.06f}, {0.006f, 0.016f, 0.016f}, {90, 220, 120, 255}, {0, 0, 0}, 1);  // status lights
        hip.box({0.118f, 0.245f, -0.035f}, {0.006f, 0.016f, 0.016f}, {255, 90, 60, 255}, {0, 0, 0}, 1);
        for (int s = -1; s <= 1; s += 2) hip.mesh(hose(s), {58, 60, 66, 255}, 0.35f);
    }
    if (fine && on(128)) hip.ballHi({0.105f, 0.21f, 0.085f}, {0.012f, 0.05f, 0.05f}, p.team, 0, 0.3f);  // mission patch
    for (int s = -1; s <= 1; s += 2) {
        if (fine && on(64)) {
            hip.ring({-0.19f, 0.25f, 0.15f * s}, {0.08f, 0.012f, 0.08f}, p.team, {0, 0, 0}, 0, 0.4f);  // tank bands
            hip.ring({-0.19f, 0.09f, 0.15f * s}, {0.08f, 0.012f, 0.08f}, p.team, {0, 0, 0}, 0, 0.4f);
        }
        if (on(2)) {
            hip.cyl({-0.2f, 0.035f, 0.08f * s}, {0.05f, 0.04f, 0.05f}, {70, 70, 75, 255}, {0, 0, 0}, 0, 0.5f);
            hip.bell({-0.2f, -0.02f, 0.08f * s}, {0.085f, 0.08f, 0.085f}, {95, 92, 96, 255});
        }
        if (p.thrusting) {
            hip.ball({-0.2f, -0.05f, 0.08f * s}, {0.06f, 0.02f, 0.06f}, {255, 210, 140, 255}, {0, 0, 0}, 1);  // glowing throat
            flame(hip, {-0.2f, -0.06f, 0.08f * s}, 0.38f, t + s);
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
        Vector3 fist[2] = {Vector3Transform({0.115f, 0.012f, -0.03f}, gunM), Vector3Transform({0, 0, 0}, gunM)};
        for (int s = -1; s <= 1; s += 2) {
            Vector3 S = Vector3Transform({0, 0.27f, 0.2f * s}, hipL.base);
            Matrix um, fm;
            armIK(S, fist[s > 0 ? 1 : 0], Vector3Normalize({-0.25f, -1.0f, 0.6f * s}), um, fm);
            Rig upper{MatrixMultiply(um, root.base)};
            upper.mesh(K.upper, tint, shine);
            shoulderPad(upper, s);
            Rig lower{MatrixMultiply(fm, root.base)};
            lower.mesh(K.fore[s > 0 ? 1 : 0], acc, shine);
            if (fine && s < 0 && on(4)) lower.box({0.0f, -0.11f, -0.0605f}, {0.05f, 0.04f, 0.003f}, SCREEN, {0, 0, 0}, 0.75f);  // wrist screen
            glove(lower.child({0, -0.165f, 0}, {0, 0.5f * s, 0}), p.team, fine, false);
        }
        drawGunModel(p.gun, MatrixMultiply(MatrixScale(0.55f, 0.55f, 0.55f), MatrixMultiply(gunM, root.base)), t, 0, p.gunSkin);
    } else {
        for (int s = -1; s <= 1; s += 2) {
            // arms swing against the legs: the right arm goes forward with the left leg
            float amp = mv * mixf(0.42f, 0.85f, p.run);
            float swing = -std::sin(p.gait + (s > 0 ? 0.0f : PI)) * amp;
            float flex = swing + 0.12f * p.run * mv;
            float abd = 0.1f + 0.04f * std::sin(t * 0.8f + s) * p.idle;
            float elbow = 0.2f + mv * mixf(0.12f, 1.35f, p.run) + 0.3f * std::max(0.0f, swing);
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
            ArmTarget at{0, 0, 0, 0, false};
            if (emote) {
                at = emoteArm(emote, s, t);
                float w = ek * at.w;
                flex = mixf(flex, at.flex - lean, w);  // emote arms ignore the lean
                abd = mixf(abd, at.abd, w);
                elbow = mixf(elbow, at.elbow, w);
                if (w > 0.5f && at.w > 0) openHand = at.open;
            }
            if (p.dead >= 0) {
                float k = sstep(0.0f, 0.75f, p.dead);
                flex = mixf(flex, 2.7f + 0.15f * s, k);
                abd = mixf(abd, 0.75f, k);
                elbow = mixf(elbow, 0.6f, k);
            }
            Vector3 rot = {-abd * s, 0, flex + lean};
            if (p.gliding) rot = {-1.45f * s, 0, 0.1f + 0.04f * std::sin(t * 6 + s)};  // spread wide to hold the wing
            Rig upper = hip.child({0, 0.27f, 0.2f * s}, rot);
            Rig lower = upper.child({0, -0.21f, 0}, {0, 0, p.gliding ? 0.0f : elbow});
            if (at.ik && ek > 0) {  // the hand goes to a place on the body
                float sf = float(s);
                Vector3 S = Vector3Transform({0, 0.27f, 0.2f * sf}, hipL.base);
                Vector3 rest = Vector3Transform({0.02f, -0.12f, 0.24f * sf}, hipL.base);
                Vector3 goal = Vector3Transform({at.hand.x, at.hand.y, at.hand.z * sf}, hipL.base);
                Matrix um, fm;
                armIK(S, Vector3Lerp(rest, goal, ek), Vector3Normalize({at.pole.x, at.pole.y, at.pole.z * sf}), um, fm);
                upper = Rig{MatrixMultiply(um, root.base)};
                lower = Rig{MatrixMultiply(fm, root.base)};
            }
            upper.mesh(K.upper, tint, shine);
            shoulderPad(upper, s);
            lower.mesh(K.fore[s > 0 ? 1 : 0], acc, shine);
            if (fine && s < 0 && on(4)) lower.box({0.0f, -0.11f, -0.0605f}, {0.05f, 0.04f, 0.003f}, SCREEN, {0, 0, 0}, 0.75f);  // wrist screen
            glove(lower.child({0, -0.165f, 0}, {0, at.ik && ek > 0 ? 0.5f * s : 0.0f, 0}), p.team, fine, openHand);
        }
        if (emote && p.showGun && !p.gliding)  // the gun slung on the back
            drawGunModel(p.gun, MatrixMultiply(MatrixScale(0.5f, 0.5f, 0.5f), hip.child({-0.27f, 0.2f, 0}, {0.9f, PI / 2, 0}).base), t, 0, p.gunSkin);
    }

    // ---- helmet: looks along the aim and stays level while the body leans ----
    float look = p.gliding ? 1.0f : p.aimPitch * 0.5f + lean * 0.7f + 0.3f * p.flinch;
    if (p.dead >= 0) look = 0.35f;
    float headYaw = 0.3f * std::sin(t * 0.23f) * p.idle * (aiming ? 0.3f : 1.0f);
    float headRoll = 0;
    if (emote) {  // the head joins in, and faces the way the body does
        float hl = emote == EMOTE_SERIOUS ? -0.08f : emote == EMOTE_HAPPY ? 0.12f : emote == EMOTE_LOSS ? -0.3f
                 : emote == EMOTE_SLEEP ? -0.42f + 0.05f * std::sin(t * 1.4f) : emote == EMOTE_GOODGAME ? 0.1f * std::sin(t * 5) : 0.0f;
        look = mixf(look, hl + lean * 0.3f, ek);
        headYaw *= 1 - ek;
        if (emote == EMOTE_COOL) headRoll = 0.15f * std::sin(t * 5.5f + 0.6f) * ek;
        if (emote == EMOTE_SERIOUS) headRoll = 0.22f * ek;  // head on one side
        if (emote == EMOTE_SUS) headRoll = -0.12f * ek;
        if (emote == EMOTE_MAD) headYaw += 0.08f * std::sin(t * 18) * ek;
        if (emote == EMOTE_GOOFY) headRoll = 0.3f * std::sin(t * 4.7f) * ek;
        if (emote == EMOTE_SLEEP) headRoll = 0.18f * ek;
        if (emote == EMOTE_HANDUP || emote == EMOTE_TSPIN) look = mixf(look, 0.0f, ek);
        if (emote == EMOTE_SHOCK) look = mixf(look, 0.15f, ek), headYaw += 0.04f * std::sin(t * 37) * ek;
        if (emote == EMOTE_LOOK) {  // left, right, left again, then straight on
            float a = pose.emoteAge, turn = 0.95f;
            float y = a < 0.8f ? turn * sstep(0.0f, 0.5f, a)
                    : a < 1.7f ? turn * (1 - 2 * sstep(0.8f, 1.4f, a))
                    : a < 2.7f ? -turn + 2 * turn * sstep(1.7f, 2.3f, a)
                               : turn * (1 - sstep(2.8f, 3.3f, a));
            headYaw += y * ek;
            look = mixf(look, 0.0f, ek);
        }
        if (emote == EMOTE_OMG) look = mixf(look, 0.25f, ek), headYaw += 0.15f * std::sin(t * 11) * ek;
    }
    Rig head = hip.child({0.0f, 0.42f, 0}, {headRoll, headYaw, look});
    head.mesh(K.helmet, tint, 0.62f);                                  // glossy shell
    float faceK = p.face > 0 ? std::clamp(p.faceK, 0.0f, 1.0f) : 0.0f;
    if (!fine) faceK = 0;
    auto screen = [&](Color c) {  // a lit face darkens the glass behind it, like a screen
        Color dark{14, 18, 28, 255};
        float m = faceK * 0.75f;
        return Color{(unsigned char)(c.r + (dark.r - c.r) * m), (unsigned char)(c.g + (dark.g - c.g) * m), (unsigned char)(c.b + (dark.b - c.b) * m), 255};
    };
    if (on(1)) head.mesh(K.visor, screen(p.visor.r == 214 && p.visor.g == 160 ? VISOR_GOLD : p.visor), 1.0f);  // visor (mirror)
    else head.mesh(K.visor, screen({26, 32, 44, 255}), 0.95f);                 // clear glass
    drawFace(head, p.face, faceK, t);
    if (fine && emote) emoteExtras(head, emote, ek, t);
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
    if (p.shield > 0) {
        Color sh{120, 200, 255, 255};
        root.ball({0, 0.55f, 0}, {0.03f, 0.03f, 0.03f}, sh, {0, 0, 0}, 1);
    }
}

// ---------------------------------------------------------------------------
// Guns: grip at the origin, barrel along +X
// ---------------------------------------------------------------------------
void drawGunModel(int gun, Matrix base, float t, float flash, int skin) {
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
