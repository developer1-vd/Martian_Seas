#include "mesh.hpp"
#include "accounts.hpp"
#include "body.hpp"
#include "json.hpp"
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "raymath.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <tuple>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

const char* const kPrimitiveNames[PRIM_COUNT] = {"Cube", "Sphere", "Cylinder", "Cone", "Torus", "Plane", "Capsule", "Wedge"};

namespace {
using Edge = std::pair<int, int>;
Edge ekey(int a, int b) { return a < b ? Edge{a, b} : Edge{b, a}; }
Vector3 lerp3(Vector3 a, Vector3 b, float t) { return Vector3Lerp(a, b, t); }

Vector3 newell(const std::vector<Vector3>& v, const std::vector<int>& f) {
    Vector3 n{0, 0, 0};
    for (size_t i = 0; i < f.size(); ++i) {
        Vector3 a = v[size_t(f[i])], b = v[size_t(f[(i + 1) % f.size()])];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    return n;  // length is twice the area
}

// Drop repeated corners (in a row, and the last against the first).
void tidyFace(std::vector<int>& f) {
    std::vector<int> o;
    for (int i : f)
        if (o.empty() || o.back() != i) o.push_back(i);
    while (o.size() > 1 && o.front() == o.back()) o.pop_back();
    f.swap(o);
}

int addVert(EditObject& o, Vector3 p, char s = 0) {
    o.v.push_back(p);
    o.sel.push_back(s);
    return int(o.v.size()) - 1;
}

// edge -> the faces using it
std::map<Edge, std::vector<int>> edgeFaces(const EditObject& o) {
    std::map<Edge, std::vector<int>> m;
    for (size_t i = 0; i < o.f.size(); ++i)
        for (size_t k = 0; k < o.f[i].size(); ++k) m[ekey(o.f[i][k], o.f[i][(k + 1) % o.f[i].size()])].push_back(int(i));
    return m;
}

bool faceHasDirected(const std::vector<int>& f, int a, int b) {
    for (size_t k = 0; k < f.size(); ++k)
        if (f[k] == a && f[(k + 1) % f.size()] == b) return true;
    return false;
}

// Closes holes whose corners are all in `ring`: each becomes a face.
void capHoles(EditObject& o, const std::set<int>& ring) {
    std::set<std::pair<int, int>> directed;
    for (auto& f : o.f)
        for (size_t k = 0; k < f.size(); ++k) directed.insert({f[k], f[(k + 1) % f.size()]});
    std::map<int, int> next;  // along a hole, the way its cap goes
    for (auto [a, b] : directed)
        if (ring.count(a) && ring.count(b) && !directed.count({b, a})) next[b] = a;
    std::set<int> used;
    for (auto [s, unused] : next) {
        (void)unused;
        if (used.count(s)) continue;
        std::vector<int> loop{s};
        int cur = s;
        bool ok = false;
        for (int guard = 0; guard < 256; ++guard) {
            auto it = next.find(cur);
            if (it == next.end()) break;
            cur = it->second;
            if (cur == s) { ok = true; break; }
            if (used.count(cur) || std::find(loop.begin(), loop.end(), cur) != loop.end()) break;
            loop.push_back(cur);
        }
        for (int i : loop) used.insert(i);
        if (ok && loop.size() >= 3) o.f.push_back(loop);
    }
}

// The bevel: the vertices in `verts` are cut off; edges in `sel` get a face of their own.
bool bevelImpl(EditObject& o, float amount, const std::set<int>& verts, const std::set<Edge>& sel) {
    if (verts.empty()) return false;
    o.fixSel();
    std::fill(o.sel.begin(), o.sel.end(), 0);
    // the slide copies: one per (vertex, other end) of an edge it slides along
    std::map<std::pair<int, int>, int> slide;
    auto slideCopy = [&](int v, int x) {
        auto it = slide.find({v, x});
        if (it != slide.end()) return it->second;
        Vector3 d = Vector3Subtract(o.v[size_t(x)], o.v[size_t(v)]);
        float len = Vector3Length(d);
        float k = std::min(amount, len * (verts.count(x) ? 0.45f : 0.9f));
        int n = addVert(o, Vector3Add(o.v[size_t(v)], Vector3Scale(Vector3Normalize(d), k)), 1);
        slide[{v, x}] = n;
        return n;
    };
    // an edge slides when a face beside it has a bevelled edge at v (or v is cut off on its own)
    auto selE = [&](int a, int b) { return sel.count(ekey(a, b)) > 0; };
    std::set<std::pair<int, int>> slides;  // (v, x)
    const auto oldF = o.f;
    for (auto& f : oldF) {
        size_t n = f.size();
        for (size_t k = 0; k < n; ++k) {
            int v = f[k], p = f[(k + n - 1) % n], q = f[(k + 1) % n];
            if (!verts.count(v)) continue;
            bool sp = selE(v, p), sq = selE(v, q);
            bool vertexOnly = true;  // v has no bevelled edges at all: cut it off
            for (auto& e : sel) if (e.first == v || e.second == v) { vertexOnly = false; break; }
            if (vertexOnly) slides.insert({v, p}), slides.insert({v, q});
            if (sp && !sq) slides.insert({v, q});
            if (sq && !sp) slides.insert({v, p});
        }
    }
    std::map<std::pair<int, int>, std::pair<int, int>> sideOf;  // (face, corner) -> (copy toward prev, copy toward next)
    std::set<int> copies;
    for (size_t fi = 0; fi < oldF.size(); ++fi) {
        const auto& f = oldF[fi];
        size_t n = f.size();
        std::vector<int> nf;
        for (size_t k = 0; k < n; ++k) {
            int v = f[k], p = f[(k + n - 1) % n], q = f[(k + 1) % n];
            if (!verts.count(v)) { nf.push_back(v); continue; }
            bool sp = selE(v, p), sq = selE(v, q);
            int a, b;
            if (sp && sq) {  // both edges bevelled: a corner inside this face
                Vector3 d = Vector3Add(Vector3Normalize(Vector3Subtract(o.v[size_t(p)], o.v[size_t(v)])),
                                       Vector3Normalize(Vector3Subtract(o.v[size_t(q)], o.v[size_t(v)])));
                float l = Vector3Length(d), sinHalf = std::sqrt(std::max(0.0f, 1 - l * l / 4));
                float most = 0.45f * std::min(Vector3Distance(o.v[size_t(p)], o.v[size_t(v)]), Vector3Distance(o.v[size_t(q)], o.v[size_t(v)]));
                float k = std::min(amount / std::max(0.25f, sinHalf), most / std::max(0.25f, sinHalf));
                Vector3 at = l > 1e-5f ? Vector3Add(o.v[size_t(v)], Vector3Scale(Vector3Scale(d, 1 / l), k)) : o.v[size_t(v)];
                a = b = addVert(o, at, 1);
            } else if (sp) {
                a = b = slideCopy(v, q);
            } else if (sq) {
                a = b = slideCopy(v, p);
            } else {
                a = slides.count({v, p}) ? slideCopy(v, p) : v;
                b = slides.count({v, q}) ? slideCopy(v, q) : v;
            }
            copies.insert(a), copies.insert(b);
            sideOf[{int(fi), v}] = {a, b};
            nf.push_back(a);
            nf.push_back(b);
        }
        tidyFace(nf);
        o.f[fi] = nf;
    }
    // a face along each bevelled edge
    auto ef = [&] {
        std::map<Edge, std::vector<int>> m;
        for (size_t i = 0; i < oldF.size(); ++i)
            for (size_t k = 0; k < oldF[i].size(); ++k) m[ekey(oldF[i][k], oldF[i][(k + 1) % oldF[i].size()])].push_back(int(i));
        return m;
    }();
    for (const Edge& e : sel) {
        auto it = ef.find(e);
        if (it == ef.end() || it->second.size() != 2) continue;
        int f1 = it->second[0], f2 = it->second[1];
        int v = e.first, w = e.second;
        if (!faceHasDirected(oldF[size_t(f1)], v, w)) std::swap(f1, f2);  // f1 goes v -> w
        auto side = [&](int f, int at, int toward) {
            auto s = sideOf.find({f, at});
            if (s == sideOf.end()) return at;
            const auto& F = oldF[size_t(f)];
            size_t n = F.size();
            for (size_t k = 0; k < n; ++k)
                if (F[k] == at) return F[(k + n - 1) % n] == toward ? s->second.first : s->second.second;
            return at;
        };
        int v1 = side(f1, v, w), w1 = side(f1, w, v), v2 = side(f2, v, w), w2 = side(f2, w, v);
        std::vector<int> q{w1, v1, v2, w2};
        tidyFace(q);
        if (q.size() >= 3) o.f.push_back(q);
    }
    capHoles(o, copies);
    removeUnused(o);
    return true;
}
}  // namespace

// ---------------------------------------------------------------------------
// EditObject
// ---------------------------------------------------------------------------
bool EditObject::faceSelected(size_t i) const {
    if (i >= f.size() || f[i].empty()) return false;
    for (int k : f[i])
        if (size_t(k) >= sel.size() || !sel[size_t(k)]) return false;
    return true;
}
int EditObject::selectedCount() const { return int(std::count(sel.begin(), sel.end(), 1)); }
Vector3 EditObject::center() const {
    if (v.empty()) return {0, 0, 0};
    Vector3 lo = v[0], hi = v[0];
    for (auto& p : v) lo = Vector3Min(lo, p), hi = Vector3Max(hi, p);
    return Vector3Scale(Vector3Add(lo, hi), 0.5f);
}
Vector3 EditObject::selCenter() const {
    Vector3 s{0, 0, 0};
    int n = 0;
    for (size_t i = 0; i < v.size(); ++i)
        if (i < sel.size() && sel[i]) s = Vector3Add(s, v[i]), ++n;
    return n ? Vector3Scale(s, 1.0f / float(n)) : center();
}
Vector3 EditObject::faceNormal(size_t i) const {
    Vector3 n = newell(v, f[i]);
    float l = Vector3Length(n);
    return l > 1e-12f ? Vector3Scale(n, 1 / l) : Vector3{0, 1, 0};
}
Vector3 EditObject::faceCenter(size_t i) const {
    Vector3 s{0, 0, 0};
    for (int k : f[i]) s = Vector3Add(s, v[size_t(k)]);
    return f[i].empty() ? s : Vector3Scale(s, 1.0f / float(f[i].size()));
}

size_t EditModel::triangles() const {
    size_t n = 0;
    for (auto& o : objs)
        for (auto& f : o.f) n += (f.size() >= 3 ? f.size() - 2 : 0) * (o.mirror ? 2 : 1);
    return n;
}

// ---------------------------------------------------------------------------
// Shapes
// ---------------------------------------------------------------------------
namespace {
// A surface of revolution around Y: rings of (radius, y), `slices` around; caps
// where a radius is 0 become a point.
EditObject lathe(const std::vector<std::pair<float, float>>& prof, int slices, bool capBottom, bool capTop) {
    EditObject o;
    std::vector<std::vector<int>> ring;
    for (auto [r, y] : prof) {
        std::vector<int> idx;
        if (r < 1e-6f) idx.assign(size_t(slices), addVert(o, {0, y, 0}));
        else
            for (int s = 0; s < slices; ++s) {
                float a = float(s) / float(slices) * 2 * PI;
                idx.push_back(addVert(o, {std::cos(a) * r, y, -std::sin(a) * r}));
            }
        ring.push_back(idx);
    }
    for (size_t k = 0; k + 1 < ring.size(); ++k)
        for (int s = 0; s < slices; ++s) {
            int s2 = (s + 1) % slices;
            std::vector<int> f{ring[k][size_t(s)], ring[k][size_t(s2)], ring[k + 1][size_t(s2)], ring[k + 1][size_t(s)]};
            tidyFace(f);
            if (f.size() >= 3) o.f.push_back(f);
        }
    if (capBottom && prof.front().first > 1e-6f) {
        std::vector<int> f(ring.front().rbegin(), ring.front().rend());
        o.f.push_back(f);
    }
    if (capTop && prof.back().first > 1e-6f) o.f.push_back(ring.back());
    o.fixSel();
    return o;
}
}  // namespace

EditObject makePrimitive(int prim, Vector3 at, float s) {
    EditObject o;
    switch (prim) {
        case PRIM_SPHERE: {
            std::vector<std::pair<float, float>> p;
            for (int i = 0; i <= 8; ++i) {
                float a = -PI / 2 + PI * float(i) / 8;
                p.push_back({std::fabs(std::cos(a)) < 1e-5f ? 0 : std::cos(a) * 0.5f, std::sin(a) * 0.5f});
            }
            o = lathe(p, 16, false, false);
            break;
        }
        case PRIM_CYLINDER: o = lathe({{0.5f, -0.5f}, {0.5f, 0.5f}}, 16, true, true); break;
        case PRIM_CONE: o = lathe({{0.5f, -0.5f}, {0, 0.5f}}, 16, true, false); break;
        case PRIM_CAPSULE: {
            std::vector<std::pair<float, float>> p;
            for (int i = 0; i <= 4; ++i) { float a = -PI / 2 + PI / 2 * float(i) / 4; p.push_back({std::fabs(std::cos(a)) < 1e-5f ? 0 : std::cos(a) * 0.3f, -0.2f + std::sin(a) * 0.3f}); }
            for (int i = 0; i <= 4; ++i) { float a = PI / 2 * float(i) / 4; p.push_back({std::fabs(std::cos(a)) < 1e-5f ? 0 : std::cos(a) * 0.3f, 0.2f + std::sin(a) * 0.3f}); }
            o = lathe(p, 12, false, false);
            break;
        }
        case PRIM_TORUS: {
            const int R = 16, S = 8;
            for (int i = 0; i < R; ++i)
                for (int j = 0; j < S; ++j) {
                    float a = float(i) / R * 2 * PI, b = float(j) / S * 2 * PI;
                    float r = 0.38f + 0.12f * std::cos(b);
                    addVert(o, {std::cos(a) * r, 0.12f * std::sin(b), -std::sin(a) * r});
                }
            for (int i = 0; i < R; ++i)
                for (int j = 0; j < S; ++j) {
                    int i2 = (i + 1) % R, j2 = (j + 1) % S;
                    o.f.push_back({i * S + j, i2 * S + j, i2 * S + j2, i * S + j2});
                }
            break;
        }
        case PRIM_PLANE:
            for (Vector3 p : {Vector3{-0.5f, 0, 0.5f}, {0.5f, 0, 0.5f}, {0.5f, 0, -0.5f}, {-0.5f, 0, -0.5f}}) addVert(o, p);
            o.f.push_back({0, 1, 2, 3});
            break;
        case PRIM_WEDGE:
            for (Vector3 p : {Vector3{-0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, -0.5f},
                              {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f}})
                addVert(o, p);
            o.f = {{0, 3, 2, 1}, {0, 1, 5, 4}, {3, 0, 4}, {1, 2, 5}, {2, 3, 4, 5}};
            break;
        default:  // the cube
            for (int i = 0; i < 8; ++i) addVert(o, {(i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f});
            o.f = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
            break;
    }
    for (auto& p : o.v) p = Vector3Add(Vector3Scale(p, s), at);
    o.fixSel();
    recalcNormals(o);
    o.name = kPrimitiveNames[std::clamp(prim, 0, PRIM_COUNT - 1)];
    for (auto& c : o.name) c = char(std::tolower((unsigned char)c));
    return o;
}

EditModel templateModel(int kind) {
    EditModel m;
    m.kind = kind;
    auto box = [&](const char* name, Vector3 lo, Vector3 hi, unsigned char r, unsigned char g, unsigned char b) {
        EditObject o = makePrimitive(PRIM_CUBE, {0, 0, 0}, 1);
        for (auto& p : o.v) p = {p.x < 0 ? lo.x : hi.x, p.y < 0 ? lo.y : hi.y, p.z < 0 ? lo.z : hi.z};
        o.name = name;
        o.col[0] = r, o.col[1] = g, o.col[2] = b;
        m.objs.push_back(o);
    };
    if (kind == EDIT_GUN) {  // the muzzle toward +Z, the grip at the bottom
        box("body", {-0.05f, -0.05f, -0.25f}, {0.05f, 0.07f, 0.2f}, 90, 92, 100);
        EditObject barrel = makePrimitive(PRIM_CYLINDER, {0, 0, 0}, 1);
        for (auto& p : barrel.v) p = {p.x * 0.05f, p.z * 0.05f + 0.02f, p.y * 0.3f + 0.34f};  // along Z
        recalcNormals(barrel);
        barrel.name = "barrel";
        barrel.col[0] = 60, barrel.col[1] = 62, barrel.col[2] = 68;
        m.objs.push_back(barrel);
        box("grip", {-0.04f, -0.2f, -0.17f}, {0.04f, -0.05f, -0.08f}, 50, 40, 36);
        box("mag", {-0.035f, -0.22f, 0.0f}, {0.035f, -0.05f, 0.08f}, 200, 160, 60);
        return m;
    }
    // a blocky astronaut, its pieces named (left is +X, the front +Z)
    const unsigned char W = 235, G = 200;
    box("head", {-0.13f, 0.86f, -0.12f}, {0.13f, 1.13f, 0.14f}, W, W, W);
    box("body", {-0.17f, 0.48f, -0.11f}, {0.17f, 0.84f, 0.11f}, W, W, W);
    for (int s = -1; s <= 1; s += 2) {
        bool left = s > 0;
        float x = 0.21f * float(s);
        box(left ? "arm_l" : "arm_r", {x - 0.045f, 0.55f, -0.045f}, {x + 0.045f, 0.79f, 0.045f}, W, W, W);
        box(left ? "forearm_l" : "forearm_r", {x - 0.04f, 0.34f, -0.04f}, {x + 0.04f, 0.55f, 0.04f}, G, G, G);
        float lx = 0.095f * float(s);
        box(left ? "leg_l" : "leg_r", {lx - 0.06f, 0.26f, -0.06f}, {lx + 0.06f, 0.48f, 0.06f}, W, W, W);
        box(left ? "shin_l" : "shin_r", {lx - 0.055f, 0.08f, -0.055f}, {lx + 0.055f, 0.26f, 0.055f}, G, G, G);
        box(left ? "foot_l" : "foot_r", {lx - 0.06f, 0.0f, -0.07f}, {lx + 0.06f, 0.08f, 0.13f}, 90, 90, 96);
    }
    // a visor
    box("head", {-0.1f, 0.93f, 0.14f}, {0.1f, 1.06f, 0.16f}, 240, 170, 60);
    return m;
}

namespace {
// A shape sized `size` around `at`; along: 1 lies it along Z (barrels), 2 along X.
EditObject kitShape(int prim, Vector3 at, Vector3 size, const char* name, unsigned char r, unsigned char g, unsigned char b, int along = 0) {
    EditObject o = makePrimitive(prim, {0, 0, 0}, 1);
    for (auto& p : o.v) {
        if (along == 1) p = {p.x, p.z, p.y};
        else if (along == 2) p = {p.y, p.x, p.z};
        p = Vector3Add(Vector3Multiply(p, size), at);
    }
    recalcNormals(o);
    o.name = name;
    o.col[0] = r, o.col[1] = g, o.col[2] = b;
    o.smooth = prim == PRIM_SPHERE || prim == PRIM_CYLINDER || prim == PRIM_CAPSULE || prim == PRIM_TORUS || prim == PRIM_CONE;
    return o;
}
}  // namespace

std::vector<KitPart> kitParts(int kind) {
    std::vector<KitPart> k;
    auto add = [&](const char* label, std::vector<EditObject> objs) { k.push_back({label, std::move(objs)}); };
    const unsigned char D = 60, M = 95;
    if (kind == EDIT_GUN) {  // the muzzle toward +Z, about the size of the template gun
        add("Long barrel", {kitShape(PRIM_CYLINDER, {0, 0.02f, 0.45f}, {0.04f, 0.04f, 0.5f}, "body", D, D, D + 6, 1)});
        add("Double barrel", {kitShape(PRIM_CYLINDER, {-0.025f, 0.02f, 0.38f}, {0.04f, 0.04f, 0.36f}, "body", D, D, D + 6, 1),
                              kitShape(PRIM_CYLINDER, {0.025f, 0.02f, 0.38f}, {0.04f, 0.04f, 0.36f}, "body", D, D, D + 6, 1)});
        add("Coil barrel", {kitShape(PRIM_CYLINDER, {0, 0.02f, 0.38f}, {0.03f, 0.03f, 0.36f}, "body", 70, 70, 80, 1),
                            kitShape(PRIM_TORUS, {0, 0.02f, 0.28f}, {0.09f, 0.09f, 0.09f}, "body", 80, 200, 255, 1),
                            kitShape(PRIM_TORUS, {0, 0.02f, 0.36f}, {0.09f, 0.09f, 0.09f}, "body", 80, 200, 255, 1),
                            kitShape(PRIM_TORUS, {0, 0.02f, 0.44f}, {0.09f, 0.09f, 0.09f}, "body", 80, 200, 255, 1)});
        add("Silencer", {kitShape(PRIM_CYLINDER, {0, 0.02f, 0.62f}, {0.06f, 0.06f, 0.2f}, "body", 40, 40, 44, 1)});
        add("Muzzle brake", {kitShape(PRIM_CUBE, {0, 0.02f, 0.58f}, {0.07f, 0.05f, 0.08f}, "body", 50, 50, 56)});
        add("Scope", {kitShape(PRIM_CYLINDER, {0, 0.12f, 0.0f}, {0.05f, 0.05f, 0.22f}, "body", 30, 30, 34, 1),
                      kitShape(PRIM_CUBE, {0, 0.085f, 0.0f}, {0.02f, 0.03f, 0.06f}, "body", 30, 30, 34)});
        add("Red dot sight", {kitShape(PRIM_CUBE, {0, 0.1f, 0.02f}, {0.04f, 0.05f, 0.06f}, "body", 30, 30, 34),
                              kitShape(PRIM_SPHERE, {0, 0.11f, 0.05f}, {0.015f, 0.015f, 0.01f}, "body", 255, 40, 40)});
        add("Stock", {kitShape(PRIM_WEDGE, {0, -0.03f, -0.38f}, {0.05f, 0.12f, 0.22f}, "body", M, 70, 50)});
        add("Grip", {kitShape(PRIM_CUBE, {0, -0.12f, -0.13f}, {0.05f, 0.15f, 0.07f}, "body", 40, 34, 30)});
        add("Box magazine", {kitShape(PRIM_CUBE, {0, -0.14f, 0.04f}, {0.05f, 0.18f, 0.07f}, "mag", 200, 160, 60)});
        add("Drum magazine", {kitShape(PRIM_CYLINDER, {0, -0.12f, 0.04f}, {0.15f, 0.06f, 0.15f}, "mag", 60, 60, 66, 2)});
        add("Power cell", {kitShape(PRIM_CAPSULE, {0, -0.12f, 0.04f}, {0.08f, 0.2f, 0.08f}, "mag", 80, 220, 255)});
        add("Blade", {kitShape(PRIM_WEDGE, {0, -0.04f, 0.55f}, {0.01f, 0.05f, 0.3f}, "body", 200, 205, 215)});
        add("Fins", {kitShape(PRIM_WEDGE, {0.05f, 0.03f, 0.0f}, {0.01f, 0.08f, 0.15f}, "body", 200, 60, 50),
                     kitShape(PRIM_WEDGE, {-0.05f, 0.03f, 0.0f}, {0.01f, 0.08f, 0.15f}, "body", 200, 60, 50)});
        add("Spikes", {kitShape(PRIM_CONE, {0, 0.1f, 0.12f}, {0.03f, 0.08f, 0.03f}, "body", 210, 210, 220),
                       kitShape(PRIM_CONE, {0, 0.1f, -0.05f}, {0.03f, 0.08f, 0.03f}, "body", 210, 210, 220)});
        add("Glow ring", {kitShape(PRIM_TORUS, {0, 0.02f, 0.5f}, {0.12f, 0.12f, 0.12f}, "body", 255, 120, 220, 1)});
        add("Antenna", {kitShape(PRIM_CYLINDER, {0.03f, 0.15f, -0.15f}, {0.008f, 0.2f, 0.008f}, "body", 70, 70, 76),
                        kitShape(PRIM_SPHERE, {0.03f, 0.26f, -0.15f}, {0.025f, 0.025f, 0.025f}, "body", 255, 80, 60)});
        return k;
    }
    // bodies: pieces named for where they move
    const unsigned char W = 235;
    add("Horns", {kitShape(PRIM_CONE, {0.09f, 1.2f, 0}, {0.05f, 0.15f, 0.05f}, "head", W, W, 220),
                  kitShape(PRIM_CONE, {-0.09f, 1.2f, 0}, {0.05f, 0.15f, 0.05f}, "head", W, W, 220)});
    add("Antennae", {kitShape(PRIM_CYLINDER, {0.06f, 1.22f, 0}, {0.012f, 0.18f, 0.012f}, "head", 70, 72, 78),
                     kitShape(PRIM_SPHERE, {0.06f, 1.32f, 0}, {0.045f, 0.045f, 0.045f}, "head", 120, 220, 120),
                     kitShape(PRIM_CYLINDER, {-0.06f, 1.22f, 0}, {0.012f, 0.18f, 0.012f}, "head", 70, 72, 78),
                     kitShape(PRIM_SPHERE, {-0.06f, 1.32f, 0}, {0.045f, 0.045f, 0.045f}, "head", 120, 220, 120)});
    add("Cat ears", {kitShape(PRIM_CONE, {0.09f, 1.17f, 0}, {0.08f, 0.1f, 0.03f}, "head", 240, 150, 190),
                     kitShape(PRIM_CONE, {-0.09f, 1.17f, 0}, {0.08f, 0.1f, 0.03f}, "head", 240, 150, 190)});
    add("Round helmet", {kitShape(PRIM_SPHERE, {0, 1.0f, 0}, {0.3f, 0.3f, 0.3f}, "head", W, W, W)});
    add("Visor", {kitShape(PRIM_SPHERE, {0, 1.0f, 0.1f}, {0.22f, 0.14f, 0.1f}, "head", 240, 170, 60)});
    add("Halo", {kitShape(PRIM_TORUS, {0, 1.25f, 0}, {0.3f, 0.3f, 0.3f}, "head", 255, 220, 90)});
    add("Backpack", {kitShape(PRIM_CUBE, {0, 0.68f, -0.16f}, {0.28f, 0.32f, 0.12f}, "body", 200, 200, 205)});
    add("Jetpack", {kitShape(PRIM_CYLINDER, {0.07f, 0.66f, -0.17f}, {0.1f, 0.3f, 0.1f}, "body", 180, 180, 190),
                    kitShape(PRIM_CYLINDER, {-0.07f, 0.66f, -0.17f}, {0.1f, 0.3f, 0.1f}, "body", 180, 180, 190),
                    kitShape(PRIM_CONE, {0.07f, 0.47f, -0.17f}, {0.08f, -0.08f, 0.08f}, "body", 240, 120, 40),
                    kitShape(PRIM_CONE, {-0.07f, 0.47f, -0.17f}, {0.08f, -0.08f, 0.08f}, "body", 240, 120, 40)});
    add("Wings", {kitShape(PRIM_WEDGE, {0.3f, 0.75f, -0.15f}, {0.4f, 0.3f, 0.03f}, "body", 230, 230, 240, 2),
                  kitShape(PRIM_WEDGE, {-0.3f, 0.75f, -0.15f}, {0.4f, 0.3f, 0.03f}, "body", 230, 230, 240, 2)});
    add("Tail", {kitShape(PRIM_CAPSULE, {0, 0.45f, -0.2f}, {0.06f, 0.35f, 0.06f}, "body", 200, 76, 50)});
    add("Shoulder pads", {kitShape(PRIM_SPHERE, {0.21f, 0.8f, 0}, {0.13f, 0.08f, 0.13f}, "arm_l", 240, 140, 40),
                          kitShape(PRIM_SPHERE, {-0.21f, 0.8f, 0}, {0.13f, 0.08f, 0.13f}, "arm_r", 240, 140, 40)});
    add("Gloves", {kitShape(PRIM_SPHERE, {0.21f, 0.33f, 0}, {0.1f, 0.1f, 0.1f}, "forearm_l", 70, 70, 76),
                   kitShape(PRIM_SPHERE, {-0.21f, 0.33f, 0}, {0.1f, 0.1f, 0.1f}, "forearm_r", 70, 70, 76)});
    add("Boots", {kitShape(PRIM_CUBE, {0.095f, 0.05f, 0.03f}, {0.14f, 0.1f, 0.24f}, "foot_l", 90, 60, 40),
                  kitShape(PRIM_CUBE, {-0.095f, 0.05f, 0.03f}, {0.14f, 0.1f, 0.24f}, "foot_r", 90, 60, 40)});
    add("Belt", {kitShape(PRIM_CYLINDER, {0, 0.5f, 0}, {0.37f, 0.05f, 0.25f}, "body", 70, 50, 36)});
    add("Cape", {kitShape(PRIM_CUBE, {0, 0.55f, -0.14f}, {0.32f, 0.55f, 0.02f}, "body", 160, 30, 40)});
    add("Crown", {kitShape(PRIM_CYLINDER, {0, 1.18f, 0}, {0.2f, 0.08f, 0.2f}, "head", 236, 190, 80)});
    return k;
}

// ---------------------------------------------------------------------------
// Edits
// ---------------------------------------------------------------------------
std::vector<std::pair<int, int>> edgesOf(const EditObject& o) {
    std::set<Edge> s;
    for (auto& f : o.f)
        for (size_t k = 0; k < f.size(); ++k) s.insert(ekey(f[k], f[(k + 1) % f.size()]));
    return {s.begin(), s.end()};
}

void removeUnused(EditObject& o) {
    for (auto& f : o.f) tidyFace(f);
    o.f.erase(std::remove_if(o.f.begin(), o.f.end(), [](const std::vector<int>& f) { return f.size() < 3; }), o.f.end());
    o.fixSel();
    std::vector<int> used(o.v.size(), 0);
    for (auto& f : o.f)
        for (int i : f) used[size_t(i)] = 1;
    std::vector<int> remap(o.v.size(), -1);
    std::vector<Vector3> nv;
    std::vector<char> ns;
    for (size_t i = 0; i < o.v.size(); ++i)
        if (used[i]) remap[i] = int(nv.size()), nv.push_back(o.v[i]), ns.push_back(o.sel[i]);
    for (auto& f : o.f)
        for (int& i : f) i = remap[size_t(i)];
    o.v.swap(nv);
    o.sel.swap(ns);
}

bool extrudeFaces(EditObject& o) {
    o.fixSel();
    std::vector<size_t> S;
    for (size_t i = 0; i < o.f.size(); ++i)
        if (o.faceSelected(i)) S.push_back(i);
    if (S.empty()) return false;
    std::map<Edge, int> uses;
    for (size_t i : S)
        for (size_t k = 0; k < o.f[i].size(); ++k) uses[ekey(o.f[i][k], o.f[i][(k + 1) % o.f[i].size()])]++;
    std::map<int, int> dup;
    auto D = [&](int a) {
        auto it = dup.find(a);
        if (it != dup.end()) return it->second;
        return dup[a] = addVert(o, o.v[size_t(a)], 1);
    };
    std::vector<std::vector<int>> side;
    for (size_t i : S) {
        auto& f = o.f[i];
        for (size_t k = 0; k < f.size(); ++k) {
            int a = f[k], b = f[(k + 1) % f.size()];
            if (uses[ekey(a, b)] == 1) side.push_back({a, b, D(b), D(a)});
        }
    }
    for (size_t i : S)
        for (int& k : o.f[i]) k = D(k);
    for (auto& f : side) o.f.push_back(f);
    for (auto [a, n] : dup) o.sel[size_t(a)] = 0, (void)n;
    removeUnused(o);
    return true;
}

bool extrudeEdges(EditObject& o) {
    o.fixSel();
    auto ef = edgeFaces(o);
    std::vector<std::pair<int, int>> run;  // directed, as in their face
    for (auto& [e, fs] : ef) {
        if (fs.size() != 1 || !o.sel[size_t(e.first)] || !o.sel[size_t(e.second)]) continue;
        const auto& f = o.f[size_t(fs[0])];
        run.push_back(faceHasDirected(f, e.first, e.second) ? e : Edge{e.second, e.first});
    }
    if (run.empty()) return false;
    std::map<int, int> dup;
    auto D = [&](int a) {
        auto it = dup.find(a);
        if (it != dup.end()) return it->second;
        return dup[a] = addVert(o, o.v[size_t(a)], 1);
    };
    for (auto [a, b] : run) o.f.push_back({b, a, D(a), D(b)});
    for (auto [a, n] : dup) o.sel[size_t(a)] = 0, (void)n;
    return true;
}

bool insetFaces(EditObject& o, float amount, bool individual) {
    o.fixSel();
    std::vector<size_t> S;
    for (size_t i = 0; i < o.f.size(); ++i)
        if (o.faceSelected(i)) S.push_back(i);
    if (S.empty()) return false;
    std::fill(o.sel.begin(), o.sel.end(), 0);
    if (individual) {
        for (size_t i : S) {
            std::vector<int> f = o.f[i];
            Vector3 c = o.faceCenter(i);
            std::vector<int> in;
            for (int k : f) {
                Vector3 p = o.v[size_t(k)];
                float d = Vector3Distance(p, c);
                in.push_back(addVert(o, lerp3(p, c, d > 1e-6f ? std::min(0.95f, amount / d) : 0), 1));
            }
            size_t n = f.size();
            for (size_t k = 0; k < n; ++k) o.f.push_back({f[k], f[(k + 1) % n], in[(k + 1) % n], in[k]});
            o.f[i] = in;
        }
        return true;
    }
    // as one region: the edge of the region moves in
    std::map<Edge, int> uses;
    for (size_t i : S)
        for (size_t k = 0; k < o.f[i].size(); ++k) uses[ekey(o.f[i][k], o.f[i][(k + 1) % o.f[i].size()])]++;
    std::map<int, Vector3> inward;  // summed per boundary vertex
    std::vector<std::pair<int, int>> bound;
    for (size_t i : S) {
        Vector3 n = o.faceNormal(i);
        auto& f = o.f[i];
        for (size_t k = 0; k < f.size(); ++k) {
            int a = f[k], b = f[(k + 1) % f.size()];
            if (uses[ekey(a, b)] != 1) continue;
            bound.push_back({a, b});
            Vector3 in = Vector3Normalize(Vector3CrossProduct(n, Vector3Subtract(o.v[size_t(b)], o.v[size_t(a)])));
            inward[a] = Vector3Add(inward[a], in);
            inward[b] = Vector3Add(inward[b], in);
        }
    }
    std::map<int, int> dup;
    for (auto& [a, d] : inward) {
        float l = Vector3Length(d);
        Vector3 dir = l > 1e-6f ? Vector3Scale(d, 1 / l) : Vector3{0, 0, 0};
        float k = amount / std::max(0.4f, l * 0.5f);  // corners move further
        dup[a] = addVert(o, Vector3Add(o.v[size_t(a)], Vector3Scale(dir, k)), 1);
    }
    for (size_t i : S)
        for (int& k : o.f[i]) {
            auto it = dup.find(k);
            if (it != dup.end()) k = it->second;
            o.sel[size_t(k)] = 1;
        }
    for (auto [a, b] : bound) o.f.push_back({a, b, dup[b], dup[a]});
    return true;
}

bool bevelVertices(EditObject& o, float amount) {
    o.fixSel();
    std::set<int> verts;
    for (size_t i = 0; i < o.v.size(); ++i)
        if (o.sel[i]) verts.insert(int(i));
    return bevelImpl(o, amount, verts, {});
}

bool bevelEdges(EditObject& o, float amount) {
    o.fixSel();
    std::set<Edge> sel;
    std::set<int> verts;
    for (auto e : edgesOf(o))
        if (o.sel[size_t(e.first)] && o.sel[size_t(e.second)]) sel.insert(e), verts.insert(e.first), verts.insert(e.second);
    if (sel.empty()) return false;
    return bevelImpl(o, amount, verts, sel);
}

bool subdivideFaces(EditObject& o) {
    o.fixSel();
    std::vector<char> target(o.f.size(), 0);
    bool any = false;
    for (size_t i = 0; i < o.f.size(); ++i) any |= (target[i] = o.faceSelected(i)) != 0;
    if (!any) std::fill(target.begin(), target.end(), 1);
    std::map<Edge, int> mid;
    for (size_t i = 0; i < o.f.size(); ++i)
        if (target[i])
            for (size_t k = 0; k < o.f[i].size(); ++k) {
                int a = o.f[i][k], b = o.f[i][(k + 1) % o.f[i].size()];
                if (!mid.count(ekey(a, b))) mid[ekey(a, b)] = addVert(o, lerp3(o.v[size_t(a)], o.v[size_t(b)], 0.5f), 1);
            }
    std::vector<std::vector<int>> out;
    const size_t nf = o.f.size();
    for (size_t i = 0; i < nf; ++i) {
        const auto f = o.f[i];
        size_t n = f.size();
        if (target[i]) {
            int c = addVert(o, o.faceCenter(i), 1);
            for (int k : f) o.sel[size_t(k)] = 1;
            for (size_t k = 0; k < n; ++k) {
                int prev = f[(k + n - 1) % n], cur = f[k], nx = f[(k + 1) % n];
                out.push_back({cur, mid[ekey(cur, nx)], c, mid[ekey(prev, cur)]});
            }
        } else {  // a neighbour: put the new middles into its edges too
            std::vector<int> g;
            for (size_t k = 0; k < n; ++k) {
                g.push_back(f[k]);
                auto it = mid.find(ekey(f[k], f[(k + 1) % n]));
                if (it != mid.end()) g.push_back(it->second);
            }
            out.push_back(g);
        }
    }
    o.f.swap(out);
    return true;
}

void smoothSubdivide(EditObject& o) {
    o.fixSel();
    auto ef = edgeFaces(o);
    const size_t nv = o.v.size();
    std::vector<Vector3> fp(o.f.size());
    for (size_t i = 0; i < o.f.size(); ++i) fp[i] = o.faceCenter(i);
    // new places for the old vertices
    std::vector<Vector3> Q(nv, {0, 0, 0}), R(nv, {0, 0, 0}), B(nv, {0, 0, 0});
    std::vector<int> nfc(nv, 0), nec(nv, 0), nb(nv, 0);
    for (size_t i = 0; i < o.f.size(); ++i)
        for (int k : o.f[i]) Q[size_t(k)] = Vector3Add(Q[size_t(k)], fp[i]), nfc[size_t(k)]++;
    std::map<Edge, Vector3> ep;
    for (auto& [e, fs] : ef) {
        Vector3 a = o.v[size_t(e.first)], b = o.v[size_t(e.second)], m = lerp3(a, b, 0.5f);
        bool mirrorSeam = o.mirror && std::fabs(a.x) < 1e-4f && std::fabs(b.x) < 1e-4f;
        if (fs.size() == 2) ep[e] = Vector3Scale(Vector3Add(Vector3Add(a, b), Vector3Add(fp[size_t(fs[0])], fp[size_t(fs[1])])), 0.25f);
        else if (mirrorSeam && fs.size() == 1) {  // across the mirror: as if the other half were there
            Vector3 f2 = fp[size_t(fs[0])];
            f2.x = -f2.x;
            ep[e] = Vector3Scale(Vector3Add(Vector3Add(a, b), Vector3Add(fp[size_t(fs[0])], f2)), 0.25f);
        } else ep[e] = m;
        for (int v : {e.first, e.second}) {
            R[size_t(v)] = Vector3Add(R[size_t(v)], m), nec[size_t(v)]++;
            if (fs.size() == 1) B[size_t(v)] = Vector3Add(B[size_t(v)], o.v[size_t(e.first + e.second - v)]), nb[size_t(v)]++;
        }
    }
    std::vector<Vector3> np(nv);
    for (size_t i = 0; i < nv; ++i) {
        Vector3 P = o.v[i];
        if (nb[i] == 2) np[i] = Vector3Scale(Vector3Add(Vector3Scale(P, 6), B[i]), 1.0f / 8);
        else if (nb[i] > 0 || nfc[i] == 0) np[i] = P;
        else {
            float n = float(nfc[i]);
            Vector3 q = Vector3Scale(Q[i], 1 / n), r = Vector3Scale(R[i], 1 / float(nec[i]));
            np[i] = Vector3Scale(Vector3Add(Vector3Add(q, Vector3Scale(r, 2)), Vector3Scale(P, n - 3)), 1 / n);
            if (o.mirror && std::fabs(P.x) < 1e-4f) np[i].x = 0;  // stays on the mirror
        }
        if (o.mirror && std::fabs(P.x) < 1e-4f) np[i].x = 0;
    }
    EditObject r = o;
    r.v = np;
    r.f.clear();
    r.sel.assign(nv, 0);
    std::map<Edge, int> ei;
    for (auto& [e, p] : ep) ei[e] = addVert(r, p);
    for (size_t i = 0; i < o.f.size(); ++i) {
        int c = addVert(r, fp[i]);
        const auto& f = o.f[i];
        size_t n = f.size();
        for (size_t k = 0; k < n; ++k) {
            int prev = f[(k + n - 1) % n], cur = f[k], nx = f[(k + 1) % n];
            r.f.push_back({cur, ei[ekey(cur, nx)], c, ei[ekey(prev, cur)]});
        }
    }
    o = r;
}

bool loopCut(EditObject& o, int a, int b, float at) {
    o.fixSel();
    auto ef = edgeFaces(o);
    Edge e0 = ekey(a, b);
    if (!ef.count(e0)) return false;
    std::vector<std::pair<int, int>> ring{{a, b}};  // oriented: the cut is at `at` from first to second
    std::set<int> cutFaces;
    bool closed = false;
    auto across = [&](const std::vector<int>& F, int x, int y) {  // x's other neighbour in F
        size_t n = F.size();
        for (size_t k = 0; k < n; ++k)
            if (F[k] == x) return F[(k + 1) % n] == y ? F[(k + n - 1) % n] : F[(k + 1) % n];
        return -1;
    };
    for (int dirn = 0; dirn < 2 && !closed; ++dirn) {
        const auto& fs = ef[e0];
        if (size_t(dirn) >= fs.size()) break;
        int face = fs[size_t(dirn)];
        std::pair<int, int> cur{a, b};
        for (int guard = 0; guard < 4096; ++guard) {
            const auto& F = o.f[size_t(face)];
            if (F.size() != 4 || cutFaces.count(face)) break;
            cutFaces.insert(face);
            std::pair<int, int> op{across(F, cur.first, cur.second), across(F, cur.second, cur.first)};
            if (ekey(op.first, op.second) == e0) { closed = true; break; }
            if (dirn == 0) ring.push_back(op);
            else ring.insert(ring.begin(), op);
            const auto& nf = ef[ekey(op.first, op.second)];
            int next = -1;
            for (int g : nf) if (g != face) next = g;
            if (next < 0) break;
            face = next;
            cur = op;
        }
    }
    std::map<Edge, int> mid;
    for (auto [x, y] : ring)
        if (!mid.count(ekey(x, y))) mid[ekey(x, y)] = addVert(o, lerp3(o.v[size_t(x)], o.v[size_t(y)], at), 1);
    std::fill(o.sel.begin(), o.sel.end(), 0);
    for (auto& [e, i] : mid) o.sel[size_t(i)] = 1, (void)e;
    std::vector<std::vector<int>> out;
    for (size_t fi = 0; fi < o.f.size(); ++fi) {
        const auto F = o.f[fi];
        size_t n = F.size();
        if (cutFaces.count(int(fi)) && n == 4) {
            int k0 = -1;  // the edge k0 -> k0+1 and its opposite are cut
            for (int k = 0; k < 4 && k0 < 0; ++k)
                if (mid.count(ekey(F[size_t(k)], F[size_t((k + 1) % 4)])) && mid.count(ekey(F[size_t((k + 2) % 4)], F[size_t((k + 3) % 4)]))) k0 = k;
            if (k0 >= 0) {
                int p = F[size_t(k0)], q = F[size_t((k0 + 1) % 4)], r = F[size_t((k0 + 2) % 4)], s = F[size_t((k0 + 3) % 4)];
                int m1 = mid[ekey(p, q)], m2 = mid[ekey(r, s)];
                out.push_back({p, m1, m2, s});
                out.push_back({m1, q, r, m2});
                continue;
            }
        }
        std::vector<int> g;
        for (size_t k = 0; k < n; ++k) {
            g.push_back(F[k]);
            auto it = mid.find(ekey(F[k], F[(k + 1) % n]));
            if (it != mid.end()) g.push_back(it->second);
        }
        out.push_back(g);
    }
    o.f.swap(out);
    return true;
}

bool knifeCut(EditObject& o, const std::vector<std::pair<std::pair<int, int>, float>>& cuts) {
    o.fixSel();
    if (cuts.size() < 2) return false;
    std::fill(o.sel.begin(), o.sel.end(), 0);
    std::vector<int> pts;
    std::map<Edge, int> made;
    for (auto& [e, t] : cuts) {
        int a = e.first, b = e.second;
        if (a < 0 || size_t(a) >= o.v.size() || size_t(b) >= o.v.size()) return false;
        int idx;
        if (a == b || t <= 0.02f) idx = a;
        else if (t >= 0.98f) idx = b;
        else if (made.count(ekey(a, b))) idx = made[ekey(a, b)];
        else {
            idx = addVert(o, lerp3(o.v[size_t(a)], o.v[size_t(b)], t));
            made[ekey(a, b)] = idx;
            for (auto& f : o.f) {  // into every face along that edge
                size_t n = f.size();
                for (size_t k = 0; k < n; ++k) {
                    int x = f[k], y = f[(k + 1) % n];
                    if (ekey(x, y) == ekey(a, b)) { f.insert(f.begin() + long(k) + 1, idx); break; }
                }
            }
        }
        o.sel[size_t(idx)] = 1;
        pts.push_back(idx);
    }
    bool cutAny = false;
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        int p = pts[i], q = pts[i + 1];
        if (p == q) continue;
        for (size_t fi = 0; fi < o.f.size(); ++fi) {
            auto& F = o.f[fi];
            auto ip = std::find(F.begin(), F.end(), p), iq = std::find(F.begin(), F.end(), q);
            if (ip == F.end() || iq == F.end()) continue;
            size_t a = size_t(ip - F.begin()), b = size_t(iq - F.begin()), n = F.size();
            if ((a + 1) % n == b || (b + 1) % n == a) break;  // already an edge
            if (a > b) std::swap(a, b);
            std::vector<int> f1(F.begin() + long(a), F.begin() + long(b) + 1), f2(F.begin() + long(b), F.end());
            f2.insert(f2.end(), F.begin(), F.begin() + long(a) + 1);
            o.f[fi] = f1;
            o.f.push_back(f2);
            cutAny = true;
            break;
        }
    }
    return cutAny;
}

bool mergeSelected(EditObject& o) {
    o.fixSel();
    int keep = -1, n = 0;
    Vector3 c = o.selCenter();
    for (size_t i = 0; i < o.v.size(); ++i)
        if (o.sel[i]) { if (keep < 0) keep = int(i); ++n; }
    if (n < 2) return false;
    o.v[size_t(keep)] = c;
    for (auto& f : o.f)
        for (int& k : f)
            if (o.sel[size_t(k)]) k = keep;
    for (auto& f : o.f) {  // a face can't use a corner twice
        std::vector<int> g;
        for (int k : f) if (std::find(g.begin(), g.end(), k) == g.end()) g.push_back(k);
        f = g;
    }
    removeUnused(o);
    return true;
}

bool fillSelected(EditObject& o) {
    o.fixSel();
    std::vector<int> s;
    for (size_t i = 0; i < o.v.size(); ++i)
        if (o.sel[i]) s.push_back(int(i));
    if (s.size() < 3) return false;
    // along an open edge, if the selected corners are one
    std::set<std::pair<int, int>> directed;
    for (auto& f : o.f)
        for (size_t k = 0; k < f.size(); ++k) directed.insert({f[k], f[(k + 1) % f.size()]});
    std::map<int, int> next;
    for (auto [a, b] : directed)
        if (o.sel[size_t(a)] && o.sel[size_t(b)] && !directed.count({b, a})) next[b] = a;
    std::vector<int> loop{s[0]};
    if (next.size() == s.size()) {
        int cur = s[0];
        for (size_t g = 0; g + 1 < s.size(); ++g) {
            auto it = next.find(cur);
            if (it == next.end()) break;
            cur = it->second;
            loop.push_back(cur);
        }
        if (loop.size() == s.size() && next.count(loop.back()) && next[loop.back()] == loop[0]) {
            o.f.push_back(loop);
            return true;
        }
    }
    // otherwise round their middle, facing away from the object's middle
    Vector3 c = o.selCenter(), n{0, 0, 0};
    for (size_t i = 0; i < s.size(); ++i)
        n = Vector3Add(n, Vector3CrossProduct(Vector3Subtract(o.v[size_t(s[i])], c), Vector3Subtract(o.v[size_t(s[(i + 1) % s.size()])], c)));
    if (Vector3Length(n) < 1e-9f) n = {0, 1, 0};
    n = Vector3Normalize(n);
    Vector3 u = Vector3Normalize(Vector3CrossProduct(n, std::fabs(n.y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0}));
    Vector3 w = Vector3CrossProduct(n, u);
    std::sort(s.begin(), s.end(), [&](int a, int b) {
        Vector3 da = Vector3Subtract(o.v[size_t(a)], c), db = Vector3Subtract(o.v[size_t(b)], c);
        return std::atan2(Vector3DotProduct(da, w), Vector3DotProduct(da, u)) < std::atan2(Vector3DotProduct(db, w), Vector3DotProduct(db, u));
    });
    Vector3 out = Vector3Subtract(c, o.center());
    if (Vector3DotProduct(n, out) < 0 && Vector3Length(out) > 1e-5f) std::reverse(s.begin(), s.end());
    o.f.push_back(s);
    return true;
}

bool deleteSelected(EditObject& o, bool facesOnly) {
    o.fixSel();
    size_t before = o.f.size(), vs = o.v.size();
    if (facesOnly) {
        std::vector<std::vector<int>> keep;
        for (size_t i = 0; i < o.f.size(); ++i)
            if (!o.faceSelected(i)) keep.push_back(o.f[i]);
        o.f.swap(keep);
    } else {
        o.f.erase(std::remove_if(o.f.begin(), o.f.end(), [&](const std::vector<int>& f) {
            for (int k : f) if (o.sel[size_t(k)]) return true;
            return false;
        }), o.f.end());
    }
    removeUnused(o);
    return o.f.size() != before || o.v.size() != vs;
}

bool duplicateSelected(EditObject& o) {
    o.fixSel();
    std::map<int, int> dup;
    std::vector<std::vector<int>> add;
    for (size_t i = 0; i < o.f.size(); ++i) {
        if (!o.faceSelected(i)) continue;
        std::vector<int> g;
        for (int k : o.f[i]) {
            if (!dup.count(k)) dup[k] = int(o.v.size()) + int(dup.size());
            g.push_back(dup[k]);
        }
        add.push_back(g);
    }
    if (add.empty()) return false;
    std::vector<Vector3> nv(dup.size());
    for (auto [a, n] : dup) nv[size_t(n) - o.v.size()] = o.v[size_t(a)];
    std::fill(o.sel.begin(), o.sel.end(), 0);
    for (auto& p : nv) addVert(o, p, 1);
    for (auto& g : add) o.f.push_back(g);
    return true;
}

bool flipSelected(EditObject& o) {
    o.fixSel();
    bool any = false;
    for (size_t i = 0; i < o.f.size(); ++i) any |= o.faceSelected(i);
    for (size_t i = 0; i < o.f.size(); ++i)
        if (!any || o.faceSelected(i)) std::reverse(o.f[i].begin(), o.f[i].end());
    return true;
}

void recalcNormals(EditObject& o) {
    // make neighbours agree, then turn each connected piece outward
    std::map<std::pair<int, int>, std::vector<int>> dir;  // directed edge -> faces
    auto ef = edgeFaces(o);
    std::vector<int> comp(o.f.size(), -1);
    int nc = 0;
    for (size_t s = 0; s < o.f.size(); ++s) {
        if (comp[s] >= 0) continue;
        std::vector<int> stack{int(s)}, members;
        comp[s] = nc;
        while (!stack.empty()) {
            int fi = stack.back();
            stack.pop_back();
            members.push_back(fi);
            const auto F = o.f[size_t(fi)];
            for (size_t k = 0; k < F.size(); ++k) {
                int a = F[k], b = F[(k + 1) % F.size()];
                for (int g : ef[ekey(a, b)]) {
                    if (comp[size_t(g)] >= 0) continue;
                    if (faceHasDirected(o.f[size_t(g)], a, b)) std::reverse(o.f[size_t(g)].begin(), o.f[size_t(g)].end());
                    comp[size_t(g)] = nc;
                    stack.push_back(g);
                }
            }
        }
        // its volume: negative means inside out
        double vol = 0;
        Vector3 c{0, 0, 0};
        int cn = 0;
        for (int fi : members)
            for (int k : o.f[size_t(fi)]) c = Vector3Add(c, o.v[size_t(k)]), ++cn;
        c = Vector3Scale(c, 1.0f / float(std::max(1, cn)));
        for (int fi : members) {
            const auto& F = o.f[size_t(fi)];
            for (size_t k = 1; k + 1 < F.size(); ++k) {
                Vector3 a = Vector3Subtract(o.v[size_t(F[0])], c), b = Vector3Subtract(o.v[size_t(F[k])], c), d = Vector3Subtract(o.v[size_t(F[k + 1])], c);
                vol += Vector3DotProduct(a, Vector3CrossProduct(b, d));
            }
        }
        if (vol < 0)
            for (int fi : members) std::reverse(o.f[size_t(fi)].begin(), o.f[size_t(fi)].end());
        ++nc;
    }
}

void mirrorSelected(EditObject& o, int axis) {
    o.fixSel();
    bool all = o.selectedCount() == int(o.v.size()) || o.selectedCount() == 0;
    Vector3 c = all ? Vector3{0, 0, 0} : o.selCenter();
    for (size_t i = 0; i < o.v.size(); ++i) {
        if (!all && !o.sel[i]) continue;
        float* p = axis == 0 ? &o.v[i].x : axis == 1 ? &o.v[i].y : &o.v[i].z;
        float m = axis == 0 ? c.x : axis == 1 ? c.y : c.z;
        *p = 2 * m - *p;
    }
    for (size_t i = 0; i < o.f.size(); ++i)  // a mirror turns faces inside out: turn them back
        if (all || o.faceSelected(i)) std::reverse(o.f[i].begin(), o.f[i].end());
}

void applyMirror(EditObject& o) {
    if (!o.mirror) return;
    o.mirror = false;
    o.fixSel();
    size_t n = o.v.size(), nf = o.f.size();
    std::vector<int> twin(n);
    for (size_t i = 0; i < n; ++i) {
        if (std::fabs(o.v[i].x) < 1e-4f) { o.v[i].x = 0; twin[i] = int(i); }
        else twin[i] = addVert(o, {-o.v[i].x, o.v[i].y, o.v[i].z}, o.sel[i]);
    }
    for (size_t i = 0; i < nf; ++i) {
        std::vector<int> g;
        for (auto it = o.f[i].rbegin(); it != o.f[i].rend(); ++it) g.push_back(twin[size_t(*it)]);
        o.f.push_back(g);
    }
}

bool separateSelected(EditObject& o, EditObject& out) {
    o.fixSel();
    out = EditObject();
    out.name = o.name;
    std::memcpy(out.col, o.col, 3);
    out.smooth = o.smooth, out.mirror = o.mirror;
    std::map<int, int> map;
    std::vector<std::vector<int>> keep;
    for (size_t i = 0; i < o.f.size(); ++i) {
        if (!o.faceSelected(i)) { keep.push_back(o.f[i]); continue; }
        std::vector<int> g;
        for (int k : o.f[i]) {
            if (!map.count(k)) map[k] = addVert(out, o.v[size_t(k)], 1);
            g.push_back(map[k]);
        }
        out.f.push_back(g);
    }
    if (out.f.empty()) return false;
    o.f.swap(keep);
    std::fill(o.sel.begin(), o.sel.end(), 0);
    removeUnused(o);
    return true;
}

void joinObjects(EditObject& into, const EditObject& from) {
    into.fixSel();
    int base = int(into.v.size());
    for (size_t i = 0; i < from.v.size(); ++i) addVert(into, from.v[i], i < from.sel.size() ? from.sel[i] : 0);
    for (auto f : from.f) {
        for (int& k : f) k += base;
        into.f.push_back(f);
    }
}

void selectLinked(EditObject& o) {
    o.fixSel();
    for (bool grew = true; grew;) {
        grew = false;
        for (auto& f : o.f) {
            bool any = false, all = true;
            for (int k : f) any |= o.sel[size_t(k)] != 0, all &= o.sel[size_t(k)] != 0;
            if (any && !all) {
                for (int k : f) o.sel[size_t(k)] = 1;
                grew = true;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Triangles
// ---------------------------------------------------------------------------
void triangulate(const EditObject& o, TriSoup& out, const std::vector<char>* faceTint, Color tint) {
    std::vector<Vector3> vn;
    if (o.smooth) {
        vn.assign(o.v.size(), {0, 0, 0});
        for (auto& f : o.f) {
            Vector3 n = newell(o.v, f);
            for (int k : f) vn[size_t(k)] = Vector3Add(vn[size_t(k)], n);
        }
        for (size_t i = 0; i < vn.size(); ++i) {
            if (o.mirror && std::fabs(o.v[i].x) < 1e-4f) vn[i].x = 0;  // smooth across the mirror
            float l = Vector3Length(vn[i]);
            vn[i] = l > 1e-12f ? Vector3Scale(vn[i], 1 / l) : Vector3{0, 1, 0};
        }
    }
    for (int side = 0; side < (o.mirror ? 2 : 1); ++side) {
        float sx = side ? -1.0f : 1.0f;
        for (size_t fi = 0; fi < o.f.size(); ++fi) {
            const auto& f = o.f[fi];
            if (f.size() < 3) continue;
            Vector3 fn = o.faceNormal(fi);
            Color c = faceTint && fi < faceTint->size() && (*faceTint)[fi] ? tint : Color{o.col[0], o.col[1], o.col[2], 255};
            // a quad splits along its shorter diagonal; others fan from the first corner
            std::vector<int> g = f;
            if (g.size() == 4 && Vector3Distance(o.v[size_t(g[1])], o.v[size_t(g[3])]) < Vector3Distance(o.v[size_t(g[0])], o.v[size_t(g[2])]))
                g = {f[1], f[2], f[3], f[0]};
            for (size_t k = 1; k + 1 < g.size(); ++k) {
                int tri[3] = {g[0], g[k], g[k + 1]};
                if (side) std::swap(tri[1], tri[2]);
                for (int t : tri) {
                    Vector3 p = o.v[size_t(t)], n = o.smooth ? vn[size_t(t)] : fn;
                    p.x *= sx, n.x *= sx;
                    out.pos.insert(out.pos.end(), {p.x, p.y, p.z});
                    out.nrm.insert(out.nrm.end(), {n.x, n.y, n.z});
                    out.col.insert(out.col.end(), {c.r, c.g, c.b, 255});
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------
namespace {
std::string cleanName(const std::string& s) {
    std::string o;
    for (char c : s)
        if (std::isalnum((unsigned char)c) || c == '_' || c == '.' || c == '-') o += char(std::tolower((unsigned char)c));
    if (o.size() > 24) o.resize(24);
    return o.empty() ? "piece" : o;
}
}  // namespace

std::string modelText(const EditModel& m) {
    std::ostringstream s;
    s << "MSM1 " << m.kind;
    char buf[64];
    for (auto& o : m.objs) {
        s << "|O " << cleanName(o.name) << ' ' << int(o.col[0]) << ' ' << int(o.col[1]) << ' ' << int(o.col[2]) << ' ' << int(o.smooth) << ' ' << int(o.mirror);
        s << "|V";
        for (auto& p : o.v) {
            std::snprintf(buf, sizeof buf, " %.4g %.4g %.4g", double(p.x), double(p.y), double(p.z));
            s << buf;
        }
        s << "|F";
        for (auto& f : o.f) {
            s << ' ' << f.size();
            for (int k : f) s << ' ' << k;
        }
    }
    return s.str();
}

bool parseModelText(const std::string& text, EditModel& m) {
    m = EditModel();
    std::vector<std::string> parts;
    {
        std::string cur;
        for (char c : text) {
            if (c == '|') parts.push_back(cur), cur.clear();
            else cur += c;
        }
        parts.push_back(cur);
    }
    if (parts.empty() || parts[0].compare(0, 5, "MSM1 ") != 0) return false;
    m.kind = std::atoi(parts[0].c_str() + 5) == EDIT_GUN ? EDIT_GUN : EDIT_BODY;
    for (size_t i = 1; i + 2 < parts.size(); i += 3) {
        if (parts[i].compare(0, 2, "O ") || parts[i + 1].compare(0, 1, "V") || parts[i + 2].compare(0, 1, "F")) return false;
        EditObject o;
        std::istringstream h(parts[i].substr(2));
        int r, g, b, sm, mi;
        if (!(h >> o.name >> r >> g >> b >> sm >> mi)) return false;
        o.name = cleanName(o.name);
        o.col[0] = (unsigned char)std::clamp(r, 0, 255), o.col[1] = (unsigned char)std::clamp(g, 0, 255), o.col[2] = (unsigned char)std::clamp(b, 0, 255);
        o.smooth = sm != 0, o.mirror = mi != 0;
        std::istringstream vs(parts[i + 1].substr(1));
        float x, y, z;
        while (vs >> x >> y >> z) {
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || o.v.size() > 200000) return false;
            o.v.push_back({x, y, z});
        }
        std::istringstream fs(parts[i + 2].substr(1));
        size_t n;
        while (fs >> n) {
            if (n < 3 || n > 4096) return false;
            std::vector<int> f(n);
            for (auto& k : f)
                if (!(fs >> k) || k < 0 || size_t(k) >= o.v.size()) return false;
            o.f.push_back(f);
        }
        o.fixSel();
        m.objs.push_back(o);
    }
    return true;
}

std::string writeGlb(const EditModel& m) {
    std::string bin;
    auto putF = [&](float f) { char b[4]; std::memcpy(b, &f, 4); bin.append(b, 4); };
    std::ostringstream meshes, nodes, mats, acc, views, nodeList;
    int nObj = 0;
    char buf[512];
    for (auto& src : m.objs) {
        EditObject o = src;
        applyMirror(o);
        if (o.f.empty()) continue;
        TriSoup t;
        triangulate(o, t);
        size_t nv = t.pos.size() / 3;
        if (nv < 3) continue;
        Vector3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
        for (size_t i = 0; i < nv; ++i) {
            Vector3 p{t.pos[i * 3], t.pos[i * 3 + 1], t.pos[i * 3 + 2]};
            lo = Vector3Min(lo, p), hi = Vector3Max(hi, p);
        }
        size_t posAt = bin.size();
        for (float f : t.pos) putF(f);
        size_t nrmAt = bin.size();
        for (float f : t.nrm) putF(f);
        int k = nObj;
        std::string sep = k ? "," : "";
        std::snprintf(buf, sizeof buf, "%s{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu,\"target\":34962},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu,\"target\":34962}",
                      sep.c_str(), posAt, nv * 12, nrmAt, nv * 12);
        views << buf;
        std::snprintf(buf, sizeof buf,
                      "%s{\"bufferView\":%d,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\",\"min\":[%g,%g,%g],\"max\":[%g,%g,%g]},"
                      "{\"bufferView\":%d,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\"}",
                      sep.c_str(), k * 2, nv, double(lo.x), double(lo.y), double(lo.z), double(hi.x), double(hi.y), double(hi.z), k * 2 + 1, nv);
        acc << buf;
        std::string name = cleanName(o.name);
        std::snprintf(buf, sizeof buf, "%s{\"name\":\"%s\",\"primitives\":[{\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d},\"material\":%d}]}",
                      sep.c_str(), name.c_str(), k * 2, k * 2 + 1, k);
        meshes << buf;
        auto lin = [](unsigned char c) { return std::pow(c / 255.0, 2.2); };
        std::snprintf(buf, sizeof buf, "%s{\"name\":\"%s\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[%.4f,%.4f,%.4f,1],\"metallicFactor\":0,\"roughnessFactor\":0.7}}",
                      sep.c_str(), name.c_str(), lin(o.col[0]), lin(o.col[1]), lin(o.col[2]));
        mats << buf;
        std::snprintf(buf, sizeof buf, "%s{\"name\":\"%s\",\"mesh\":%d}", sep.c_str(), name.c_str(), k);
        nodes << buf;
        nodeList << sep << k;
        ++nObj;
    }
    std::string json = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Martian Seas model editor\"},\"scene\":0,\"scenes\":[{\"nodes\":[" + nodeList.str() +
                       "]}],\"nodes\":[" + nodes.str() + "],\"meshes\":[" + meshes.str() + "],\"materials\":[" + mats.str() + "],\"accessors\":[" + acc.str() +
                       "],\"bufferViews\":[" + views.str() + "],\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) +
                       "}],\"extras\":{\"martianSeasModel\":\"" + modelText(m) + "\"}}";
    while (json.size() % 4) json += ' ';
    while (bin.size() % 4) bin += '\0';
    std::string out;
    auto put32 = [&](uint32_t v) { char b[4]; std::memcpy(b, &v, 4); out.append(b, 4); };
    put32(0x46546C67u);
    put32(2);
    put32(uint32_t(12 + 8 + json.size() + 8 + bin.size()));
    put32(uint32_t(json.size()));
    put32(0x4E4F534Au);
    out += json;
    put32(uint32_t(bin.size()));
    put32(0x004E4942u);
    out += bin;
    return out;
}

bool loadEditModel(const std::string& hash, int kind, EditModel& out, std::string& err) {
    std::string ext, bytes;
    if (!readModel(hash, ext, bytes) || ext == "clip") { err = "that model is not on this computer"; return false; }
    if (ext == "glb" && bytes.size() >= 20) {  // ours: it carries the model as it was edited
        uint32_t jl;
        std::memcpy(&jl, bytes.data() + 12, 4);
        Json j;
        if (20 + size_t(jl) <= bytes.size() && Json::parse(bytes.substr(20, jl), j)) {
            const Json& x = j["extras"]["martianSeasModel"];
            if (x.type == Json::String && parseModelText(x.str, out)) { out.kind = kind; return true; }
        }
    }
    // anyone's: its triangles, joined where they touch
    ModelGeo g;
    if (!parseModel(bytes, ext, 0, 1, g, err)) return false;
    static const char* kBoneNames[BONE_COUNT] = {"body", "head", "arm_l", "arm_r", "forearm_l", "forearm_r", "leg_l", "leg_r",
                                                 "shin_l", "shin_r", "foot_l", "foot_r", "mag"};
    out = EditModel();
    out.kind = kind;
    for (int b = 0; b < BONE_COUNT; ++b) {
        std::map<uint32_t, size_t> byColour;  // one object per colour
        for (size_t t = 0; t + 8 < g.pos[b].size(); t += 9) {
            const unsigned char* c = &g.col[b][t / 3 * 4];
            uint32_t key = uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
            if (!byColour.count(key)) {
                if (byColour.size() >= 8) key = byColour.begin()->first;
                else {
                    byColour[key] = out.objs.size();
                    EditObject o;
                    o.name = kBoneNames[b];
                    o.col[0] = c[0], o.col[1] = c[1], o.col[2] = c[2];
                    out.objs.push_back(o);
                }
            }
            EditObject& o = out.objs[byColour[key]];
            std::vector<int> f;
            for (int k = 0; k < 3; ++k) {
                const float* p = &g.pos[b][t + size_t(k) * 3];
                f.push_back(addVert(o, {-p[2], p[1], p[0]}));  // the game's space -> the editor's (front +Z)
            }
            o.f.push_back(f);
        }
    }
    for (auto& o : out.objs) {  // weld
        std::map<std::tuple<long, long, long>, int> at;
        std::vector<int> remap(o.v.size());
        for (size_t i = 0; i < o.v.size(); ++i) {
            auto key = std::make_tuple(std::lround(o.v[i].x * 1e4), std::lround(o.v[i].y * 1e4), std::lround(o.v[i].z * 1e4));
            auto it = at.find(key);
            remap[i] = it == at.end() ? (at[key] = int(i)) : it->second;
        }
        for (auto& f : o.f)
            for (int& k : f) k = remap[size_t(k)];
        removeUnused(o);
        o.smooth = o.f.size() > 200;
    }
    out.objs.erase(std::remove_if(out.objs.begin(), out.objs.end(), [](const EditObject& o) { return o.f.empty(); }), out.objs.end());
    if (out.objs.empty()) { err = "the file has no faces in it"; return false; }
    return true;
}

std::vector<MadeModel> madeModels() {
    std::vector<MadeModel> out;
    std::ifstream f(modelsDir() + "/made.txt");
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream s(line);
        MadeModel m;
        if (!(s >> m.hash >> m.kind) || !isModelHash(m.hash) || modelPath(m.hash).empty()) continue;
        std::getline(s, m.name);
        while (!m.name.empty() && m.name.front() == ' ') m.name.erase(0, 1);
        out.push_back(m);
    }
    return out;
}

namespace {
void writeMade(const std::vector<MadeModel>& l) {
    std::ofstream f(modelsDir() + "/made.txt", std::ios::trunc);
    for (auto& m : l) {
        std::string n = m.name;
        for (char& c : n) if (c == '\n' || c == '\r') c = ' ';
        f << m.hash << ' ' << m.kind << ' ' << n << '\n';
    }
}
}  // namespace

void rememberMadeModel(const MadeModel& m, const std::string& replaces) {
    auto l = madeModels();
    l.erase(std::remove_if(l.begin(), l.end(), [&](const MadeModel& x) { return x.hash == m.hash || (!replaces.empty() && x.hash == replaces); }), l.end());
    l.insert(l.begin(), m);
    if (l.size() > 64) l.resize(64);
    writeMade(l);
}

void forgetMadeModel(const std::string& hash) {
    auto l = madeModels();
    l.erase(std::remove_if(l.begin(), l.end(), [&](const MadeModel& x) { return x.hash == hash; }), l.end());
    writeMade(l);
}

std::string saveEditModel(const EditModel& m, std::string& err) {
    if (m.triangles() == 0) { err = "there is nothing to save: add a shape"; return ""; }
    if (m.triangles() > 60000) { err = "too detailed: keep it under 60000 triangles"; return ""; }
    std::string bytes = writeGlb(m);
    if (bytes.size() > kMaxModelBytes) { err = "too big: keep it under 512 KB (fewer faces)"; return ""; }
    std::string hash = sha256Hex(bytes).substr(0, 32);
    if (!storeModel(hash, "glb", bytes)) { err = "could not save it in the models folder"; return ""; }
    return hash;
}
