#include "gunfx.hpp"

#include <algorithm>
#include <cmath>

#include "rlgl.h"

namespace {
constexpr size_t kMost = 2500;

float rnd(float a) { return GetRandomValue(-10000, 10000) / 10000.0f * a; }
float rnd01() { return GetRandomValue(0, 10000) / 10000.0f; }

// Two directions square to d.
void basis(Vector3 d, Vector3& u, Vector3& w) {
    Vector3 up = std::fabs(d.y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
    u = Vector3Normalize(Vector3CrossProduct(d, up));
    w = Vector3CrossProduct(u, d);
}

// A direction within `spread` degrees of d.
Vector3 cone(Vector3 d, float spreadDeg) {
    Vector3 u, w;
    basis(d, u, w);
    float t = spreadDeg * DEG2RAD * std::sqrt(rnd01()), ph = rnd01() * 2 * PI;
    return Vector3Normalize(Vector3Add(Vector3Scale(d, std::cos(t)),
                                       Vector3Add(Vector3Scale(u, std::sin(t) * std::cos(ph)), Vector3Scale(w, std::sin(t) * std::sin(ph)))));
}

Vector3 anyDir() {
    float z = rnd(1), ph = rnd01() * 2 * PI, r = std::sqrt(std::max(0.0f, 1 - z * z));
    return {r * std::cos(ph), z, r * std::sin(ph)};
}

Color col(const unsigned char* c) { return {c[0], c[1], c[2], 255}; }
Color lerpC(Color a, Color b, float k) {
    auto l = [&](unsigned char x, unsigned char y) { return (unsigned char)std::lround(x + (y - x) * std::clamp(k, 0.0f, 1.0f)); };
    return {l(a.r, b.r), l(a.g, b.g), l(a.b, b.b), l(a.a, b.a)};
}
Color hue(float h) {  // a bright colour around the wheel
    float r = std::clamp(std::fabs(std::fmod(h * 6, 6.0f) - 3) - 1, 0.0f, 1.0f), g = std::clamp(2 - std::fabs(std::fmod(h * 6, 6.0f) - 2), 0.0f, 1.0f),
          b = std::clamp(2 - std::fabs(std::fmod(h * 6, 6.0f) - 4), 0.0f, 1.0f);
    return {(unsigned char)(70 + 185 * r), (unsigned char)(70 + 185 * g), (unsigned char)(70 + 185 * b), 255};
}

// One particle of emitter e, at `at`, going along d (i of n, for rings and spirals; t along a trail).
void one(const FxEmitter& e, Vector3 at, Vector3 d, int i, int n, float t, std::vector<Particle>& out) {
    if (out.size() >= kMost) return;
    Vector3 u, w;
    basis(d, u, w);
    Vector3 v{};
    float sp = e.speed * (0.7f + 0.6f * rnd01());
    Color a = col(e.a), b = col(e.b);
    float size = e.size * (0.75f + 0.5f * rnd01()), life = e.life * (0.7f + 0.6f * rnd01());
    switch (e.shape) {
        case FXS_SPRAY: v = Vector3Scale(cone(d, e.spread), sp); break;
        case FXS_BURST: v = Vector3Scale(anyDir(), sp); break;
        case FXS_RING: {
            float ph = 2 * PI * (i + rnd(0.2f)) / float(std::max(1, n));
            Vector3 r = Vector3Add(Vector3Scale(u, std::cos(ph)), Vector3Scale(w, std::sin(ph)));
            v = Vector3Scale(r, sp);
            break;
        }
        case FXS_SPIRAL: {
            float ph = t * 40 + 2 * PI * i / float(std::max(1, n)) * 3;
            Vector3 r = Vector3Add(Vector3Scale(u, std::cos(ph)), Vector3Scale(w, std::sin(ph)));
            at = Vector3Add(at, Vector3Scale(r, 0.06f + e.spread * 0.001f));
            v = Vector3Add(Vector3Scale(r, sp), Vector3Scale(d, sp * 0.3f));
            break;
        }
        case FXS_FOUNTAIN: v = Vector3Scale(cone({0, 1, 0}, std::max(10.0f, e.spread)), sp); break;
        case FXS_SPARKS: v = Vector3Scale(cone(d, std::max(20.0f, e.spread)), sp * 1.4f), life *= 0.6f, size *= 0.7f; break;
        case FXS_SMOKE: v = Vector3Add(Vector3Scale(anyDir(), sp * 0.4f), Vector3Scale(cone(d, e.spread), sp * 0.6f)); break;
        case FXS_CONFETTI: {
            v = Vector3Scale(cone(d, std::max(20.0f, e.spread)), sp);
            float k = rnd01();  // each piece a colour between the two, or a bright random one
            a = GetRandomValue(0, 2) ? lerpC(a, b, k) : hue(rnd01());
            b = a;
            break;
        }
        default: return;
    }
    out.push_back({at, v, life, life, size, a, e.glow && e.shape != FXS_SMOKE, b, e.gravity, e.drag});
}
}  // namespace

void emitGunShot(const GunFx& fx, Vector3 muzzle, Vector3 end, bool hitSomething, std::vector<Particle>& out) {
    Vector3 path = Vector3Subtract(end, muzzle);
    float len = Vector3Length(path);
    Vector3 d = len > 1e-4f ? Vector3Scale(path, 1 / len) : Vector3{1, 0, 0};
    const FxEmitter& m = fx.e[FXE_MUZZLE];
    for (int i = 0; m.shape && i < m.count; ++i) one(m, muzzle, d, i, m.count, 0, out);
    const FxEmitter& t = fx.e[FXE_TRAIL];
    if (t.shape && len > 0.2f) {
        // count is a metre's worth (at least a few along a short shot), at most 300 in all
        int n = std::clamp(int(t.count * std::min(len, 60.0f) / 6.0f), 3, 300);
        for (int i = 0; i < n; ++i) {
            float k = (i + rnd01()) / float(n);
            one(t, Vector3Add(muzzle, Vector3Scale(path, k)), d, i, n, k * len, out);
        }
    }
    const FxEmitter& h = fx.e[FXE_HIT];
    if (h.shape) {
        Vector3 back = Vector3Scale(d, -1);  // sprays come back off what it hit
        for (int i = 0; i < h.count; ++i) one(h, Vector3Add(end, Vector3Scale(back, 0.05f)), hitSomething ? back : d, i, h.count, 0, out);
    }
}

void emitGunHeld(const GunFx& fx, Vector3 muzzle, Vector3 dir, float dt, float& acc, std::vector<Particle>& out) {
    const FxEmitter& e = fx.e[FXE_HELD];
    if (!e.shape) { acc = 0; return; }
    acc += e.count * dt;
    int n = 0;
    while (acc >= 1 && n < 20) acc -= 1, ++n;
    static int turn = 0;
    for (int i = 0; i < n; ++i) one(e, muzzle, dir, turn++ % 12, 12, float(GetTime()), out);
}

void stepParticles(std::vector<Particle>& ps, float dt) {
    for (auto& q : ps) {
        q.life -= dt;
        q.v.y -= q.grav * dt;
        q.p = Vector3Add(q.p, Vector3Scale(q.v, dt));
        q.v = Vector3Scale(q.v, std::max(0.0f, 1 - q.drag * dt));
    }
    ps.erase(std::remove_if(ps.begin(), ps.end(), [](const Particle& q) { return q.life <= 0; }), ps.end());
}

void drawParticleList(const std::vector<Particle>& ps, const Camera3D& cam) {
    rlDisableDepthMask();
    for (int pass = 0; pass < 2; ++pass) {
        BeginBlendMode(pass == 0 ? BLEND_ALPHA : BLEND_ADDITIVE);
        for (auto& q : ps) {
            if (q.additive != (pass == 1)) continue;
            float k = q.life / q.maxLife;
            Color c = q.c2.a ? lerpC(q.c2, q.c, k) : q.c;
            c.a = (unsigned char)(q.c.a * (q.additive ? k : std::min(1.0f, k * (1 - k) * 4)));
            float size = q.additive ? q.size * (0.5f + k * 0.5f) : q.size * (1.5f - k);
            DrawBillboard(cam, gfx.glow, q.p, size, c);
        }
        EndBlendMode();
    }
    rlEnableDepthMask();
}
