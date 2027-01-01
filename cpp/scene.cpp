// The 3D scenes: the surface of Mars and Explore Space.
#include "i18n.hpp"
#include "scene.hpp"
#include "gunlook.hpp"
#include "shop.hpp"

#include <algorithm>
#include <map>
#include <cstdio>
#include <cmath>

#include "models.hpp"
#include "rlgl.h"
#include "rng.hpp"


const char* camName(int m) {
    static const char* n[] = {"First person", "Over the shoulder", "Chase", "Orbit", "Top down"};
    return tr(n[std::clamp(m, 0, CAM_COUNT - 1)]);
}
const char* spaceCamName(int m) {
    static const char* n[] = {"Cockpit", "Chase", "Orbit"};
    return tr(n[std::clamp(m, 0, SCAM_COUNT - 1)]);
}

namespace {

// ---------------------------------------------------------------------------
// Noise
// ---------------------------------------------------------------------------
float vnoise3(float x, float y, float z) {
    int ix = int(std::floor(x)), iy = int(std::floor(y)), iz = int(std::floor(z));
    float fx = x - ix, fy = y - iy, fz = z - iz;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz);
    auto l = [](float a, float b, float t) { return a + (b - a) * t; };
    float c[2][2][2];
    for (int a = 0; a < 2; ++a)
        for (int b = 0; b < 2; ++b)
            for (int d = 0; d < 2; ++d) c[a][b][d] = hash3(ix + a, iy + b, iz + d);
    return l(l(l(c[0][0][0], c[1][0][0], fx), l(c[0][1][0], c[1][1][0], fx), fy),
             l(l(c[0][0][1], c[1][0][1], fx), l(c[0][1][1], c[1][1][1], fx), fy), fz);
}
float fbm3(Vector3 p, int oct) {
    float v = 0, a = 0.5f;
    for (int i = 0; i < oct; ++i) { v += a * vnoise3(p.x, p.y, p.z); p = Vector3Scale(p, 2.03f); a *= 0.5f; }
    return v / (1 - std::pow(0.5f, float(oct)));
}
float fbm2(float x, float y, int oct) {
    float v = 0, a = 0.5f;
    for (int i = 0; i < oct; ++i) { v += a * vnoise(x, y); x *= 2.03f; y *= 2.03f; a *= 0.5f; }
    return v;
}
float smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
Vector3 lerp3(Vector3 a, Vector3 b, float t) { return Vector3Lerp(a, b, t); }
Color lerpC(Color a, Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {(unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t), (unsigned char)(a.b + (b.b - a.b) * t),
            (unsigned char)(a.a + (b.a - a.a) * t)};
}

// A boulder: a lumpy core cut by a few flat fracture planes (so it has faces and
// edges, as broken rock does), weathered, with a flatter underside where it sits.
float rockBump(Vector3 n, unsigned seed) {
    Vector3 q = Vector3Add(Vector3Scale(n, 1.7f), {seed * 7.1f, seed * 3.3f, 0});
    float b = 0.84f + 0.32f * fbm3(q, 3);
    for (int i = 0; i < 7; ++i) {  // fracture planes at random angles and depths
        Vector3 pn = Vector3Normalize({hash3(int(seed), i, 1) - 0.5f, (hash3(int(seed), i, 2) - 0.5f) * 0.8f, hash3(int(seed), i, 3) - 0.5f});
        float d = 0.72f + 0.2f * hash3(int(seed), i, 4), c = Vector3DotProduct(n, pn);
        if (c > 0.05f) b = std::min(b, d / c);
    }
    if (n.y < -0.35f) b = std::min(b, 0.62f / -n.y);  // the flat bed it rests on
    // weathering: chips, pits and fine grit
    b += 0.045f * (fbm3(Vector3Scale(q, 4.1f), 3) - 0.5f);
    b -= 0.035f * std::fabs(fbm3(Vector3Scale(q, 2.3f), 2) - 0.5f);
    b += 0.012f * (fbm3(Vector3Scale(q, 11.0f), 2) - 0.5f);
    return b;
}
float moonBump(Vector3 n, unsigned seed) {
    float b = 0.72f + 0.42f * fbm3(Vector3Add(Vector3Scale(n, 1.3f), {seed * 5.7f, 1.3f, seed * 2.1f}), 6);
    // small craters pock the surface
    for (int i = 0; i < 14; ++i) {
        Vector3 c = Vector3Normalize({hash3(int(seed), i, 11) - 0.5f, hash3(int(seed), i, 12) - 0.5f, hash3(int(seed), i, 13) - 0.5f});
        float d = Vector3Distance(n, c), r = 0.06f + 0.08f * hash3(int(seed), i, 14);
        if (d < r) b -= 0.035f * (1 - (d / r) * (d / r));
        else if (d < r * 1.3f) b += 0.012f;
    }
    // a couple of big craters
    for (int i = 0; i < 4; ++i) {
        Vector3 c = Vector3Normalize({hash3(int(seed), i, 1) - 0.5f, hash3(int(seed), i, 2) - 0.5f, hash3(int(seed), i, 3) - 0.5f});
        float d = Vector3Distance(n, c), r = 0.25f + 0.2f * hash3(int(seed), i, 4);
        if (d < r) b -= 0.1f * (1 - (d / r) * (d / r));
        else if (d < r * 1.25f) b += 0.03f;
    }
    return b;
}

// Sphere texture u,v -> the direction it maps to (matches buildSphere).
Vector3 sphereDir(float u, float v) {
    float theta = v * PI, phi = (1 - u) * 2 * PI;
    return {std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi)};
}

Texture2D moonTexture() {
    const int W = 512, H = 256;
    Image img = GenImageColor(W, H, BLACK);
    Color* px = (Color*)img.data;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            Vector3 n = sphereDir((x + 0.5f) / W, (y + 0.5f) / H);
            float k = 0.45f + 0.45f * fbm3(Vector3Scale(n, 6), 5);
            float c = fbm3(Vector3Add(Vector3Scale(n, 14), {9, 9, 9}), 2);
            if (c > 0.68f) k *= 0.75f;
            px[y * W + x] = rgba(int(150 * k), int(132 * k), int(118 * k));
        }
    return finishTexture(img, true);
}

// ---------------------------------------------------------------------------
// Building non-indexed meshes
// ---------------------------------------------------------------------------
struct MB {
    std::vector<float> v, n, t;
    void vert(Vector3 p, Vector3 nn, Vector2 uv) {
        v.insert(v.end(), {p.x, p.y, p.z});
        n.insert(n.end(), {nn.x, nn.y, nn.z});
        t.insert(t.end(), {uv.x, uv.y});
    }
    void quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Vector3 nn, Vector2 ta, Vector2 tb, Vector2 tc, Vector2 td) {
        Vector3 cr = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
        if (Vector3DotProduct(cr, nn) >= 0) {
            vert(a, nn, ta); vert(b, nn, tb); vert(c, nn, tc);
            vert(a, nn, ta); vert(c, nn, tc); vert(d, nn, td);
        } else {
            vert(a, nn, ta); vert(c, nn, tc); vert(b, nn, tb);
            vert(a, nn, ta); vert(d, nn, td); vert(c, nn, tc);
        }
    }
    // quad with a normal per corner; nn only picks the winding
    void quadN(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Vector3 na, Vector3 nb, Vector3 nc, Vector3 nd, Vector3 nn, Vector2 ta, Vector2 tb,
               Vector2 tc, Vector2 td) {
        Vector3 cr = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
        if (Vector3DotProduct(cr, nn) >= 0) {
            vert(a, na, ta); vert(b, nb, tb); vert(c, nc, tc);
            vert(a, na, ta); vert(c, nc, tc); vert(d, nd, td);
        } else {
            vert(a, na, ta); vert(c, nc, tc); vert(b, nb, tb);
            vert(a, na, ta); vert(d, nd, td); vert(c, nc, tc);
        }
    }
    // A finely divided patch: pos(i, j) gives the (already displaced) grid points,
    // uv(i, j) their texture coordinates. Normals come from the grid itself.
    template <class P, class U>
    void patch(int ni, int nj, P pos, U uv, Vector3 nn) {
        std::vector<Vector3> g(size_t((ni + 1) * (nj + 1)));
        for (int j = 0; j <= nj; ++j)
            for (int i = 0; i <= ni; ++i) g[size_t(j * (ni + 1) + i)] = pos(i, j);
        auto at = [&](int i, int j) { return g[size_t(std::clamp(j, 0, nj) * (ni + 1) + std::clamp(i, 0, ni))]; };
        std::vector<Vector3> nrm(g.size());
        for (int j = 0; j <= nj; ++j)
            for (int i = 0; i <= ni; ++i) {
                Vector3 du = Vector3Subtract(at(i + 1, j), at(i - 1, j)), dv = Vector3Subtract(at(i, j + 1), at(i, j - 1));
                Vector3 n = Vector3CrossProduct(du, dv);
                if (Vector3DotProduct(n, nn) < 0) n = Vector3Negate(n);
                float l = Vector3Length(n);
                nrm[size_t(j * (ni + 1) + i)] = l > 1e-6f ? Vector3Scale(n, 1 / l) : nn;
            }
        auto N = [&](int i, int j) { return nrm[size_t(j * (ni + 1) + i)]; };
        for (int j = 0; j < nj; ++j)
            for (int i = 0; i < ni; ++i)
                quadN(at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1), N(i, j), N(i + 1, j), N(i + 1, j + 1), N(i, j + 1), nn, uv(i, j),
                      uv(i + 1, j), uv(i + 1, j + 1), uv(i, j + 1));
    }
    // Copy a (indexed or not) mesh in, moved by t (for scattering small things into one mesh).
    void add(const Mesh& src, Matrix t) {
        Matrix nt = MatrixTranspose(MatrixInvert(t));
        auto one = [&](int k) {
            Vector3 p = Vector3Transform({src.vertices[k * 3], src.vertices[k * 3 + 1], src.vertices[k * 3 + 2]}, t);
            Vector3 q = {src.normals[k * 3], src.normals[k * 3 + 1], src.normals[k * 3 + 2]};
            Vector3 nn = Vector3Normalize({nt.m0 * q.x + nt.m4 * q.y + nt.m8 * q.z, nt.m1 * q.x + nt.m5 * q.y + nt.m9 * q.z,
                                           nt.m2 * q.x + nt.m6 * q.y + nt.m10 * q.z});
            Vector2 uv = src.texcoords ? Vector2{src.texcoords[k * 2], src.texcoords[k * 2 + 1]} : Vector2{0, 0};
            vert(p, nn, uv);
        };
        if (src.indices)
            for (int i = 0; i < src.triangleCount * 3; ++i) one(src.indices[i]);
        else
            for (int i = 0; i < src.vertexCount; ++i) one(i);
    }
    bool empty() const { return v.empty(); }
    Mesh upload() {
        Mesh m{};
        m.vertexCount = int(v.size() / 3);
        m.triangleCount = m.vertexCount / 3;
        m.vertices = (float*)MemAlloc(unsigned(v.size() * sizeof(float)));
        m.normals = (float*)MemAlloc(unsigned(n.size() * sizeof(float)));
        m.texcoords = (float*)MemAlloc(unsigned(t.size() * sizeof(float)));
        std::copy(v.begin(), v.end(), m.vertices);
        std::copy(n.begin(), n.end(), m.normals);
        std::copy(t.begin(), t.end(), m.texcoords);
        UploadMesh(&m, false);
        return m;
    }
};

constexpr float kBorderTop = 5.2f;
float renderTop(int c) { return c == BORDER ? kBorderTop : wallTop(c); }

// The ground: the site's own shape where you play, carrying on past the border
// and rising into hills further out.
float groundHeight(const World& w, float x, float y) {
    const int W = w.W, H = w.H;
    float out = std::max(std::max(-x, x - W), std::max(-y, y - H));
    float inside = w.terrain(x, y);
    if (out <= 0) return inside;
    float far = w.siteHeight(x, y) - w.hOffset_;
    float h = inside + (far - inside) * smooth(0.0f, 4.0f, out);
    float hills = 5 + 26 * fbm2(x * 0.018f + 3.1f, y * 0.018f + 7.7f, 5);
    float dunes = 1.2f * std::sin(x * 0.11f + 2 * fbm2(x * 0.05f, y * 0.05f, 2));
    return h + smooth(0.5f, 28, out) * (hills + dunes) + out * 0.05f;
}

Color teamColor(const World& w, const Player& p) {
    if (w.mode == Mode::TDM) return p.team == 0 ? Color{230, 90, 50, 255} : Color{70, 140, 240, 255};
    static const Color pal[] = {{240, 190, 60, 255}, {220, 70, 70, 255}, {80, 170, 240, 255}, {110, 210, 110, 255},
                                {200, 110, 230, 255}, {240, 140, 60, 255}, {70, 210, 200, 255}, {235, 235, 235, 255}};
    return pal[p.id % 8];
}

Matrix basisMatrix(Vector3 pos, Vector3 fwd, Vector3 up, Vector3 right) {
    Matrix m = MatrixIdentity();
    m.m0 = fwd.x; m.m1 = fwd.y; m.m2 = fwd.z;
    m.m4 = up.x; m.m5 = up.y; m.m6 = up.z;
    m.m8 = right.x; m.m9 = right.y; m.m10 = right.z;
    m.m12 = pos.x; m.m13 = pos.y; m.m14 = pos.z;
    return m;
}

// A unit cylinder (base at 0, height 1) stretched from a to b.
float sstep(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
Matrix stretch(Vector3 a, Vector3 b, float radius) {
    Vector3 d = Vector3Subtract(b, a);
    float len = Vector3Length(d);
    if (len < 1e-4f) return MatrixScale(0, 0, 0);
    Vector3 dir = Vector3Scale(d, 1 / len);
    Vector3 axis = Vector3CrossProduct({0, 1, 0}, dir);
    float ang = std::acos(std::clamp(dir.y, -1.0f, 1.0f));
    Matrix rot = Vector3Length(axis) < 1e-5f ? (dir.y > 0 ? MatrixIdentity() : MatrixRotateX(PI)) : MatrixRotate(Vector3Normalize(axis), ang);
    return MatrixMultiply(MatrixMultiply(MatrixScale(radius, len, radius), rot), MatrixTranslate(a.x, a.y, a.z));
}

}  // namespace

// ===========================================================================
// Surface
// ===========================================================================
SurfaceView::~SurfaceView() { clear(); }

void SurfaceView::clear() {
    if (!built) return;
    for (auto& m : ground_) UnloadMesh(m);
    ground_.clear();
    for (int i = 0; i < kWallMeshes; ++i) if (hasWalls_[i]) UnloadMesh(walls_[i]), hasWalls_[i] = false;
    if (hasDebris_) UnloadMesh(debris_), hasDebris_ = false;
    scorches_.clear();
    for (auto& m : boulderMeshes_) UnloadMesh(m);
    boulderMeshes_.clear();
    UnloadMesh(moonMesh_[0]); UnloadMesh(moonMesh_[1]);
    UnloadTexture(moonTex_);
    UnloadTexture(minimap);
    UnloadTexture(groundTex_);
    groundTex_ = Texture2D{};
    built = false;
}

// Other worlds' air: Earth-like gas plus a haze or dust of the world's own colour.
static Atmosphere alienAir(float gas, Vector3 hazeColour, float haze, float hazeH, float g, Vector3 ground) {
    Atmosphere A;
    A.on = true;
    A.planetR = 3000, A.top = 60;
    A.rayleigh = Vector3Scale({5.8e-3f, 13.5e-3f, 33.1e-3f}, gas);
    A.rayleighH = 8;
    Vector3 c{std::pow(hazeColour.x, 2.2f), std::pow(hazeColour.y, 2.2f), std::pow(hazeColour.z, 2.2f)};
    float m = std::max({c.x, c.y, c.z, 1e-3f});
    c = Vector3Scale(c, 1 / m);
    A.mieScatter = Vector3Scale(c, haze);
    A.mieAbsorb = Vector3Scale(Vector3Subtract({1, 1, 1}, c), haze * 0.5f);
    A.mieH = hazeH;
    A.mieG = {g, g, g};
    A.multi = 0.3f;
    A.intensity = 9;
    A.ground = ground;
    return A;
}

WorldLook worldLook(const Globe& g, bool ice) {
    WorldLook L;
    L.iceGround = ice;
    if (g.mars()) {
        L.atmo = marsAtmosphere();
        L.clouds = ice ? 0.5f : 0.35f;
        L.dustStorms = !ice;
        if (ice) {  // the polar cap: ice over dark rock, red dust drifted into the hollows
            L.gravelCol = {0.26f, 0.2f, 0.18f};
            L.bedrockCol = {0.46f, 0.36f, 0.32f};
            L.dustCol = {0.7f, 0.46f, 0.32f};
            L.layers = {0.5f, 1.0f, 0.5f, 0.0f};
        }
        return L;
    }
    auto c = [](int r, int gg, int b, int a = 255) { return Color{(unsigned char)r, (unsigned char)gg, (unsigned char)b, (unsigned char)a}; };
    L.alienGround = !ice;
    switch (g.style) {
        case GLOBE_MOON:
            L.groundDark = c(42, 42, 46); L.groundLight = c(178, 175, 170); L.rockTint = c(150, 170, 185);
            L.dayTop = L.lowTop = {0.008f, 0.01f, 0.02f}; L.dayHorizon = L.lowHorizon = {0.05f, 0.05f, 0.06f};
            L.dayAmbient = {0.2f, 0.2f, 0.23f}; L.fog = 0.0015f; L.mapGround = c(110, 110, 112, 200);
            break;
        case STYLE_ICE:
            L.alienGround = false; L.iceGround = true; L.rockTint = c(185, 205, 240);
            L.dayTop = {0.32f, 0.48f, 0.72f}; L.dayHorizon = {0.78f, 0.86f, 0.95f};
            L.lowTop = {0.3f, 0.3f, 0.5f}; L.lowHorizon = {0.92f, 0.62f, 0.52f};
            L.dayAmbient = {0.32f, 0.36f, 0.45f}; L.fog = 0.012f; L.mapGround = c(170, 190, 210, 200);
            L.atmo = alienAir(0.8f, {0.9f, 0.93f, 0.97f}, 0.005f, 1.2f, 0.8f, {0.55f, 0.6f, 0.68f});
            L.clouds = 0.55f;
            break;
        case STYLE_LAVA:
            L.groundDark = c(12, 10, 10); L.groundLight = c(70, 60, 56); L.rockTint = c(85, 72, 72);
            L.dayTop = {0.32f, 0.1f, 0.05f}; L.dayHorizon = {0.86f, 0.36f, 0.13f};
            L.lowTop = {0.25f, 0.06f, 0.05f}; L.lowHorizon = {0.9f, 0.25f, 0.08f};
            L.dayAmbient = {0.44f, 0.22f, 0.15f}; L.fog = 0.017f; L.mapGround = c(60, 40, 36, 200);
            L.atmo = alienAir(0.15f, {0.95f, 0.45f, 0.2f}, 0.06f, 5, 0.7f, {0.05f, 0.03f, 0.03f});
            break;
        case STYLE_OCEAN:
            L.groundDark = c(70, 76, 58); L.groundLight = c(206, 194, 150); L.rockTint = c(150, 165, 150);
            L.dayTop = {0.2f, 0.46f, 0.6f}; L.dayHorizon = {0.64f, 0.85f, 0.86f};
            L.lowTop = {0.3f, 0.25f, 0.42f}; L.lowHorizon = {0.95f, 0.6f, 0.45f};
            L.dayAmbient = {0.3f, 0.37f, 0.39f}; L.fog = 0.01f; L.water = true; L.mapGround = c(150, 150, 110, 200);
            L.atmo = alienAir(1.0f, {0.92f, 0.94f, 0.95f}, 0.008f, 1.2f, 0.78f, {0.2f, 0.22f, 0.15f});
            L.clouds = 0.7f;
            break;
        default: {  // rocky: one of a few colour schemes, picked by the seed
            switch (g.seed % 4) {
                case 0:  // grey-brown, hazy yellow sky
                    L.groundDark = c(50, 44, 38); L.groundLight = c(170, 156, 136); L.rockTint = c(170, 160, 150);
                    L.dayTop = {0.45f, 0.42f, 0.3f}; L.dayHorizon = {0.85f, 0.8f, 0.6f}; L.mapGround = c(120, 110, 96, 200);
                    break;
                case 1:  // violet dust, pink sky
                    L.groundDark = c(48, 30, 52); L.groundLight = c(170, 120, 175); L.rockTint = c(160, 130, 180);
                    L.dayTop = {0.42f, 0.3f, 0.5f}; L.dayHorizon = {0.88f, 0.7f, 0.84f}; L.mapGround = c(120, 84, 124, 200);
                    break;
                case 2:  // olive rock, teal sky
                    L.groundDark = c(40, 46, 28); L.groundLight = c(150, 160, 104); L.rockTint = c(150, 165, 130);
                    L.dayTop = {0.22f, 0.42f, 0.42f}; L.dayHorizon = {0.66f, 0.82f, 0.74f}; L.mapGround = c(104, 112, 74, 200);
                    break;
                default:  // pale chalk, deep blue sky
                    L.groundDark = c(80, 80, 86); L.groundLight = c(222, 218, 210); L.rockTint = c(190, 190, 200);
                    L.dayTop = {0.12f, 0.24f, 0.55f}; L.dayHorizon = {0.6f, 0.7f, 0.9f}; L.mapGround = c(160, 158, 156, 200);
                    break;
            }
            L.lowTop = Vector3Scale(L.dayTop, 0.6f);
            L.lowHorizon = {0.9f, 0.55f, 0.4f};
            L.dayAmbient = Vector3Scale(L.dayHorizon, 0.45f);
            L.fog = 0.009f;
            L.clouds = 0.3f;
            L.dustStorms = true;
            L.atmo = alienAir(0.55f, L.dayHorizon, 0.02f, 3, 0.72f,
                              {std::pow(L.groundLight.r / 255.0f, 2.2f) * 0.6f, std::pow(L.groundLight.g / 255.0f, 2.2f) * 0.6f,
                               std::pow(L.groundLight.b / 255.0f, 2.2f) * 0.6f});
            break;
        }
    }
    // The ground's layers, from the world's own colours.
    auto v = [](Color k, float s) { return Vector3{k.r / 255.0f * s, k.g / 255.0f * s, k.b / 255.0f * s}; };
    Color rk = L.rockTint;
    L.gravelCol = v(L.groundDark, 1.25f);
    L.bedrockCol = {rk.r / 255.0f * 0.5f, rk.g / 255.0f * 0.5f, rk.b / 255.0f * 0.5f};
    L.dustCol = v(L.groundLight, 1.0f);
    L.layers = {0.6f, 1.0f, 0.6f, 0.4f};
    switch (g.style) {
        case GLOBE_MOON: L.layers = {0.8f, 0.8f, 0.7f, 0.0f}; break;
        case STYLE_ICE:  // snow drifting into the hollows of the ice
            L.gravelCol = {0.22f, 0.24f, 0.28f}; L.bedrockCol = {0.42f, 0.46f, 0.52f}; L.dustCol = {0.9f, 0.92f, 0.95f};
            L.layers = {0.4f, 1.0f, 0.7f, 0.0f};
            break;
        case STYLE_LAVA:  // basalt and ash
            L.gravelCol = {0.12f, 0.1f, 0.1f}; L.dustCol = {0.32f, 0.29f, 0.28f};
            L.layers = {0.9f, 1.0f, 0.6f, 0.0f};
            break;
        default: break;
    }
    return L;
}

// Rock on the minimap: Mars's dark red, or this world's rock colour.
static Color mapDark(const WorldLook& L, int r, int g, int b, int a) {
    Color t = L.rockTint;
    if (t.r == 255 && t.g == 255 && t.b == 255) return Color{(unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)a};
    float k = r / 150.0f;
    return Color{(unsigned char)(t.r * k * 0.6f), (unsigned char)(t.g * k * 0.6f), (unsigned char)(t.b * k * 0.6f), (unsigned char)a};
}

void SurfaceView::build(const World& w) {
    clear();
    const int W = w.W, H = w.H;
    look = worldLook(w.globe, w.style.ice);
    if (look.alienGround) gfx.makeAlienGround(look.groundDark, look.groundLight);
    waterLevel_ = -1e9f;
    windowLights_.clear();
    decals_.clear();
    flashes_.clear();
    if (look.water) {  // the lowest fifth of the land is under water
        std::vector<float> hs;
        for (int y = 0; y <= H; y += 2)
            for (int x = 0; x <= W; x += 2) hs.push_back(w.terrain(float(x), float(y)));
        std::nth_element(hs.begin(), hs.begin() + long(hs.size() / 5), hs.end());
        waterLevel_ = hs[hs.size() / 5] + 0.15f;
    }
    // Walls: one mesh per kind; only faces you can see are made. Metal and glass
    // stay crisp; cliffs and the border are finely divided and pushed around by a
    // 3D noise field that depends only on position, so neighbouring faces still meet.
    MB mb[kWallMeshes];
    // Crags fade out next to metal and glass so they meet those flat faces cleanly.
    auto flatNear = [&](float x, float z) {
        float d = 9;
        for (int cy = int(std::floor(z)) - 1; cy <= int(std::floor(z)) + 1; ++cy)
            for (int cx = int(std::floor(x)) - 1; cx <= int(std::floor(x)) + 1; ++cx) {
                int c = w.cell(cx, cy);
                if (cx < 0 || cy < 0 || cx >= W || cy >= H || (c != METAL && c != GLASS && c != TOWER && c != SKYSCRAPER)) continue;
                float ex = std::max({cx - x, 0.0f, x - (cx + 1)}), ez = std::max({cy - z, 0.0f, z - (cy + 1)});
                d = std::min(d, std::sqrt(ex * ex + ez * ez));
            }
        return smooth(0.0f, 0.8f, d);
    };
    // Rounded outlines: walls follow the 0.5 line of the map's wall cells blurred
    // over about a metre, so outside corners curve instead of meeting at right
    // angles, and cliffs lose the stair-steps of the grid.
    auto solidAt = [&](int cx, int cy) {
        if (cx < 0 || cy < 0 || cx >= W || cy >= H) return 1.0f;
        int c = w.cell(cx, cy);
        return (c == EMPTY || c == ROCK) ? 0.0f : 1.0f;
    };
    const float kRound = 0.85f;  // half-width of the blur, in cells
    auto blurAt = [&](float x, float z) {
        float sum = 0;
        for (int cy = int(std::floor(z - kRound)); cy <= int(std::floor(z + kRound)); ++cy)
            for (int cx = int(std::floor(x - kRound)); cx <= int(std::floor(x + kRound)); ++cx) {
                float ox = std::min(x + kRound, cx + 1.0f) - std::max(x - kRound, float(cx));
                float oz = std::min(z + kRound, cy + 1.0f) - std::max(z - kRound, float(cy));
                if (ox > 0 && oz > 0) sum += ox * oz * solidAt(cx, cy);
            }
        return sum / (4 * kRound * kRound);
    };
    auto roundOff = [&](Vector3 p) {  // pull a point on an outside corner in onto the rounded outline
        for (int it = 0; it < 3; ++it) {
            float v = blurAt(p.x, p.z);
            if (v >= 0.5f) break;
            const float e = 0.02f;
            float gx = (blurAt(p.x + e, p.z) - blurAt(p.x - e, p.z)) / (2 * e);
            float gz = (blurAt(p.x, p.z + e) - blurAt(p.x, p.z - e)) / (2 * e);
            float g2 = gx * gx + gz * gz;
            if (g2 < 1e-4f) break;
            float k = std::min((0.5f - v) / g2, 0.6f);
            p.x += gx * k;
            p.z += gz * k;
        }
        return p;
    };
    auto crag = [&](Vector3 p) {
        p = roundOff(p);
        float a = flatNear(p.x, p.z);
        if (a <= 0) return p;
        Vector3 q = Vector3Scale(p, 1.35f);
        float dx = fbm3(Vector3Add(q, {3.7f, 1.1f, 8.2f}), 4) - 0.5f;
        float dz = fbm3(Vector3Add(q, {9.4f, 5.3f, 2.6f}), 4) - 0.5f;
        float dy = fbm3(Vector3Add(q, {1.9f, 7.7f, 4.4f}), 3) - 0.5f;
        // ledges: a little horizontal banding
        float band = 0.07f * std::sin(p.y * 4.0f + 5 * fbm3(Vector3Scale(p, 0.6f), 3));
        float k = a * (0.6f + band);
        return Vector3{p.x + dx * k, p.y + dy * 0.22f * a * smooth(0.0f, 0.6f, p.y), p.z + dz * k};
    };
    // Rows at fixed heights (absolute, so neighbouring faces' corner columns line up).
    auto rowsBetween = [](float lo, float hi, float step = 0.25f) {
        std::vector<float> ys{lo};
        for (float r = std::ceil((lo + 0.03f) / step) * step; r < hi - 0.03f; r += step) ys.push_back(r);
        ys.push_back(hi);
        return ys;
    };
    // the lowest ground along a cell edge, so walls reach below it
    auto edgeLow = [&](float ax, float ay, float bx, float by) {
        float m = 1e9f;
        for (int i = 0; i <= 4; ++i) {
            float f = i / 4.0f, x = ax + (bx - ax) * f, y = ay + (by - ay) * f;
            bool in = x >= 0 && y >= 0 && x <= W && y <= H;
            m = std::min(m, in ? w.terrain(x, y) : w.siteHeight(x, y) - w.hOffset_);
        }
        return m - 0.35f;
    };
    const int DIV = 4;  // grid steps per cell along each edge
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            int c = w.cell(x, y);
            if (c == EMPTY || c == ROCK) continue;
            float base = w.wallBase(x, y);
            float h = base + renderTop(c);
            MB& m = mb[c];
            bool rough = c == CLIFF || c == BORDER;
            const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k) {
                int nx = x + dx[k], ny = y + dy[k];
                bool outside = nx < 0 || ny < 0 || nx >= W || ny >= H;
                int nc = outside ? int(EMPTY) : w.cell(nx, ny);
                // the shared edge
                float ax, ay, bx, by;
                if (dx[k] == 1) { ax = x + 1.f; ay = float(y); bx = x + 1.f; by = y + 1.f; }
                else if (dx[k] == -1) { ax = float(x); ay = float(y); bx = float(x); by = y + 1.f; }
                else if (dy[k] == 1) { ax = float(x); ay = y + 1.f; bx = x + 1.f; by = y + 1.f; }
                else { ax = float(x); ay = float(y); bx = x + 1.f; by = float(y); }
                float nh = (nc == EMPTY || nc == ROCK) ? edgeLow(ax, ay, bx, by) : w.wallBase(nx, ny) + renderTop(nc);
                if (nh >= h) continue;
                float lo = nh;
                float u0 = (dx[k] != 0 ? ay : ax) * 0.5f, u1 = (dx[k] != 0 ? by : bx) * 0.5f;
                Vector3 nn{float(dx[k]), 0, float(dy[k])};
                if (!rough) {  // straight up, but with the corners rounded
                    m.patch(DIV, 1,
                            [&](int i, int j) {
                                float f = float(i) / DIV;
                                return roundOff({ax + (bx - ax) * f, j ? h : lo, ay + (by - ay) * f});
                            },
                            [&](int i, int j) { return Vector2{u0 + (u1 - u0) * float(i) / DIV, -(j ? h : lo) * 0.5f}; }, nn);
                    if (c != GLASS) {  // a capping lip along the top and a plinth at the foot
                        auto band = [&](float y0, float y1, float out) {
                            auto pt = [&](float f, float yy, float o) {
                                return Vector3Add(roundOff({ax + (bx - ax) * f, yy, ay + (by - ay) * f}), Vector3Scale(nn, o));
                            };
                            Vector2 t0{u0, 0.3f}, t1{u1, 0.3f}, t2{u1, 0.34f}, t3{u0, 0.34f};
                            for (int i = 0; i < DIV; ++i) {
                                float f0 = float(i) / DIV, f1 = float(i + 1) / DIV;
                                m.quad(pt(f0, y0, out), pt(f1, y0, out), pt(f1, y1, out), pt(f0, y1, out), nn, t0, t1, t2, t3);
                                m.quad(pt(f0, y1, 0), pt(f1, y1, 0), pt(f1, y1, out), pt(f0, y1, out), {0, 1, 0}, t0, t1, t2, t3);
                                m.quad(pt(f0, y0, 0), pt(f1, y0, 0), pt(f1, y0, out), pt(f0, y0, out), {0, -1, 0}, t0, t1, t2, t3);
                            }
                        };
                        if (h - lo > 0.5f) band(h - 0.09f, h + 0.015f, 0.045f);
                        if (lo < base + 0.05f && h - base > 0.8f) band(lo, base + 0.2f, 0.03f);
                    }
                    if (c == TOWER || c == SKYSCRAPER) {  // rows of windows, most of them lit
                        int row = 0;
                        for (float wy = base + 0.55f; wy + 0.42f < h - 0.25f; wy += 0.72f, ++row) {
                            if (wy < lo + 0.1f) continue;
                            for (int half = 0; half < 2; ++half) {
                                unsigned hsh = unsigned(x * 73856093) ^ unsigned(y * 19349663) ^ unsigned(row * 83492791) ^ unsigned(k * 2654435761u + half * 97);
                                hsh ^= hsh >> 13; hsh *= 0x5bd1e995; hsh ^= hsh >> 15;
                                bool litW = (hsh % 10) < 7;
                                MB& wm = mb[litW ? kLitWindows : kDarkWindows];
                                float f0 = half ? 0.58f : 0.12f, f1 = f0 + 0.3f;
                                auto pt = [&](float f, float yy) {
                                    return Vector3Add(roundOff({ax + (bx - ax) * f, yy, ay + (by - ay) * f}), Vector3Scale(nn, 0.02f));
                                };
                                wm.quad(pt(f0, wy), pt(f1, wy), pt(f1, wy + 0.42f), pt(f0, wy + 0.42f), nn, {0, 0}, {1, 0}, {1, 1}, {0, 1});
                                if (litW && (hsh >> 8) % 3 == 0)  // every third lit window throws light out
                                    windowLights_.push_back(Vector3Add(pt((f0 + f1) * 0.5f, wy + 0.21f), Vector3Scale(nn, 0.5f)));
                            }
                        }
                    }
                    continue;
                }
                std::vector<float> ys = rowsBetween(lo, h, 0.125f);
                int nj = int(ys.size()) - 1;
                m.patch(DIV * 2, nj,
                        [&](int i, int j) {
                            float f = float(i) / (DIV * 2);
                            Vector3 p = crag({ax + (bx - ax) * f, ys[size_t(j)], ay + (by - ay) * f});
                            // rock strata: each layer juts out toward its top as a ledge, then the next
                            // steps back in; the layers wander and thin out along the face
                            float a = flatNear(p.x, p.z);
                            float t = p.y / 0.46f + 0.9f * fbm2(p.x * 0.35f + p.z * 0.35f, p.y * 0.2f, 2);
                            float fr = t - std::floor(t);
                            float ledge = 0.11f * fr * fr * fr * (0.5f + fbm2(p.x * 0.6f + 4.2f, p.z * 0.6f, 2));
                            return Vector3Add(p, Vector3Scale(nn, ledge * a * smooth(0.1f, 0.5f, p.y - lo)));
                        },
                        [&](int i, int j) { return Vector2{u0 + (u1 - u0) * float(i) / (DIV * 2), -ys[size_t(j)] * 0.5f}; }, nn);
            }
            if (!rough) {
                m.patch(DIV, DIV, [&](int i, int j) { return roundOff({x + float(i) / DIV, h, y + float(j) / DIV}); },
                        [&](int i, int j) { return Vector2{(x + float(i) / DIV) * 0.5f, (y + float(j) / DIV) * 0.5f}; }, {0, 1, 0});
            } else {
                m.patch(DIV, DIV, [&](int i, int j) { return crag({x + float(i) / DIV, h, y + float(j) / DIV}); },
                        [&](int i, int j) { return Vector2{(x + float(i) / DIV) * 0.5f, (y + float(j) / DIV) * 0.5f}; }, {0, 1, 0});
            }
        }
    for (int i = 0; i < kWallMeshes; ++i) {
        hasWalls_[i] = !mb[i].empty();
        if (hasWalls_[i]) walls_[i] = mb[i].upload();
    }

    // Boulders for rock cells: lumpy, each turned and sized a little differently.
    for (unsigned s = 0; s < 5; ++s) boulderMeshes_.push_back(buildSphere(80, 136, rockBump, s + 1));  // fine enough to stay round up close
    boulders_.clear();
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (w.cell(x, y) == ROCK) {
                float j = hash2(x, y);
                boulders_.push_back({x + 0.5f + (j - 0.5f) * 0.1f, y + 0.5f + (hash2(y, x) - 0.5f) * 0.1f, j * 6.28f,
                                     0.62f + 0.08f * hash2(x + 7, y), 0.85f + 0.12f * hash2(x, y + 9), 0.62f + 0.08f * hash2(x + 3, y + 5),
                                     int(hash2(x + 1, y + 1) * 5) % 5});
            }

    for (auto& b : boulders_) b.ground = w.terrain(b.x, b.y);

    // Ground heightfield, cut into chunks that fit 16-bit indices: every half metre in
    // and around the play area (with a little more shape), every metre further out.
    // Where the two meet, the fine edge follows the coarse one exactly, so no cracks.
    const int fine0x = -16, fine0y = -16, fine1x = W + 16, fine1y = H + 16;
    auto hgtBase = [&](float x, float y) {
        float h = groundHeight(w, x, y);
        // fine ripples and pebbly bumps (tiny, so footing still matches the flat play area)
        h += 0.035f * std::sin(x * 1.7f + 2.5f * fbm2(x * 0.21f, y * 0.21f, 2)) + 0.05f * (fbm2(x * 0.9f + 11, y * 0.9f + 5, 3) - 0.5f);
        return h;
    };
    auto hgt = [&](float x, float y) {
        float h = hgtBase(x, y);
        float in = std::min(std::min(x - fine0x, fine1x - x), std::min(y - fine0y, fine1y - y));
        if (in > 0) {  // wind-shaped swells and hummocks, fading out toward the coarse ground
            float k = smooth(0.0f, 4.0f, in);
            h += k * (0.03f * std::sin(x * 3.1f + y * 1.3f + 3.0f * fbm2(x * 0.4f, y * 0.4f, 2)) + 0.04f * (fbm2(x * 1.9f + 3, y * 1.9f + 8, 2) - 0.5f));
        }
        return h;
    };
    {
        const int pad = 120, CH = 128;
        auto grid = [&](float gx0, float gy0, int ncx, int ncy, float st, bool fine) {
            for (int cy = 0; cy < ncy; cy += CH)
                for (int cx = 0; cx < ncx; cx += CH) {
                    int cw = std::min(CH, ncx - cx), chh = std::min(CH, ncy - cy);
                    int vx = cw + 1, vy = chh + 1;
                    auto inFine = [&](int i, int j) {  // a coarse cell the fine grid covers
                        float x = gx0 + (cx + i) * st, y = gy0 + (cy + j) * st;
                        return x >= fine0x && x + st <= fine1x && y >= fine0y && y + st <= fine1y;
                    };
                    int quads = 0;
                    for (int j = 0; j < chh; ++j)
                        for (int i = 0; i < cw; ++i) quads += fine || !inFine(i, j);
                    if (!quads) continue;
                    Mesh m{};
                    m.vertexCount = vx * vy;
                    m.triangleCount = quads * 2;
                    m.vertices = (float*)MemAlloc(unsigned(m.vertexCount * 3 * sizeof(float)));
                    m.normals = (float*)MemAlloc(unsigned(m.vertexCount * 3 * sizeof(float)));
                    m.texcoords = (float*)MemAlloc(unsigned(m.vertexCount * 2 * sizeof(float)));
                    m.indices = (unsigned short*)MemAlloc(unsigned(m.triangleCount * 3 * sizeof(unsigned short)));
                    for (int j = 0; j < vy; ++j)
                        for (int i = 0; i < vx; ++i) {
                            float x = gx0 + (cx + i) * st, y = gy0 + (cy + j) * st;
                            float h = hgt(x, y);
                            // on the fine grid's outer edge, halfway points sit on the coarse edge's straight line
                            bool edgeX = x <= fine0x || x >= fine1x, edgeY = y <= fine0y || y >= fine1y;
                            if (fine && edgeX && std::fabs(y - std::round(y)) > 0.01f) h = 0.5f * (hgt(x, y - st) + hgt(x, y + st));
                            else if (fine && edgeY && std::fabs(x - std::round(x)) > 0.01f) h = 0.5f * (hgt(x - st, y) + hgt(x + st, y));
                            int k = j * vx + i;
                            m.vertices[k * 3] = x; m.vertices[k * 3 + 1] = h; m.vertices[k * 3 + 2] = y;
                            float e = st * 0.5f;
                            float hx = hgt(x + e, y) - hgt(x - e, y);
                            float hy = hgt(x, y + e) - hgt(x, y - e);
                            Vector3 n = Vector3Normalize({-hx, 2 * e, -hy});
                            m.normals[k * 3] = n.x; m.normals[k * 3 + 1] = n.y; m.normals[k * 3 + 2] = n.z;
                            m.texcoords[k * 2] = x / 3; m.texcoords[k * 2 + 1] = y / 3;
                        }
                    int t = 0;
                    for (int j = 0; j < chh; ++j)
                        for (int i = 0; i < cw; ++i) {
                            if (!fine && inFine(i, j)) continue;
                            unsigned short a = (unsigned short)(j * vx + i), b = (unsigned short)(a + 1), c = (unsigned short)(a + vx),
                                           d = (unsigned short)(c + 1);
                            m.indices[t++] = a; m.indices[t++] = c; m.indices[t++] = b;
                            m.indices[t++] = b; m.indices[t++] = c; m.indices[t++] = d;
                        }
                    UploadMesh(&m, false);
                    ground_.push_back(m);
                }
        };
        grid(float(-pad), float(-pad), W + 2 * pad, H + 2 * pad, 1.0f, false);
        grid(float(fine0x), float(fine0y), (fine1x - fine0x) * 2, (fine1y - fine0y) * 2, 0.5f, true);
    }

    // Loose rocks scattered over the ground (looks only: you walk through them),
    // a few low-detail shapes turned, sized and squashed, baked into one mesh.
    {
        Mesh shapes[3];
        for (unsigned k = 0; k < 3; ++k) shapes[k] = buildSphere(5, 8, rockBump, 40 + k);
        MB mbD;
        for (int y = -10; y < H + 10; ++y)
            for (int x = -10; x < W + 10; ++x) {
                bool inside = x >= 0 && y >= 0 && x < W && y < H;
                if (inside && w.cell(x, y) != EMPTY) continue;
                float r0 = hash3(x, y, 71);
                int n = r0 < 0.55f ? 0 : r0 < 0.85f ? 1 : r0 < 0.96f ? 2 : 3;
                for (int k = 0; k < n; ++k) {
                    float px = x + hash3(x, y, 72 + k * 5), py = y + hash3(x, y, 73 + k * 5);
                    float sz = 0.035f + 0.1f * std::pow(hash3(x, y, 74 + k * 5), 2.5f);
                    if (hash3(x, y, 75 + k * 5) > 0.97f) sz = 0.16f + 0.08f * hash3(x, y, 76);  // now and then a bigger one
                    float gy = hgt(px, py);
                    Matrix t = MatrixMultiply(MatrixMultiply(MatrixScale(sz, sz * (0.55f + 0.3f * hash3(x, y, 77 + k)), sz * (0.8f + 0.4f * hash3(x, k, 78))),
                                                             MatrixRotateXYZ({0.3f * hash3(y, x, 79 + k), 6.28f * hash3(x, y, 80 + k), 0.3f * hash3(k, x, 81)})),
                                              MatrixTranslate(px, gy + sz * 0.2f, py));
                    mbD.add(shapes[((x * 7 + y * 3 + k) % 3 + 3) % 3], t);  // (x, y can be negative)
                }
            }
        for (auto& sh : shapes) UnloadMesh(sh);
        hasDebris_ = !mbD.empty();
        if (hasDebris_) debris_ = mbD.upload();
    }

    moonMesh_[0] = buildSphere(96, 160, moonBump, 11);
    moonMesh_[1] = buildSphere(96, 160, moonBump, 22);
    moonTex_ = moonTexture();

    // Minimap
    {
        const int S = 4;
        Image img = GenImageColor(W * S, H * S, BLANK);
        Color* px = (Color*)img.data;
        for (int y = 0; y < H * S; ++y)
            for (int x = 0; x < W * S; ++x) {
                int c = w.cell(x / S, y / S);
                Color col = c == EMPTY ? look.mapGround : c == ROCK ? mapDark(look, 80, 40, 26, 230) : c == METAL ? Color{170, 172, 180, 240}
                            : c == GLASS ? Color{120, 200, 225, 240} : c == CLIFF ? mapDark(look, 60, 28, 18, 240)
                            : c == TOWER ? Color{150, 140, 130, 245} : c == SKYSCRAPER ? Color{110, 122, 150, 245} : mapDark(look, 30, 14, 10, 240);
                if (c == EMPTY) {  // shade the ground by height and slope, with faint contour lines
                    float fx = (x + 0.5f) / S, fy = (y + 0.5f) / S, h = w.terrain(fx, fy);
                    float lit = std::clamp(1 + (w.terrain(fx - 0.5f, fy - 0.5f) - h) * 0.9f + h * 0.03f, 0.55f, 1.45f);
                    if (std::fabs(std::fmod(h + 100.5f, 1.5f)) < 0.08f) lit *= 0.82f;
                    col.r = (unsigned char)std::clamp(col.r * lit, 0.0f, 255.0f);
                    col.g = (unsigned char)std::clamp(col.g * lit, 0.0f, 255.0f);
                    col.b = (unsigned char)std::clamp(col.b * lit, 0.0f, 255.0f);
                    if (w.style.ice && w.globe.mars()) col = Color{(unsigned char)(col.r / 2 + 110), (unsigned char)(col.g / 2 + 100), (unsigned char)(col.b / 2 + 105), col.a};
                    if (h < waterLevel_) col = Color{(unsigned char)(col.r / 3 + 30), (unsigned char)(col.g / 3 + 90), (unsigned char)(col.b / 3 + 120), col.a};
                }
                px[y * W * S + x] = col;
            }
        minimap = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureFilter(minimap, TEXTURE_FILTER_BILINEAR);
        mapW = W; mapH = H;
    }
    // Ground heights for the shader's contact shading.
    {
        groundSize_ = std::max(W, H);
        int n = groundSize_ + 1;
        std::vector<float> hs(size_t(n) * n);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) hs[size_t(y) * n + x] = w.terrain(float(x), float(y));
        Image img{hs.data(), n, n, 1, PIXELFORMAT_UNCOMPRESSED_R32};
        groundTex_ = LoadTextureFromImage(img);
        SetTextureFilter(groundTex_, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(groundTex_, TEXTURE_WRAP_CLAMP);
    }
    particles_.clear();
    built = true;
}

// The sun's height over the horizon (radians) in Explore's day cycle.
static float sunElevation(float clock) {
    float tod = std::fmod(clock / 240.0f + 0.25f, 1.0f);
    float ang = (tod - 0.25f) * 2 * PI;  // 6:00 sunrise, 18:00 sunset
    return std::asin(std::sin(ang) * 0.95f);
}

// Dust storms (looks only): in Explore, about one day in three a storm blows
// up in the late morning and dies down in the afternoon. Matches stay clear.
// MARTIAN_SEAS_STORM=0..1 forces one, for testing.
static float stormAmount(const World& w, const WorldLook& look) {
    static const float forced = [] { const char* e = std::getenv("MARTIAN_SEAS_STORM"); return e ? std::clamp(float(std::atof(e)), 0.0f, 1.0f) : -1.0f; }();
    if (forced >= 0) return look.dustStorms ? forced : 0.0f;
    if (!look.dustStorms || w.mode != Mode::Explore) return 0;
    float days = w.clock / 240.0f + 0.25f;  // 0 at midnight
    int day = int(std::floor(days));
    if (day < 1 || hash32(uint32_t(day) * 2654435761u) % 3 != 1) return 0;  // never on the first day
    float f = days - float(day);
    return smooth(0.3f, 0.45f, f) * (1 - smooth(0.62f, 0.78f, f));
}

float goldenHour(const World& w) {
    if (w.mode != Mode::Explore || w.globe.style == GLOBE_MOON) return 0;
    float s = std::sin(sunElevation(w.clock));
    return smooth(-0.05f, 0.05f, s) * (1 - smooth(0.24f, 0.42f, s));
}

void SurfaceView::setLight(const World& w) {
    float el, az;
    if (w.mode == Mode::Explore) {
        float tod = std::fmod(w.clock / 240.0f + 0.25f, 1.0f);
        float ang = (tod - 0.25f) * 2 * PI;
        el = sunElevation(w.clock);
        az = ang * 0.5f + 0.6f;
    } else {
        el = 0.62f; az = 2.2f;
    }
    Vector3 toSun{std::cos(az) * std::cos(el), std::sin(el), std::sin(az) * std::cos(el)};
    float day = smooth(-0.12f, 0.22f, std::sin(el));
    float low = 1 - smooth(0.05f, 0.5f, std::sin(el));  // sunrise / sunset tint
    light.space = false;
    light.night = 1 - day;
    light.atmo = look.atmo;
    light.gravelCol = look.gravelCol; light.bedrockCol = look.bedrockCol; light.dustCol = look.dustCol; light.frostCol = look.frostCol;
    light.layers = look.layers; light.frostAbove = look.frostAbove;
    light.legacySky = 0;
    light.skySun = Vector3Negate(toSun);
    // At night the light comes softly from high up (Phobos, stars and the Milky Way).
    Vector3 moonDir{-0.3f, -0.9f, 0.3f};
    light.sunDir = Vector3Normalize(lerp3(moonDir, Vector3Negate(toSun), day));
    Vector3 dayCol = lerp3({1.0f, 0.92f, 0.8f}, {1.0f, 0.62f, 0.38f}, low);
    light.sunColor = lerp3({0.27f, 0.3f, 0.44f}, dayCol, day);
    light.ambient = lerp3({0.2f, 0.22f, 0.34f}, look.dayAmbient, day);
    light.skyTop = lerp3({0.01f, 0.012f, 0.03f}, lerp3(look.dayTop, look.lowTop, low), day);
    light.skyHorizon = lerp3({0.04f, 0.035f, 0.06f}, lerp3(look.dayHorizon, look.lowHorizon, low), day);
    // Golden hour: the sun low but up. Its light turns deep gold and strong, the
    // shadows grow long, the sky glows warm along the horizon and the dust in the
    // air catches the light.
    if (float g = goldenHour(w); g > 0) {
        light.sunColor = lerp3(light.sunColor, {1.45f, 0.86f, 0.42f}, g);
        light.ambient = lerp3(light.ambient, Vector3Multiply(light.ambient, {1.08f, 0.84f, 0.62f}), g);
        light.skyHorizon = lerp3(light.skyHorizon, {1.0f, 0.76f, 0.42f}, g * 0.55f);
        light.skyTop = lerp3(light.skyTop, Vector3Multiply(light.skyTop, {1.0f, 0.82f, 0.78f}), g);
    }
    light.fogColor = Vector3Scale(light.skyHorizon, 0.92f);
    light.fogDensity = look.fog * (1 + 0.12f * goldenHour(w));
    light.cloud = look.clouds;
    light.cloudT = float(GetTime());
    // A dust storm: thick rusty haze closes in, the sun dims to a pale disc, the sky
    // turns the colour of the dust and the clouds are lost in it.
    storm_ = stormAmount(w, look);
    if (storm_ > 0) {
        float s = storm_;
        Vector3 dust = Vector3Scale(look.dustCol, 0.35f + 0.75f * day);
        light.fogDensity *= 1 + 6 * s;
        light.fogColor = lerp3(light.fogColor, dust, s * 0.85f);
        light.sunColor = Vector3Scale(light.sunColor, 1 - 0.6f * s);
        light.ambient = lerp3(light.ambient, Vector3Scale(dust, 0.9f), s * 0.5f);
        light.skyTop = lerp3(light.skyTop, Vector3Scale(dust, 0.8f), s);
        light.skyHorizon = lerp3(light.skyHorizon, dust, s);
        light.legacySky = std::max(light.legacySky, s * 0.9f);
        light.cloud *= 1 - s;
    }
    if (w.globe.style == GLOBE_MOON) light.night = std::max(light.night, 0.85f);  // no air: stars by day
    if (w.doomT > World::kDoomBlow - 0.2f) {  // the sky burns after the blast
        float k = smooth(World::kDoomBlow, World::kDoomBlow + 4, w.doomT);
        float flash = std::max(0.0f, 1 - std::fabs(w.doomT - World::kDoomBlow - 0.3f) / 1.5f);
        light.skyTop = lerp3(light.skyTop, {0.32f, 0.04f, 0.02f}, k);
        light.skyHorizon = lerp3(light.skyHorizon, {0.98f, 0.3f, 0.07f}, k);
        light.ambient = Vector3Add(lerp3(light.ambient, {0.5f, 0.2f, 0.1f}, k), Vector3Scale({1.0f, 0.8f, 0.6f}, flash * 1.5f));
        light.sunColor = lerp3(light.sunColor, {1.2f, 0.45f, 0.2f}, k);
        light.fogColor = Vector3Scale(light.skyHorizon, 0.85f);
        light.night *= 1 - k;
        light.legacySky = std::max(k, flash);
    }
}

void SurfaceView::computeCamera(const World& w, int viewId, int mode, float yaw, float pitch, float time) {
    const Player& p = w.players[size_t(viewId)];
    Vector3 fwd{std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch)};
    Vector3 right{-std::sin(yaw), 0, std::cos(yaw)};
    Vector3 up{0, 1, 0};
    Vector3 eye = to3(p.x, p.y, p.z + (p.gliding ? 0.45f : kEye));
    const Vehicle* veh = nullptr;
    if (p.vehicle >= 0 && size_t(p.vehicle) < w.vehicles.size()) {
        veh = &w.vehicles[size_t(p.vehicle)];
        Vector3 so = seatOffset(veh->kind, std::max(0, p.seat));
        so.y += 0.75f;
        eye = Vector3Transform(so, place(veh->x, veh->y, veh->z, veh->a));
    }
    if (!p.alive) eye = to3(p.x, p.y, p.z + 0.3f);
    Vector3 center = veh ? to3(veh->x, veh->y, veh->z + 0.8f) : to3(p.x, p.y, p.z + 0.6f);
    Vector3 pos = eye, target = Vector3Add(eye, fwd), pivot = eye;
    camera.fovy = 72;
    switch (mode) {
        case CAM_FIRST: break;
        case CAM_SHOULDER:
            pivot = Vector3Add(Vector3Add(eye, Vector3Scale(right, 0.5f)), {0, 0.15f, 0});
            pos = Vector3Subtract(pivot, Vector3Scale(fwd, 1.8f));
            target = Vector3Add(pivot, Vector3Scale(fwd, 12));
            camera.fovy = 65;
            break;
        case CAM_CHASE: {
            float dist = veh ? (veh->kind == VEH_SUV ? 6.0f : 5.0f) : 3.4f;
            pivot = Vector3Add(center, {0, veh ? 0.9f : 0.5f, 0});
            pos = Vector3Add(Vector3Subtract(pivot, Vector3Scale(fwd, dist)), {0, 0.8f, 0});
            target = Vector3Add(pivot, Vector3Scale(fwd, 6));
            camera.fovy = 68;
            break;
        }
        case CAM_ORBIT: {
            float d = veh ? 7.0f : 4.5f;
            pivot = center;
            pos = Vector3Add(center, {std::cos(orbitYaw) * d, 1.6f + 0.6f * std::sin(time * 0.2f), std::sin(orbitYaw) * d});
            target = Vector3Add(center, {0, 0.2f, 0});
            camera.fovy = 60;
            break;
        }
        case CAM_EMOTE: {  // out in front, a little to one side, looking back at you
            float a = p.a + 0.42f, d = 2.1f;
            pivot = to3(p.x, p.y, p.z + 0.8f);
            pos = Vector3Add(pivot, {std::cos(a) * d, 0.12f, std::sin(a) * d});
            target = to3(p.x, p.y, p.z + 0.62f);
            camera.fovy = 55;
            break;
        }
        case CAM_TOP:
            pivot = center;
            pos = Vector3Add(center, {-std::cos(yaw) * 4.0f, 16, -std::sin(yaw) * 4.0f});
            target = center;
            camera.fovy = 60;
            break;
    }
    // Speed: the view widens as the wingsuit picks up speed.
    if (p.gliding && p.alive) camera.fovy += std::clamp((p.glideSpeed - 6) * 0.7f, 0.0f, 16.0f);
    // Keep the camera out of walls and above the ground.
    if (mode != CAM_FIRST) {
        Vector3 d = Vector3Subtract(pos, pivot);
        float len = Vector3Length(d);
        if (len > 1e-3f && mode != CAM_TOP) {  // the top view looks down over walls
            float hd = std::hypot(d.x, d.z);
            float ang = std::atan2(d.z, d.x), pt = std::atan2(d.y, hd);
            float hit = w.castShot(pivot.x, pivot.z, pivot.y, ang, pt, len + 0.3f);
            if (hit < len + 0.3f) pos = Vector3Add(pivot, Vector3Scale(d, std::max(0.25f, hit - 0.3f) / len));
        }
        pos.y = std::max({pos.y, w.groundAt(pos.x, pos.z, 0.1f) + 0.25f, groundHeight(w, pos.x, pos.z) + 0.25f});
    }
    camera.position = pos;
    camera.target = target;
    camera.up = up;
    camera.projection = CAMERA_PERSPECTIVE;
}

void SurfaceView::drawSkyBodies(const World& w, float time) {
    if (w.globe.style == GLOBE_MOON) {  // from a moon of Mars, Mars fills the sky
        SceneLight ml = light;
        ml.fogDensity = 0;
        ml.sunDir = Vector3Normalize(light.skySun);
        ml.sunColor = {1.1f, 1.0f, 0.95f};
        ml.ambient = {0.02f, 0.02f, 0.03f};
        gfx.applyLight(ml, camera.position);
        Vector3 dir = Vector3Normalize({0.5f, 0.55f, -0.65f});
        Vector3 p = Vector3Add(camera.position, Vector3Scale(dir, 900));
        gfx.drawTextured(gfx.sphere, TRS(p, {0.44f, time * 0.004f, 0}, {160, 160, 160}), gfx.mars, WHITE, 0.03f);
        gfx.applyLight(light, camera.position);
        return;
    }
    if (!w.globe.mars()) return;  // other worlds have their own moons, too far to see
    // Phobos races across the sky; Deimos drifts slowly.
    struct M { int i; float az, el, dist, r; Color c; } moons[2] = {
        {0, time * 0.02f + 1.0f, 0.45f + 0.25f * std::sin(time * 0.013f), 330, 3.4f, {200, 185, 170, 255}},
        {1, -time * 0.004f + 3.2f, 0.75f, 340, 1.5f, {215, 200, 185, 255}},
    };
    SceneLight ml = light;
    ml.fogDensity = 0;
    ml.sunDir = Vector3Normalize(light.skySun);
    ml.sunColor = {1, 0.95f, 0.9f};
    ml.ambient = Vector3Scale(light.skyHorizon, 0.9f);  // daylight washes the dark side out
    gfx.applyLight(ml, camera.position);
    for (auto& m : moons) {
        Vector3 dir{std::cos(m.az) * std::cos(m.el), std::sin(m.el), std::sin(m.az) * std::cos(m.el)};
        Vector3 p = Vector3Add(camera.position, Vector3Scale(dir, m.dist));
        gfx.drawTextured(moonMesh_[m.i], TRS(p, {0.3f, time * 0.01f, 0.2f}, {m.r * 1.3f, m.r, m.r}), moonTex_, m.c, 0.1f);
    }
    gfx.applyLight(light, camera.position);
}

// Sheets of dust blowing past in a storm: soft puffs streaming with the wind
// in a box that moves with you.
void SurfaceView::drawStormDust(float time) {
    const int N = 90;
    const float box = 26;
    Vector3 wind{7.5f, 0.4f, 2.5f};
    Vector3 c = camera.position;
    Vector3 dust = Vector3Scale(light.fogColor, 255);
    BeginBlendMode(BLEND_ALPHA);
    rlDisableDepthMask();
    for (int i = 0; i < N; ++i) {
        Vector3 p{hash3(i, 1, 9) * box, hash3(i, 2, 9) * 7 - 1.5f, hash3(i, 3, 9) * box};
        p = Vector3Add(p, Vector3Scale(wind, time * (0.7f + 0.6f * hash3(i, 4, 9))));
        auto wrap = [&](float v, float centre, float span) { return centre + (v - centre - span * std::floor((v - centre) / span + 0.5f)); };
        p.x = wrap(p.x, c.x, box); p.z = wrap(p.z, c.z, box); p.y = c.y + (std::fmod(p.y + 100, 7.0f) - 2.5f);
        float d = Vector3Distance(p, c);
        float a = storm_ * 70 * smooth(1.5f, 4.0f, d) * (1 - smooth(box * 0.35f, box * 0.5f, d));
        if (a < 1) continue;
        float size = 3 + 4 * hash3(i, 5, 9);
        DrawBillboard(camera, gfx.glow, p, size,
                      {(unsigned char)std::min(255.0f, dust.x), (unsigned char)std::min(255.0f, dust.y), (unsigned char)std::min(255.0f, dust.z),
                       (unsigned char)a});
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    EndBlendMode();
}

// Glowing cracks across the ground (lava worlds, and Mars as it breaks up). Call inside additive blending.
void SurfaceView::drawCracks(const World& w, float open, int count, uint32_t seed) {
    Rng cr(seed);
    for (int i = 0; i < count; ++i) {
        float x = cr.uni(4, w.W - 4.0f), y = cr.uni(4, w.H - 4.0f), a = cr.uni(0, 2 * PI), len = cr.uni(10, 34) * open;
        float px = x, py = y;
        for (float d = 1.5f; d <= len; d += 1.5f) {
            a += cr.uni(-0.35f, 0.35f);
            float nx = px + std::cos(a) * 1.5f, ny = py + std::sin(a) * 1.5f;
            if (w.solid(nx, ny)) break;
            Vector3 p0 = to3(px, py, w.terrain(px, py) + 0.04f), p1 = to3(nx, ny, w.terrain(nx, ny) + 0.04f);
            gfx.draw(gfx.cylinder, stretch(p0, p1, 0.09f + 0.12f * open), {255, 110, 30, 230}, 1);
            px = nx; py = ny;
        }
    }
}

void SurfaceView::drawDoom(const World& w, float time) {
    const float B = World::kDoomBlow, t = w.doomT;
    // It is far away: draw it without the haze that would hide it.
    SceneLight dl = light;
    dl.fogDensity = light.fogDensity * 0.15f;
    gfx.applyLight(dl, camera.position);
    Vector3f r = w.doomRocket();
    Vector3 base = to3(r.x, r.y, r.z);
    if (t < B) {
        // the rocket: a tall white stack with black bands, fins and a pointed nose
        Vector3f r2 = w.doomRocketAt(t + 0.2f);
        Vector3 ahead = Vector3Subtract(to3(r2.x, r2.y, r2.z), base);
        Vector3 up = Vector3Length(ahead) > 1e-3f ? Vector3Normalize(ahead) : Vector3{0, 1, 0};
        if (t < 0.5f) up = {0, 1, 0};
        Vector3 top = Vector3Add(base, Vector3Scale(up, 86));
        gfx.draw(gfx.cylinder, stretch(base, top, 7.5f), {236, 234, 228, 255}, 0.05f, 0.5f);
        for (float b : {0.18f, 0.55f, 0.82f})
            gfx.draw(gfx.cylinder, stretch(Vector3Add(base, Vector3Scale(up, 86 * b)), Vector3Add(base, Vector3Scale(up, 86 * b + 5)), 7.7f), {30, 30, 34, 255});
        gfx.draw(gfx.cylinder, stretch(top, Vector3Add(top, Vector3Scale(up, 18)), 4.6f), {236, 234, 228, 255});
        gfx.draw(gfx.sphereLow, TRS(Vector3Add(top, Vector3Scale(up, 18)), {0, 0, 0}, {9.2f, 12, 9.2f}), {200, 40, 30, 255});
        for (int f = 0; f < 4; ++f) {
            float a = f * PI / 2;
            Vector3 side{std::cos(a) * 9.5f, 7, std::sin(a) * 9.5f};
            gfx.draw(gfx.cube, TRS(Vector3Add(base, side), {0, -a, 0}, {5.6f, 16, 1.0f}), {200, 40, 30, 255});
        }
        // the flame and the column of smoke it leaves behind
        BeginBlendMode(BLEND_ADDITIVE);
        rlDisableDepthMask();
        float flick = 0.85f + 0.15f * std::sin(time * 40);
        Vector3 nozzle = Vector3Subtract(base, Vector3Scale(up, 3));
        gfx.draw(gfx.cylinder, stretch(Vector3Subtract(nozzle, Vector3Scale(up, 55 * flick)), nozzle, 5.8f), {255, 150, 50, 180}, 1);
        DrawBillboard(camera, gfx.glow, nozzle, 70 * flick, {255, 190, 110, 255});
        DrawBillboard(camera, gfx.glow, nozzle, 190, {255, 120, 40, 90});
        rlDrawRenderBatchActive();  // draw the billboards before depth writes come back on
        rlEnableDepthMask();
        EndBlendMode();
        BeginBlendMode(BLEND_ADDITIVE);
        rlDisableDepthMask();
        for (float back = 0.25f; back < t; back += 0.25f) {  // sunlit smoke left hanging in the air
            Vector3f s0 = w.doomRocketAt(t - back);
            float grow = 10 + back * 3;
            DrawBillboard(camera, gfx.glow, to3(s0.x, s0.y, s0.z - 6), grow * 2.2f, {120, 112, 104, (unsigned char)std::max(0.0f, 90 - back * 3)});
        }
        rlDrawRenderBatchActive();  // draw the billboards before depth writes come back on
        rlEnableDepthMask();
        EndBlendMode();
    } else {
        // the blast: a white flash, a fireball that swells and darkens, a ring of fire racing out
        float since = t - B;
        BeginBlendMode(BLEND_ADDITIVE);
        rlDisableDepthMask();
        float flash = std::max(0.0f, 1 - since / 2.5f);
        DrawBillboard(camera, gfx.glow, base, 900 * flash + 50, {255, 245, 220, (unsigned char)(255 * flash)});
        float fr = 30 + 140 * (1 - std::exp(-since / 3));
        unsigned char fa = (unsigned char)(220 * std::exp(-since / 9));
        gfx.draw(gfx.sphere, TRS(base, {0, time * 0.1f, 0}, {fr, fr * 0.8f, fr}), {255, 110, 30, fa}, 1);
        gfx.draw(gfx.sphere, TRS(base, {0, 0, 0}, {fr * 0.6f, fr * 0.5f, fr * 0.6f}), {255, 220, 150, fa}, 1);
        DrawBillboard(camera, gfx.glow, base, fr * 4, {255, 120, 40, fa});
        // shock wave over the ground, from under the blast out across the map
        float ring = since * 45;
        if (ring < 700) {
            Vector3 c = to3(r.x, r.y, 0);
            unsigned char ra = (unsigned char)(200 * std::max(0.0f, 1 - ring / 700));
            gfx.draw(gfx.torus, TRS(c, {0, 0, 0}, {ring * 2, 0.04f * 60, ring * 2}), {255, 170, 90, ra}, 1);
        }
        // glowing cracks open across the ground as Mars comes apart
        float open = smooth(8, World::kDoomEnd - B, since);
        if (open > 0) drawCracks(w, open, 14, w.seed * 7 + 3);
        rlDrawRenderBatchActive();  // draw the billboards before depth writes come back on
        rlEnableDepthMask();
        EndBlendMode();
    }
    gfx.applyLight(light, camera.position);
}

void SurfaceView::drawPlayers(const World& w, int viewId, int camMode, float time, bool shadow) {
    for (const auto& p : w.players) {
        int id = std::clamp(p.id, 0, World::kMaxPlayers - 1);
        const Animator& an = anim_[id];
        if (!p.alive && !an.lying()) continue;
        if (p.id == viewId && camMode == CAM_FIRST && !shadow && p.alive) continue;  // you still cast a shadow
        AstroPose pose;
        pose.time = time + p.id;
        an.apply(pose);
        pose.aimPitch = p.pitch;
        pose.gliding = p.gliding && p.alive;
        pose.thrusting = p.thrusting && p.alive;
        pose.team = teamColor(w, p);
        if (const ShopItem* worn = suitItem(p.suit)) {
            const ShopItem& it = *worn;
            pose.suit = {it.r, it.g, it.b, 255};
            pose.suitShine = it.shine;
            pose.style = it.style;
            pose.accent = {it.ar, it.ag, it.ab, it.aa};
            pose.visor = {it.vr, it.vg, it.vb, 255};
        }
        pose.hidden = p.hidden;
        pose.gun = p.gun;
        pose.gunSkin = p.gunSkin;
        pose.hurt = p.hurt;
        pose.shield = p.shield;
        pose.showGun = w.mode != Mode::Explore;
        pose.body = bodyFor(p.body);
        pose.gunLook = gunLookFor(p.gunLook);
        pose.gunClip = gunClipNow(pose.gunLook, p.gunAnim, p.gunAnimT);
        pose.gunClipT = p.gunAnimT;
        if (p.alive && p.emote > 0 && p.emoteT > 0)
            if (const CustomEmote* e = emoteFor(p.emoteNow)) {
                float age = std::max(0.0f, p.emoteLen - p.emoteT);
                pose.emote = e;
                pose.emoteAge = age;
                pose.emoteK = std::clamp(std::min(age, p.emoteT) / 0.3f, 0.0f, 1.0f);
                pose.face = &e->face[emoteFaceAt(*e, age)];
                pose.faceColor = {e->color[0], e->color[1], e->color[2], 255};
                pose.faceK = std::clamp(std::min(age, p.emoteT) / 0.2f, 0.0f, 1.0f);
            }
        float px = p.alive ? p.x : an.deadX, py = p.alive ? p.y : an.deadY, pz = p.alive ? p.z : an.deadZ, pa = p.alive ? p.a : an.deadA;
        if (pose.air < 0.5f) {  // feet follow the slope underfoot
            float c = std::cos(pa) * 0.25f, s = std::sin(pa) * 0.25f;
            pose.slope = std::atan2(w.terrain(px + c, py + s) - w.terrain(px - c, py - s), 0.5f);
        }
        bool near = Vector3Distance(camera.position, to3(px, py, pz)) < 16;
        if (near && p.vehicle < 0) pose.ground = [&w](float x, float z) { return w.groundAt(x, z, 0.06f); };
        pose.fine = !shadow && near;
        pose.lod = near ? 0 : 1;  // shadows use the same body mesh, so folds don't shadow themselves
        Matrix base = place(px, py, pz, pa);
        if (p.alive && p.vehicle >= 0 && size_t(p.vehicle) < w.vehicles.size()) {
            const Vehicle& v = w.vehicles[size_t(p.vehicle)];
            if (kVehicles[v.kind].armored) continue;  // inside the SUV
            pose.seated = true;
            pose.moving = 0;
            pose.air = 0;
            pose.showGun = p.seat != 0 && w.mode != Mode::Explore;
            pose.driving = p.seat == 0;
            Vector3 so = seatOffset(v.kind, std::max(0, p.seat));
            Matrix vb = place(v.x, v.y, v.z, v.a);
            base = MatrixMultiply(MatrixTranslate(so.x, so.y, so.z), vb);
        }
        float gone = an.deadTime() >= 0 ? sstep(2.0f, Animator::kGone, an.deadTime()) : 0.0f;
        if (gone > 0) base = MatrixMultiply(MatrixScale(1 + 0.15f * gone, 1 - 0.95f * gone, 1 + 0.15f * gone), base);  // melting into light
        drawAstronaut(pose, base);
        if (!shadow && p.alive && pose.spawn >= 0 && p.vehicle < 0 && !(p.id == viewId && camMode == CAM_FIRST)) {
            // the beam it arrived in, and a ring of light where it lands
            float a = pose.spawn, beam = (1 - sstep(0.4f, 1.0f, a)) * sstep(0.0f, 0.08f, a);
            Color tc = pose.team;
            Vector3 g = to3(px, py, pz);
            BeginBlendMode(BLEND_ADDITIVE);
            rlDisableDepthMask();
            gfx.draw(gfx.cylinder, stretch(g, Vector3Add(g, {0, 7, 0}), 0.42f), {tc.r, tc.g, tc.b, (unsigned char)(45 * beam)}, 1);
            gfx.draw(gfx.cylinder, stretch(g, Vector3Add(g, {0, 7, 0}), 0.16f), {255, 255, 255, (unsigned char)(70 * beam)}, 1);
            float ring = sstep(0.45f, 1.0f, a);
            if (ring > 0 && ring < 1) {  // a thin ring of light spreading over the ground
                float r = 0.3f + 1.4f * ring;
                for (int i = 0; i < 28; ++i) {
                    float an = i * 2 * PI / 28;
                    DrawBillboard(camera, gfx.glow, Vector3Add(g, {std::cos(an) * r, 0.08f, std::sin(an) * r}), 0.32f,
                                  {tc.r, tc.g, tc.b, (unsigned char)(230 * (1 - ring))});
                }
            }
            DrawBillboard(camera, gfx.glow, Vector3Add(g, {0, 0.5f, 0}), 1.4f * beam, {tc.r, tc.g, tc.b, (unsigned char)(80 * beam)});
            rlEnableDepthMask();
            EndBlendMode();
        }
        if (!shadow && p.alive && p.flash > 0 && !p.gliding && pose.showGun) {
            float cp = std::cos(p.pitch);
            Vector3 m = to3(p.x + std::cos(p.a) * cp * 0.75f, p.y + std::sin(p.a) * cp * 0.75f, p.z + 0.72f + std::sin(p.pitch) * 0.75f);
            const GunInfo& g = kGuns[p.gun];
            BeginBlendMode(BLEND_ADDITIVE);
            DrawBillboard(camera, gfx.glow, m, 0.6f, Color{g.r, g.g, g.b, 255});
            EndBlendMode();
        }
    }
    if (shadow) return;
    // spawn shields
    BeginBlendMode(BLEND_ALPHA);
    for (const auto& p : w.players)
        if (w.mode != Mode::Explore && p.alive && p.shield > 0 && p.vehicle < 0 && !(p.id == viewId && camMode == CAM_FIRST))
            gfx.draw(gfx.sphereLow, TRS(to3(p.x, p.y, p.z + 0.5f), {0, time, 0}, {0.7f, 0.75f, 0.7f}), {110, 200, 255, 60}, 0.8f);
    EndBlendMode();
}

void SurfaceView::drawEchoes(const World& w, float time) {
    // An echo: a see-through, glowing copy walking the path its player took a
    // few seconds ago. A rewind shows where everyone is about to be pulled back to.
    bool rewind = w.paradox == World::PARA_REWIND;
    float ago = rewind ? World::kRewindBack + std::min(w.paraT, 0.6f) : World::kEchoBack;
    float k = rewind ? sstep(0.0f, 0.4f, w.paraT) * (1 - sstep(0.6f, 1.2f, w.paraT))
                     : std::clamp(std::min(w.paraT, w.paraLen - w.paraT) / 1.0f, 0.0f, 1.0f);
    if (k <= 0 || w.past.empty()) return;
    // the two remembered moments either side of then, to glide between them
    float t = w.clock - ago;
    const World::PastFrame *a = nullptr, *b = nullptr;
    for (const auto& f : w.past) {
        if (f.clock <= t) a = &f;
        else { b = &f; break; }
    }
    if (!a) return;
    if (!b) b = a;
    float u = b->clock > a->clock ? std::clamp((t - a->clock) / (b->clock - a->clock), 0.0f, 1.0f) : 0.0f;
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    for (size_t i = 0; i < a->who.size() && i < b->who.size(); ++i) {
        const World::Past &p0 = a->who[i], &p1 = b->who[i];
        if (!p0.alive || !p1.alive || p0.vehicle >= 0) continue;
        float x = p0.x + (p1.x - p0.x) * u, y = p0.y + (p1.y - p0.y) * u, z = p0.z + (p1.z - p0.z) * u;
        if (Vector3Distance(camera.position, to3(x, y, z + 0.9f)) < 1.6f) continue;  // standing where your eyes are
        float ang = p0.a + wrapAngle(p1.a - p0.a) * u;
        float stride = std::hypot(p1.x - p0.x, p1.y - p0.y) / std::max(0.05f, b->clock - a->clock);
        AstroPose pose;
        pose.time = time + float(i);
        pose.gait = (p0.walk + (p1.walk - p0.walk) * u) * 1.3f;
        pose.moving = std::clamp(stride / 2.5f, 0.0f, 1.0f);
        pose.run = std::clamp((stride - 2) / 2, 0.0f, 1.0f);
        pose.air = std::clamp((z - w.groundAt(x, y)) / 1.0f, 0.0f, 1.0f);
        float flicker = 0.75f + 0.25f * std::sin(time * 23 + float(i) * 1.7f);
        unsigned char lv = (unsigned char)(150 * k * flicker);
        Color glow = rewind ? Color{255, 110, 220, 255} : Color{110, 220, 255, 255};
        pose.suit = {(unsigned char)(glow.r * lv / 255), (unsigned char)(glow.g * lv / 255), (unsigned char)(glow.b * lv / 255), 255};
        pose.team = pose.suit;
        pose.visor = pose.suit;
        pose.suitShine = 0;
        pose.showGun = false;
        drawAstronaut(pose, place(x, y, z, ang));
        DrawBillboard(camera, gfx.glow, to3(x, y, z + 0.9f), 1.6f, Color{glow.r, glow.g, glow.b, (unsigned char)(40 * k)});
    }
    rlEnableDepthMask();
    EndBlendMode();
}

void SurfaceView::drawEffects(const World& w) {
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    for (const auto& e : w.effects) {
        if (e.kind >= FX_ROCK) continue;  // Survival's: drawSurvival
        if (e.kind == FX_DEATH) {  // a short flash where someone went down
            float k = std::clamp((e.ttl - 1.2f) / 0.4f, 0.0f, 1.0f);
            if (k > 0) DrawBillboard(camera, gfx.glow, to3(e.x, e.y, e.z), 2.5f * k + 0.3f, {255, 230, 200, (unsigned char)(220 * k)});
            continue;
        }
        const GunInfo& g = kGuns[std::clamp(e.gun, 0, GUN_SLOTS - 1)];
        Color c{g.r, g.g, g.b, 255};
        if (e.kind == FX_METEOR) {  // a burning piece of rocket falling out of the sky
            float u = std::clamp(1 - e.ttl / 1.1f, 0.0f, 1.0f);
            Vector3 a = to3(e.x0, e.y0, e.z0), b = to3(e.x, e.y, e.z);
            Vector3 head = Vector3Lerp(a, b, u), dir = Vector3Normalize(Vector3Subtract(b, a));
            Vector3 tail = Vector3Subtract(head, Vector3Scale(dir, 7));
            gfx.draw(gfx.cylinder, stretch(tail, head, 0.25f), {255, 120, 40, 150}, 1);
            gfx.draw(gfx.cylinder, stretch(Vector3Subtract(head, Vector3Scale(dir, 2.5f)), head, 0.12f), {255, 230, 160, 255}, 1);
            DrawBillboard(camera, gfx.glow, head, 3.2f, {255, 170, 70, 255});
            rlDrawRenderBatchActive();
            continue;
        }
        if (e.kind == FX_BEAM) {
            float k = std::clamp(e.ttl / 0.25f, 0.0f, 1.0f);
            Vector3 a = to3(e.x0, e.y0, e.z0 - 0.08f), b = to3(e.x, e.y, e.z);
            Color cc = c;
            cc.a = (unsigned char)(255 * k);
            gfx.draw(gfx.cylinder, stretch(a, b, 0.035f * k + 0.01f), cc, 1);
            gfx.draw(gfx.cylinder, stretch(a, b, 0.012f), {255, 255, 255, (unsigned char)(255 * k)}, 1);
            DrawBillboard(camera, gfx.glow, b, 0.8f * k, cc);
        } else {
            float k = std::clamp(e.ttl / 0.6f, 0.0f, 1.0f);
            Vector3 p = to3(e.x, e.y, e.z);
            if (e.kind == FX_IMPLODE) {
                float r = 0.3f + 2.4f * k;
                gfx.draw(gfx.sphereLow, TRS(p, {0, k * 6, 0}, {r, r, r}), {150, 60, 220, (unsigned char)(160 * k)}, 1);
                gfx.draw(gfx.sphereLow, TRS(p, {0, 0, 0}, {r * 1.3f, 0.05f, r * 1.3f}), {200, 120, 255, (unsigned char)(200 * k)}, 1);
                DrawBillboard(camera, gfx.glow, p, 3 * k + 0.5f, {120, 40, 200, 255});
            } else {
                float r = 0.3f + 3.0f * (1 - k);
                gfx.draw(gfx.sphereLow, TRS(p, {0, 0, 0}, {r, r, r}), {255, 150, 50, (unsigned char)(200 * k)}, 1);
                DrawBillboard(camera, gfx.glow, p, r * 3, {255, 200, 120, (unsigned char)(255 * k)});
            }
        }
    }
    rlEnableDepthMask();
    EndBlendMode();
}

void SurfaceView::updateParticles(const World& w, float dt, int viewId, int camMode) {
    puff_ += dt;
    bool emit = puff_ > 1.0f / 40;
    if (emit) puff_ = 0;
    auto add = [&](Vector3 p, Vector3 v, float life, float size, Color c, bool add) {
        if (particles_.size() < 1500) particles_.push_back({p, v, life, life, size, c, add});
    };
    // Someone just went down: oxygen bursts from the suit, sparks, bits of the suit and
    // visor fly, and a puff of dust.
    for (const auto& p : w.players) {
        int id = std::clamp(p.id, 0, World::kMaxPlayers - 1);
        bool justDown = wasAlive_[id] && !p.alive;
        wasAlive_[id] = p.alive;
        if (!justDown) continue;
        auto rnd = [](float a) { return GetRandomValue(-1000, 1000) / 1000.0f * a; };
        Vector3 at = to3(p.x, p.y, p.z + 0.6f);
        Color suit{236, 234, 228, 255}, visor{255, 196, 92, 255};
        if (const ShopItem* it = suitItem(p.suit)) suit = {it->r, it->g, it->b, 255}, visor = {it->vr, it->vg, it->vb, 255};
        Color team = teamColor(w, p);
        for (int i = 0; i < 26; ++i)  // oxygen venting: white vapour
            add(Vector3Add(at, {rnd(0.15f), rnd(0.15f) + 0.2f, rnd(0.15f)}), {rnd(1.6f), 0.6f + rnd(0.8f), rnd(1.6f)}, 1.4f + rnd(0.4f), 0.5f,
                {230, 236, 245, 150}, false);
        for (int i = 0; i < 30; ++i)  // sparks in the team colour
            add(at, {rnd(4.0f), 1.5f + rnd(2.5f), rnd(4.0f)}, 0.6f + rnd(0.2f), 0.12f, team, true);
        for (int i = 0; i < 12; ++i)  // bits of suit and visor
            add(at, {rnd(3.0f), 2.0f + rnd(1.5f), rnd(3.0f)}, 1.0f, 0.09f, i % 3 == 0 ? visor : suit, false);
        for (int i = 0; i < 14; ++i)  // dust kicked up
            add(to3(p.x + rnd(0.4f), p.y + rnd(0.4f), w.groundAt(p.x, p.y) + 0.1f), {rnd(1.2f), 0.4f, rnd(1.2f)}, 1.6f, 0.9f, {170, 110, 80, 110}, false);
    }
    if (emit) {
        for (const auto& p : w.players) {  // a knocked-out body breaks up into motes of light
            const Animator& an = anim_[std::clamp(p.id, 0, World::kMaxPlayers - 1)];
            float dt2 = an.deadTime();
            if (p.alive || dt2 < 1.9f || dt2 > Animator::kGone) continue;
            Color team = teamColor(w, p);
            for (int i = 0; i < 4; ++i) {
                float ox = GetRandomValue(-600, 600) / 1000.0f, oy = GetRandomValue(-600, 600) / 1000.0f;
                add(to3(an.deadX + ox * std::cos(an.deadA), an.deadY + ox * std::sin(an.deadA) + oy * 0.4f, an.deadZ + 0.15f),
                    {0, 1.2f + GetRandomValue(0, 100) / 100.0f, 0}, 0.9f, 0.14f, i % 2 ? team : Color{255, 255, 255, 255}, true);
            }
        }
        for (const auto& p : w.players) {
            if (!p.alive || !p.thrusting || p.vehicle >= 0) continue;
            float bx = p.x - std::cos(p.a) * 0.22f, by = p.y - std::sin(p.a) * 0.22f;
            for (int s = -1; s <= 1; s += 2) {
                Vector3 at = to3(bx - std::sin(p.a) * 0.08f * s, by + std::cos(p.a) * 0.08f * s, p.z + 0.38f);
                add(at, {GetRandomValue(-10, 10) / 60.0f, -2.5f, GetRandomValue(-10, 10) / 60.0f}, 0.35f, 0.35f, {255, 150, 60, 255}, true);
            }
            if (p.z - w.groundAt(p.x, p.y) < 2.0f)  // the jet kicks up dust
                add(to3(p.x, p.y, w.groundAt(p.x, p.y) + 0.1f), {GetRandomValue(-60, 60) / 60.0f, 0.3f, GetRandomValue(-60, 60) / 60.0f},
                    1.2f, 0.8f, {170, 110, 80, 120}, false);
        }
        for (const auto& v : w.vehicles) {
            if (!v.alive) continue;
            const VehicleInfo& vi = kVehicles[v.kind];
            float back = -vi.radius;
            Vector3 at = to3(v.x + std::cos(v.a) * back, v.y + std::sin(v.a) * back, v.z + 0.15f);
            if (!vi.flies && std::fabs(v.speed) > 2)
                add(at, {GetRandomValue(-30, 30) / 60.0f, 0.6f, GetRandomValue(-30, 30) / 60.0f}, 1.4f, 0.7f + std::fabs(v.speed) * 0.05f,
                    {175, 110, 75, 110}, false);
            if (vi.flies && v.driver() >= 0 && v.z - w.groundAt(v.x, v.y) < 3)
                add(to3(v.x, v.y, w.groundAt(v.x, v.y) + 0.1f), {GetRandomValue(-90, 90) / 60.0f, 0.2f, GetRandomValue(-90, 90) / 60.0f},
                    1.0f, 1.0f, {175, 115, 80, 90}, false);
        }
    }
    // Every new shot (the muzzle flash starting again): a flash of light at the
    // muzzle, and where it lands sparks, dust and a mark; then the gun looks'
    // own particles (the Particle maker).
    for (const auto& p : w.players) {
        int id = std::clamp(p.id, 0, World::kMaxPlayers - 1);
        bool shot = p.flash > lastFlash_[id] + 0.01f;
        lastFlash_[id] = p.flash;
        if (!p.alive || p.gliding || w.mode == Mode::Explore) { heldAcc_[id] = 0; continue; }
        float cp = std::cos(p.pitch);
        Vector3 dir = Vector3Normalize(to3(std::cos(p.a) * cp, std::sin(p.a) * cp, std::sin(p.pitch)));
        if (dir.x == 0 && dir.y == 0 && dir.z == 0) continue;
        Vector3 muzzle;
        if (p.id == viewId && camMode == CAM_FIRST) {  // where your own gun is on the screen
            Vector3 fwd = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
            Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, {0, 1, 0}));
            Vector3 up = Vector3CrossProduct(right, fwd);
            muzzle = Vector3Add(camera.position, Vector3Add(Vector3Scale(fwd, 0.75f), Vector3Add(Vector3Scale(right, 0.13f), Vector3Scale(up, -0.1f))));
        } else {
            muzzle = to3(p.x + std::cos(p.a) * cp * 0.75f, p.y + std::sin(p.a) * cp * 0.75f, p.z + 0.72f + std::sin(p.pitch) * 0.75f);
        }
        Vector3 end{};
        bool hit = false;
        if (shot) {
            const float eye = p.z + kEye;
            float range = 80, d = w.castShot(p.x, p.y, eye, p.a, p.pitch, range);
            hit = d < range - 0.1f;
            bool onPlayer = false;
            float dx = std::cos(p.a) * cp, dy = std::sin(p.a) * cp, dz = std::sin(p.pitch);
            for (const auto& q : w.players) {  // the first player in the way
                if (q.id == p.id || !q.alive) continue;
                float ox = q.x - p.x, oy = q.y - p.y, oz = q.z + 0.5f - eye;
                float t = ox * dx + oy * dy + oz * dz;
                if (t <= 0 || t >= d) continue;
                float m2 = ox * ox + oy * oy + oz * oz - t * t;
                if (m2 < 0.45f * 0.45f) d = t, hit = true, onPlayer = true;
            }
            end = to3(p.x + dx * d, p.y + dy * d, eye + dz * d);
            const GunInfo& gi = kGuns[std::clamp(p.gun, 0, GUN_SLOTS - 1)];
            Vector3 gc{gi.r / 255.0f, gi.g / 255.0f, gi.b / 255.0f};
            flashes_.push_back({muzzle, Vector3Lerp(gc, {1.0f, 0.75f, 0.45f}, 0.5f), 5.0f, 2.2f, GetTime(), 0.07f});
            if (hit) shotLanded(w, p.gun, end, dir, onPlayer);
        }
        const GunLook* look = gunLookFor(p.gunLook);
        if (!look || !look->fx.any()) continue;
        if (shot) emitGunShot(look->fx, muzzle, end, hit, particles_);
        emitGunHeld(look->fx, muzzle, dir, dt, heldAcc_[id], particles_);
    }
    // For testing (MARTIAN_SEAS_FXTEST=1): every few seconds, shots into what is in
    // front of you and a blast a few metres ahead.
    static const bool fxTest = std::getenv("MARTIAN_SEAS_FXTEST") != nullptr;
    if (fxTest && viewId >= 0 && size_t(viewId) < w.players.size()) {
        static double next = 0;
        const Player& me = w.players[size_t(viewId)];
        if (me.alive && GetTime() > next) {
            next = GetTime() + 2.5;
            float eye = me.z + kEye;
            for (int k = 0; k < 6; ++k) {
                float a = me.a + (k - 2.5f) * 0.06f, pt = me.pitch - 0.05f * float(k % 3);
                float d = w.castShot(me.x, me.y, eye, a, pt, 40);
                Vector3 dir = Vector3Normalize(to3(std::cos(a) * std::cos(pt), std::sin(a) * std::cos(pt), std::sin(pt)));
                if (d < 39.9f) shotLanded(w, me.gun, to3(me.x + std::cos(a) * std::cos(pt) * d, me.y + std::sin(a) * std::cos(pt) * d, eye + std::sin(pt) * d), dir, false);
            }
            float bx = me.x + std::cos(me.a + 0.4f) * 5, by = me.y + std::sin(me.a + 0.4f) * 5;
            Vector3 at = to3(bx, by, w.terrain(bx, by) + 0.1f);
            scorches_.push_back({at, 1.5f, GetTime()});
            blastFx(at, false);
        }
    }
    // smoke still curling up from fresh blasts
    if (emit)
        for (const Scorch& sc : scorches_) {
            float age = float(GetTime() - sc.born);
            if (age > 12 || GetRandomValue(0, 99) > int(30 * (1 - age / 12))) continue;
            float r = sc.radius * 0.5f;
            add(Vector3Add(sc.at, {GetRandomValue(-100, 100) / 100.0f * r, 0.2f, GetRandomValue(-100, 100) / 100.0f * r}),
                {GetRandomValue(-20, 20) / 100.0f, 0.5f + GetRandomValue(0, 40) / 100.0f, GetRandomValue(-20, 20) / 100.0f}, 5.0f, 1.6f,
                {58, 50, 46, 95}, false);
            particles_.back().grav = -0.12f;
            particles_.back().drag = 0.5f;
        }
    stepParticles(particles_, dt);
}

void SurfaceView::drawParticles() { drawParticleList(particles_, camera); }

// A shot landed: sparks fly off, a little dust puffs up, the spot lights up for
// a moment and, on a wall or the ground, it leaves a mark.
void SurfaceView::shotLanded(const World& w, int gun, Vector3 end, Vector3 dir, bool onPlayer) {
    const GunInfo& gi = kGuns[std::clamp(gun, 0, GUN_SLOTS - 1)];
    if (gi.blast > 0) return;  // the blast does its own
    auto rnd = [](float a) { return GetRandomValue(-1000, 1000) / 1000.0f * a; };
    Vector3 gc{gi.r / 255.0f, gi.g / 255.0f, gi.b / 255.0f};
    Vector3 n{0, 1, 0};
    float ex = end.x, ey = end.z, ground = w.groundAt(ex, ey);
    if (end.y - ground > 0.12f) {  // a wall: which face it went into
        float px = ex - dir.x * 0.25f, py = ey - dir.z * 0.25f, qx = ex + dir.x * 0.25f, qy = ey + dir.z * 0.25f;
        if (w.solid(qx, qy) && std::floor(px) != std::floor(qx) && std::floor(py) == std::floor(qy)) n = {dir.x > 0 ? -1.0f : 1.0f, 0, 0};
        else if (w.solid(qx, qy) && std::floor(py) != std::floor(qy)) n = {0, 0, dir.z > 0 ? -1.0f : 1.0f};
        else n = Vector3Negate(dir);
    }
    flashes_.push_back({Vector3Add(end, Vector3Scale(n, 0.2f)), Vector3Lerp(gc, {1, 0.85f, 0.6f}, 0.4f), 3.0f, 1.2f, GetTime(), 0.1f});
    auto add = [&](Vector3 p, Vector3 v, float life, float size, Color c, bool glow, float grav, float drag) {
        if (particles_.size() < 1500) particles_.push_back({p, v, life, life, size, c, glow, {0, 0, 0, 0}, grav, drag});
    };
    Vector3 bounce = Vector3Subtract(dir, Vector3Scale(n, 2 * Vector3DotProduct(dir, n)));
    int sparks = onPlayer ? 4 : 9;
    for (int i = 0; i < sparks; ++i)
        add(end, Vector3Add(Vector3Scale(bounce, 2.5f + rnd(1.5f)), {rnd(1.8f), rnd(1.5f) + 0.8f, rnd(1.8f)}), 0.3f + rnd(0.12f), 0.07f,
            {255, 225, 160, 255}, true, 3.7f, 0.6f);
    if (onPlayer) return;
    Color dust = w.solid(ex + dir.x * 0.25f, ey + dir.z * 0.25f) ? Color{150, 140, 130, 120} : Color{170, 112, 78, 120};
    for (int i = 0; i < 3; ++i)
        add(Vector3Add(end, Vector3Scale(n, 0.05f)), Vector3Add(Vector3Scale(n, 0.5f), {rnd(0.3f), 0.2f, rnd(0.3f)}), 0.9f, 0.3f, dust, false, -0.1f, 1.2f);
    if (gi.laser) return;  // lasers scorch nothing small
    decals_.push_back({Vector3Add(end, Vector3Scale(n, 0.004f)), n, 0.03f + GetRandomValue(0, 100) / 100.0f * 0.025f, GetTime()});
    if (decals_.size() > 96) decals_.erase(decals_.begin());
}

// A blast: a ball of fire, a shower of sparks, then a column of smoke (kept up by
// the scorch it leaves, see updateParticles) and a bright flash of light.
void SurfaceView::blastFx(Vector3 at, bool big) {
    auto rnd = [](float a) { return GetRandomValue(-1000, 1000) / 1000.0f * a; };
    float s = big ? 2.2f : 1.0f;
    auto add = [&](Vector3 p, Vector3 v, float life, float size, Color c, Color c2, bool glow, float grav, float drag) {
        if (particles_.size() < 1500) particles_.push_back({p, v, life, life, size, c, glow, c2, grav, drag});
    };
    for (int i = 0; i < int(14 * s); ++i)  // fire
        add(Vector3Add(at, {rnd(0.3f * s), 0.3f, rnd(0.3f * s)}), {rnd(3.0f * s), 1.0f + rnd(2.0f), rnd(3.0f * s)}, 0.45f + rnd(0.15f), 1.3f * s,
            {255, 190, 90, 255}, {200, 60, 20, 255}, true, -1.0f, 2.5f);
    for (int i = 0; i < int(36 * s); ++i)  // sparks
        add(at, {rnd(7.0f * s), 2.5f + rnd(3.0f) * s, rnd(7.0f * s)}, 0.8f + rnd(0.5f), 0.08f, {255, 230, 170, 255}, {255, 120, 40, 255}, true, 3.7f,
            0.35f);
    for (int i = 0; i < int(12 * s); ++i)  // the first thick smoke
        add(Vector3Add(at, {rnd(0.6f * s), 0.4f, rnd(0.6f * s)}), {rnd(1.2f), 0.8f + rnd(0.5f), rnd(1.2f)}, 3.5f + rnd(1.0f), 1.8f * s,
            {70, 60, 54, 150}, {0, 0, 0, 0}, false, -0.15f, 0.7f);
    flashes_.push_back({Vector3Add(at, {0, 1.0f, 0}), {1.0f, 0.62f, 0.3f}, 14.0f * (big ? 1.8f : 1.0f), 4.0f, GetTime(), 0.7f});
}

// Up to 32 lights this frame, the ones that matter most where you are: flashes,
// beams, blasts, jets and, after dark, the windows near you.
void SurfaceView::gatherLights(const World& w) {
    struct C { float score; Vector4 pos, col; };
    std::vector<C> cs;
    Vector3 cam = camera.position;
    auto add = [&](Vector3 p, Vector3 c, float r, float k) {
        if (k <= 0.01f) return;
        float d = Vector3Distance(p, cam);
        if (d > r + 70) return;
        cs.push_back({k * r / (1 + d * 0.15f), {p.x, p.y, p.z, r}, {c.x, c.y, c.z, k}});
    };
    double now = GetTime();
    static const float slow = std::getenv("MARTIAN_SEAS_FXTEST") ? 40.0f : 1.0f;  // testing on a slow machine: flashes linger
    flashes_.erase(std::remove_if(flashes_.begin(), flashes_.end(), [&](const Flash& f) { return now - f.born > f.dur * slow; }), flashes_.end());
    for (const Flash& f : flashes_) add(f.p, f.col, f.r, f.k * (1 - float(now - f.born) / (f.dur * slow)));
    for (const Effect& e : w.effects) {
        const GunInfo& gi = kGuns[std::clamp(e.gun, 0, GUN_SLOTS - 1)];
        Vector3 gc{gi.r / 255.0f, gi.g / 255.0f, gi.b / 255.0f};
        if (e.kind == FX_BEAM) add(to3(e.x, e.y, e.z), gc, 3.5f, 2.0f * e.ttl / 0.25f);
        else if (e.kind == FX_IMPACT) add(to3(e.x, e.y, e.z + 2), {1.0f, 0.5f, 0.2f}, 28, 6 * std::min(1.0f, e.ttl / 3));
        else if (e.kind == FX_IMPLODE) add(to3(e.x, e.y, e.z), {0.6f, 0.35f, 1.0f}, 8, 3 * std::min(1.0f, e.ttl / 0.4f));
    }
    for (const auto& p : w.players)
        if (p.alive && p.thrusting && p.vehicle < 0) add(to3(p.x, p.y, p.z + 0.15f), {1.0f, 0.55f, 0.25f}, 4, 1.5f);
    float dusk = std::max(light.night, storm_ * 0.6f);
    if (dusk > 0.05f)
        for (const Vector3& wl : windowLights_) add(wl, {1.0f, 0.78f, 0.5f}, 4.5f, 0.9f * dusk);
    std::sort(cs.begin(), cs.end(), [](const C& a, const C& b) { return a.score > b.score; });
    Vector4 pos[32], col[32];
    int n = std::min<int>(32, int(cs.size()));
    for (int i = 0; i < n; ++i) pos[i] = cs[size_t(i)].pos, col[i] = cs[size_t(i)].col;
    gfx.setPointLights(pos, col, n);
}

// Bullet marks: a dark pit with a faint sooty ring, fading after half a minute.
void SurfaceView::drawDecals() {
    double now = GetTime();
    decals_.erase(std::remove_if(decals_.begin(), decals_.end(), [&](const Decal& d) { return now - d.born > 40; }), decals_.end());
    if (decals_.empty()) return;
    BeginBlendMode(BLEND_ALPHA);
    rlDisableDepthMask();
    for (const Decal& d : decals_) {
        float a = 1 - smooth(28, 40, float(now - d.born));
        gfx.draw(gfx.cylinder, stretch(Vector3Subtract(d.p, Vector3Scale(d.n, 0.003f)), Vector3Add(d.p, Vector3Scale(d.n, 0.002f)), d.size * 2.4f),
                 {35, 28, 24, (unsigned char)(70 * a)}, 0, 0.05f);
        gfx.draw(gfx.cylinder, stretch(Vector3Subtract(d.p, Vector3Scale(d.n, 0.003f)), Vector3Add(d.p, Vector3Scale(d.n, 0.004f)), d.size),
                 {22, 18, 16, (unsigned char)(230 * a)}, 0, 0.05f);
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    EndBlendMode();
}

void SurfaceView::drawViewModel(const World& w, int viewId, float time) {
    const Player& p = w.players[size_t(viewId)];
    if (!p.alive || p.gliding || w.mode == Mode::Explore) return;
    if (p.vehicle >= 0 && p.seat == 0) return;  // hands on the wheel
    gfx.clearDepth();  // the gun is never inside a wall
    Vector3 fwd = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, {0, 1, 0}));
    Vector3 up = Vector3CrossProduct(right, fwd);
    float bob = std::sin(p.walk * 3) * 0.012f, sway = std::cos(p.walk * 1.5f) * 0.01f;
    float recoil = p.flash > 0 ? p.flash * 0.6f : 0;
    {  // weight: turning leaves the gun a touch behind, then it catches up
        static float lastYaw = 0, lastPitch = 0, lagX = 0, lagY = 0;
        static bool seen = false;
        float dt = std::clamp(GetFrameTime(), 0.001f, 0.1f);
        float yaw = std::atan2(fwd.z, fwd.x), pitch = std::asin(std::clamp(fwd.y, -1.0f, 1.0f));
        float dy = seen ? wrapAngle(yaw - lastYaw) : 0.0f, dp = seen ? pitch - lastPitch : 0.0f;
        seen = true;
        lastYaw = yaw, lastPitch = pitch;
        float k = 1 - std::exp(-dt / 0.09f);
        lagX += (std::clamp(-dy / dt * 0.006f, -0.05f, 0.05f) - lagX) * k;
        lagY += (std::clamp(-dp / dt * 0.006f, -0.04f, 0.04f) - lagY) * k;
        sway += lagX;
        bob += lagY;
    }
    float jab = p.meleeT > 0 ? std::sin(PI * std::clamp(1 - p.meleeT / 0.35f, 0.0f, 1.0f)) : 0.0f;  // melee: thrust the gun
    Vector3 at = camera.position;
    at = Vector3Add(at, Vector3Scale(fwd, 0.3f - recoil * 0.5f + 0.18f * jab));
    at = Vector3Add(at, Vector3Scale(right, -0.08f * jab));
    at = Vector3Add(at, Vector3Scale(right, 0.19f + sway));
    at = Vector3Add(at, Vector3Scale(up, -0.17f + bob + recoil * 0.1f));
    Matrix m = MatrixMultiply(MatrixScale(0.48f, 0.48f, 0.48f), basisMatrix(at, fwd, up, right));
    Matrix gunM = MatrixMultiply(MatrixRotateZ(recoil * 1.5f - 0.5f * jab), MatrixMultiply(MatrixRotateY(0.6f * jab), m));
    const GunLook* look = gunLookFor(p.gunLook);
    const AnimClip* clip = gunClipNow(look, p.gunAnim, p.gunAnimT);  // a gun look's Fire, Equip, Reload or Inspect
    if (clip) gunM = MatrixMultiply(gunClipMatrix(clip, p.gunAnimT), gunM);
    setGunMag(clip ? clip->value(CH_MAG, p.gunAnimT) : 0.0f);
    drawGunModel(p.gun, gunM, time, p.flash, p.gunSkin, look);
    setGunMag(0);
    // gloved hand on the grip, sleeve going back
    Color tc = teamColor(w, p);
    // gloved hand round the grip, sleeve going back
    drawGlove(MatrixMultiply(TRS({-0.04f, 0.02f, 0.0f}, {0, 0, -0.25f}, {1.7f, 1.7f, 1.7f}), gunM), tc);
    Color sleeve{236, 234, 228, 255};
    if (const ShopItem* worn = suitItem(p.suit)) sleeve = worn->aa ? Color{worn->ar, worn->ag, worn->ab, 255} : Color{worn->r, worn->g, worn->b, 255};
    gfx.draw(gfx.capsule, MatrixMultiply(TRS({-0.27f, -0.02f, 0.02f}, {0, 0.1f, 0.15f - PI / 2}, {0.12f, 0.42f, 0.12f}), gunM), sleeve);
    gfx.draw(gfx.torus, MatrixMultiply(TRS({-0.07f, 0.0f, 0.02f}, {0, 0.1f, 0.15f - PI / 2}, {0.13f, 0.03f / 0.2f, 0.13f}), gunM), tc, 0, 0.5f);
}

void SurfaceView::drawSolids(const World& w, int viewId, int camMode, float time, bool shadow) {
    if (!shadow)
        for (auto& g : ground_) gfx.drawGround(g, look.alienGround ? gfx.alien : look.iceGround ? gfx.ice : gfx.sand);
    Color rt = look.rockTint;
    Color border{(unsigned char)(rt.r * 220 / 255), (unsigned char)(rt.g * 205 / 255), (unsigned char)(rt.b * 200 / 255), 255};
    for (int c : {METAL, CLIFF, BORDER})
        if (hasWalls_[c]) gfx.drawTextured(walls_[c], MatrixIdentity(), c == METAL ? gfx.metal : gfx.cliff, c == BORDER ? border : c == CLIFF ? rt : WHITE);
    if (hasWalls_[TOWER]) gfx.drawTextured(walls_[TOWER], MatrixIdentity(), gfx.metal, {196, 186, 176, 255});
    if (hasWalls_[SKYSCRAPER]) gfx.drawTextured(walls_[SKYSCRAPER], MatrixIdentity(), gfx.metal, {150, 162, 186, 255});
    if (hasWalls_[kLitWindows])  // the colony's lights: brighter as the day fades (and in a storm)
        gfx.drawTextured(walls_[kLitWindows], MatrixIdentity(), gfx.white, {255, 214, 150, 255},
                         0.85f + 2.6f * std::max(light.night, storm_ * 0.6f));
    if (hasWalls_[kDarkWindows]) gfx.drawTextured(walls_[kDarkWindows], MatrixIdentity(), gfx.white, {34, 46, 62, 255}, 0.0f);
    if (!w.decor.empty()) drawDecor(w, time, shadow);
    for (auto& b : boulders_)
        gfx.drawTextured(boulderMeshes_[size_t(b.mesh)], TRS({b.x, b.ground + b.sy * 0.56f, b.y}, {0, b.rot, 0}, {b.sx, b.sy, b.sz}), gfx.rock, rt);
    if (hasDebris_) gfx.drawTextured(debris_, MatrixIdentity(), gfx.rock, rt);

    for (const auto& l : w.landmarks) drawLandmark(l.kind, place(l.x, l.y, w.terrain(l.x, l.y), hash2(int(l.x), int(l.y)) * 6.28f), time);
    for (const auto& pk : w.pickups)
        if (pk.timer <= 0) drawPickup(pk.gun, place(pk.x, pk.y, w.terrain(pk.x, pk.y), 0), time);
    for (const auto& d : w.drops)  // what fallen players left; blinks out at the end
        if (d.ttl > 3 || std::sin(time * 14) > 0)
            drawDrop(d.kind, place(d.x, d.y, w.terrain(d.x, d.y), d.x * 3), time + d.x, std::min(1.0f, (World::kDropLife - d.ttl) * 4 + 0.2f));
    for (const auto& pc : w.pieces) {  // placed barricades: they face the one who put them up
        float x = pc.x + 0.5f, y = pc.y + 0.5f, a = pc.side ? PI / 2 : 0;
        if (pc.ttl > 3 || std::sin(time * 14) > 0)
            drawPiece(place(x, y, w.terrain(x, y), a), {pc.r, pc.g, pc.b, 255}, (World::kPieceLife - pc.ttl) * 3 + 0.1f);
    }
    if (w.mode == Mode::Survival) drawPumps(w, time);
    if (w.mode == Mode::Hill && !shadow) {  // the hill: a glowing ring and a beacon
        float gz = w.terrain(w.hillX, w.hillY);
        Vector3 c{w.hillX, gz + 0.05f, w.hillY};
        float pulse = 0.5f + 0.5f * std::sin(time * 2);
        gfx.draw(gfx.torus, TRS(c, {0, time * 0.2f, 0}, {World::kHillRadius, 0.03f / 0.2f, World::kHillRadius}), {255, 200, 80, 255}, 0.6f + 0.4f * pulse);
        gfx.draw(gfx.cylinder, TRS(Vector3Add(c, {0, 0.4f, 0}), {0, 0, 0}, {0.08f, 0.8f, 0.08f}), {90, 90, 96, 255}, 0, 0.5f);
        gfx.draw(gfx.cubeSoft, TRS(Vector3Add(c, {0.22f, 0.7f, 0}), {0, std::sin(time * 3) * 0.3f, 0}, {0.4f, 0.24f, 0.02f}), {255, 200, 80, 255}, 0.3f);
    }
    for (const auto& g : w.grenades) {  // a dark shell with a light that blinks faster as the fuse runs down
        Vector3 c{g.x, g.z, g.y};
        float spin = time * 9;
        gfx.draw(gfx.sphere, TRS(c, {spin, spin * 0.7f, 0}, {0.11f, 0.13f, 0.11f}), {70, 78, 62, 255}, 0, 0.35f);
        gfx.draw(gfx.cylinder, TRS(Vector3Add(c, {0, 0.12f, 0}), {0, 0, 0}, {0.04f, 0.05f, 0.04f}), {150, 150, 140, 255}, 0, 0.5f);
        if (!shadow) {
            float rate = g.fuse < 0.8f ? 14.0f : 5.0f;
            bool on = std::sin(time * rate) > 0;
            gfx.draw(gfx.sphere, TRS(Vector3Add(c, {0, 0.16f, 0}), {0, 0, 0}, {0.03f, 0.03f, 0.03f}), on ? Color{255, 60, 40, 255} : Color{90, 30, 25, 255},
                     on ? 1.0f : 0.0f);
        }
    }
    const Player& viewer = w.players[size_t(viewId)];
    for (const auto& v : w.vehicles) {
        if (!v.alive && v.respawn <= 12) continue;
        Matrix vm = place(v.x, v.y, v.z, v.a);
        if (!shadow && camMode == CAM_FIRST && viewer.vehicle == v.id && kVehicles[v.kind].armored) {
            // from the driver's seat you see the bonnet through the windscreen
            gfx.draw(gfx.cubeSoft, MatrixMultiply(TRS({0.75f, 0.7f, 0}, {0, 0, -0.08f}, {0.6f, 0.08f, 1.05f}), vm), {kVehicles[v.kind].r, kVehicles[v.kind].g, kVehicles[v.kind].b, 255});
            continue;
        }
        drawVehicle(v, vm, time, !v.alive);
    }
    for (const auto& h : w.helpers) {
        if (h.owner < 0 || size_t(h.owner) >= w.players.size()) continue;
        drawRoverBot(place(h.x, h.y, h.z, h.a), wrapAngle(h.turret - h.a), h.wheel, h.flash, h.hp / World::kHelperHp,
                     teamColor(w, w.players[size_t(h.owner)]), time);
    }
    drawPlayers(w, viewId, camMode, time, shadow);

}

void SurfaceView::updateScorches(const World& w) {
    const double now = GetTime(), life = 90;
    for (const Effect& e : w.effects) {
        if (e.kind != FX_BLAST && e.kind != FX_IMPACT) continue;
        float ground = w.terrain(e.x, e.y);
        Vector3 at = to3(e.x, e.y, std::min(e.z, ground + 0.15f));
        bool known = false;
        for (const Scorch& s : scorches_)
            if (now - s.born < 2.0 && Vector3Distance(s.at, at) < 0.4f) known = true;
        if (!known) {
            scorches_.push_back({at, e.kind == FX_IMPACT ? 3.2f : e.gun == GUN_REGOLITH ? 1.1f : 1.5f, now});
            blastFx(at, e.kind == FX_IMPACT);
        }
    }
    scorches_.erase(std::remove_if(scorches_.begin(), scorches_.end(), [&](const Scorch& s) { return now - s.born > life; }), scorches_.end());
    if (scorches_.size() > 16) scorches_.erase(scorches_.begin(), scorches_.end() - 16);
    Vector4 at[16];
    float k[16];
    int n = 0;
    for (const Scorch& s : scorches_) {
        at[n] = {s.at.x, s.at.y, s.at.z, s.radius};
        float age = float(now - s.born);
        k[n++] = std::min(1.0f, age * 6) * (1 - smooth(float(life) * 0.6f, float(life), age));
    }
    gfx.setScorches(at, k, n);
}

void SurfaceView::render(const World& w, int viewId, int camMode, float yaw, float pitch, float time, float dt) {
    if (!built) build(w);
    orbitYaw += dt * 0.35f;
    setLight(w);
    computeCamera(w, viewId, camMode, yaw, pitch, time);
    if (w.doomT >= 0) {  // the ground shakes: a rumble at lift-off, a quake once Mars breaks up
        float d = w.doomT, B = World::kDoomBlow;
        float amp = d < B ? 0.015f * std::min(1.0f, d / 3) : 0.05f + 0.16f * std::min(1.0f, (d - B) / (World::kDoomEnd - B));
        if (d > B && d < B + 1.5f) amp += 0.25f * (1 - (d - B) / 1.5f);  // the shock wave
        Vector3 off{amp * std::sin(time * 37.0f), amp * 0.7f * std::sin(time * 43.0f + 1.3f), amp * std::sin(time * 31.0f + 2.1f)};
        camera.position = Vector3Add(camera.position, off);
        camera.target = Vector3Add(camera.target, Vector3Scale(off, 0.5f));
    }
    updateParticles(w, dt, viewId, camMode);
    for (const auto& p : w.players)  // stopped in time: stopped mid-stride too
        if (!w.frozen(p)) anim_[std::clamp(p.id, 0, World::kMaxPlayers - 1)].update(p, w.groundAt(p.x, p.y), dt);

    // Sun shadows over the area around you (a little ahead of where you look).
    {
        const Player& me = w.players[size_t(viewId)];
        Vector3 focus = to3(me.x, me.y, me.z);
        Vector3 look = Vector3Subtract(camera.target, camera.position);
        look.y = 0;
        if (Vector3Length(look) > 1e-3f) focus = Vector3Add(focus, Vector3Scale(Vector3Normalize(look), camMode == CAM_TOP ? 0.0f : 12.0f));
        gfx.beginShadow(light, focus, 48);  // the wide map, reaching far
        if (gfx.shadowPass) drawSolids(w, viewId, camMode, time, true);
        gfx.endShadow();
        // and a small sharp one right around you, where crisp contact shadows show most
        Vector3 nearFocus = to3(me.x, me.y, me.z);
        if (Vector3Length(look) > 1e-3f) nearFocus = Vector3Add(nearFocus, Vector3Scale(Vector3Normalize(look), camMode == CAM_TOP ? 0.0f : 4.0f));
        gfx.beginShadow(light, nearFocus, 9, 1);
        if (gfx.shadowPass) drawSolids(w, viewId, camMode, time, true);
        gfx.endShadow();
    }

    gfx.updateSky(light);  // the physically based sky: sets the sun, sky, haze and ambient colours
    updateScorches(w);
    gatherLights(w);
    gfx.beginScene(BLACK);
    rlSetClipPlanes(0.04, 1500);
    BeginMode3D(camera);
    gfx.taaJitter(camera);
    gfx.applyLight(light, camera.position);
    gfx.setGround(groundTex_, groundSize_);
    gfx.drawSky(camera.position, light);
    Vector3 sunDir = light.sunDir;
    drawSkyBodies(w, time);
    (void)sunDir;

    {  // light shafts through the dust and ambient occlusion, worked out in present()
        Vector3 toSun = Vector3Normalize(Vector3Negate(Vector3Length(light.skySun) > 0 ? light.skySun : light.sunDir));
        float dust = std::clamp(light.fogDensity * 40, 0.25f, 1.0f) * (1 - light.night) * std::clamp(toSun.y * 4 + 0.6f, 0.0f, 1.0f);
        Vector3 rays = Vector3Scale(light.sunColor, 0.55f * dust);
        if (w.doomT >= 0) rays = Vector3Scale(rays, 1.6f);
        float airDust = std::clamp(light.fogDensity * 30, 0.0f, 1.0f) * (1 - 0.6f * light.night);
        if (w.doomT >= 0) airDust = std::min(1.0f, airDust + 0.4f);
        gfx.setPostView(camera, toSun, rays, 0.04f, 1500, true, airDust);
    }
    drawSolids(w, viewId, camMode, time, false);
    drawDecals();
    const float sea = std::max(waterLevel_, w.seaNow());  // a time paradox can bring the old seas back
    bool reflective = sea > -1e8f || look.iceGround;
    if (reflective) gfx.copyScene();  // reflections pick their colours from this frame
    if (look.iceGround) {  // polished ice gives back the rocks, the bases and the sky
        BeginBlendMode(BLEND_ADDITIVE);
        rlDisableDepthMask();
        for (auto& g : ground_) gfx.drawReflective(g, MatrixIdentity(), WHITE, 1, 0.8f, time);
        rlEnableDepthMask();
        EndBlendMode();
    }
    if (sea > -1e8f) {  // shallow seas, rippled and mirroring the shore
        rlDisableBackfaceCulling();
        BeginBlendMode(BLEND_ALPHA);
        float ripple = 0.03f * std::sin(time * 0.8f);
        // the colour the water turns with depth (and, without effects, its see-through colour)
        Color water = sea > waterLevel_ ? Color{30, 92, 150, 190} : Color{40, 122, 132, 175};  // the ancient seas run deeper and bluer
        gfx.drawReflective(gfx.sharpCube, TRS({w.W * 0.5f, sea + ripple, w.H * 0.5f}, {0, 0, 0}, {w.W + 240.0f, 0.01f, w.H + 240.0f}),
                           water, 0, 1.0f, time);
        EndBlendMode();
        rlEnableBackfaceCulling();
    }

    if (storm_ > 0.02f) drawStormDust(time);

    // glass last, see-through from both sides
    if (hasWalls_[GLASS]) {
        rlDisableBackfaceCulling();
        BeginBlendMode(BLEND_ALPHA);
        gfx.drawTextured(walls_[GLASS], MatrixIdentity(), gfx.glass, WHITE, 0.1f);
        drawDomes(w);
        EndBlendMode();
        rlEnableBackfaceCulling();
    }
    drawEffects(w);
    drawParticles();
    if (w.paradox == World::PARA_ECHO || w.paradox == World::PARA_REWIND) drawEchoes(w, time);
    if (w.doomT >= 0) drawDoom(w, time);
    drawSurvival(w, time);
    if (w.globe.style == STYLE_LAVA) {  // lava shows through cracks in the basalt
        BeginBlendMode(BLEND_ADDITIVE);
        rlDisableDepthMask();
        drawCracks(w, 0.75f + 0.05f * std::sin(time * 1.3f), 22, w.globe.seed ^ w.seed);
        rlEnableDepthMask();
        EndBlendMode();
    }
    if (camMode == CAM_FIRST) drawViewModel(w, viewId, time);
    EndMode3D();
    gfx.endScene();
}

// ===========================================================================
// Space
// ===========================================================================
namespace {

struct Palette { Color a, b, c; };

Color mixC(Color a, Color b, float t) { return lerpC(a, b, t); }

Texture2D planetTexture(int style, uint32_t seed) {
    const int W = 512, H = 256;
    Rng r(seed);
    auto rc = [&](int lo, int hi) { return (unsigned char)r.range(lo, hi); };
    Palette pal{{rc(150, 240), rc(100, 220), rc(60, 200), 255}, {rc(60, 200), rc(50, 160), rc(40, 160), 255},
                {rc(180, 255), rc(170, 250), rc(150, 240), 255}};
    float off = float(seed % 1000);
    Image img = GenImageColor(W, H, BLACK);
    Color* px = (Color*)img.data;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            Vector3 n = sphereDir((x + 0.5f) / W, (y + 0.5f) / H);
            Vector3 q = Vector3Add(n, {off, off * 0.7f, off * 0.3f});
            float lat = std::asin(std::clamp(n.y, -1.0f, 1.0f));
            Color c;
            switch (style) {
                case STYLE_GAS: {
                    float turb = fbm3(Vector3Scale(q, 3), 5);
                    float band = 0.5f + 0.5f * std::sin(lat * 14 + turb * 5);
                    float band2 = 0.5f + 0.5f * std::sin(lat * 31 + turb * 3);
                    c = mixC(mixC(pal.a, pal.b, band), pal.c, band2 * 0.35f);
                    // a great storm
                    float sd = Vector3Distance(n, Vector3Normalize({0.7f, -0.35f, 0.6f}));
                    if (sd < 0.22f) c = mixC(c, {220, 120, 80, 255}, (1 - sd / 0.22f) * (0.6f + 0.4f * turb));
                    break;
                }
                case STYLE_ICE: {
                    float h = fbm3(Vector3Scale(q, 4), 5);
                    c = mixC({170, 200, 225, 255}, {245, 250, 255, 255}, h);
                    float crack = std::fabs(fbm3(Vector3Scale(q, 7), 4) - 0.5f);
                    if (crack < 0.018f) c = {90, 140, 190, 255};
                    break;
                }
                case STYLE_LAVA: {
                    float h = fbm3(Vector3Scale(q, 4), 5);
                    c = mixC({28, 22, 22, 255}, {70, 55, 50, 255}, h);
                    float vein = std::fabs(fbm3(Vector3Scale(q, 5), 4) - 0.5f);
                    if (vein < 0.035f) c = mixC({255, 220, 90, 255}, {230, 70, 20, 255}, vein / 0.035f);
                    break;
                }
                case STYLE_OCEAN: {
                    float h = fbm3(Vector3Scale(q, 2.5f), 6);
                    if (h > 0.56f) c = mixC({70, 120, 50, 255}, {150, 120, 80, 255}, (h - 0.56f) * 5);
                    else c = mixC({10, 30, 90, 255}, {30, 90, 160, 255}, h / 0.56f);
                    if (std::fabs(lat) > 1.2f + 0.1f * fbm3(Vector3Scale(q, 6), 2)) c = {235, 240, 245, 255};
                    float cloud = fbm3(Vector3Add(Vector3Scale(q, 5), {50, 0, 0}), 5);
                    if (cloud > 0.55f) c = mixC(c, WHITE, std::min(1.0f, (cloud - 0.55f) * 5));
                    break;
                }
                default: {  // rocky
                    float h = fbm3(Vector3Scale(q, 4), 6);
                    c = mixC(mixC(pal.b, {90, 85, 80, 255}, 0.5f), mixC(pal.a, {200, 190, 175, 255}, 0.4f), h);
                    float cr = fbm3(Vector3Scale(q, 12), 2);
                    if (cr > 0.66f) c = mixC(c, BLACK, 0.3f);
                    break;
                }
            }
            px[y * W + x] = c;
        }
    return finishTexture(img, true);
}

Vector3 atmoColor(const Body& b) {
    switch (b.style) {
        case STYLE_GAS: return {0.9f, 0.75f, 0.55f};
        case STYLE_ICE: return {0.6f, 0.8f, 1.0f};
        case STYLE_LAVA: return {1.0f, 0.4f, 0.1f};
        case STYLE_OCEAN: return {0.4f, 0.65f, 1.0f};
        default: return {0.6f, 0.5f, 0.4f};
    }
}

Vector3 v3(V3 a) { return {a.x, a.y, a.z}; }

}  // namespace

// ---------------------------------------------------------------------------
// Survival
// ---------------------------------------------------------------------------
void SurfaceView::drawDecor(const World& w, float time, bool shadow) {
    const Color steel{70, 72, 78, 255};
    float night = light.night;
    for (const auto& d : w.decor) {
        float g = w.terrain(d.x, d.y);
        switch (d.kind) {
            case DEC_LAMP: {  // a street lamp: a pole, an arm and a warm light
                Vector3 b{d.x, g, d.y}, top{d.x, g + 2.6f, d.y};
                gfx.draw(gfx.cylinder, stretch(b, top, 0.055f), steel, 0, 0.5f);
                gfx.draw(gfx.cylinder, stretch(top, Vector3Add(top, {0.55f, 0.05f, 0}), 0.035f), steel, 0, 0.5f);
                Vector3 head = Vector3Add(top, {0.55f, -0.05f, 0});
                gfx.draw(gfx.cubeSoft, TRS(head, {0, 0, 0}, {0.3f, 0.08f, 0.18f}), {255, 226, 170, 255}, 0.95f);
                if (!shadow) {
                    BeginBlendMode(BLEND_ADDITIVE);
                    rlDisableDepthMask();
                    DrawBillboard(camera, gfx.glow, Vector3Add(head, {0, -0.1f, 0}), 1.2f + 2.5f * night, {255, 200, 130, (unsigned char)(60 + 150 * night)});
                    rlDrawRenderBatchActive();
                    rlEnableDepthMask();
                    EndBlendMode();
                }
                break;
            }
            case DEC_PAD: {  // a landing pad: a dark disc, a yellow ring and an H
                Vector3 c{d.x, g, d.y};
                gfx.draw(gfx.cylinder, TRS(Vector3Add(c, {0, -0.05f, 0}), {0, 0, 0}, {d.r, 0.1f, d.r}), {58, 58, 62, 255}, 0, 0.25f);
                gfx.draw(gfx.torus, TRS(Vector3Add(c, {0, 0.06f, 0}), {0, 0, 0}, {d.r * 0.92f, 0.02f / 0.2f, d.r * 0.92f}), {240, 190, 40, 255}, 0.4f);
                Color y{240, 190, 40, 255};
                float s = d.r * 0.35f;
                gfx.draw(gfx.cube, TRS(Vector3Add(c, {-s * 0.6f, 0.06f, 0}), {0, 0, 0}, {0.22f, 0.02f, s * 2}), y, 0.4f);
                gfx.draw(gfx.cube, TRS(Vector3Add(c, {s * 0.6f, 0.06f, 0}), {0, 0, 0}, {0.22f, 0.02f, s * 2}), y, 0.4f);
                gfx.draw(gfx.cube, TRS(Vector3Add(c, {0, 0.06f, 0}), {0, 0, 0}, {s * 1.2f, 0.02f, 0.22f}), y, 0.4f);
                break;
            }
            case DEC_FARM: {  // rows of green under grow lights
                for (float dy = -d.r + 0.4f; dy <= d.r - 0.4f; dy += 0.75f) {
                    float half = std::sqrt(std::max(0.0f, d.r * d.r - dy * dy)) * 0.85f;
                    if (half < 0.4f) continue;
                    gfx.draw(gfx.cubeSoft, TRS({d.x, g + 0.14f, d.y + dy}, {0, 0, 0}, {half * 2, 0.28f, 0.34f}), {78, 158, 62, 255}, 0.12f, 0.1f);
                }
                break;
            }
            case DEC_STATUE: {  // on top of the monument: a flag of Mars that waves
                int cx = int(std::floor(d.x)), cy = int(std::floor(d.y));
                float top = w.wallBase(cx, cy) + wallTop(TOWER);
                Vector3 b{d.x, top, d.y};
                gfx.draw(gfx.sphereLow, TRS(Vector3Add(b, {0, 0.3f, 0}), {0, 0, 0}, {0.3f, 0.3f, 0.3f}), {214, 170, 70, 255}, 0.2f, 0.8f);
                gfx.draw(gfx.cylinder, stretch(b, Vector3Add(b, {0, 2.4f, 0}), 0.04f), {200, 200, 205, 255}, 0, 0.6f);
                for (int i = 0; i < 6; ++i) {  // the cloth, in strips that ripple
                    float u = i / 6.0f, wv = std::sin(time * 4 - u * 5) * 0.08f * u;
                    gfx.draw(gfx.cube, TRS(Vector3Add(b, {0.08f + u * 0.9f + 0.075f, 2.1f, wv}), {0, wv, 0}, {0.16f, 0.55f, 0.02f}),
                             i % 2 ? Color{200, 70, 40, 255} : Color{214, 90, 50, 255}, 0.05f);
                }
                break;
            }
            default: break;
        }
    }
}

void SurfaceView::drawDomes(const World& w) {
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    for (const auto& d : w.decor)
        if (d.kind == DEC_DOME) {
            float g = w.terrain(d.x, d.y);
            gfx.draw(gfx.sphere, TRS({d.x, g + 1.4f, d.y}, {0, 0, 0}, {d.r, d.r * 0.62f, d.r}), {175, 225, 245, 40}, 0.15f, 0.9f);
        }
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
}

void SurfaceView::drawPumps(const World& w, float time) {
    // A pumpjack: a slab, an A-frame, a walking beam that nods with a horse head at the front,
    // a crank with counterweights at the back, and a tank whose glowing gauge shows the oil.
    const Color steel{70, 72, 78, 255}, paint{226, 150, 40, 255}, dark{36, 36, 40, 255}, concrete{150, 144, 136, 255};
    for (size_t i = 0; i < w.pumps.size(); ++i) {
        const Pump& pj = w.pumps[i];
        Matrix pm = place(pj.x, pj.y, w.terrain(pj.x, pj.y), pj.a);
        auto put = [&](const Mesh& m, Matrix local, Color c, float em = 0, float spec = 0.35f) { gfx.draw(m, MatrixMultiply(local, pm), c, em, spec); };
        auto rod = [&](Vector3 a, Vector3 b, float r, Color c, float em = 0) { put(gfx.cylinder, stretch(a, b, r), c, em); };
        float phi = time * 1.9f + float(i) * 1.7f, th = -0.28f * std::sin(phi);
        put(gfx.cubeSoft, TRS({0, 0.07f, 0}, {0, 0, 0}, {3.0f, 0.14f, 1.0f}), concrete, 0, 0.1f);
        Vector3 pivot{0, 1.6f, 0};
        for (float s : {-1.0f, 1.0f}) {  // the A-frame
            rod({-0.45f, 0.14f, 0.38f * s}, pivot, 0.05f, paint);
            rod({0.4f, 0.14f, 0.38f * s}, pivot, 0.05f, paint);
        }
        Vector3 front{pivot.x + 1.35f * std::cos(th), pivot.y + 1.35f * std::sin(th), 0};
        Vector3 back{pivot.x - 1.15f * std::cos(th), pivot.y - 1.15f * std::sin(th), 0};
        put(gfx.cubeSoft, MatrixMultiply(TRS({0.1f, 0, 0}, {0, 0, 0}, {2.5f, 0.16f, 0.14f}),
                                         MatrixMultiply(MatrixRotateZ(th), MatrixTranslate(pivot.x, pivot.y, pivot.z))), paint);  // the beam
        put(gfx.cubeSoft, MatrixMultiply(TRS({0.12f, -0.18f, 0}, {0, 0, 0.25f}, {0.32f, 0.62f, 0.2f}),
                                         MatrixMultiply(MatrixRotateZ(th), MatrixTranslate(front.x, front.y, 0))), paint);  // the horse head
        Vector3 well{1.62f, 0.32f, 0};
        rod(Vector3Add(front, {0.3f, -0.45f, 0}), well, 0.018f, dark);  // the bridle down the well
        rod({1.62f, 0.0f, 0}, well, 0.09f, steel);                      // the wellhead
        put(gfx.cubeSoft, TRS({1.62f, 0.33f, 0}, {0, 0, 0}, {0.3f, 0.06f, 0.3f}), steel);
        put(gfx.cubeSoft, TRS({-1.05f, 0.45f, 0}, {0, 0, 0}, {0.55f, 0.55f, 0.5f}), steel);  // gearbox
        Vector3 hub{-1.05f, 0.55f, 0};
        for (float s : {-1.0f, 1.0f}) {  // cranks, counterweights, and the arms up to the beam
            Vector3 pin{hub.x + 0.38f * std::cos(phi), hub.y + 0.38f * std::sin(phi), 0.33f * s};
            Vector3 weight{hub.x - 0.36f * std::cos(phi), hub.y - 0.36f * std::sin(phi), 0.33f * s};
            rod(Vector3Add(hub, {0, 0, 0.33f * s}), pin, 0.05f, dark);
            put(gfx.cubeSoft, TRS(weight, {0, 0, phi}, {0.34f, 0.26f, 0.1f}), dark);
            rod(pin, Vector3Add(back, {0, 0, 0.2f * s}), 0.035f, steel);
        }
        // the tank, with a gauge that glows amber as it fills
        float fill = std::clamp(pj.oil / World::kPumpCap, 0.0f, 1.0f);
        Vector3 tank{0, 0.0f, 1.25f};
        rod(tank, Vector3Add(tank, {0, 1.3f, 0}), 0.42f, {40, 38, 36, 255});
        put(gfx.cubeSoft, TRS({tank.x, 0.12f + 0.53f * fill, tank.z + 0.41f}, {0, 0, 0}, {0.12f, 1.06f * fill + 0.01f, 0.04f}), {255, 170, 40, 255},
            0.9f);
        put(gfx.cubeSoft, TRS({tank.x, 0.65f, tank.z + 0.4f}, {0, 0, 0}, {0.16f, 1.12f, 0.03f}), {20, 20, 22, 255});
        bool full = fill > 0.98f;
        put(gfx.sphereLow, TRS({tank.x, 1.38f, tank.z}, {0, 0, 0}, {0.07f, 0.07f, 0.07f}),
            full && std::sin(time * 6) > 0 ? Color{255, 190, 60, 255} : Color{70, 50, 30, 255}, full ? 1.0f : 0.0f);
    }
}

void SurfaceView::drawSurvival(const World& w, float time) {
    if (w.mode != Mode::Survival) return;
    static std::map<int, Texture2D> texCache;
    auto texFor = [&](int wave) {
        wave = std::clamp(wave, 0, kWaves - 1);
        auto it = texCache.find(wave);
        if (it != texCache.end()) return it->second;
        Texture2D t = planetTexture(kInvaders[wave].style, kInvaders[wave].seed);
        texCache[wave] = t;
        return t;
    };
    SceneLight dl = light;  // far away and huge: no haze over it
    dl.fogDensity = light.fogDensity * 0.1f;
    gfx.applyLight(dl, camera.position);
    auto hashDir = [](int i, int salt) {
        unsigned h = unsigned(i) * 2654435761u ^ unsigned(salt) * 40503u;
        float a = float(h % 6283) / 1000.0f, b = float((h / 6283) % 2000) / 1000.0f - 1;
        float c = std::sqrt(std::max(0.0f, 1 - b * b));
        return Vector3{c * std::cos(a), b, c * std::sin(a)};
    };
    if (w.invaderUp()) {
        const Invader& iv = w.invader();
        Vector3f c3 = w.invaderPos();
        Vector3 p = to3(c3.x, c3.y, c3.z);
        float r = iv.radius, f = std::clamp(w.waveT / iv.approach, 0.0f, 1.0f), hurt = 1 - std::clamp(w.invHp / w.invHpMax, 0.0f, 1.0f);
        gfx.drawTextured(gfx.sphere, TRS(p, {0.4f, time * 0.06f, 0.25f}, {r, r, r}), texFor(w.wave), WHITE, 0.4f);
        BeginBlendMode(BLEND_ADDITIVE);
        rlDisableDepthMask();
        if (iv.style == STYLE_OCEAN) gfx.draw(gfx.sphere, TRS(p, {0, 0, 0}, {r * 1.05f, r * 1.05f, r * 1.05f}), {70, 130, 255, 45}, 1);  // air
        // cracks of fire as it is shot up
        if (hurt > 0.05f) gfx.draw(gfx.sphere, TRS(p, {0.4f, time * 0.06f, 0.25f}, {r * 1.01f, r * 1.01f, r * 1.01f}), {255, 90, 20, (unsigned char)(150 * hurt)}, 1);
        // heat on the side coming down, and a trail of burning air behind it
        float heat = 0.25f + 0.75f * f;
        DrawBillboard(camera, gfx.glow, p, r * 3.2f, {255, 120, 50, (unsigned char)(90 * heat)});
        for (int k = 1; k <= 14; ++k) {
            Vector3f b = w.invaderAt(w.waveT - k * 1.6f);
            DrawBillboard(camera, gfx.glow, to3(b.x, b.y, b.z), r * (2.4f - k * 0.1f), {255, 150, 80, (unsigned char)std::max(0.0f, 70 * heat - k * 4)});
        }
        rlDrawRenderBatchActive();
        rlEnableDepthMask();
        EndBlendMode();
    }
    for (const auto& e : w.effects) {
        if (e.kind == FX_ROCK) {  // a burning rock coming down
            float u = std::clamp(1 - e.ttl / World::kRockFall, 0.0f, 1.0f);
            Vector3 a = to3(e.x0, e.y0, e.z0), b = to3(e.x, e.y, e.z);
            Vector3 head = Vector3Lerp(a, b, u), dir = Vector3Normalize(Vector3Subtract(b, a));
            Color rc = e.gun == STYLE_ICE ? Color{200, 215, 230, 255} : e.gun == STYLE_LAVA ? Color{60, 45, 40, 255} : Color{110, 88, 72, 255};
            float spin = time * 2 + e.x;
            gfx.draw(gfx.sphereLow, TRS(head, {spin, spin * 0.7f, 0.3f}, {1.0f, 0.8f, 0.9f}), rc, 0.05f, 0.2f);
            BeginBlendMode(BLEND_ADDITIVE);
            rlDisableDepthMask();
            gfx.draw(gfx.cylinder, stretch(Vector3Subtract(head, Vector3Scale(dir, 9)), head, 0.55f), {255, 110, 40, 120}, 1);
            DrawBillboard(camera, gfx.glow, head, 3.4f, {255, 160, 70, 200});
            rlDrawRenderBatchActive();
            rlEnableDepthMask();
            EndBlendMode();
        } else if (e.kind == FX_SHATTER) {  // blown to pieces
            const Invader& iv = kInvaders[std::clamp(e.gun, 0, kWaves - 1)];
            float t = 4 - e.ttl, r = iv.radius;
            Vector3 c = to3(e.x, e.y, e.z);
            for (int i = 0; i < 26; ++i) {
                Vector3 d = hashDir(i, e.gun);
                float sz = r * (0.16f + 0.1f * float(i % 3)) * std::max(0.0f, 1 - t / 4);
                Vector3 at = Vector3Add(c, Vector3Scale(d, r * 0.5f + t * r * 0.8f));
                at.y -= t * t * 2.5f;
                gfx.drawTextured(gfx.sphereLow, TRS(at, {t * d.x * 2, t * d.y * 2, 0}, {sz, sz * 0.8f, sz}), texFor(e.gun), WHITE, 0.3f);
            }
            BeginBlendMode(BLEND_ADDITIVE);
            rlDisableDepthMask();
            float fl = std::max(0.0f, 1 - t / 1.5f);
            DrawBillboard(camera, gfx.glow, c, r * (4 + 6 * (1 - fl)), {255, 220, 160, (unsigned char)(255 * fl)});
            DrawBillboard(camera, gfx.glow, c, r * (2 + t * 2.5f), {255, 110, 40, (unsigned char)(200 * std::max(0.0f, 1 - t / 4))});
            rlDrawRenderBatchActive();
            rlEnableDepthMask();
            EndBlendMode();
        } else if (e.kind == FX_IMPACT) {  // it landed: it sinks into the ground in a sea of fire
            const Invader& iv = kInvaders[std::clamp(e.gun, 0, kWaves - 1)];
            float t = 5 - e.ttl, r = iv.radius;
            Vector3 g = to3(e.x, e.y, e.z);
            gfx.drawTextured(gfx.sphere, TRS(to3(e.x0, e.y0, e.z0 - t * r * 0.12f), {0.4f, 0, 0.25f}, {r, r, r}), texFor(e.gun), {255, 170, 140, 255}, 0.3f);
            BeginBlendMode(BLEND_ADDITIVE);
            rlDisableDepthMask();
            float fl = std::max(0.0f, 1 - t / 2);
            DrawBillboard(camera, gfx.glow, Vector3Add(g, {0, 10, 0}), r * 8 * fl + 20, {255, 240, 210, (unsigned char)(255 * fl)});
            float fr = r * (0.8f + 1.2f * (1 - std::exp(-t)));
            unsigned char fa = (unsigned char)(200 * std::max(0.0f, 1 - t / 5));
            gfx.draw(gfx.sphere, TRS(g, {0, time * 0.1f, 0}, {fr, fr * 0.6f, fr}), {255, 100, 30, fa}, 1);
            float ring = 6 + t * 45;
            gfx.draw(gfx.torus, TRS(Vector3Add(g, {0, 0.6f, 0}), {0, 0, 0}, {ring, 1.0f / 0.2f, ring}), {255, 170, 90, fa}, 1);
            rlDrawRenderBatchActive();
            rlEnableDepthMask();
            EndBlendMode();
        }
    }
    gfx.applyLight(light, camera.position);
}

SpaceView::~SpaceView() { clear(); }

void SpaceView::clear() {
    if (!built) return;
    for (auto& t : tex_) if (t.id && t.id != gfx.mars.id && t.id != moonTex_.id) UnloadTexture(t);
    for (auto& m : lumpy_) UnloadMesh(m);
    tex_.clear(); lumpy_.clear(); lumpyIndex_.clear();
    UnloadMesh(ring_);
    UnloadTexture(ringTex_); UnloadTexture(diskTex_); UnloadTexture(moonTex_);
    built = false;
}

void SpaceView::build(const Space& s) {
    clear();
    moonTex_ = moonTexture();
    for (unsigned i = 0; i < 6; ++i) lumpy_.push_back(buildSphere(40, 64, moonBump, 300 + i));  // asteroid shapes
    lumpy_.push_back(buildSphere(32, 48, moonBump, 11));  // Phobos
    lumpy_.push_back(buildSphere(32, 48, moonBump, 22));  // Deimos
    {  // pieces of a shattered Mars: big slabs and a cloud of smaller rocks
        Rng cr(77);
        for (int i = 0; i < 70; ++i) {
            float z = cr.uni(-1, 1), a = cr.uni(0, 2 * PI), q = std::sqrt(1 - z * z);
            bool big = i < 16;
            chunks_.push_back({{q * std::cos(a), z, q * std::sin(a)}, cr.uni(0.6f, 1.4f) * (big ? 1.0f : 1.6f),
                               big ? cr.uni(0.2f, 0.38f) : cr.uni(0.02f, 0.08f), cr.uni(-0.05f, 0.05f), cr.range(0, 5)});
        }
    }
    for (const auto& b : s.bodies()) {
        Texture2D t{};
        int li = -1;
        if (b.kind == BODY_MARS) t = gfx.mars;
        else if (b.kind == BODY_MOON) { t = moonTex_; li = b.seed == 11 ? 6 : 7; }
        else if (b.kind == BODY_ASTEROID) { t = moonTex_; li = int(b.seed % 6); }
        else if (b.kind == BODY_PLANET) t = planetTexture(b.style, b.seed);
        tex_.push_back(t);
        lumpyIndex_.push_back(li);
    }
    ring_ = buildRing(1.0f, 2.0f, 128);
    {
        Image img = GenImageColor(512, 4, BLANK);
        Color* px = (Color*)img.data;
        for (int x = 0; x < 512; ++x) {
            float u = x / 511.0f;
            float band = 0.55f + 0.45f * std::sin(u * 60 + std::sin(u * 13) * 3) * std::sin(u * 23);
            float a = smooth(0.0f, 0.08f, u) * smooth(1.0f, 0.85f, u) * band;
            if (u > 0.55f && u < 0.6f) a *= 0.15f;  // a gap
            for (int y = 0; y < 4; ++y) px[y * 512 + x] = rgba(int(210 + 30 * band), int(190 + 20 * band), int(160 + 20 * band), int(a * 230));
        }
        ringTex_ = finishTexture(img, false);
    }
    {
        Image img = GenImageColor(512, 4, BLANK);
        Color* px = (Color*)img.data;
        for (int x = 0; x < 512; ++x) {
            float u = x / 511.0f;  // 0 inner (hottest) .. 1 outer
            Color c = u < 0.3f ? lerpC({255, 250, 235, 255}, {255, 190, 90, 255}, u / 0.3f) : lerpC({255, 190, 90, 255}, {200, 60, 30, 255}, (u - 0.3f) / 0.7f);
            float a = smooth(0.0f, 0.04f, u) * (1 - u) * (0.75f + 0.25f * std::sin(u * 90));
            c.a = (unsigned char)(255 * std::clamp(a, 0.0f, 1.0f));
            for (int y = 0; y < 4; ++y) px[y * 512 + x] = c;
        }
        diskTex_ = finishTexture(img, false);
    }
    built = true;
}

void SpaceView::render(const Space& s, int camMode, float time, bool showShip, float thrust, float dt) {
    if (!built) build(s);
    orbitYaw += dt * 0.3f;
    Vector3 pos = v3(s.pos()), fwd = v3(s.forward());
    float yaw = s.yaw(), pitch = s.pitch();
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, {0, 1, 0}));
    Vector3 up = Vector3CrossProduct(right, fwd);
    Matrix shipM = MatrixMultiply(MatrixMultiply(MatrixRotateZ(pitch), MatrixRotateY(yaw - PI / 2)), MatrixTranslate(pos.x, pos.y, pos.z));

    camera.up = {0, 1, 0};
    camera.fovy = 65;
    camera.projection = CAMERA_PERSPECTIVE;
    if (!showShip || camMode == SCAM_COCKPIT) {
        camera.position = Vector3Add(Vector3Add(pos, Vector3Scale(fwd, showShip ? 2.4f : 0)), Vector3Scale(up, showShip ? 0.55f : 0));
        camera.target = Vector3Add(camera.position, fwd);
        camera.up = up;
    } else if (camMode == SCAM_CHASE) {
        camera.position = Vector3Add(Vector3Subtract(pos, Vector3Scale(fwd, 16)), Vector3Scale(up, 4.5f));
        camera.target = Vector3Add(pos, Vector3Scale(fwd, 20));
        camera.up = up;
    } else {
        camera.position = Vector3Add(pos, {std::cos(orbitYaw) * 18, 5 + 3 * std::sin(time * 0.15f), std::sin(orbitYaw) * 18});
        camera.target = pos;
    }
    Vector3 cam = camera.position;

    SceneLight L;
    L.space = true;
    L.ambient = {0.035f, 0.035f, 0.05f};
    const StarSystem& sys = s.info();
    L.sunColor = {sys.star[0], sys.star[1], sys.star[2]};
    L.fogDensity = 0;
    L.sunDir = Vector3Normalize(Vector3Subtract(cam, v3(s.sunPos())));
    // in space the sky shader takes the nebula's tint and the star's glow from these
    L.skyTop = {sys.sky[0], sys.sky[1], sys.sky[2]};
    L.skyHorizon = {sys.star[0] * 0.87f, sys.star[1] * 0.83f, sys.star[2] * 0.77f};
    L.ambient = {0.035f * sys.sky[0], 0.035f * sys.sky[1], 0.05f * sys.sky[2]};

    gfx.beginScene(BLACK);
    rlSetClipPlanes(0.3, 30000);
    BeginMode3D(camera);
    gfx.applyLight(L, cam);
    gfx.drawSky(cam, L);

    // Far bodies are pulled closer (and shrunk to match) so the depth buffer copes.
    auto squeeze = [&](Vector3 c, float r, Vector3& outC, float& outR) {
        Vector3 d = Vector3Subtract(c, cam);
        float dist = Vector3Length(d);
        const float near = 6000;
        if (dist < near) { outC = c; outR = r; return dist; }
        float nd = near + 20000 * (1 - std::exp(-(dist - near) / 40000));
        outC = Vector3Add(cam, Vector3Scale(d, nd / dist));
        outR = r * nd / dist;
        return dist;
    };
    // draw far to near
    const auto& bodies = s.bodies();
    std::vector<int> order(bodies.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return Vector3Distance(v3(bodies[size_t(a)].c), cam) > Vector3Distance(v3(bodies[size_t(b)].c), cam);
    });
    Vector3 sun = v3(s.sunPos());
    for (int i : order) {
        const Body& b = bodies[size_t(i)];
        Vector3 c;
        float r;
        squeeze(v3(b.c), b.r, c, r);
        SceneLight bl = L;
        bl.sunDir = Vector3Normalize(Vector3Subtract(v3(b.c), sun));
        gfx.applyLight(bl, cam);
        float spin = time * b.spin;
        switch (b.kind) {
            case BODY_SUN: {
                auto tint = [&](float k, float lift, unsigned char a) {  // the star's colour, lifted toward white
                    return Color{(unsigned char)std::min(255.0f, 255 * (b.col[0] * k + lift)), (unsigned char)std::min(255.0f, 255 * (b.col[1] * k + lift)),
                                 (unsigned char)std::min(255.0f, 255 * (b.col[2] * k + lift)), a};
                };
                if (b.star == STAR_SOL) {
                    gfx.draw(gfx.sphere, TRS(c, {0, 0, 0}, {r, r, r}), {255, 244, 214, 255}, 1);
                } else {
                    gfx.draw(gfx.sphere, TRS(c, {0, spin, 0}, {r, r, r}), tint(0.95f, 0.08f, 255), 1);
                }
                BeginBlendMode(BLEND_ADDITIVE);
                rlDisableDepthMask();
                switch (b.star) {
                    case STAR_SOL:
                        DrawBillboard(camera, gfx.glow, c, r * 7, {255, 150, 60, 200});
                        DrawBillboard(camera, gfx.glow, c, r * 3.2f, {255, 230, 180, 255});
                        break;
                    case STAR_RED_DWARF: {  // flickers, with flares now and then
                        float flare = std::pow(std::max(0.0f, std::sin(time * 0.7f + b.c.x)), 12.0f);
                        DrawBillboard(camera, gfx.glow, c, r * (8 + 3 * flare), tint(0.9f, 0, 200));
                        DrawBillboard(camera, gfx.glow, c, r * 3.0f, tint(1, 0.15f, 255));
                        break;
                    }
                    case STAR_BLUE_GIANT:
                        DrawBillboard(camera, gfx.glow, c, r * 12, {40, 90, 255, 150});
                        DrawBillboard(camera, gfx.glow, c, r * 5, {90, 150, 255, 220});
                        DrawBillboard(camera, gfx.glow, c, r * 2.7f, {170, 210, 255, 255});
                        break;
                    case STAR_WHITE_DWARF:  // a tiny hot star inside the shell of gas it blew off
                        for (int k = 0; k < 14; ++k) {  // a lumpy shell: overlapping glows round a ring
                            float a = k * 2 * PI / 14 + time * 0.01f;
                            Vector3 off = Vector3Add(Vector3Scale(Vector3Normalize(Vector3CrossProduct(Vector3Subtract(cam, c), {0, 1, 0})), std::cos(a) * r * 30),
                                                     {0, std::sin(a) * r * 30, 0});
                            DrawBillboard(camera, gfx.glow, Vector3Add(c, off), r * (26 + 8 * std::sin(k * 2.3f)), k % 2 ? Color{60, 220, 200, 120} : Color{240, 80, 160, 110});
                        }
                        DrawBillboard(camera, gfx.glow, c, r * 40, {90, 160, 255, 90});
                        DrawBillboard(camera, gfx.glow, c, r * 6, tint(0.7f, 0.35f, 255));
                        break;
                    case STAR_NEUTRON: {  // spins fast, sweeping two beams round the system
                        DrawBillboard(camera, gfx.glow, c, r * 9, tint(0.7f, 0.2f, 230));
                        float a = time * 2.5f;
                        Vector3 axis = Vector3Normalize({std::cos(a), 0.45f, std::sin(a)});
                        for (int sgn = -1; sgn <= 1; sgn += 2)
                            for (int k = 1; k <= 60; ++k) {  // overlapping glows make a beam that widens and fades
                                Vector3 q = Vector3Add(c, Vector3Scale(axis, sgn * r * (2.0f + k * k * 0.35f)));
                                DrawBillboard(camera, gfx.glow, q, r * (2.5f + k * 0.8f), {140, 170, 255, (unsigned char)(230 - k * 3.5f)});
                            }
                        break;
                    }
                    default:
                        DrawBillboard(camera, gfx.glow, c, r * 7, tint(0.8f, 0, 200));
                        DrawBillboard(camera, gfx.glow, c, r * 3.2f, tint(1, 0.2f, 255));
                }
                rlDrawRenderBatchActive();
                rlEnableDepthMask();
                EndBlendMode();
                break;
            }
            case BODY_BLACKHOLE: {
                BeginBlendMode(BLEND_ADDITIVE);
                rlDisableDepthMask();
                DrawBillboard(camera, gfx.glow, c, r * 9, {120, 60, 200, 120});
                rlDisableBackfaceCulling();
                gfx.drawTextured(ring_, TRS(c, {0.35f, spin * 3, 0.15f}, {r * 1.4f, r, r * 1.4f}), diskTex_, WHITE, 1);
                // light bent over the top of the hole: a disk seen edge on, facing you
                Vector3 toCam = Vector3Normalize(Vector3Subtract(cam, c));
                float yawc = std::atan2(toCam.x, toCam.z);
                gfx.drawTextured(ring_, MatrixMultiply(MatrixMultiply(MatrixScale(r * 0.75f, r, r * 0.75f), MatrixRotateX(PI / 2)),
                                                       MatrixMultiply(MatrixRotateY(yawc), MatrixTranslate(c.x, c.y, c.z))),
                                 diskTex_, {255, 220, 180, 200}, 1);
                rlEnableBackfaceCulling();
                rlEnableDepthMask();
                EndBlendMode();
                gfx.draw(gfx.sphere, TRS(c, {0, 0, 0}, {r, r, r}), BLACK, 1);
                break;
            }
            case BODY_MARS:
                if (s.breakT >= 0) {
                    // Mars in pieces: slabs drifting apart round a fading molten glow
                    float bt = s.breakT;
                    float spread = 1.7f * (1 - std::exp(-bt / 10)) + 0.003f * bt;
                    float zero = 0, hot = std::max(0.0f, 0.6f * std::exp(-bt / 25));
                    SetShaderValue(gfx.planet, gfx.plAtmo, &zero, SHADER_UNIFORM_FLOAT);
                    SetShaderValue(gfx.planet, gfx.plEmissive, &hot, SHADER_UNIFORM_FLOAT);
                    gfx.planetMat.maps[MATERIAL_MAP_DIFFUSE].texture = gfx.mars;
                    for (const auto& ch : chunks_) {
                        Vector3 p = Vector3Add(c, Vector3Scale(ch.dir, r * (0.25f + spread * ch.speed)));
                        float cr = r * ch.size;
                        gfx.planetMat.maps[MATERIAL_MAP_DIFFUSE].color = ch.size > 0.15f ? WHITE : Color{200, 150, 120, 255};
                        DrawMesh(lumpy_[size_t(ch.mesh)], gfx.planetMat, TRS(p, {ch.dir.x * 3 + bt * ch.spin, ch.dir.y * 3 + bt * ch.spin * 1.3f, ch.dir.z}, {cr * 1.2f, cr, cr * 0.9f}));
                    }
                    BeginBlendMode(BLEND_ADDITIVE);
                    rlDisableDepthMask();
                    float glowA = std::exp(-bt / 30);
                    DrawBillboard(camera, gfx.glow, c, r * (2.5f + spread), {255, 110, 40, (unsigned char)(200 * glowA)});
                    if (bt < 4) DrawBillboard(camera, gfx.glow, c, r * 12 * (1 - bt / 4) + r, {255, 240, 210, (unsigned char)(255 * (1 - bt / 4))});
                    rlDrawRenderBatchActive();
                    rlEnableDepthMask();
                    EndBlendMode();
                    break;
                }
                [[fallthrough]];
            case BODY_PLANET: {
                Vector3 ac = b.kind == BODY_MARS ? Vector3{0.95f, 0.6f, 0.4f} : atmoColor(b);
                float atmo = b.kind == BODY_MARS ? 0.5f : (b.style == STYLE_ROCKY ? 0.25f : 0.8f);
                float em = b.style == STYLE_LAVA && b.kind == BODY_PLANET ? 0.12f : 0.0f;
                SetShaderValue(gfx.planet, gfx.plAtmo, &atmo, SHADER_UNIFORM_FLOAT);
                SetShaderValue(gfx.planet, gfx.plAtmoColor, &ac, SHADER_UNIFORM_VEC3);
                SetShaderValue(gfx.planet, gfx.plEmissive, &em, SHADER_UNIFORM_FLOAT);
                gfx.planetMat.maps[MATERIAL_MAP_DIFFUSE].texture = tex_[size_t(i)];
                gfx.planetMat.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
                float tilt = b.kind == BODY_MARS ? 0.44f : (b.seed % 100) / 300.0f;
                DrawMesh(gfx.sphere, gfx.planetMat, TRS(c, {tilt, spin, 0}, {r, r, r}));
                if (b.ring) {
                    rlDisableBackfaceCulling();
                    BeginBlendMode(BLEND_ALPHA);
                    gfx.drawTextured(ring_, TRS(c, {tilt + 0.1f, 0, 0.1f}, {r * 1.25f, r, r * 1.25f}), ringTex_, WHITE, 0.15f);
                    EndBlendMode();
                    rlEnableBackfaceCulling();
                }
                break;
            }
            default: {  // moons and asteroids
                float zero = 0;
                SetShaderValue(gfx.planet, gfx.plAtmo, &zero, SHADER_UNIFORM_FLOAT);
                SetShaderValue(gfx.planet, gfx.plEmissive, &zero, SHADER_UNIFORM_FLOAT);
                gfx.planetMat.maps[MATERIAL_MAP_DIFFUSE].texture = tex_[size_t(i)];
                gfx.planetMat.maps[MATERIAL_MAP_DIFFUSE].color = b.kind == BODY_MOON ? Color{205, 190, 175, 255} : Color{170, 160, 150, 255};
                int li = lumpyIndex_[size_t(i)];
                float sq = b.kind == BODY_MOON && b.seed == 11 ? 1.35f : 1.15f;  // Phobos is a potato
                DrawMesh(lumpy_[size_t(std::max(0, li))], gfx.planetMat, TRS(c, {b.seed * 0.7f, spin + b.seed, 0.3f}, {r * sq, r, r}));
                break;
            }
        }
    }
    if (s.doomT >= 0) {  // the doomsday rocket climbing out of Mars
        Vector3 p = v3(s.doomPos()), up = v3(s.doomDir);
        SceneLight rl = L;
        rl.sunDir = Vector3Normalize(Vector3Subtract(p, sun));
        gfx.applyLight(rl, cam);
        gfx.draw(gfx.cylinder, stretch(p, Vector3Add(p, Vector3Scale(up, 9)), 0.8f), {236, 234, 228, 255});
        gfx.draw(gfx.sphereLow, TRS(Vector3Add(p, Vector3Scale(up, 9)), {0, 0, 0}, {1.0f, 1.0f, 1.0f}), {200, 40, 30, 255});
        BeginBlendMode(BLEND_ADDITIVE);
        rlDisableDepthMask();
        DrawBillboard(camera, gfx.glow, p, 10 + 2 * std::sin(time * 30), {255, 170, 80, 255});
        for (float b = 0.4f; b < s.doomT; b += 0.4f) {  // its trail back down to the ground
            float t = s.doomT - b;
            Vector3 q = Vector3Add(v3(bodies[0].c), Vector3Scale(up, bodies[0].r + 1 + 1.2f * t * t + 2 * t));
            DrawBillboard(camera, gfx.glow, q, 4 + b * 0.8f, {200, 170, 150, (unsigned char)std::max(0.0f, 140 - b * 10)});
        }
        rlDrawRenderBatchActive();
        rlEnableDepthMask();
        EndBlendMode();
    }
    if (showShip && camMode != SCAM_COCKPIT) {
        SceneLight sl = L;
        sl.sunDir = Vector3Normalize(Vector3Subtract(pos, sun));
        gfx.applyLight(sl, cam);
        drawShip(shipM, thrust, time);
    }
    EndMode3D();
    gfx.endScene();
}
