#include "body.hpp"
#include "accounts.hpp"
#include "clip.hpp"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <sys/stat.h>
#if defined(_WIN32)
#include <direct.h>
#endif

// ---------------------------------------------------------------------------
// The recipe:
//   b,<height*100>,<build*100>,<head*100>,<arms*100>,<legs*100>,<helmet>,
//     <parts: 5 hex bytes each (on, size*100, r, g, b)>,<model hash or ->,<turn>
// ---------------------------------------------------------------------------
namespace {
const char* kHex = "0123456789abcdef";
int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> f;
    std::string cur;
    for (char c : s) {
        if (c == sep) { f.push_back(cur); cur.clear(); }
        else cur += c;
    }
    f.push_back(cur);
    return f;
}
bool toInt(const std::string& s, long lo, long hi, long& v) {
    if (s.empty() || s.size() > 6) return false;
    char* end = nullptr;
    v = std::strtol(s.c_str(), &end, 10);
    return *end == 0 && v >= lo && v <= hi;
}
}  // namespace

bool isModelHash(const std::string& h) {
    if (h.size() != 32) return false;
    for (char c : h) if (hexv(c) < 0) return false;
    return true;
}

std::string encodeBody(const CustomBody& b) {
    auto pc = [](float v) { return std::to_string(int(std::lround(v * 100))); };
    std::string s = "b," + pc(b.height) + "," + pc(b.build) + "," + pc(b.head) + "," + pc(b.arms) + "," + pc(b.legs) + "," +
                    std::to_string(std::clamp(b.helmet, 0, HELMET_COUNT - 1)) + ",";
    for (const BodyPart& p : b.parts) {
        unsigned char v[5] = {(unsigned char)(p.on ? 1 : 0), (unsigned char)std::clamp(int(std::lround(p.size * 100)), 50, 160), p.color[0],
                              p.color[1], p.color[2]};
        for (unsigned char x : v) { s += kHex[x >> 4]; s += kHex[x & 15]; }
    }
    s += "," + (isModelHash(b.model) ? b.model : std::string("-")) + "," + std::to_string(((b.modelTurn % 4) + 4) % 4);
    if (!(b.walk == WalkStyle())) {  // a walk of your own: 10 more bytes
        const WalkStyle& w = b.walk;
        auto by = [](float v, int lo, int hi) { return (unsigned char)std::clamp(int(std::lround(v)), lo, hi); };
        unsigned char v[10] = {by(w.stride * 100, 40, 160), by(w.tempo * 100, 60, 160), by(w.bounce * 50, 0, 150), by(w.swing * 50, 0, 125),
                               by(w.sway * 50, 0, 150),     by((w.lean + 0.3f) * 200, 0, 160), by(w.knees * 50, 0, 125),
                               by(w.crouch * 200, 0, 100),  by(w.wide * 50, 0, 100),
                               (unsigned char)(std::clamp(w.arms, 0, ARMS_COUNT - 1) | (w.robot ? 4 : 0))};
        s += ",w";
        for (unsigned char x : v) { s += kHex[x >> 4]; s += kHex[x & 15]; }
    }
    if (isModelHash(b.walkClip)) s += ",@" + b.walkClip;
    return s;
}

bool decodeBody(const std::string& recipe, CustomBody& b) {
    if (recipe.size() > 260 || recipe.compare(0, 2, "b,") != 0) return false;
    auto f = split(recipe, ',');
    if (f.size() < 10 || f.size() > 12) return false;
    CustomBody o;
    long v[6];
    const long lo[6] = {80, 80, 80, 85, 85, 0}, hi[6] = {120, 135, 150, 120, 120, HELMET_COUNT - 1};
    for (int i = 0; i < 6; ++i)
        if (!toInt(f[size_t(i) + 1], lo[i], hi[i], v[i])) return false;
    o.height = v[0] / 100.0f, o.build = v[1] / 100.0f, o.head = v[2] / 100.0f, o.arms = v[3] / 100.0f, o.legs = v[4] / 100.0f;
    o.helmet = int(v[5]);
    const std::string& ph = f[7];
    if (ph.size() != size_t(PART_COUNT) * 10) return false;
    for (int i = 0; i < PART_COUNT; ++i) {
        int x[5];
        for (int k = 0; k < 5; ++k) {
            int a = hexv(ph[size_t(i * 10 + k * 2)]), c = hexv(ph[size_t(i * 10 + k * 2 + 1)]);
            if (a < 0 || c < 0) return false;
            x[k] = a * 16 + c;
        }
        if (x[0] > 1 || x[1] < 50 || x[1] > 160) return false;
        o.parts[i].on = x[0] == 1;
        o.parts[i].size = x[1] / 100.0f;
        for (int k = 0; k < 3; ++k) o.parts[i].color[k] = (unsigned char)x[k + 2];
    }
    if (f[8] != "-" && !isModelHash(f[8])) return false;
    o.model = f[8] == "-" ? "" : f[8];
    long turn;
    if (!toInt(f[9], 0, 3, turn)) return false;
    o.modelTurn = int(turn);
    bool gotWalk = false, gotClip = false;
    for (size_t extra = 10; extra < f.size(); ++extra) {
        if (f[extra].size() == 33 && f[extra][0] == '@' && isModelHash(f[extra].substr(1)) && !gotClip) {  // a keyframed walk
            o.walkClip = f[extra].substr(1);
            gotClip = true;
            continue;
        }
        if (gotWalk || gotClip) return false;  // the walk's numbers come first, once
        gotWalk = true;
        const std::string& wh = f[extra];
        if (wh.size() != 21 || wh[0] != 'w') return false;
        int x[10];
        for (int k = 0; k < 10; ++k) {
            int a = hexv(wh[size_t(1 + k * 2)]), c = hexv(wh[size_t(2 + k * 2)]);
            if (a < 0 || c < 0) return false;
            x[k] = a * 16 + c;
        }
        const int lo[9] = {40, 60, 0, 0, 0, 0, 0, 0, 0}, hi[9] = {160, 160, 150, 125, 150, 160, 125, 100, 100};
        for (int k = 0; k < 9; ++k)
            if (x[k] < lo[k] || x[k] > hi[k]) return false;
        if ((x[9] & 3) >= ARMS_COUNT || x[9] > 7) return false;
        WalkStyle& w = o.walk;
        w.stride = x[0] / 100.0f, w.tempo = x[1] / 100.0f, w.bounce = x[2] / 50.0f, w.swing = x[3] / 50.0f, w.sway = x[4] / 50.0f;
        w.lean = x[5] / 200.0f - 0.3f, w.knees = x[6] / 50.0f, w.crouch = x[7] / 200.0f, w.wide = x[8] / 50.0f;
        w.arms = x[9] & 3, w.robot = (x[9] & 4) != 0;
    }
    b = o;
    return true;
}

bool WalkStyle::operator==(const WalkStyle& o) const {
    auto eq = [](float a, float b) { return std::fabs(a - b) < 0.011f; };
    return eq(stride, o.stride) && eq(tempo, o.tempo) && eq(bounce, o.bounce) && eq(swing, o.swing) && eq(sway, o.sway) && eq(lean, o.lean) &&
           eq(knees, o.knees) && eq(crouch, o.crouch) && eq(wide, o.wide) && arms == o.arms && robot == o.robot;
}

const std::vector<WalkPreset>& walkPresets() {
    static const std::vector<WalkPreset> k = [] {
        std::vector<WalkPreset> v;
        auto add = [&](const char* n, float stride, float tempo, float bounce, float swing, float sway, float lean, float knees, float crouch,
                       float wide, int arms, bool robot) {
            WalkStyle w;
            w.stride = stride, w.tempo = tempo, w.bounce = bounce, w.swing = swing, w.sway = sway, w.lean = lean, w.knees = knees;
            w.crouch = crouch, w.wide = wide, w.arms = arms, w.robot = robot;
            v.push_back({n, w});
        };
        add("Normal", 1, 1, 1, 1, 1, 0, 1, 0, 0, ARMS_SWING, false);
        add("Swagger", 1.1f, 0.9f, 1.6f, 1.7f, 2.4f, -0.1f, 0.9f, 0, 0.3f, ARMS_SWING, false);
        add("Robot", 0.8f, 0.9f, 0, 0.6f, 0, 0, 0.3f, 0, 0.2f, ARMS_SWING, true);
        add("Bouncy", 0.9f, 1.2f, 3, 1.4f, 1, -0.05f, 1.8f, 0, 0, ARMS_SWING, false);
        add("Sneaky", 0.7f, 0.8f, 0.4f, 0.3f, 0.6f, 0.3f, 1.2f, 0.35f, 0.4f, ARMS_BEHIND, false);
        add("March", 1, 1, 0.6f, 2.2f, 0.3f, -0.08f, 2.5f, 0, 0, ARMS_SWING, false);
        add("Waddle", 0.5f, 1.5f, 0.8f, 0.4f, 3, 0, 0.3f, 0.1f, 1.6f, ARMS_SWING, false);
        add("Zombie", 0.6f, 0.6f, 0.5f, 0.2f, 2, 0.25f, 0.4f, 0.1f, 0.6f, ARMS_FORWARD, false);
        add("Stroll", 0.9f, 0.85f, 0.7f, 0.5f, 1.2f, -0.05f, 0.8f, 0, 0, ARMS_BEHIND, false);
        return v;
    }();
    return k;
}

int walkPresetOf(const WalkStyle& w) {
    const auto& k = walkPresets();
    for (size_t i = 0; i < k.size(); ++i)
        if (k[i].w == w) return int(i);
    return -1;
}

const CustomBody* bodyFor(const std::string& recipe) {
    if (recipe.empty()) return nullptr;
    static std::mutex mu;
    static std::map<std::string, std::unique_ptr<CustomBody>> cache;
    std::lock_guard<std::mutex> lock(mu);
    auto it = cache.find(recipe);
    if (it != cache.end()) return it->second.get();
    if (cache.size() > 256) cache.clear();
    CustomBody b;
    auto& slot = cache[recipe];
    if (decodeBody(recipe, b)) slot = std::make_unique<CustomBody>(b);
    return slot.get();
}

// ---------------------------------------------------------------------------
// Names to bones
// ---------------------------------------------------------------------------
int boneForName(const std::string& raw) {
    std::string n;
    for (char c : raw) n += (c == '.' || c == ' ' || c == '-') ? '_' : char(std::tolower((unsigned char)c));
    auto has = [&](const char* w) { return n.find(w) != std::string::npos; };
    auto ends = [&](const char* w) { size_t l = std::strlen(w); return n.size() >= l && n.compare(n.size() - l, l, w) == 0; };
    int side = (has("left") || ends("_l") || n.rfind("l_", 0) == 0) ? 0 : (has("right") || ends("_r") || n.rfind("r_", 0) == 0) ? 1 : -1;
    if (n == "mag" || has("magazine") || n.rfind("mag_", 0) == 0 || ends("_mag")) return BONE_MAG;
    if (has("head") || has("helmet") || has("skull")) return BONE_HEAD;
    if (has("fore") || has("lower_arm") || has("lowerarm") || has("hand") || has("wrist")) return side < 0 ? -1 : BONE_FORE_L + side;
    if (has("arm")) return side < 0 ? -1 : BONE_ARM_L + side;
    if (has("foot") || has("feet") || has("boot") || has("shoe") || has("toe")) return side < 0 ? -1 : BONE_FOOT_L + side;
    if (has("shin") || has("calf") || has("lower_leg") || has("lowerleg")) return side < 0 ? -1 : BONE_SHIN_L + side;
    if (has("leg") || has("thigh")) return side < 0 ? -1 : BONE_LEG_L + side;
    if (has("body") || has("torso") || has("chest") || has("spine") || has("hip") || has("pelvis")) return BONE_BODY;
    return -1;
}

// ---------------------------------------------------------------------------
// Reading models
// ---------------------------------------------------------------------------
namespace {
struct M4 {  // column-major, like glTF
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};
M4 mul(const M4& a, const M4& b) {  // a * b
    M4 r;
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
void apply(const M4& a, const float* p, float w, float* out) {
    for (int r = 0; r < 3; ++r) out[r] = a.m[r] * p[0] + a.m[4 + r] * p[1] + a.m[8 + r] * p[2] + a.m[12 + r] * w;
}

struct Tri {
    int bone;
    float p[9], n[9];
    unsigned char c[4];
};

void flatNormal(Tri& t) {
    float ax = t.p[3] - t.p[0], ay = t.p[4] - t.p[1], az = t.p[5] - t.p[2];
    float bx = t.p[6] - t.p[0], by = t.p[7] - t.p[1], bz = t.p[8] - t.p[2];
    float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
    float l = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (l < 1e-12f) l = 1;
    for (int v = 0; v < 3; ++v) t.n[v * 3] = nx / l, t.n[v * 3 + 1] = ny / l, t.n[v * 3 + 2] = nz / l;
}

constexpr size_t kMaxTris = 60000;

bool readGlb(const std::string& bytes, std::vector<Tri>& tris, bool& named, std::string& err) {
    auto u32 = [&](size_t at) {
        uint32_t v;
        std::memcpy(&v, bytes.data() + at, 4);
        return v;
    };
    if (bytes.size() < 20 || u32(0) != 0x46546C67u || u32(4) != 2) { err = "not a .glb file (export glTF Binary)"; return false; }
    size_t jl = u32(12);
    if (u32(16) != 0x4E4F534Au || 20 + jl > bytes.size()) { err = "broken .glb file"; return false; }
    Json j;
    if (!Json::parse(bytes.substr(20, jl), j)) { err = "broken .glb file"; return false; }
    size_t binAt = 20 + ((jl + 3) & ~size_t(3)), binLen = 0;
    if (binAt + 8 <= bytes.size() && u32(binAt + 4) == 0x004E4942u) {
        binLen = u32(binAt);
        binAt += 8;
        if (binAt + binLen > bytes.size()) { err = "broken .glb file"; return false; }
    }
    auto num = [](const Json& x, double fb) { return x.number(fb); };
    // An accessor's numbers as floats (comps per element), checked against the buffer.
    auto accessor = [&](int idx, int wantComps, std::vector<float>& out) -> bool {
        const Json& acc = j["accessors"];
        if (acc.type != Json::Array || idx < 0 || size_t(idx) >= acc.arr.size()) return false;
        const Json& a = acc.arr[size_t(idx)];
        size_t count = size_t(num(a["count"], 0));
        int ct = int(num(a["componentType"], 0));
        std::string type = a["type"].text();
        int comps = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 0;
        if (comps == 0 || (wantComps && comps < wantComps) || count > kMaxTris * 3) return false;
        int cs = ct == 5126 || ct == 5125 ? 4 : ct == 5123 || ct == 5122 ? 2 : ct == 5121 || ct == 5120 ? 1 : 0;
        if (!cs) return false;
        const Json& views = j["bufferViews"];
        int vi = int(num(a["bufferView"], -1));
        if (views.type != Json::Array || vi < 0 || size_t(vi) >= views.arr.size()) return false;
        const Json& v = views.arr[size_t(vi)];
        if (int(num(v["buffer"], 0)) != 0) return false;
        size_t off = size_t(num(v["byteOffset"], 0)) + size_t(num(a["byteOffset"], 0));
        size_t stride = size_t(num(v["byteStride"], 0));
        if (stride == 0) stride = size_t(cs * comps);
        if (count && off + stride * (count - 1) + size_t(cs * comps) > binLen) return false;
        bool norm = a["normalized"].type == Json::Bool && a["normalized"].b;
        int keep = wantComps ? wantComps : comps;
        out.resize(count * size_t(keep));
        for (size_t e = 0; e < count; ++e)
            for (int c = 0; c < keep; ++c) {
                const char* p = bytes.data() + binAt + off + stride * e + size_t(c * cs);
                float f = 0;
                if (ct == 5126) std::memcpy(&f, p, 4);
                else if (ct == 5125) { uint32_t x; std::memcpy(&x, p, 4); f = float(x); }
                else if (ct == 5123) { uint16_t x; std::memcpy(&x, p, 2); f = norm ? x / 65535.0f : float(x); }
                else if (ct == 5122) { int16_t x; std::memcpy(&x, p, 2); f = norm ? std::max(-1.0f, x / 32767.0f) : float(x); }
                else if (ct == 5121) { uint8_t x = uint8_t(*p); f = norm ? x / 255.0f : float(x); }
                else { int8_t x = int8_t(*p); f = norm ? std::max(-1.0f, x / 127.0f) : float(x); }
                out[e * size_t(keep) + size_t(c)] = f;
            }
        return true;
    };
    const Json& nodes = j["nodes"];
    if (nodes.type != Json::Array || nodes.arr.empty()) { err = "the file has no objects in it"; return false; }
    // the roots: the scene's, or every node nobody holds
    std::vector<int> roots;
    const Json& scenes = j["scenes"];
    int sc = int(num(j["scene"], 0));
    if (scenes.type == Json::Array && sc >= 0 && size_t(sc) < scenes.arr.size())
        for (auto& n : scenes.arr[size_t(sc)]["nodes"].arr) roots.push_back(int(n.number(-1)));
    if (roots.empty()) {
        std::vector<bool> child(nodes.arr.size());
        for (auto& n : nodes.arr)
            for (auto& c : n["children"].arr) if (c.number(-1) >= 0 && size_t(c.number(-1)) < child.size()) child[size_t(c.number())] = true;
        for (size_t i = 0; i < child.size(); ++i) if (!child[i]) roots.push_back(int(i));
    }
    named = false;
    int visits = 0;
    std::function<bool(int, const M4&, int)> walk = [&](int ni, const M4& parent, int parentBone) -> bool {
        if (ni < 0 || size_t(ni) >= nodes.arr.size() || ++visits > 4096) return true;
        const Json& n = nodes.arr[size_t(ni)];
        M4 local;
        if (n["matrix"].arr.size() == 16) {
            for (int i = 0; i < 16; ++i) local.m[i] = float(n["matrix"].arr[size_t(i)].number());
        } else {
            float t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
            if (n["translation"].arr.size() == 3) for (int i = 0; i < 3; ++i) t[i] = float(n["translation"].arr[size_t(i)].number());
            if (n["rotation"].arr.size() == 4) for (int i = 0; i < 4; ++i) q[i] = float(n["rotation"].arr[size_t(i)].number());
            if (n["scale"].arr.size() == 3) for (int i = 0; i < 3; ++i) s[i] = float(n["scale"].arr[size_t(i)].number(1));
            float x = q[0], y = q[1], z = q[2], w = q[3];
            float r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w),
                          2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
                          2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
            for (int c = 0; c < 3; ++c)
                for (int rr = 0; rr < 3; ++rr) local.m[c * 4 + rr] = r[c * 3 + rr] * s[c];
            local.m[12] = t[0], local.m[13] = t[1], local.m[14] = t[2];
        }
        M4 world = mul(parent, local);
        int bone = boneForName(n["name"].text());
        if (bone >= 0) named = true;
        else bone = parentBone;
        int mi = int(n["mesh"].number(-1));
        const Json& meshes = j["meshes"];
        if (mi >= 0 && meshes.type == Json::Array && size_t(mi) < meshes.arr.size()) {
            int mb = boneForName(meshes.arr[size_t(mi)]["name"].text());
            if (mb >= 0 && boneForName(n["name"].text()) < 0) { named = true; bone = mb; }
            for (auto& prim : meshes.arr[size_t(mi)]["primitives"].arr) {
                if (int(prim["mode"].number(4)) != 4) continue;  // triangles only
                std::vector<float> P, N, I;
                if (!accessor(int(prim["attributes"]["POSITION"].number(-1)), 3, P)) { err = "a mesh in the file is broken"; return false; }
                bool hasN = prim["attributes"]["NORMAL"].type == Json::Number && accessor(int(prim["attributes"]["NORMAL"].number()), 3, N) &&
                            N.size() == P.size();
                std::vector<float> C;
                bool hasC = prim["attributes"]["COLOR_0"].type == Json::Number && accessor(int(prim["attributes"]["COLOR_0"].number()), 0, C);
                size_t cComps = hasC && !P.empty() ? C.size() / (P.size() / 3) : 0;
                if (cComps < 3) hasC = false;
                unsigned char mc[4] = {235, 235, 235, 255};
                int mat = int(prim["material"].number(-1));
                const Json& mats = j["materials"];
                if (mat >= 0 && mats.type == Json::Array && size_t(mat) < mats.arr.size()) {
                    const Json& f = mats.arr[size_t(mat)]["pbrMetallicRoughness"]["baseColorFactor"];
                    if (f.arr.size() >= 3)
                        for (int k = 0; k < 3; ++k) {  // linear to sRGB-ish
                            float v = std::clamp(float(f.arr[size_t(k)].number(1)), 0.0f, 1.0f);
                            mc[k] = (unsigned char)std::lround(std::pow(v, 1 / 2.2f) * 255);
                        }
                }
                size_t vc = P.size() / 3;
                bool indexed = prim["indices"].type == Json::Number;
                if (indexed && !accessor(int(prim["indices"].number()), 1, I)) { err = "a mesh in the file is broken"; return false; }
                size_t n3 = indexed ? I.size() / 3 : vc / 3;
                for (size_t ti = 0; ti < n3; ++ti) {
                    if (tris.size() >= kMaxTris) { err = "too detailed: keep it under 60000 triangles"; return false; }
                    Tri t{};
                    t.bone = bone < 0 ? -1 : bone;
                    bool ok = true;
                    for (int v = 0; v < 3; ++v) {
                        size_t k = indexed ? size_t(I[ti * 3 + size_t(v)]) : ti * 3 + size_t(v);
                        if (k >= vc) { ok = false; break; }
                        apply(world, &P[k * 3], 1, &t.p[v * 3]);
                        if (hasN) apply(world, &N[k * 3], 0, &t.n[v * 3]);
                        if (v == 0) {
                            for (int c = 0; c < 4; ++c) t.c[c] = mc[c];
                            if (hasC)
                                for (int c = 0; c < 3; ++c)
                                    t.c[c] = (unsigned char)std::lround(std::clamp(std::pow(std::max(0.0f, C[k * cComps + size_t(c)]), 1 / 2.2f), 0.0f, 1.0f) * mc[c]);
                        }
                    }
                    if (!ok) { err = "a mesh in the file is broken"; return false; }
                    if (!hasN) flatNormal(t);
                    tris.push_back(t);
                }
            }
        }
        for (auto& c : n["children"].arr)
            if (!walk(int(c.number(-1)), world, bone)) return false;
        return true;
    };
    for (int r : roots)
        if (!walk(r, M4(), -1)) return false;
    return true;
}

bool readObj(const std::string& bytes, std::vector<Tri>& tris, bool& named, std::string& err) {
    std::vector<float> V, VN;
    std::vector<unsigned char> VC;
    std::istringstream in(bytes);
    std::string line;
    int bone = -1;
    named = false;
    size_t lines = 0;
    while (std::getline(in, line)) {
        if (++lines > 2000000) break;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ls(line);
        std::string k;
        ls >> k;
        if (k == "v") {
            float x = 0, y = 0, z = 0, r = -1, g = -1, b = -1;
            ls >> x >> y >> z;
            if (ls >> r >> g >> b) {
                VC.push_back((unsigned char)std::lround(std::clamp(r, 0.0f, 1.0f) * 255));
                VC.push_back((unsigned char)std::lround(std::clamp(g, 0.0f, 1.0f) * 255));
                VC.push_back((unsigned char)std::lround(std::clamp(b, 0.0f, 1.0f) * 255));
            } else {
                VC.insert(VC.end(), {235, 235, 235});
            }
            V.insert(V.end(), {x, y, z});
        } else if (k == "vn") {
            float x = 0, y = 0, z = 0;
            ls >> x >> y >> z;
            VN.insert(VN.end(), {x, y, z});
        } else if (k == "o" || k == "g") {
            std::string name;
            std::getline(ls, name);
            int b = boneForName(name);
            if (b >= 0) named = true;
            bone = b;
        } else if (k == "f") {
            std::vector<long> vi, ni;
            std::string w;
            while (ls >> w) {
                long a = 0, n = 0;
                auto s1 = w.find('/');
                a = std::atol(w.substr(0, s1).c_str());
                if (s1 != std::string::npos) {
                    auto s2 = w.find('/', s1 + 1);
                    if (s2 != std::string::npos) n = std::atol(w.substr(s2 + 1).c_str());
                }
                long vc = long(V.size() / 3), nc = long(VN.size() / 3);
                a = a < 0 ? vc + a : a - 1;
                n = n < 0 ? nc + n : n - 1;
                if (a < 0 || a >= vc) { err = "broken .obj file"; return false; }
                vi.push_back(a);
                ni.push_back(n >= 0 && n < nc ? n : -1);
            }
            for (size_t i = 2; i < vi.size(); ++i) {
                if (tris.size() >= kMaxTris) { err = "too detailed: keep it under 60000 triangles"; return false; }
                Tri t{};
                t.bone = bone;
                size_t c3[3] = {0, i - 1, i};
                bool hasN = true;
                for (int v = 0; v < 3; ++v) {
                    std::memcpy(&t.p[v * 3], &V[size_t(vi[c3[v]]) * 3], 12);
                    if (ni[c3[v]] >= 0) std::memcpy(&t.n[v * 3], &VN[size_t(ni[c3[v]]) * 3], 12);
                    else hasN = false;
                }
                for (int c = 0; c < 3; ++c) t.c[c] = VC[size_t(vi[0]) * 3 + size_t(c)];
                t.c[3] = 255;
                if (!hasN) flatNormal(t);
                tris.push_back(t);
            }
        }
    }
    if (tris.empty()) { err = "the file has no faces in it"; return false; }
    return true;
}
}  // namespace

bool parseModel(const std::string& bytes, const std::string& ext, int turn, float height, ModelGeo& out, std::string& err) {
    out = ModelGeo();
    if (bytes.size() > kMaxModelBytes) { err = "too big: keep the file under 512 KB"; return false; }
    std::vector<Tri> tris;
    bool named = false;
    if (ext == "glb") { if (!readGlb(bytes, tris, named, err)) return false; }
    else if (ext == "obj") { if (!readObj(bytes, tris, named, err)) return false; }
    else { err = "use a .glb or .obj file"; return false; }
    if (tris.empty()) { err = "the file has no faces in it"; return false; }
    // Face +X (models face +Z), then the extra quarter turns.
    float yaw = 3.14159265f / 2 + float(turn) * 3.14159265f / 2;
    float cy = std::cos(yaw), sy = std::sin(yaw);
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (Tri& t : tris)
        for (int v = 0; v < 3; ++v) {
            for (float* a : {&t.p[v * 3], &t.n[v * 3]}) {
                float x = a[0], z = a[2];
                a[0] = x * cy + z * sy;
                a[2] = -x * sy + z * cy;
            }
            for (int k = 0; k < 3; ++k) {
                if (!std::isfinite(t.p[v * 3 + k])) { err = "broken numbers in the file"; return false; }
                lo[k] = std::min(lo[k], t.p[v * 3 + k]);
                hi[k] = std::max(hi[k], t.p[v * 3 + k]);
            }
        }
    float h = hi[1] - lo[1];
    if (h < 1e-6f) { err = "the model is flat: nothing stands up"; return false; }
    const float kTall = 1.15f * height;  // as tall as the astronaut
    float s = kTall / h, mx = (lo[0] + hi[0]) / 2, mz = (lo[2] + hi[2]) / 2;
    for (Tri& t : tris) {
        for (int v = 0; v < 3; ++v) {
            t.p[v * 3] = (t.p[v * 3] - mx) * s;
            t.p[v * 3 + 1] = (t.p[v * 3 + 1] - lo[1]) * s;
            t.p[v * 3 + 2] = (t.p[v * 3 + 2] - mz) * s;
            float* n = &t.n[v * 3];
            float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (l > 1e-9f) n[0] /= l, n[1] /= l, n[2] /= l;
            else n[1] = 1;
        }
        int bone = t.bone;
        if (!named) {  // cut up by height and side, in the astronaut's proportions
            float y = (t.p[1] + t.p[4] + t.p[7]) / 3 / kTall, z = (t.p[2] + t.p[5] + t.p[8]) / 3 / kTall;
            int side = z > 0 ? 1 : 0;
            if (y > 0.74f) bone = BONE_HEAD;
            else if (std::fabs(z) > 0.15f && y > 0.38f) bone = (y < 0.55f ? BONE_FORE_L : BONE_ARM_L) + side;
            else if (y < 0.42f) bone = (y < 0.09f ? BONE_FOOT_L : y < 0.24f ? BONE_SHIN_L : BONE_LEG_L) + side;
            else bone = BONE_BODY;
        } else if (bone < 0) {
            bone = BONE_BODY;
        }
        for (int v = 0; v < 3; ++v) {
            out.pos[bone].insert(out.pos[bone].end(), &t.p[v * 3], &t.p[v * 3] + 3);
            out.nrm[bone].insert(out.nrm[bone].end(), &t.n[v * 3], &t.n[v * 3] + 3);
            out.col[bone].insert(out.col[bone].end(), t.c, t.c + 4);
        }
    }
    out.named = named;
    out.triangles = tris.size();
    return true;
}

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------
std::string modelsDir() { return dataDir() + "/models"; }

namespace {
bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}
void makeDir(const std::string& d) {
#if defined(_WIN32)
    _mkdir(d.c_str());
#else
    mkdir(d.c_str(), 0755);
#endif
}
bool writeFile(const std::string& path, const std::string& bytes) {
    makeDir(dataDir());
    makeDir(modelsDir());
    std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(bytes.data(), std::streamsize(bytes.size()));
        if (!f) return false;
    }
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}
std::string hashOf(const std::string& bytes) { return sha256Hex(bytes).substr(0, 32); }
}  // namespace

std::string modelPath(const std::string& hash) {
    if (!isModelHash(hash)) return "";
    for (const char* e : {".glb", ".obj", ".clip"}) {
        std::string p = modelsDir() + "/" + hash + e;
        std::ifstream f(p, std::ios::binary);
        if (f) return p;
    }
    return "";
}

bool readModel(const std::string& hash, std::string& ext, std::string& bytes) {
    std::string p = modelPath(hash);
    if (p.empty() || !readFile(p, bytes)) return false;
    ext = p.substr(p.rfind('.') + 1);
    return hashOf(bytes) == hash;
}

bool importModel(const std::string& rawPath, std::string& hash, std::string& err) {
    std::string path = rawPath;
    while (!path.empty() && (path.back() == ' ' || path.back() == '"' || path.back() == '\'')) path.pop_back();
    while (!path.empty() && (path.front() == ' ' || path.front() == '"' || path.front() == '\'')) path.erase(0, 1);
    std::string ext = path.size() > 4 ? path.substr(path.size() - 4) : "";
    for (auto& c : ext) c = char(std::tolower((unsigned char)c));
    if (ext == ".gltf") { err = "save it as .glb (glTF Binary) instead of .gltf"; return false; }
    if (ext == ".3ds" || ext == ".max" || ext == "lend" || ext == ".fbx") { err = "export it as .glb or .obj first"; return false; }
    if (ext != ".glb" && ext != ".obj") { err = "use a .glb or .obj file"; return false; }
    std::string bytes;
    if (!readFile(path, bytes)) { err = "could not open that file"; return false; }
    if (bytes.size() > kMaxModelBytes) { err = "too big: keep the file under 512 KB"; return false; }
    ModelGeo g;
    if (!parseModel(bytes, ext.substr(1), 0, 1, g, err)) return false;
    hash = hashOf(bytes);
    if (!writeFile(modelsDir() + "/" + hash + ext, bytes)) { err = "could not save it in the models folder"; return false; }
    return true;
}

bool storeModel(const std::string& hash, const std::string& ext, const std::string& bytes) {
    if (!isModelHash(hash) || (ext != "glb" && ext != "obj" && ext != "clip") || bytes.size() > kMaxModelBytes || hashOf(bytes) != hash) return false;
    if (!modelPath(hash).empty()) return true;
    if (ext == "clip") {  // an animation clip (clip.hpp)
        AnimClip c;
        return parseClip(bytes, c) && writeFile(modelsDir() + "/" + hash + ".clip", bytes);
    }
    ModelGeo g;
    std::string err;
    if (!parseModel(bytes, ext, 0, 1, g, err)) return false;
    return writeFile(modelsDir() + "/" + hash + "." + ext, bytes);
}

// ---------------------------------------------------------------------------
// Sending models
// ---------------------------------------------------------------------------
std::string base64Encode(const std::string& s) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    o.reserve((s.size() + 2) / 3 * 4);
    for (size_t i = 0; i < s.size(); i += 3) {
        uint32_t v = uint32_t((unsigned char)s[i]) << 16;
        if (i + 1 < s.size()) v |= uint32_t((unsigned char)s[i + 1]) << 8;
        if (i + 2 < s.size()) v |= uint32_t((unsigned char)s[i + 2]);
        o += t[(v >> 18) & 63];
        o += t[(v >> 12) & 63];
        o += i + 1 < s.size() ? t[(v >> 6) & 63] : '=';
        o += i + 2 < s.size() ? t[v & 63] : '=';
    }
    return o;
}

std::string base64Decode(const std::string& s) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::string o;
    uint32_t acc = 0;
    int bits = 0;
    for (char c : s) {
        int v = val(c);
        if (v < 0) continue;
        acc = (acc << 6) | uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            o += char((acc >> bits) & 255);
        }
    }
    return o;
}

std::vector<std::string> modelChunks(const std::string& hash) {
    std::string ext, bytes;
    std::vector<std::string> out;
    if (!readModel(hash, ext, bytes)) return out;
    const size_t kChunk = 3000;
    size_t n = (bytes.size() + kChunk - 1) / kChunk;
    for (size_t i = 0; i < n; ++i)
        out.push_back("MFILE " + hash + " " + ext + " " + std::to_string(i) + " " + std::to_string(n) + " " +
                      base64Encode(bytes.substr(i * kChunk, kChunk)));
    return out;
}

bool ModelInbox::add(const std::string& line, std::string& doneHash) {
    std::istringstream in(line);
    std::string tag, hash, ext, data;
    long idx = -1, n = 0;
    in >> tag >> hash >> ext >> idx >> n >> data;
    const long kMaxParts = long(kMaxModelBytes / 3000 + 1);
    if (tag != "MFILE" || !isModelHash(hash) || (ext != "glb" && ext != "obj" && ext != "clip") || n < 1 || n > kMaxParts || idx < 0 || idx >= n) return false;
    if (!modelPath(hash).empty()) return false;  // have it already
    Part* p = nullptr;
    for (auto& b : busy) if (b.first == hash) p = &b.second;
    if (!p) {
        if (busy.size() >= 8) busy.erase(busy.begin());
        busy.push_back({hash, Part{ext, std::vector<std::string>(size_t(n)), 0}});
        p = &busy.back().second;
    }
    if (p->parts.size() != size_t(n) || p->ext != ext) return false;
    std::string& slot = p->parts[size_t(idx)];
    if (slot.empty()) {
        slot = base64Decode(data);
        if (slot.empty()) return false;
        ++p->got;
    }
    if (p->got < p->parts.size()) return false;
    std::string all;
    for (auto& s : p->parts) all += s;
    bool ok = storeModel(hash, ext, all);
    busy.erase(std::remove_if(busy.begin(), busy.end(), [&](const std::pair<std::string, Part>& b) { return b.first == hash; }), busy.end());
    if (ok) doneHash = hash;
    return ok;
}
