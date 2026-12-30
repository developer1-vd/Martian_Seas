#include "clip.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>

#include "accounts.hpp"
#include "body.hpp"

namespace {
constexpr float kPi = 3.14159265f;
const ChannelInfo kChannels[CH_COUNT] = {
    {"Lean", -0.8f, 0.8f, 0, false},
    {"Sway", -0.5f, 0.5f, 0, false},
    {"Twist", -1.0f, 1.0f, 0, false},
    {"Hop", 0, 1.0f, 0, false},
    {"Spin", -2 * kPi, 2 * kPi, 0, false},
    {"Nod", -0.8f, 0.8f, 0, false},
    {"Turn", -1.2f, 1.2f, 0, false},
    {"Tilt", -0.6f, 0.6f, 0, false},
    {"Left arm up", -1.2f, 3.2f, 0.05f, false},
    {"Left arm out", -0.3f, 2.0f, 0.12f, false},
    {"Left elbow", 0, 2.6f, 0.2f, false},
    {"Left hand open", 0, 1, 0, true},
    {"Right arm up", -1.2f, 3.2f, 0.05f, false},
    {"Right arm out", -0.3f, 2.0f, 0.12f, false},
    {"Right elbow", 0, 2.6f, 0.2f, false},
    {"Right hand open", 0, 1, 0, true},
    {"Left thigh", -1.4f, 2.0f, 0.04f, false},
    {"Left leg out", -0.3f, 1.0f, 0.035f, false},
    {"Left knee", -2.6f, 0.1f, -0.09f, false},
    {"Left ankle", -0.9f, 0.9f, 0, false},
    {"Right thigh", -1.4f, 2.0f, 0.04f, false},
    {"Right leg out", -0.3f, 1.0f, 0.035f, false},
    {"Right knee", -2.6f, 0.1f, -0.09f, false},
    {"Right ankle", -0.9f, 0.9f, 0, false},
    {"Gun forward", -0.5f, 0.5f, 0, false},
    {"Gun up", -0.5f, 0.5f, 0, false},
    {"Gun side", -0.5f, 0.5f, 0, false},
    {"Gun pitch", -2 * kPi, 2 * kPi, 0, false},
    {"Gun yaw", -2 * kPi, 2 * kPi, 0, false},
    {"Gun roll", -2 * kPi, 2 * kPi, 0, false},
    {"Magazine out", 0, 0.5f, 0, false},
};
const JointInfo kJoints[J_COUNT] = {
    {"Whole body", {CH_HOP, CH_SPIN, -1, -1, -1, -1}},
    {"Body", {CH_LEAN, CH_SWAY, CH_TWIST, -1, -1, -1}},
    {"Head", {CH_NOD, CH_TURN, CH_TILT, -1, -1, -1}},
    {"Left arm", {CH_RAISE_L, CH_OUT_L, -1, -1, -1, -1}},
    {"Left forearm", {CH_BEND_L, -1, -1, -1, -1, -1}},
    {"Left hand", {CH_HAND_L, -1, -1, -1, -1, -1}},
    {"Right arm", {CH_RAISE_R, CH_OUT_R, -1, -1, -1, -1}},
    {"Right forearm", {CH_BEND_R, -1, -1, -1, -1, -1}},
    {"Right hand", {CH_HAND_R, -1, -1, -1, -1, -1}},
    {"Left thigh", {CH_THIGH_L, CH_SPLAY_L, -1, -1, -1, -1}},
    {"Left shin", {CH_KNEE_L, -1, -1, -1, -1, -1}},
    {"Left foot", {CH_ANKLE_L, -1, -1, -1, -1, -1}},
    {"Right thigh", {CH_THIGH_R, CH_SPLAY_R, -1, -1, -1, -1}},
    {"Right shin", {CH_KNEE_R, -1, -1, -1, -1, -1}},
    {"Right foot", {CH_ANKLE_R, -1, -1, -1, -1, -1}},
    {"Gun", {CH_GUN_X, CH_GUN_Y, CH_GUN_Z, CH_GUN_PITCH, CH_GUN_YAW, CH_GUN_ROLL}},
    {"Magazine", {CH_MAG, -1, -1, -1, -1, -1}},
};
const char* kHexd = "0123456789abcdef";
int hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
void putHex(std::string& s, int v, int digits) {
    for (int d = digits - 1; d >= 0; --d) s += kHexd[(v >> (d * 4)) & 15];
}
bool getHex(const std::string& s, size_t at, int digits, int& v) {
    if (at + size_t(digits) > s.size()) return false;
    v = 0;
    for (int d = 0; d < digits; ++d) {
        int h = hexv(s[at + size_t(d)]);
        if (h < 0) return false;
        v = v * 16 + h;
    }
    return true;
}
}  // namespace

const ChannelInfo& channelInfo(int ch) { return kChannels[std::clamp(ch, 0, CH_COUNT - 1)]; }
const JointInfo& jointInfo(int j) { return kJoints[std::clamp(j, 0, J_COUNT - 1)]; }
bool channelMoves(int ch) { return ch == CH_HOP || ch == CH_GUN_X || ch == CH_GUN_Y || ch == CH_GUN_Z || ch == CH_MAG; }

float easeCurve(int ease, float u) {
    u = std::clamp(u, 0.0f, 1.0f);
    switch (ease) {
        case EASE_CONSTANT: return 0;
        case EASE_LINEAR: return u;
        case EASE_IN: return u * u;
        case EASE_OUT: return 1 - (1 - u) * (1 - u);
        case EASE_BACK: {
            const float c = 1.70158f;
            float x = u - 1;
            return 1 + (c + 1) * x * x * x + c * x * x;
        }
        case EASE_BOUNCE: {
            const float n = 7.5625f, d = 2.75f;
            if (u < 1 / d) return n * u * u;
            if (u < 2 / d) { u -= 1.5f / d; return n * u * u + 0.75f; }
            if (u < 2.5f / d) { u -= 2.25f / d; return n * u * u + 0.9375f; }
            u -= 2.625f / d;
            return n * u * u + 0.984375f;
        }
        case EASE_ELASTIC:
            if (u <= 0 || u >= 1) return u;
            return std::pow(2.0f, -10 * u) * std::sin((u * 10 - 0.75f) * (2 * kPi / 3)) + 1;
        default: return u * u * (3 - 2 * u);
    }
}

int AnimClip::keyCount() const {
    int n = 0;
    for (auto& k : keys) n += int(k.size());
    return n;
}

float AnimClip::value(int ch, float t) const {
    const auto& ks = keys[size_t(ch)];
    const ChannelInfo& ci = channelInfo(ch);
    if (ks.empty()) return ci.rest;
    if (ks.size() == 1) return ks[0].v;
    if (loop && length > 0) {
        t = std::fmod(t, length);
        if (t < 0) t += length;
    }
    const Key *a = nullptr, *b = nullptr;
    float ta = 0, tb = 0;
    if (t < ks.front().t) {
        if (!loop) return ks.front().v;
        a = &ks.back(), b = &ks.front(), ta = ks.back().t - length, tb = ks.front().t;
    } else if (t >= ks.back().t) {
        if (!loop) return ks.back().v;
        a = &ks.back(), b = &ks.front(), ta = ks.back().t, tb = ks.front().t + length;
    } else {
        for (size_t i = 0; i + 1 < ks.size(); ++i)
            if (t < ks[i + 1].t) { a = &ks[i], b = &ks[i + 1], ta = a->t, tb = b->t; break; }
    }
    if (!a) return ks.back().v;
    if (ci.step || a->ease == EASE_CONSTANT || tb - ta < 1e-5f) return a->v;
    float u = (t - ta) / (tb - ta);
    return a->v + (b->v - a->v) * easeCurve(a->ease, u);
}

int AnimClip::keyAt(int ch, float t) const {
    const auto& ks = keys[size_t(ch)];
    for (size_t i = 0; i < ks.size(); ++i)
        if (std::fabs(ks[i].t - t) < 0.5f / kClipFps) return int(i);
    return -1;
}

void AnimClip::sort() {
    for (auto& ks : keys) std::stable_sort(ks.begin(), ks.end(), [](const Key& a, const Key& b) { return a.t < b.t; });
}

void AnimClip::setKey(int ch, float t, float v, int ease) {
    t = std::clamp(std::round(t * kClipFps) / kClipFps, 0.0f, length);
    const ChannelInfo& ci = channelInfo(ch);
    v = std::clamp(v, ci.lo, ci.hi);
    if (ci.step) v = v >= 0.5f ? 1.0f : 0.0f;
    int i = keyAt(ch, t);
    auto& ks = keys[size_t(ch)];
    if (i >= 0) {
        ks[size_t(i)].v = v;
        if (ease >= 0) ks[size_t(i)].ease = ease;
        return;
    }
    if (keyCount() >= kMaxClipKeys) return;
    ks.push_back({t, v, ease >= 0 ? ease : EASE_SMOOTH});
    sort();
}

bool AnimClip::removeKey(int ch, float t) {
    int i = keyAt(ch, t);
    if (i < 0) return false;
    keys[size_t(ch)].erase(keys[size_t(ch)].begin() + i);
    return true;
}

// "C1,kind,length in hundredths,loop" then ",ch:" and 7 hex a key: frame (3),
// value across the channel's range (3), easing (1).
std::string clipText(const AnimClip& c) {
    std::string s = "C1," + std::to_string(std::clamp(c.kind, 0, CLIP_KINDS - 1)) + "," +
                    std::to_string(int(std::lround(std::clamp(c.length, 0.2f, 10.0f) * 100))) + "," + (c.loop ? "1" : "0");
    for (int ch = 0; ch < CH_COUNT; ++ch) {
        const auto& ks = c.keys[size_t(ch)];
        if (ks.empty()) continue;
        const ChannelInfo& ci = channelInfo(ch);
        s += "," + std::to_string(ch) + ":";
        for (const Key& k : ks) {
            putHex(s, std::clamp(int(std::lround(k.t * kClipFps)), 0, 4095), 3);
            putHex(s, std::clamp(int(std::lround((k.v - ci.lo) / (ci.hi - ci.lo) * 4095)), 0, 4095), 3);
            putHex(s, std::clamp(k.ease, 0, EASE_COUNT - 1), 1);
        }
    }
    return s;
}

bool parseClip(const std::string& text, AnimClip& out) {
    if (text.size() > kMaxClipText || text.compare(0, 3, "C1,") != 0) return false;
    std::vector<std::string> f;
    std::stringstream ss(text);
    std::string part;
    while (std::getline(ss, part, ',')) f.push_back(part);
    if (f.size() < 4) return false;
    AnimClip c;
    try {
        c.kind = std::stoi(f[1]);
        int len = std::stoi(f[2]);
        if (c.kind < 0 || c.kind >= CLIP_KINDS || len < 20 || len > 1000 || (f[3] != "0" && f[3] != "1")) return false;
        c.length = len / 100.0f;
    } catch (...) {
        return false;
    }
    c.loop = f[3] == "1";
    bool seen[CH_COUNT] = {};
    int total = 0;
    for (size_t i = 4; i < f.size(); ++i) {
        size_t colon = f[i].find(':');
        if (colon == std::string::npos || colon == 0 || colon > 2) return false;
        int ch = 0;
        for (size_t k = 0; k < colon; ++k) {
            if (f[i][k] < '0' || f[i][k] > '9') return false;
            ch = ch * 10 + (f[i][k] - '0');
        }
        if (ch >= CH_COUNT || seen[ch]) return false;
        seen[ch] = true;
        const std::string& d = f[i];
        size_t n = d.size() - colon - 1;
        if (n == 0 || n % 7 != 0) return false;
        const ChannelInfo& ci = channelInfo(ch);
        float last = -1;
        for (size_t at = colon + 1; at < d.size(); at += 7) {
            int fr, v, e;
            if (!getHex(d, at, 3, fr) || !getHex(d, at + 3, 3, v) || !getHex(d, at + 6, 1, e)) return false;
            float t = fr / kClipFps;
            if (e >= EASE_COUNT || t > c.length + 1e-4f || t <= last) return false;
            last = t;
            c.keys[size_t(ch)].push_back({t, ci.lo + v / 4095.0f * (ci.hi - ci.lo), e});
            if (++total > kMaxClipKeys) return false;
        }
    }
    out = c;
    return true;
}

std::string clipHash(const std::string& text) { return sha256Hex(text).substr(0, 32); }

namespace {
std::mutex gClipMu;
std::map<std::string, std::unique_ptr<AnimClip>> gClips;  // nullptr: tried, not there
std::vector<std::string> gMissingClips;
}  // namespace

bool storeClip(const std::string& text, std::string& hash) {
    AnimClip c;
    if (!parseClip(text, c)) return false;
    hash = clipHash(text);
    return storeModel(hash, "clip", text);
}

const AnimClip* clipFor(const std::string& hash) {
    if (!isModelHash(hash)) return nullptr;
    std::lock_guard<std::mutex> g(gClipMu);
    auto it = gClips.find(hash);
    if (it != gClips.end()) return it->second.get();
    std::string ext, text;
    std::unique_ptr<AnimClip> c;
    if (readModel(hash, ext, text) && ext == "clip") {
        c = std::make_unique<AnimClip>();
        if (!parseClip(text, *c)) c.reset();
    } else if (std::find(gMissingClips.begin(), gMissingClips.end(), hash) == gMissingClips.end() && gMissingClips.size() < 32) {
        gMissingClips.push_back(hash);
    }
    auto& slot = gClips[hash];
    slot = std::move(c);
    return slot.get();
}

std::vector<std::string> missingClips() {
    std::lock_guard<std::mutex> g(gClipMu);
    std::vector<std::string> out;
    out.swap(gMissingClips);
    // ask again later for the ones that are still missing
    for (auto it = gClips.begin(); it != gClips.end();)
        it = it->second ? std::next(it) : gClips.erase(it);
    return out;
}

void forgetClip(const std::string& hash) {
    std::lock_guard<std::mutex> g(gClipMu);
    gClips.erase(hash);
}

std::vector<std::string> recipeAssets(const std::string& recipe) {
    std::vector<std::string> out;
    for (size_t i = 0; i < recipe.size(); ++i) {
        if (recipe[i] != '@') continue;
        std::string h = recipe.substr(i + 1, 32);
        if (isModelHash(h) && std::find(out.begin(), out.end(), h) == out.end()) out.push_back(h);
    }
    if (const CustomBody* b = bodyFor(recipe))
        if (!b->model.empty()) out.push_back(b->model);
    return out;
}
