#include "render.hpp"

#include <algorithm>
#include <cmath>

static constexpr float PI = 3.14159265f;
static constexpr float FOV = 1.15f;  // horizontal field of view, radians

RGB playerColor(const World& w, const Player& p) {
    if (w.mode == Mode::TDM) return p.team == 0 ? RGB{230, 90, 50} : RGB{70, 140, 240};
    static const RGB pal[] = {{240, 240, 240}, {80, 200, 120}, {240, 200, 60}, {200, 90, 220},
                              {80, 200, 230},  {240, 130, 60}, {150, 150, 255}, {255, 110, 140}};
    return pal[p.id % 8];
}

namespace {

struct Light {
    float day = 1;        // 0 night .. 1 noon
    float sunAz = 0.8f;   // world azimuth of the sun
    float sunEl = 0.5f;   // elevation, radians
    RGB skyTop, skyHorizon, fog;
};

Light lighting(const World& w) {
    Light L;
    if (w.mode == Mode::Explore) {
        // One Martian day every 4 minutes.
        float t = w.clock / 240.0f * 2 * PI;
        L.sunEl = std::sin(t) * 1.1f;
        L.sunAz = 0.8f + std::cos(t) * 1.4f;
        L.day = std::clamp(std::sin(t) * 2.2f + 0.35f, 0.08f, 1.0f);
    }
    RGB dayTop{176, 122, 88}, dayHor{226, 176, 132}, nightTop{4, 4, 14}, nightHor{38, 24, 30};
    L.skyTop = mix(nightTop, dayTop, L.day);
    L.skyHorizon = mix(nightHor, dayHor, L.day);
    // Martian sunsets are blue-ish near the sun.
    float dusk = std::clamp(1 - std::fabs(L.sunEl) * 4, 0.0f, 1.0f) * (L.sunEl > -0.2f ? 1.0f : 0.0f);
    L.skyHorizon = mix(L.skyHorizon, RGB{120, 110, 140}, dusk * 0.4f);
    L.fog = L.skyHorizon;
    return L;
}

RGB sandColor(float fx, float fy) {
    float n = vnoise(fx * 0.9f, fy * 0.9f) * 0.55f + vnoise(fx * 3.1f, fy * 3.1f) * 0.25f;
    RGB c = rgb(150 + n * 60, 72 + n * 35, 40 + n * 18);
    float pebble = hash2(int(std::floor(fx * 6)), int(std::floor(fy * 6)));
    if (pebble > 0.94f) c = scale(c, 0.7f);
    else if (pebble < 0.03f) c = scale(c, 1.15f);
    return c;
}

RGB wallTexture(int type, float u, float v, float cellSeed) {
    switch (type) {
        case METAL: {
            RGB base{150, 150, 158};
            if (v > 0.12f && v < 0.2f) base = {210, 110, 40};  // orange stripe
            if (std::fmod(u * 2, 1.0f) < 0.05f || std::fmod(v * 3, 1.0f) < 0.04f) base = scale(base, 0.6f);
            float rivet = std::fmod(u * 2, 1.0f), rv = std::fmod(v * 3, 1.0f);
            if (std::fabs(rivet - 0.12f) < 0.04f && std::fabs(rv - 0.15f) < 0.05f) base = {200, 200, 205};
            return base;
        }
        case GLASS: {
            RGB base{90, 170, 190};
            if (std::fabs(u - v * 0.5f - 0.3f) < 0.05f) base = {200, 240, 250};  // glint
            if (u < 0.06f || u > 0.94f || std::fmod(v, 1.0f) < 0.05f) base = {120, 120, 128};
            return base;
        }
        case CLIFF:
        case BORDER: {
            float strata = std::sin(v * 9 + vnoise(u * 3 + cellSeed, v) * 2.5f) * 0.5f + 0.5f;
            RGB a{150, 70, 42}, b{110, 50, 32};
            RGB c = mix(a, b, strata);
            float n = vnoise(u * 6 + cellSeed * 3, v * 6);
            return scale(c, 0.8f + n * 0.35f);
        }
        case ROCK:
        default: {
            float n = vnoise(u * 5 + cellSeed * 7, v * 5) * 0.6f + vnoise(u * 13, v * 13 + cellSeed) * 0.4f;
            RGB c = rgb(120 + n * 50, 58 + n * 25, 38 + n * 15);
            if (n > 0.78f) c = scale(c, 0.75f);
            return c;
        }
    }
}

RGB applyFog(RGB c, float dist, const Light& L, float k) {
    float f = 1 - std::exp(-dist * k);
    return mix(scale(c, 0.25f + 0.75f * L.day), L.fog, f);
}

// --- Sprites -----------------------------------------------------------------
enum SpriteKind { SPR_PLAYER, SPR_MEDKIT, SPR_LANDMARK, SPR_CRATE, SPR_EFFECT, SPR_BEAM };

RGB gunColor(int g) { return {kGuns[g].r, kGuns[g].g, kGuns[g].b}; }

struct Sprite {
    float x, y;
    SpriteKind kind;
    int idx;       // player / pickup / landmark index
    float width, height, lift;
    float depth = 0;
};

bool inEllipse(float u, float v, float cu, float cv, float ru, float rv) {
    float a = (u - cu) / ru, b = (v - cv) / rv;
    return a * a + b * b <= 1;
}

// Astronaut. front: are they facing us? Returns false for transparent.
bool astronaut(float u, float v, RGB team, bool front, bool flash, RGB gunCol, RGB& out) {
    // helmet
    if (inEllipse(u, v, 0.5f, 0.17f, 0.2f, 0.15f)) {
        if (front && inEllipse(u, v, 0.5f, 0.18f, 0.14f, 0.09f)) out = {225, 170, 60};  // gold visor
        else out = {235, 235, 235};
        return true;
    }
    // backpack (seen from behind)
    if (!front && u > 0.28f && u < 0.72f && v > 0.32f && v < 0.6f) { out = {150, 150, 155}; return true; }
    // torso
    if (u > 0.24f && u < 0.76f && v > 0.3f && v < 0.68f) {
        out = front && v > 0.38f && v < 0.44f && u > 0.4f && u < 0.6f ? RGB{40, 40, 40} : team;
        return true;
    }
    // arms
    if (((u > 0.1f && u < 0.24f) || (u > 0.76f && u < 0.9f)) && v > 0.32f && v < 0.6f) { out = scale(team, 0.8f); return true; }
    // blaster
    if (u > 0.64f && u < 0.98f && v > 0.48f && v < 0.56f) { out = scale(gunCol, 0.8f); return true; }
    if (flash && inEllipse(u, v, 0.98f, 0.52f, 0.1f, 0.08f)) { out = mix(gunCol, RGB{255, 255, 255}, 0.6f); return true; }
    // legs and boots
    if (((u > 0.28f && u < 0.46f) || (u > 0.54f && u < 0.72f)) && v >= 0.68f) {
        out = v > 0.92f ? RGB{70, 60, 55} : RGB{225, 225, 225};
        return true;
    }
    return false;
}

// Weapon crate, striped in its gun's colour. Rare guns glow.
bool crate(float u, float v, int gun, float clock, RGB& out) {
    if (u < 0.08f || u > 0.92f || v < 0.2f || v > 0.95f) {
        if (gun >= GUN_RAIL && inEllipse(u, v, 0.5f, 0.55f, 0.5f, 0.45f)) {  // glow
            out = gunColor(gun);
            return std::fmod(clock * 3, 1.0f) < 0.5f && hash2(int(u * 20), int(v * 20)) > 0.6f;
        }
        return false;
    }
    RGB g = gunColor(gun);
    out = {90, 80, 70};
    if (v > 0.45f && v < 0.65f) out = g;                                     // stripe
    if (u < 0.14f || u > 0.86f || v < 0.26f || v > 0.89f) out = {60, 55, 50}; // frame
    if (gun == GUN_BLACKHOLE && inEllipse(u, v, 0.5f, 0.55f, 0.12f, 0.1f)) out = {10, 0, 20};
    return true;
}

// Short-lived effects. t goes from 1 (new) to 0 (gone).
bool effectShape(int kind, int gun, float u, float v, float t, RGB& out) {
    float d = std::hypot(u - 0.5f, v - 0.5f) * 2;  // 0 centre .. 1 edge
    if (kind == FX_IMPLODE) {
        float r = 0.25f + 0.6f * t;  // ring shrinks into the hole
        if (d < 0.3f) { out = {0, 0, 0}; return true; }
        if (std::fabs(d - r) < 0.08f) { out = mix(RGB{255, 160, 70}, RGB{170, 70, 255}, d); return true; }
        return false;
    }
    if (kind == FX_BLAST) {
        float r = 1 - t * 0.6f;
        if (d > r) return false;
        out = mix(RGB{255, 255, 230}, gunColor(gun), d / r);
        return hash2(int(u * 24), int(v * 24 + t * 30)) > d * 0.7f;
    }
    if (d > 1) return false;
    out = mix(RGB{255, 255, 255}, gunColor(gun), d);  // beam dot
    return true;
}

bool medkit(float u, float v, RGB& out) {
    if (u < 0.1f || u > 0.9f || v < 0.15f || v > 0.95f) return false;
    out = {235, 235, 235};
    bool cross = (std::fabs(u - 0.5f) < 0.1f && v > 0.35f && v < 0.75f) || (std::fabs(v - 0.55f) < 0.1f && u > 0.3f && u < 0.7f);
    if (cross) out = {210, 40, 40};
    if (v < 0.25f) out = {110, 200, 110};
    return true;
}

bool landmarkShape(int kind, float u, float v, float clock, RGB& out) {
    switch (kind) {
        case LM_BEACON:
            if (std::fabs(u - 0.5f) < 0.06f && v > 0.15f) { out = {170, 170, 175}; return true; }
            if (inEllipse(u, v, 0.5f, 0.1f, 0.14f, 0.07f)) {
                out = std::fmod(clock, 1.0f) < 0.5f ? RGB{255, 60, 40} : RGB{90, 20, 20};
                return true;
            }
            if (std::fabs(u - 0.5f) < 0.25f && v > 0.92f) { out = {110, 110, 115}; return true; }
            return false;
        case LM_ROVER:
            if (v < 0.35f) return false;
            if (u > 0.4f && u < 0.46f && v < 0.55f) { out = {170, 170, 170}; return true; }  // mast
            if (inEllipse(u, v, 0.43f, 0.38f, 0.08f, 0.04f)) { out = {60, 60, 70}; return true; }
            if (u > 0.08f && u < 0.92f && v > 0.55f && v < 0.78f) { out = {210, 205, 190}; return true; }
            if (u > 0.08f && u < 0.92f && v > 0.5f && v < 0.55f) { out = {40, 50, 110}; return true; }  // solar
            for (float wu : {0.2f, 0.5f, 0.8f})
                if (inEllipse(u, v, wu, 0.86f, 0.09f, 0.1f)) { out = {50, 45, 45}; return true; }
            return false;
        case LM_LANDER:
            if (inEllipse(u, v, 0.5f, 0.38f, 0.32f, 0.28f)) {
                out = v < 0.25f ? RGB{235, 235, 240} : RGB{200, 200, 205};
                if (inEllipse(u, v, 0.5f, 0.32f, 0.08f, 0.06f)) out = {60, 90, 120};
                if (std::fabs(v - 0.45f) < 0.02f) out = {210, 110, 40};
                return true;
            }
            if (v > 0.6f && (std::fabs(u - (0.3f - (v - 0.6f) * 0.5f)) < 0.03f ||
                             std::fabs(u - (0.7f + (v - 0.6f) * 0.5f)) < 0.03f)) { out = {150, 150, 155}; return true; }
            if (v > 0.6f && v < 0.75f && std::fabs(u - 0.5f) < 0.12f) { out = {80, 80, 85}; return true; }  // nozzle
            return false;
        case LM_MONOLITH:
            if (u > 0.3f && u < 0.7f && v > 0.02f) {
                out = {25, 20, 22};
                if (std::fabs(u - 0.35f) < 0.02f) out = {80, 60, 60};
                return true;
            }
            return false;
        case LM_FLAG:
            if (std::fabs(u - 0.25f) < 0.025f) { out = {200, 200, 200}; return true; }
            if (u > 0.27f && u < 0.85f && v > 0.05f && v < 0.38f) {
                float wave = std::sin(u * 12 - clock * 4) * 0.02f;
                if (v < 0.06f + wave || v > 0.37f + wave) return false;
                bool stripe = int((v + wave) * 18) % 2 == 0;
                out = stripe ? RGB{220, 80, 40} : RGB{240, 230, 210};
                return true;
            }
            return false;
        case LM_ICE: {
            float d = std::fabs(u - 0.5f) * 2 + std::fabs(v - 0.55f) * 1.4f;
            if (d < 0.65f) {
                out = mix(RGB{220, 250, 255}, RGB{90, 170, 220}, d * 1.5f);
                if (std::fabs(u - 0.45f + v * 0.2f) < 0.02f) out = {255, 255, 255};
                return true;
            }
            return false;
        }
        case LM_DISH:
            if (v > 0.15f && v < 0.55f) {
                float q = (v - 0.35f) / 0.2f;
                float half = std::sqrt(std::max(0.0f, 1 - q * q)) * 0.45f;
                if (std::fabs(u - 0.5f) < half) { out = mix(RGB{240, 240, 240}, RGB{170, 170, 175}, (v - 0.15f) * 2.5f); return true; }
            }
            if (std::fabs(u - 0.5f) < 0.04f && v >= 0.5f) { out = {150, 150, 150}; return true; }
            if (std::fabs(u - 0.5f) < 0.2f && v > 0.92f) { out = {110, 110, 110}; return true; }
            return false;
        case LM_SKULL:
            if (v < 0.5f) return false;
            // fossil spiral on a slab
            if (u > 0.05f && u < 0.95f && v > 0.62f) {
                float cu = u - 0.5f, cv = (v - 0.8f) * 2;
                float r = std::hypot(cu, cv), ang = std::atan2(cv, cu);
                float spiral = std::fmod(r * 40 - ang * 1.5f + 100, 6.28f);
                out = (r < 0.18f && spiral < 1.2f) ? RGB{230, 210, 170} : RGB{125, 95, 75};
                return true;
            }
            return false;
    }
    return false;
}

}  // namespace

void renderWorld(Canvas& c, const World& w, const View& v) {
    const int W = c.w, H = c.h;
    if (W <= 0 || H <= 0 || w.players.empty()) return;
    const Player& me = w.players[size_t(std::clamp(v.playerId, 0, int(w.players.size()) - 1))];
    const float px = me.x, py = me.y, pa = v.angle;
    const Light L = lighting(w);
    const float fogK = w.mode == Mode::Explore ? 0.028f : 0.04f;
    const float tanHalf = std::tan(FOV / 2);
    const float bob = (me.alive && v.gun) ? std::sin(me.walk) * 0.6f : 0;
    const float horizon = H / 2.0f + bob;
    std::vector<float> zbuf(size_t(W), 1e9f);

    for (int x = 0; x < W; ++x) {
        float camX = ((x + 0.5f) / W * 2 - 1) * tanHalf;
        float rayA = pa + std::atan(camX);
        float cosd = std::cos(rayA - pa);
        float rdx = std::cos(rayA), rdy = std::sin(rayA);
        int type = 0, side = 0;
        float u = 0;
        float dist = w.cast(px, py, rayA, &type, &u, &side);
        float perp = std::max(0.05f, dist * cosd);
        zbuf[size_t(x)] = perp;
        float unit = (W / 2.0f) / tanHalf / perp;  // pixels per world unit at this depth
        float hgt = wallHeight(type);
        float bottom = horizon + unit * 0.5f;
        float top = bottom - unit * hgt;
        float hx = px + rdx * dist, hy = py + rdy * dist;
        float cellSeed = hash2(int(std::floor(hx - (side == 0 ? rdx * 0.01f : 0))), int(std::floor(hy - (side ? rdy * 0.01f : 0))));

        for (int y = 0; y < H; ++y) {
            RGB col;
            if (y < top) {
                // Sky
                float elev = std::atan((horizon - y) / ((W / 2.0f) / tanHalf));
                float t = std::clamp(elev / 0.6f, 0.0f, 1.0f);
                col = mix(L.skyHorizon, L.skyTop, std::pow(t, 0.7f));
                float dAz = wrapAngle(rayA - L.sunAz);
                float ang = std::hypot(dAz * std::cos(elev), elev - L.sunEl);
                if (L.sunEl > -0.15f) {
                    col = add(col, scale(RGB{120, 130, 160}, std::exp(-ang * 5) * 0.6f));
                    if (ang < 0.035f) col = {255, 250, 235};
                }
                if (L.day < 0.6f) {  // stars
                    float hs = hash2(int(std::floor(wrapAngle(rayA) * 260)), int(elev * 260));
                    if (hs > 0.993f) col = mix(col, RGB{230, 230, 255}, (0.6f - L.day) * 1.6f * (hs - 0.993f) * 140);
                }
                // Phobos crossing the sky
                float phAz = 2.4f + w.clock * 0.02f, phEl = 0.38f;
                if (std::hypot(wrapAngle(rayA - phAz) * std::cos(elev), elev - phEl) < 0.025f) col = {150, 140, 130};
            } else if (y <= bottom) {
                float v2 = (y - top) / (bottom - top) * hgt;
                col = wallTexture(type, u, std::fmod(v2, 1.0f), cellSeed);
                if (type == CLIFF || type == BORDER) col = wallTexture(type, u, v2 / hgt, cellSeed);
                if (side) col = scale(col, 0.78f);
                col = applyFog(col, perp, L, fogK);
            } else {
                // Ground
                float rowDist = ((W / 2.0f) / tanHalf * 0.5f) / (y - horizon + 0.5f);
                float d = rowDist / cosd;
                float fx = px + rdx * d, fy = py + rdy * d;
                col = sandColor(fx, fy);
                col = applyFog(col, rowDist, L, fogK);
            }
            c.set(x, y, col);
        }
    }

    // ----- Sprites -----
    std::vector<Sprite> sprites;
    for (size_t i = 0; i < w.players.size(); ++i) {
        const Player& p = w.players[i];
        if (int(i) == me.id || !p.alive) continue;
        sprites.push_back({p.x, p.y, SPR_PLAYER, int(i), 0.55f, 0.9f, 0});
    }
    for (size_t i = 0; i < w.pickups.size(); ++i) {
        const Pickup& pk = w.pickups[i];
        if (pk.timer > 0) continue;
        float bobLift = 0.08f + 0.05f * std::sin(w.clock * 3 + i);
        if (pk.gun < 0) sprites.push_back({pk.x, pk.y, SPR_MEDKIT, int(i), 0.35f, 0.35f, bobLift});
        else sprites.push_back({pk.x, pk.y, SPR_CRATE, int(i), 0.5f, 0.45f, bobLift * 0.5f});
    }
    for (size_t i = 0; i < w.effects.size(); ++i) {
        const Effect& e = w.effects[i];
        if (e.kind == FX_BEAM) {  // a line of glowing dots from the shooter
            float len = std::hypot(e.x - e.x0, e.y - e.y0);
            for (float d = 1.5f; d < len; d += 0.3f)
                sprites.push_back({e.x0 + (e.x - e.x0) * d / len, e.y0 + (e.y - e.y0) * d / len, SPR_BEAM, int(i), 0.08f, 0.08f, 0.42f});
        } else {
            float size = e.gun == GUN_OWNER ? 2.4f : 1.6f;
            sprites.push_back({e.x, e.y, SPR_EFFECT, int(i), size, size, 0.5f - size / 2});
        }
    }
    for (size_t i = 0; i < w.landmarks.size(); ++i) {
        const auto& l = w.landmarks[i];
        float sw = 1.2f, sh = 1.4f;
        switch (l.kind) {
            case LM_BEACON: sw = 0.6f; sh = 2.2f; break;
            case LM_ROVER: sw = 1.6f; sh = 1.3f; break;
            case LM_LANDER: sw = 2.0f; sh = 2.0f; break;
            case LM_MONOLITH: sw = 1.0f; sh = 2.8f; break;
            case LM_FLAG: sw = 1.0f; sh = 1.8f; break;
            case LM_DISH: sw = 1.8f; sh = 2.0f; break;
            case LM_SKULL: sw = 1.6f; sh = 1.6f; break;
            default: break;
        }
        sprites.push_back({l.x, l.y, SPR_LANDMARK, int(i), sw, sh, 0});
    }
    const float ca = std::cos(pa), sa = std::sin(pa);
    for (auto& s : sprites) s.depth = (s.x - px) * ca + (s.y - py) * sa;
    std::sort(sprites.begin(), sprites.end(), [](const Sprite& a, const Sprite& b) { return a.depth > b.depth; });

    for (const auto& s : sprites) {
        if (s.depth < 0.15f) continue;
        float side = -(s.x - px) * sa + (s.y - py) * ca;
        float unit = (W / 2.0f) / tanHalf / s.depth;
        float sx = W / 2.0f + side * unit;
        float bottom = horizon + unit * (0.5f - s.lift);
        float top = bottom - unit * s.height;
        float left = sx - unit * s.width / 2, right = sx + unit * s.width / 2;
        bool front = false, flash = false;
        RGB team{}, gunCol{};
        if (s.kind == SPR_PLAYER) {
            const Player& p = w.players[size_t(s.idx)];
            float toViewer = std::atan2(py - p.y, px - p.x);
            front = std::fabs(wrapAngle(p.a - toViewer)) < PI / 2;
            flash = p.flash > 0;
            team = playerColor(w, p);
            gunCol = gunColor(std::clamp(p.gun, 0, GUN_COUNT - 1));
            if (p.hurt > 0.2f) team = {255, 80, 80};
            if (p.shield > 0 && std::fmod(w.clock * 8, 1.0f) < 0.5f) team = {150, 230, 255};
        }
        for (int x = std::max(0, int(left)); x <= std::min(W - 1, int(right)); ++x) {
            if (s.depth >= zbuf[size_t(x)]) continue;
            float u = (x + 0.5f - left) / (right - left);
            for (int y = std::max(0, int(top)); y <= std::min(H - 1, int(bottom)); ++y) {
                float vv = (y + 0.5f - top) / (bottom - top);
                RGB col;
                bool ok = false;
                bool glows = false;
                if (s.kind == SPR_PLAYER) ok = astronaut(u, vv, team, front, flash, gunCol, col);
                else if (s.kind == SPR_MEDKIT) ok = medkit(u, vv, col);
                else if (s.kind == SPR_CRATE) ok = crate(u, vv, w.pickups[size_t(s.idx)].gun, w.clock, col);
                else if (s.kind == SPR_EFFECT || s.kind == SPR_BEAM) {
                    const Effect& e = w.effects[size_t(s.idx)];
                    ok = effectShape(s.kind == SPR_BEAM ? FX_BEAM : e.kind, e.gun, u, vv, std::clamp(e.ttl / 0.6f, 0.0f, 1.0f), col);
                    glows = true;
                } else ok = landmarkShape(w.landmarks[size_t(s.idx)].kind, u, vv, w.clock, col);
                if (!ok) continue;
                if (!glows && !(s.kind == SPR_PLAYER && flash && col.r == 255)) col = applyFog(col, s.depth, L, fogK);
                c.set(x, y, col);
            }
        }
    }

    // ----- Gun (each one looks different) -----
    if (v.gun && me.alive) {
        const int g = std::clamp(me.gun, 0, GUN_COUNT - 1);
        const RGB gc = gunColor(g);
        int gx = W / 2 + W / 10, gy = H - 1;
        int recoil = me.flash > 0 ? (g == GUN_RAIL || g == GUN_BLACKHOLE ? 4 : 2) : 0;
        int bobY = int(std::fabs(std::sin(me.walk)) * 2);
        int gw = std::max(6, W / 9), gh = std::max(5, H / 5);
        if (g == GUN_BOB || g == GUN_DUST || g == GUN_SPITTER) { gw = gw * 3 / 4; gh = gh * 4 / 5; }
        int top = gy - gh + recoil + bobY;
        RGB body = scale(gc, 0.55f), edge = scale(gc, 0.85f);
        if (g == GUN_BLACKHOLE) { body = {25, 15, 35}; edge = {80, 40, 120}; }
        if (g == GUN_OWNER) { body = {200, 160, 30}; edge = {255, 235, 120}; }
        for (int y = top; y <= gy; ++y) {
            float t = float(y - top) / gh;
            int x0 = gx - int(gw * (0.35f + t * 0.3f)), x1 = gx + int(gw * (0.2f + t * 0.35f));
            for (int x = x0; x <= x1; ++x) {
                RGB col = body;
                if (y == top || x == x0) col = edge;
                if (y == top + gh / 3) col = g == GUN_BOB ? RGB{40, 40, 40} : scale(gc, 1.2f);
                if (g == GUN_OWNER && hash2(x, y + int(w.clock * 8)) > 0.93f) col = {255, 255, 255};  // sparkle
                c.set(x, y, col);
            }
        }
        if (g == GUN_BOB) {  // the Bob Gun has a little face
            c.set(gx - gw / 6, top + gh / 2, {40, 40, 40});
            c.set(gx + gw / 6, top + gh / 2, {40, 40, 40});
            for (int dx = -gw / 6; dx <= gw / 6; ++dx) c.set(gx + dx, top + gh / 2 + 2 + (std::abs(dx) == gw / 6 ? -1 : 0), {40, 40, 40});
        }
        // barrel(s)
        int blen = std::max(2, gh / 3), bw = std::max(1, gw / 10);
        if (g == GUN_RAIL || g == GUN_OWNER) blen = gh * 2 / 3;
        if (g == GUN_REGOLITH || g == GUN_PLASMA || g == GUN_PULSAR) blen = gh / 2;
        if (g == GUN_PULSAR) bw += 1;
        int tipY = top - blen;
        auto barrel = [&](int bx) {
            for (int y = tipY; y < top; ++y)
                for (int x = bx - bw; x <= bx + bw; ++x) {
                    RGB col = scale(body, 0.8f);
                    if (g == GUN_RAIL && (y - tipY) % 3 == 0) col = {120, 180, 255};  // coils
                    if (g == GUN_PLASMA && x == bx) col = {150, 250, 255};
                    if (kGuns[g].laser && g != GUN_RAIL && g != GUN_OWNER && x == bx)  // laser emitter
                        col = (y + int(w.clock * 20)) % 4 < 2 ? mix(gc, RGB{255, 255, 255}, 0.6f) : gc;
                    c.set(x, y, col);
                }
        };
        if (g == GUN_SCATTER) { barrel(gx - bw - 1); barrel(gx + bw + 1); }
        else barrel(gx);
        if (g == GUN_BLACKHOLE) {  // a tiny black hole sits in the muzzle
            float pulse = 0.5f + 0.5f * std::sin(w.clock * 6);
            int r = std::max(2, bw + 2);
            for (int dy = -r - 1; dy <= r + 1; ++dy)
                for (int dx = -r - 1; dx <= r + 1; ++dx) {
                    float d = std::hypot(float(dx), float(dy));
                    if (d < r * 0.6f) c.set(gx + dx, tipY - r + dy, {0, 0, 0});
                    else if (d <= r + 0.8f) c.set(gx + dx, tipY - r + dy, mix(RGB{170, 70, 255}, RGB{255, 160, 70}, pulse));
                }
        }
        if (me.flash > 0) {
            RGB hot = mix(gc, RGB{255, 255, 255}, 0.6f);
            int fy = tipY - 2, size = (g == GUN_SCATTER || g == GUN_OWNER) ? 5 : 3;
            for (int dy = -size; dy <= size; ++dy)
                for (int dx = -size; dx <= size; ++dx)
                    if (std::abs(dx) + std::abs(dy) <= size) c.set(gx + dx, fy + dy, dx == 0 || dy == 0 ? RGB{255, 255, 230} : hot);
        }
    }

    // ----- Crosshair -----
    if (me.alive && v.gun) {
        RGB ch = me.hitMark > 0 ? RGB{255, 50, 50} : RGB{240, 240, 240};
        int cx = W / 2, cy = int(horizon);
        for (int d = 2; d <= 3; ++d) { c.set(cx + d, cy, ch); c.set(cx - d, cy, ch); c.set(cx, cy + d, ch); c.set(cx, cy - d, ch); }
    }

    // ----- Minimap (radar) -----
    if (v.minimap && W > 40 && H > 30) {
        const int R = std::min(14, H / 6);
        int ox = W - 2 * R - 3, oy = 2;
        for (int dy = -R; dy <= R; ++dy)
            for (int dx = -R; dx <= R; ++dx) {
                if (dx * dx + dy * dy > R * R) continue;
                int mx = int(std::floor(px)) + dx, my = int(std::floor(py)) + dy;
                if (mx < 0 || my < 0 || mx >= w.W || my >= w.H) continue;  // outside the map
                uint8_t t = w.cell(mx, my);
                RGB col = t == EMPTY ? RGB{60, 30, 20} : t == METAL ? RGB{170, 170, 180} : t == GLASS ? RGB{100, 180, 200} : RGB{140, 70, 40};
                c.blend(ox + R + dx, oy + R + dy, col, 0.8f);
            }
        auto dot = [&](float wx, float wy, RGB col) {
            int dx = int(std::floor(wx)) - int(std::floor(px)), dy = int(std::floor(wy)) - int(std::floor(py));
            if (dx * dx + dy * dy <= R * R) c.set(ox + R + dx, oy + R + dy, col);
        };
        for (auto& pk : w.pickups) if (pk.timer <= 0) dot(pk.x, pk.y, pk.gun < 0 ? RGB{80, 230, 80} : gunColor(pk.gun));
        for (auto& l : w.landmarks) dot(l.x, l.y, l.found ? RGB{255, 220, 60} : RGB{120, 120, 120});
        for (auto& p : w.players) {
            if (p.id == me.id || !p.alive) continue;
            bool ally = w.mode == Mode::TDM && p.team == me.team;
            if (ally) dot(p.x, p.y, playerColor(w, p));
            else if (p.flash > 0) dot(p.x, p.y, {255, 60, 60});  // enemies show when they shoot
        }
        c.set(ox + R, oy + R, {255, 255, 255});
        c.set(ox + R + int(std::lround(std::cos(pa) * 2)), oy + R + int(std::lround(std::sin(pa) * 2)), {255, 255, 255});
    }

    // ----- Damage / death tint -----
    if (me.hurt > 0 || !me.alive) {
        float k = me.alive ? me.hurt * 1.4f : 0.45f;
        for (auto& p : c.px) p = mix(p, RGB{160, 0, 0}, std::min(0.6f, k));
    }
}
