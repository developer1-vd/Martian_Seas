#include "gunlook.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>

#include "body.hpp"
#include "censor.hpp"
#include "guns.hpp"

namespace {
const char* kHx = "0123456789abcdef";
int hx(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> v(1);
    for (char ch : s) {
        if (ch == ',') v.emplace_back();
        else v.back() += ch;
    }
    return v;
}
// A name: printable, 24 letters at most, censored; spaces travel as '_'.
std::string cleanName(const std::string& in) {
    std::string out;
    int letters = 0;
    for (unsigned char c : in) {
        if (c < 32 || c == 127 || c == ',' || c == '\t') continue;
        if ((c & 0xC0) != 0x80) { if (letters == 24) break; ++letters; }
        out += char(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out[0] == ' ') out.erase(0, 1);
    return censorText(out);
}
std::string pct(const std::string& s) {
    std::string o;
    char buf[4];
    for (unsigned char ch : s) {
        if (std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_') o += char(ch);
        else { std::snprintf(buf, sizeof buf, "%%%02X", ch); o += buf; }
    }
    return o;
}
std::string unpct(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) { o += char(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; }
        else o += s[i];
    }
    return o;
}
bool isHash(const std::string& h) { return isModelHash(h); }
}  // namespace

// G,gun,name,parts (21 hex bytes),model or -,turn,sound,pitch,fire,equip,reload,inspect (@hash or -)[,~particles]
// ~ then 14 hex bytes an emitter: shape count speed spread size life gravity drag a(3) b(3) flags.
std::string encodeGunFx(const GunFx& f) {
    if (!f.any()) return "";
    std::string s = "~";
    auto by = [](float v, int lo, int hi) { return std::clamp(int(std::lround(v)), lo, hi); };
    for (const FxEmitter& e : f.e) {
        int b[14] = {std::clamp(e.shape, 0, FXS_COUNT - 1), std::clamp(e.count, 1, 120), by(e.speed * 10, 0, 250), by(e.spread, 0, 180),
                     by(e.size * 100, 2, 150), by(e.life * 50, 3, 200), by(e.gravity * 10 + 128, 28, 228), by(e.drag * 40, 0, 240),
                     e.a[0], e.a[1], e.a[2], e.b[0], e.b[1], e.b[2]};
        int flags = e.glow ? 1 : 0;
        for (int i = 0; i < 14; ++i) { s += kHx[(b[i] >> 4) & 15]; s += kHx[b[i] & 15]; }
        s += kHx[flags & 15];
    }
    return s;
}

bool decodeGunFx(const std::string& s, GunFx& out) {
    const size_t per = 29;
    if (s.size() != 1 + per * FXE_COUNT || s[0] != '~') return false;
    GunFx f;
    for (int k = 0; k < FXE_COUNT; ++k) {
        int b[14];
        size_t at = 1 + per * size_t(k);
        for (int i = 0; i < 14; ++i) {
            int x = hx(s[at + size_t(i) * 2]), y = hx(s[at + size_t(i) * 2 + 1]);
            if (x < 0 || y < 0) return false;
            b[i] = x * 16 + y;
        }
        int flags = hx(s[at + 28]);
        if (flags < 0 || b[0] >= FXS_COUNT) return false;
        FxEmitter& e = f.e[k];
        e.shape = b[0], e.count = std::clamp(b[1], 1, 120), e.speed = std::min(b[2], 250) / 10.0f, e.spread = float(std::min(b[3], 180));
        e.size = std::clamp(b[4], 2, 150) / 100.0f, e.life = std::clamp(b[5], 3, 200) / 50.0f, e.gravity = (std::clamp(b[6], 28, 228) - 128) / 10.0f;
        e.drag = std::min(b[7], 240) / 40.0f;
        for (int c = 0; c < 3; ++c) e.a[c] = (unsigned char)b[8 + c], e.b[c] = (unsigned char)b[11 + c];
        e.glow = flags & 1;
    }
    out = f;
    return true;
}

GunFx fxPreset(int i) {
    GunFx f;
    auto set = [](FxEmitter& e, int shape, int count, float speed, float spread, float size, float life, float grav, float drag,
                  std::array<int, 3> a, std::array<int, 3> b, bool glow) {
        e.shape = shape, e.count = count, e.speed = speed, e.spread = spread, e.size = size, e.life = life, e.gravity = grav, e.drag = drag;
        for (int c = 0; c < 3; ++c) e.a[c] = (unsigned char)a[size_t(c)], e.b[c] = (unsigned char)b[size_t(c)];
        e.glow = glow;
    };
    FxEmitter* e = f.e;
    switch (i) {
        case 1:  // Fire
            set(e[FXE_MUZZLE], FXS_SPRAY, 18, 5, 25, 0.16f, 0.25f, -2, 3, {255, 220, 120}, {255, 60, 10}, true);
            set(e[FXE_TRAIL], FXS_SMOKE, 30, 0.4f, 0, 0.18f, 0.5f, -1.5f, 2, {255, 150, 40}, {120, 30, 10}, true);
            set(e[FXE_HIT], FXS_FOUNTAIN, 30, 5, 60, 0.12f, 0.7f, 6, 1, {255, 210, 90}, {230, 50, 10}, true);
            set(e[FXE_HELD], FXS_SMOKE, 14, 0.3f, 0, 0.08f, 0.6f, -2, 2, {255, 140, 40}, {80, 20, 10}, true);
            break;
        case 2:  // Plasma
            set(e[FXE_MUZZLE], FXS_RING, 20, 3, 0, 0.1f, 0.3f, 0, 4, {160, 240, 255}, {60, 90, 255}, true);
            set(e[FXE_TRAIL], FXS_SPIRAL, 60, 0.3f, 0, 0.07f, 0.4f, 0, 1, {140, 230, 255}, {80, 60, 255}, true);
            set(e[FXE_HIT], FXS_RING, 36, 5, 0, 0.14f, 0.45f, 0, 3, {200, 250, 255}, {70, 80, 255}, true);
            set(e[FXE_HELD], FXS_SPIRAL, 20, 0.4f, 0, 0.04f, 0.5f, 0, 1, {120, 220, 255}, {60, 80, 255}, true);
            break;
        case 3:  // Ice
            set(e[FXE_MUZZLE], FXS_SPRAY, 16, 4, 35, 0.08f, 0.4f, 2, 2, {230, 250, 255}, {120, 190, 255}, true);
            set(e[FXE_TRAIL], FXS_SMOKE, 24, 0.2f, 0, 0.14f, 0.7f, 0.5f, 2, {220, 240, 255}, {150, 200, 240}, false);
            set(e[FXE_HIT], FXS_BURST, 30, 4, 0, 0.07f, 0.8f, 6, 1, {240, 250, 255}, {130, 200, 255}, true);
            set(e[FXE_HELD], FXS_FOUNTAIN, 6, 0.3f, 40, 0.04f, 0.8f, 1.5f, 0.5f, {230, 250, 255}, {150, 210, 255}, true);
            break;
        case 4:  // Lightning
            set(e[FXE_MUZZLE], FXS_SPARKS, 14, 9, 60, 0.05f, 0.12f, 0, 1, {255, 255, 255}, {170, 120, 255}, true);
            set(e[FXE_TRAIL], FXS_SPARKS, 50, 2.5f, 90, 0.05f, 0.15f, 0, 1, {240, 240, 255}, {140, 110, 255}, true);
            set(e[FXE_HIT], FXS_SPARKS, 30, 10, 0, 0.06f, 0.25f, 3, 1, {255, 255, 255}, {150, 120, 255}, true);
            set(e[FXE_HELD], FXS_SPARKS, 10, 2, 90, 0.03f, 0.1f, 0, 1, {230, 230, 255}, {140, 110, 255}, true);
            break;
        case 5:  // Toxic
            set(e[FXE_MUZZLE], FXS_SMOKE, 10, 1.5f, 40, 0.22f, 0.7f, -0.5f, 2, {150, 255, 80}, {40, 120, 20}, false);
            set(e[FXE_TRAIL], FXS_SPIRAL, 30, 0.2f, 0, 0.08f, 0.5f, 0.5f, 1, {170, 255, 90}, {60, 160, 30}, true);
            set(e[FXE_HIT], FXS_SMOKE, 16, 1.5f, 0, 0.45f, 1.6f, -0.3f, 1.5f, {140, 240, 70}, {50, 110, 20}, false);
            set(e[FXE_HELD], FXS_FOUNTAIN, 8, 0.5f, 30, 0.05f, 0.7f, 2, 0.5f, {160, 255, 80}, {60, 150, 30}, true);
            break;
        case 6:  // Confetti
            set(e[FXE_MUZZLE], FXS_CONFETTI, 24, 4, 45, 0.06f, 1.2f, 4, 2, {255, 80, 160}, {80, 200, 255}, false);
            set(e[FXE_HIT], FXS_CONFETTI, 50, 5, 0, 0.07f, 1.6f, 4, 1.5f, {255, 220, 60}, {120, 255, 140}, false);
            break;
        case 7:  // Smoke
            set(e[FXE_MUZZLE], FXS_SMOKE, 8, 1, 30, 0.3f, 1.0f, -0.6f, 2, {200, 196, 190}, {120, 116, 112}, false);
            set(e[FXE_TRAIL], FXS_SMOKE, 30, 0.1f, 0, 0.12f, 0.9f, -0.3f, 1, {210, 205, 200}, {150, 145, 140}, false);
            set(e[FXE_HIT], FXS_SMOKE, 12, 1.5f, 0, 0.5f, 1.4f, -0.4f, 1.5f, {170, 140, 120}, {110, 90, 80}, false);
            break;
        case 8:  // Stars
            set(e[FXE_MUZZLE], FXS_BURST, 12, 2, 0, 0.09f, 0.5f, 0, 2, {255, 250, 200}, {255, 200, 80}, true);
            set(e[FXE_TRAIL], FXS_SPRAY, 30, 0.5f, 180, 0.07f, 0.6f, 0, 1, {255, 255, 220}, {255, 190, 90}, true);
            set(e[FXE_HIT], FXS_BURST, 26, 3, 0, 0.12f, 0.8f, 0, 1.5f, {255, 255, 230}, {255, 180, 60}, true);
            set(e[FXE_HELD], FXS_BURST, 6, 0.3f, 0, 0.05f, 0.7f, 0, 1, {255, 250, 210}, {255, 190, 80}, true);
            break;
        case 9:  // Void
            set(e[FXE_MUZZLE], FXS_RING, 16, -2, 0, 0.14f, 0.35f, 0, 0, {200, 120, 255}, {40, 10, 80}, true);
            set(e[FXE_TRAIL], FXS_SPIRAL, 40, 0.2f, 0, 0.1f, 0.6f, 0, 0, {170, 80, 255}, {30, 0, 60}, true);
            set(e[FXE_HIT], FXS_BURST, 40, -4, 0, 0.12f, 0.5f, 0, 0, {220, 150, 255}, {40, 0, 90}, true);
            set(e[FXE_HELD], FXS_RING, 10, -0.6f, 0, 0.05f, 0.5f, 0, 0, {190, 110, 255}, {40, 0, 80}, true);
            break;
        default: break;
    }
    return f;
}

std::string encodeGunLook(const GunLook& g) {
    std::string s = "G," + std::to_string(std::clamp(g.gun, -1, GUN_COUNT - 1)) + "," + pct(cleanName(g.name)) + ",";
    auto by = [](float v, int lo, int hi) { return std::clamp(int(std::lround(v)), lo, hi); };
    int b[21] = {std::clamp(g.body, 0, GB_COUNT - 1), std::clamp(g.barrel, 0, GBR_COUNT - 1), std::clamp(g.stock, 0, GS_COUNT - 1),
                 std::clamp(g.grip, 0, GG_COUNT - 1), std::clamp(g.sight, 0, GSI_COUNT - 1), std::clamp(g.mag, 0, GM_COUNT - 1),
                 std::clamp(g.muzzle, 0, GMZ_COUNT - 1), std::clamp(g.extra, 0, GX_COUNT - 1), by(g.bodyLen * 100, 60, 160),
                 by(g.barrelLen * 100, 50, 200), by(g.size * 100, 70, 140), by(g.glow * 100, 0, 100),
                 g.main[0], g.main[1], g.main[2], g.dark[0], g.dark[1], g.dark[2], g.light[0], g.light[1], g.light[2]};
    for (int x : b) { s += kHx[(x >> 4) & 15]; s += kHx[x & 15]; }
    s += "," + (isHash(g.model) ? g.model : std::string("-")) + "," + std::to_string(((g.modelTurn % 4) + 4) % 4) + "," +
         std::to_string(std::clamp(g.sound, 0, SND_COUNT - 1)) + "," + std::to_string(by(g.pitch * 100, 50, 200));
    for (const std::string& a : g.anim) s += "," + (isHash(a) ? "@" + a : std::string("-"));
    std::string fx = encodeGunFx(g.fx);
    if (!fx.empty()) s += "," + fx;
    return s;
}

bool decodeGunLook(const std::string& r, GunLook& out) {
    if (r.size() > kMaxGunLookRecipe || r.compare(0, 2, "G,") != 0) return false;
    auto f = split(r);
    if (f.size() != 12 && f.size() != 13) return false;
    GunLook g;
    auto num = [](const std::string& s, int lo, int hi, int& v) {
        if (s.empty() || s.size() > 4) return false;
        char* end = nullptr;
        long x = std::strtol(s.c_str(), &end, 10);
        if (*end || x < lo || x > hi) return false;
        v = int(x);
        return true;
    };
    if (!num(f[1], -1, GUN_COUNT - 1, g.gun)) return false;
    g.name = cleanName(unpct(f[2]));
    if (f[3].size() != 42) return false;
    int b[21];
    for (int i = 0; i < 21; ++i) {
        int a = hx(f[3][size_t(i * 2)]), c = hx(f[3][size_t(i * 2 + 1)]);
        if (a < 0 || c < 0) return false;
        b[i] = a * 16 + c;
    }
    const int hi[12] = {GB_COUNT - 1, GBR_COUNT - 1, GS_COUNT - 1, GG_COUNT - 1, GSI_COUNT - 1, GM_COUNT - 1, GMZ_COUNT - 1, GX_COUNT - 1,
                        160, 200, 140, 100};
    const int lo[12] = {0, 0, 0, 0, 0, 0, 0, 0, 60, 50, 70, 0};
    for (int i = 0; i < 12; ++i)
        if (b[i] < lo[i] || b[i] > hi[i]) return false;
    g.body = b[0], g.barrel = b[1], g.stock = b[2], g.grip = b[3], g.sight = b[4], g.mag = b[5], g.muzzle = b[6], g.extra = b[7];
    g.bodyLen = b[8] / 100.0f, g.barrelLen = b[9] / 100.0f, g.size = b[10] / 100.0f, g.glow = b[11] / 100.0f;
    for (int k = 0; k < 3; ++k) g.main[k] = (unsigned char)b[12 + k], g.dark[k] = (unsigned char)b[15 + k], g.light[k] = (unsigned char)b[18 + k];
    if (f[4] != "-" && !isHash(f[4])) return false;
    g.model = f[4] == "-" ? "" : f[4];
    int pitch = 100;
    if (!num(f[5], 0, 3, g.modelTurn) || !num(f[6], 0, SND_COUNT - 1, g.sound) || !num(f[7], 50, 200, pitch)) return false;
    g.pitch = pitch / 100.0f;
    for (int a = 0; a < GA_COUNT; ++a) {
        const std::string& x = f[8 + size_t(a)];
        if (x == "-") continue;
        if (x.size() != 33 || x[0] != '@' || !isHash(x.substr(1))) return false;
        g.anim[a] = x.substr(1);
    }
    if (f.size() == 13 && !decodeGunFx(f[12], g.fx)) return false;
    out = g;
    return true;
}

const GunLook* gunLookFor(const std::string& recipe) {
    if (recipe.empty()) return nullptr;
    static std::mutex mu;
    static std::map<std::string, std::unique_ptr<GunLook>> cache;
    std::lock_guard<std::mutex> lock(mu);
    auto it = cache.find(recipe);
    if (it != cache.end()) return it->second.get();
    if (cache.size() > 512) cache.clear();
    auto& slot = cache[recipe];
    GunLook g;
    if (decodeGunLook(recipe, g)) slot = std::make_unique<GunLook>(g);
    return slot.get();
}

std::string pickGunLook(const std::vector<std::string>& looks, int gun) {
    if (isCustomGun(gun))  // a gun of its own wears the look with its name
        for (const std::string& r : looks)
            if (const GunLook* g = gunLookFor(r); g && g->name == gCustomGun[gun - GUN_COUNT].name) return r;
    gun = gunShape(gun);
    std::string any;
    for (const std::string& r : looks) {
        const GunLook* g = gunLookFor(r);
        if (!g) continue;
        if (g->gun == gun) return r;
        if (g->gun < 0 && any.empty()) any = r;
    }
    return any;
}
