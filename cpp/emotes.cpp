#include "emotes.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

#include "censor.hpp"

namespace {

// Each pose is 16 bytes in hex: every number squeezed into 0..255 over its range.
struct Field { float EmotePose::*one; float (EmotePose::*arm)[2]; int side; float lo, hi; };
const Field kFields[] = {
    {nullptr, &EmotePose::raise, 0, 0, 3.1f},  {nullptr, &EmotePose::raise, 1, 0, 3.1f},
    {nullptr, &EmotePose::out, 0, 0, 1.6f},    {nullptr, &EmotePose::out, 1, 0, 1.6f},
    {nullptr, &EmotePose::bend, 0, 0, 2.4f},   {nullptr, &EmotePose::bend, 1, 0, 2.4f},
    {&EmotePose::turn, nullptr, 0, -1, 1},     {&EmotePose::nod, nullptr, 0, -0.6f, 0.6f},
    {&EmotePose::tilt, nullptr, 0, -0.4f, 0.4f}, {&EmotePose::lean, nullptr, 0, -0.5f, 0.6f},
    {&EmotePose::sway, nullptr, 0, -0.35f, 0.35f}, {&EmotePose::twist, nullptr, 0, -0.6f, 0.6f},
    {&EmotePose::crouch, nullptr, 0, 0, 1},    {&EmotePose::hop, nullptr, 0, 0, 0.5f},
};
constexpr int kPoseBytes = int(sizeof kFields / sizeof kFields[0]) + 1;  // + the hands
constexpr int kFaceBytes = (kFaceW * kFaceH + 7) / 8;

float& at(EmotePose& p, const Field& f) { return f.one ? p.*(f.one) : (p.*(f.arm))[f.side]; }

const char* kHex = "0123456789abcdef";
void putByte(std::string& s, int b) { s += kHex[(b >> 4) & 15]; s += kHex[b & 15]; }
int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = char(std::tolower((unsigned char)c));
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
bool getBytes(const std::string& s, std::vector<int>& out) {
    if (s.size() % 2) return false;
    out.clear();
    for (size_t i = 0; i < s.size(); i += 2) {
        int a = hexVal(s[i]), b = hexVal(s[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back(a * 16 + b);
    }
    return true;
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
std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> v(1);
    for (char ch : s) {
        if (ch == ',') v.emplace_back();
        else v.back() += ch;
    }
    return v;
}

// What it says: printable, at most 40 letters, and censored like chat.
std::string cleanText(const std::string& in) {
    std::string out;
    int letters = 0;
    for (unsigned char c : in) {
        if (c < 32 || c == 127) continue;
        if ((c & 0xC0) != 0x80) { if (letters == 40) break; ++letters; }
        out += char(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out[0] == ' ') out.erase(0, 1);
    return censorText(out);
}

float smooth01(float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); }

}  // namespace

std::string encodeEmote(const CustomEmote& e) {
    std::string s = "e," + pct(cleanText(e.text)) + "," + std::to_string(int(std::lround(std::clamp(e.beat, 0.1f, 2.0f) * 100))) + "," +
                    std::to_string(int(std::lround(std::clamp(e.length, 1.0f, 10.0f) * 10))) + "," +
                    std::to_string(int(std::lround(std::clamp(e.spin, -2.0f, 2.0f) * 100))) + "," + (e.dance ? "1" : "0") + "," +
                    std::to_string(e.color[0]) + "," + std::to_string(e.color[1]) + "," + std::to_string(e.color[2]) + ",";
    size_t n = std::clamp(e.poses.size(), size_t(1), size_t(kMaxPoses));
    for (size_t i = 0; i < n; ++i) {
        EmotePose p = i < e.poses.size() ? e.poses[i] : EmotePose();
        for (const Field& f : kFields) {
            float v = std::clamp(at(p, f), f.lo, f.hi);
            putByte(s, int(std::lround((v - f.lo) / (f.hi - f.lo) * 255)));
        }
        putByte(s, (p.open[0] ? 1 : 0) | (p.open[1] ? 2 : 0));
    }
    for (int k = 0; k < 2; ++k) {
        s += ",";
        if (k == 1 && !e.twoFaces) { s += "-"; break; }
        for (int b = 0; b < kFaceBytes; ++b) {
            int v = 0;
            for (int i = 0; i < 8; ++i)
                if (b * 8 + i < kFaceW * kFaceH && e.face[k][size_t(b * 8 + i)]) v |= 1 << i;
            putByte(s, v);
        }
    }
    if (e.clip.size() == 32 && e.clip.find_first_not_of("0123456789abcdef") == std::string::npos) s += ",@" + e.clip;  // made in the Animator
    return s;
}

bool decodeEmote(const std::string& r, CustomEmote& e) {
    if (r.size() > 600) return false;
    auto v = split(r);
    if ((v.size() != 12 && v.size() != 13) || v[0] != "e") return false;
    CustomEmote out;
    if (v.size() == 13) {
        if (v[12].size() != 33 || v[12][0] != '@' || v[12].find_first_not_of("0123456789abcdef", 1) != std::string::npos) return false;
        out.clip = v[12].substr(1);
    }
    out.text = cleanText(unpct(v[1]));
    out.beat = std::clamp(std::atoi(v[2].c_str()) / 100.0f, 0.1f, 2.0f);
    out.length = std::clamp(std::atoi(v[3].c_str()) / 10.0f, 1.0f, 10.0f);
    out.spin = std::clamp(std::atoi(v[4].c_str()) / 100.0f, -2.0f, 2.0f);
    out.dance = v[5] == "1";
    for (int i = 0; i < 3; ++i) out.color[i] = (unsigned char)std::clamp(std::atoi(v[6 + size_t(i)].c_str()), 0, 255);
    std::vector<int> bytes;
    if (!getBytes(v[9], bytes) || bytes.empty() || bytes.size() % kPoseBytes || bytes.size() / kPoseBytes > size_t(kMaxPoses)) return false;
    out.poses.clear();
    for (size_t at0 = 0; at0 < bytes.size(); at0 += kPoseBytes) {
        EmotePose p;
        int i = 0;
        for (const Field& f : kFields) at(p, f) = f.lo + (f.hi - f.lo) * bytes[at0 + size_t(i++)] / 255.0f;
        int hands = bytes[at0 + size_t(i)];
        p.open[0] = hands & 1;
        p.open[1] = hands & 2;
        out.poses.push_back(p);
    }
    for (int k = 0; k < 2; ++k) {
        const std::string& f = v[10 + size_t(k)];
        if (k == 1 && f == "-") break;
        if (!getBytes(f, bytes) || bytes.size() != size_t(kFaceBytes)) return false;
        for (int b = 0; b < kFaceBytes; ++b)
            for (int i = 0; i < 8; ++i)
                if (b * 8 + i < kFaceW * kFaceH) out.face[k][size_t(b * 8 + i)] = (bytes[size_t(b)] >> i) & 1;
        if (k == 1) out.twoFaces = true;
    }
    e = out;
    return true;
}

const CustomEmote* emoteFor(const std::string& recipe) {
    struct Entry { bool ok; CustomEmote e; };
    static std::unordered_map<std::string, Entry> cache;
    if (recipe.empty()) return nullptr;
    auto it = cache.find(recipe);
    if (it == cache.end()) {
        if (cache.size() > 256) cache.clear();
        Entry en;
        en.ok = decodeEmote(recipe, en.e);
        it = cache.emplace(recipe, en).first;
    }
    return it->second.ok ? &it->second.e : nullptr;
}

EmotePose emotePoseAt(const CustomEmote& e, float age) {
    if (e.poses.empty()) return EmotePose();
    size_t n = e.poses.size();
    if (n == 1) return e.poses[0];
    float b = age / std::max(0.1f, e.beat);
    size_t i = size_t(std::max(0.0f, std::floor(b))) % n, j = (i + 1) % n;
    float k = smooth01(b - std::floor(b));
    const EmotePose &p = e.poses[i], &q = e.poses[j];
    EmotePose o = p;
    for (const Field& f : kFields) {
        float a = at(const_cast<EmotePose&>(p), f), c = at(const_cast<EmotePose&>(q), f);
        at(o, f) = a + (c - a) * k;
    }
    for (int s = 0; s < 2; ++s) o.open[s] = k < 0.5f ? p.open[s] : q.open[s];
    return o;
}

int emoteFaceAt(const CustomEmote& e, float age) {
    if (!e.twoFaces) return 0;
    return int(std::max(0.0f, age) / std::max(0.1f, e.beat)) % 2;
}
