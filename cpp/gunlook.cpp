#include "gunlook.hpp"

#include <algorithm>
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

// G,gun,name,parts (21 hex bytes),model or -,turn,sound,pitch,fire,equip,reload,inspect (@hash or -)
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
    return s;
}

bool decodeGunLook(const std::string& r, GunLook& out) {
    if (r.size() > kMaxGunLookRecipe || r.compare(0, 2, "G,") != 0) return false;
    auto f = split(r);
    if (f.size() != 12) return false;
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
