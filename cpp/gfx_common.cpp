#include "gfx.hpp"
#include "workers.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include "rng.hpp"


// Code shared by every renderer: the assets folder, textures painted in code,
// meshes built in code and text. The OpenGL and Vulkan back ends add the rest.

Gfx gfx;

namespace {
// ---------------------------------------------------------------------------
// Procedural textures
// ---------------------------------------------------------------------------
// Tileable fBm (wraps every `period` units).
float tileNoise(float x, float y, int period, int oct) {
    float v = 0, a = 0.5f;
    int p = period;
    for (int i = 0; i < oct; ++i) {
        int ix = int(std::floor(x)), iy = int(std::floor(y));
        float fx = x - ix, fy = y - iy;
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        auto h = [&](int X, int Y) { return hash2(((X % p) + p) % p + i * 1000, ((Y % p) + p) % p); };
        float n = (h(ix, iy) * (1 - fx) + h(ix + 1, iy) * fx) * (1 - fy) + (h(ix, iy + 1) * (1 - fx) + h(ix + 1, iy + 1) * fx) * fy;
        v += a * n;
        x *= 2; y *= 2; p *= 2; a *= 0.5f;
    }
    return v;
}

Image makeImage(int w, int h, Color (*fn)(float u, float v)) {
    Image img = GenImageColor(w, h, BLACK);
    Color* px = (Color*)img.data;
    // Big textures: share the rows out between all the CPU cores.
    int n = workerCount();
    runWorkers(n, [&](int t) {
        for (int y = t; y < h; y += n)
            for (int x = 0; x < w; ++x) px[y * w + x] = fn((x + 0.5f) / w, (y + 0.5f) / h);
    });
    return img;
}

// A material's surface, packed: height, roughness, metalness, crevice shade (1 open .. 0 deep).
Color surf(float h, float rough, float metal, float cavity) {
    auto b = [](float x) { return int(std::clamp(x, 0.0f, 1.0f) * 255 + 0.5f); };
    return rgba(b(h), b(rough), b(metal), b(cavity));
}
float sandFields(float u, float v, float& ripple, float& pebble, float& d) {
    float n = tileNoise(u * 8, v * 8, 8, 5);
    d = tileNoise(u * 32, v * 32, 32, 3);
    ripple = 0.5f + 0.5f * std::sin((u + tileNoise(u * 4, v * 4, 4, 2) * 0.3f) * 2 * PI * 14);
    pebble = std::clamp((tileNoise(u * 64, v * 64, 64, 1) - 0.82f) * 12.0f, 0.0f, 1.0f);
    return n;
}
Color sandFn(float u, float v) {
    float ripple, pebble, d, n = sandFields(u, v, ripple, pebble, d);
    float k = 0.72f + n * 0.4f + d * 0.12f + ripple * 0.05f;
    k *= 1 - 0.28f * pebble;  // pebbles
    return rgba(int(std::min(255.f, 172 * k)), int(std::min(255.f, 92 * k)), int(std::min(255.f, 56 * k)));
}
// Wind ripples and raised pebbles; the ripple crests a little smoother.
Color sandSurfFn(float u, float v) {
    float ripple, pebble, d, n = sandFields(u, v, ripple, pebble, d);
    float h = 0.2f + ripple * 0.34f + n * 0.22f + d * 0.1f + pebble * 0.32f;
    return surf(h, 0.86f + 0.1f * (1 - ripple) - 0.12f * pebble, 0, 0.82f + 0.18f * std::min(1.0f, h * 1.4f));
}
// Polar ice: bright frost, patches of wind-blown red dust and faint layering.
Color iceFn(float u, float v) {
    float n = tileNoise(u * 4, v * 4, 4, 5), d = tileNoise(u * 24, v * 24, 24, 3), f = tileNoise(u * 64, v * 64, 64, 2);
    float layers = 0.5f + 0.5f * std::sin((v + tileNoise(u * 3, v * 3, 3, 3) * 0.4f) * 2 * PI * 6);
    float dust = std::clamp((n - 0.52f) * 3.0f, 0.0f, 1.0f) * 0.55f + layers * 0.08f;
    // Snow a shade below pure white, so sunlit slopes keep their texture instead of clipping.
    float k = 0.84f + d * 0.1f + f * 0.06f;
    float r = 212 * k, g = 220 * k, b = 236 * k;
    r += (196 * k - r) * dust; g += (140 * k - g) * dust; b += (112 * k - b) * dust;
    return rgba(int(std::min(255.f, r)), int(std::min(255.f, g)), int(std::min(255.f, b)));
}
// Glassy where clean, rough where the dust lies; wind-cut layers in the height.
Color iceSurfFn(float u, float v) {
    float n = tileNoise(u * 4, v * 4, 4, 5), d = tileNoise(u * 24, v * 24, 24, 3), f = tileNoise(u * 64, v * 64, 64, 2);
    float layers = 0.5f + 0.5f * std::sin((v + tileNoise(u * 3, v * 3, 3, 3) * 0.4f) * 2 * PI * 6);
    float dust = std::clamp((n - 0.52f) * 3.0f, 0.0f, 1.0f);
    float h = 0.3f + layers * 0.25f + d * 0.25f + f * 0.12f - dust * 0.1f;
    return surf(h, 0.16f + 0.2f * f + 0.55f * dust, 0, 0.9f + 0.1f * d);
}
// The sand pattern recoloured for another world.
Color gAlienDark{60, 60, 60, 255}, gAlienLight{200, 200, 200, 255};
Color alienFn(float u, float v) {
    Color c = sandFn(u, v);
    float k = std::clamp((c.r - 95) / 110.0f, 0.0f, 1.25f);
    auto mix = [&](unsigned char a, unsigned char b) { return int(std::clamp(a + (b - a) * k, 0.0f, 255.0f)); };
    return rgba(mix(gAlienDark.r, gAlienLight.r), mix(gAlienDark.g, gAlienLight.g), mix(gAlienDark.b, gAlienLight.b));
}
Color rockSurfFn(float u, float v) {
    float n = tileNoise(u * 6, v * 6, 6, 6), c = tileNoise(u * 20, v * 20, 20, 2), g = tileNoise(u * 48, v * 48, 48, 2);
    float crack = std::clamp((c - 0.74f) * 8.0f, 0.0f, 1.0f);
    float h = 0.25f + n * 0.5f + g * 0.15f - crack * 0.3f;
    return surf(h, 0.72f + 0.2f * g, 0, 1 - 0.55f * crack);
}
Color cliffSurfFn(float u, float v) {
    float strata = 0.5f + 0.5f * std::sin(v * 2 * PI * 7 + tileNoise(u * 4, v * 4, 4, 3) * 4);
    float n = tileNoise(u * 10, v * 10, 10, 4), g = tileNoise(u * 40, v * 40, 40, 2);
    // ledges: each stratum steps out sharply at its top
    float ledge = std::pow(strata, 3.0f);
    float h = 0.15f + ledge * 0.45f + n * 0.3f + g * 0.1f;
    return surf(h, 0.8f + 0.15f * g, 0, 0.55f + 0.45f * std::min(1.0f, strata * 1.6f));
}
Color metalSurfFn(float u, float v) {
    float g = tileNoise(u * 16, v * 16, 16, 2), s = tileNoise(u * 96, v * 24, 96, 3);
    float pu = std::fmod(u * 4, 1.0f), pv = std::fmod(v * 2, 1.0f);
    // painted panels, slightly domed; where the paint is worn through, bare brushed metal
    float dome = 1 - 4 * ((pu - 0.5f) * (pu - 0.5f) + (pv - 0.5f) * (pv - 0.5f)) * 0.5f;
    // paint wears through along the panel edges, where hands and tools knock it
    float edge = std::min(std::min(pu, 1 - pu) * 4, std::min(pv, 1 - pv) * 2);
    float worn = std::clamp((tileNoise(u * 24, v * 24, 24, 4) - 0.7f) * 6.0f, 0.0f, 1.0f) * (1 - std::clamp(edge / 0.12f, 0.0f, 1.0f)) * 0.8f;
    float h = 0.55f + 0.1f * dome + 0.02f * s - 0.03f * worn, rough = 0.42f + 0.16f * g + 0.06f * s - 0.12f * worn, metal = 0.08f + 0.84f * worn, cav = 1;
    if (v > 0.12f && v < 0.17f) rough = 0.5f, metal = 0.0f, h += 0.02f;  // painted stripe
    if (pu < 0.02f || pv < 0.02f) h = 0.1f, rough = 0.75f, metal = 0.4f, cav = 0.35f;  // panel seams
    float rv = std::hypot((pu - 0.06f) / 0.012f, (pv - 0.08f) / 0.025f);
    if (rv < 1) h = 0.75f + 0.2f * std::sqrt(1 - rv * rv), rough = 0.25f;  // rivets
    return surf(h, rough, metal, cav);
}
// Ground layers: gravel (R height, G shade) and bedrock strata (B height, A shade).
Color groundLayersFn(float u, float v) {
    // gravel: cells with a stone in each, of varied size and colour
    float gx = u * 48, gy = v * 48, best = 9, second = 9, shade = 0.5f;
    int ix = int(std::floor(gx)), iy = int(std::floor(gy));
    for (int oy = -1; oy <= 1; ++oy)
        for (int ox = -1; ox <= 1; ++ox) {
            int cx = ix + ox, cy = iy + oy, wx = ((cx % 48) + 48) % 48, wy = ((cy % 48) + 48) % 48;
            float px = cx + 0.2f + 0.6f * hash2(wx, wy), py = cy + 0.2f + 0.6f * hash2(wy + 91, wx + 17);
            float d = std::hypot(gx - px, gy - py) / (0.55f + 0.4f * hash2(wx + 5, wy + 3));
            if (d < best) second = best, best = d, shade = hash2(wx + 33, wy + 71);
            else if (d < second) second = d;
        }
    float stone = std::clamp(1 - best, 0.0f, 1.0f);
    float gh = std::sqrt(stone) * 0.9f + 0.05f * tileNoise(u * 96, v * 96, 96, 2);
    float gs = stone > 0.02f ? 0.55f + 0.45f * shade : 0.35f;
    // bedrock: layered, cracked, weathered
    float strata = 0.5f + 0.5f * std::sin(v * 2 * PI * 9 + tileNoise(u * 4, v * 4, 4, 3) * 5);
    float c = tileNoise(u * 16, v * 16, 16, 3), crack = std::clamp((std::fabs(c - 0.5f) < 0.03f ? 1.0f : 0.0f), 0.0f, 1.0f);
    float bh = 0.2f + 0.45f * std::pow(strata, 2.5f) + 0.3f * tileNoise(u * 12, v * 12, 12, 4) - 0.25f * crack;
    float bs = 0.65f + 0.25f * strata + 0.1f * c - 0.3f * crack;
    return surf(gh, gs, bh, bs);
}
// Noise for the ground: large soft patches, fine grain height and shade, a second patch field.
// The grain shade is sharp per-texel speckle (single sand grains) over soft clumps.
Color groundNoiseFn(float u, float v) {
    int tx = int(u * 512), ty = int(v * 512);
    float speck = hash2(tx * 7 + 3, ty * 13 + 5);
    float grainH = tileNoise(u * 64, v * 64, 64, 3) * 0.6f + speck * 0.4f;
    float grainS = tileNoise(u * 64 + 17, v * 64 + 9, 64, 2) * 0.45f + speck * 0.55f;
    return surf(tileNoise(u * 4, v * 4, 4, 5), grainH, grainS, tileNoise(u * 6 + 3.3f, v * 6 + 8.1f, 6, 4));
}
Color rockFn(float u, float v) {
    float n = tileNoise(u * 6, v * 6, 6, 6), c = tileNoise(u * 20, v * 20, 20, 2);
    float k = 0.55f + n * 0.6f;
    if (c > 0.78f) k *= 0.7f;
    return rgba(int(std::min(255.f, 150 * k)), int(std::min(255.f, 74 * k)), int(std::min(255.f, 48 * k)));
}
Color cliffFn(float u, float v) {
    float strata = 0.5f + 0.5f * std::sin(v * 2 * PI * 7 + tileNoise(u * 4, v * 4, 4, 3) * 4);
    float n = tileNoise(u * 10, v * 10, 10, 4);
    float k = (0.6f + n * 0.5f) * (0.82f + strata * 0.25f);
    return rgba(int(std::min(255.f, 165 * k)), int(std::min(255.f, 80 * k)), int(std::min(255.f, 50 * k)));
}
Color metalFn(float u, float v) {
    float k = 0.8f + tileNoise(u * 16, v * 16, 16, 2) * 0.15f;
    Color c = rgba(int(168 * k), int(170 * k), int(178 * k));
    float pu = std::fmod(u * 4, 1.0f), pv = std::fmod(v * 2, 1.0f);
    if (pu < 0.02f || pv < 0.02f) c = rgba(70, 72, 78);                                  // panel seams
    if (std::fabs(pu - 0.06f) < 0.012f && std::fabs(pv - 0.08f) < 0.025f) c = rgba(210, 212, 220);  // rivets
    if (v > 0.12f && v < 0.17f) c = rgba(214, 110, 38);                                  // orange stripe
    return c;
}
Color glassFn(float u, float v) {
    Color c = rgba(120, 200, 225, 150);
    if (std::fabs(u - v * 0.6f - 0.25f) < 0.03f) c = rgba(230, 250, 255, 200);
    if (u < 0.04f || u > 0.96f || v < 0.04f || v > 0.96f) c = rgba(130, 132, 140, 255);
    return c;
}
Color glowFn(float u, float v) {
    float d = std::hypot(u - 0.5f, v - 0.5f) * 2;
    float a = std::pow(std::max(0.0f, 1 - d), 2.2f);
    return rgba(255, 255, 255, int(a * 255));
}



}  // namespace

// ---------------------------------------------------------------------------
// Meshes
// ---------------------------------------------------------------------------
Mesh buildSphere(int rings, int slices, float (*bump)(Vector3 n, unsigned seed), unsigned seed) {
    Mesh m{};
    int vc = (rings + 1) * (slices + 1);
    m.vertexCount = vc;
    m.triangleCount = rings * slices * 2;
    m.vertices = (float*)MemAlloc(vc * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(vc * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(vc * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    std::vector<Vector3> pos(vc);
    for (int r = 0; r <= rings; ++r) {
        float v = float(r) / rings, theta = v * PI;
        for (int s = 0; s <= slices; ++s) {
            float u = float(s) / slices, phi = u * 2 * PI;
            Vector3 n{std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi)};
            float rad = bump ? bump(n, seed) : 1.0f;
            int i = r * (slices + 1) + s;
            pos[i] = Vector3Scale(n, rad);
            m.texcoords[i * 2] = 1 - u;
            m.texcoords[i * 2 + 1] = v;
        }
    }
    int t = 0;
    for (int r = 0; r < rings; ++r)
        for (int s = 0; s < slices; ++s) {
            unsigned short a = r * (slices + 1) + s, b = a + slices + 1;
            m.indices[t++] = a; m.indices[t++] = a + 1; m.indices[t++] = b;
            m.indices[t++] = b; m.indices[t++] = a + 1; m.indices[t++] = b + 1;
        }
    // normals from the (possibly bumpy) surface
    std::vector<Vector3> nrm(vc, Vector3{0, 0, 0});
    for (int i = 0; i < m.triangleCount; ++i) {
        int a = m.indices[i * 3], b = m.indices[i * 3 + 1], c = m.indices[i * 3 + 2];
        Vector3 fn = Vector3CrossProduct(Vector3Subtract(pos[b], pos[a]), Vector3Subtract(pos[c], pos[a]));
        nrm[a] = Vector3Add(nrm[a], fn); nrm[b] = Vector3Add(nrm[b], fn); nrm[c] = Vector3Add(nrm[c], fn);
    }
    for (int i = 0; i < vc; ++i) {
        Vector3 n = Vector3Normalize(nrm[i]);
        if (Vector3Length(nrm[i]) < 1e-6f) n = Vector3Normalize(pos[i]);
        if (Vector3DotProduct(n, pos[i]) < 0) n = Vector3Negate(n);
        m.vertices[i * 3] = pos[i].x; m.vertices[i * 3 + 1] = pos[i].y; m.vertices[i * 3 + 2] = pos[i].z;
        m.normals[i * 3] = n.x; m.normals[i * 3 + 1] = n.y; m.normals[i * 3 + 2] = n.z;
    }
    UploadMesh(&m, false);
    return m;
}

Mesh buildRing(float inner, float outer, int segments) {
    Mesh m{};
    m.vertexCount = (segments + 1) * 2;
    m.triangleCount = segments * 2;
    m.vertices = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    for (int s = 0; s <= segments; ++s) {
        float a = float(s) / segments * 2 * PI;
        for (int k = 0; k < 2; ++k) {
            int i = s * 2 + k;
            float r = k ? outer : inner;
            m.vertices[i * 3] = std::cos(a) * r; m.vertices[i * 3 + 1] = 0; m.vertices[i * 3 + 2] = std::sin(a) * r;
            m.normals[i * 3] = 0; m.normals[i * 3 + 1] = 1; m.normals[i * 3 + 2] = 0;
            m.texcoords[i * 2] = float(k); m.texcoords[i * 2 + 1] = 0.5f;
        }
    }
    int t = 0;
    for (int s = 0; s < segments; ++s) {
        unsigned short a = s * 2;
        m.indices[t++] = a; m.indices[t++] = a + 1; m.indices[t++] = a + 2;
        m.indices[t++] = a + 2; m.indices[t++] = a + 1; m.indices[t++] = a + 3;
    }
    UploadMesh(&m, false);
    return m;
}

Mesh buildRoundCube(float r, int n) {
    // Six subdivided faces; every point is pulled onto a rounded box.
    const Vector3 N[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    const Vector3 U[6] = {{0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    const Vector3 V[6] = {{0, 0, 1}, {0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}, {1, 0, 0}};
    int side = n + 1;
    Mesh m{};
    m.vertexCount = 6 * side * side;
    m.triangleCount = 6 * n * n * 2;
    m.vertices = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    float inner = 0.5f - r;
    int t = 0;
    for (int f = 0; f < 6; ++f)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i <= n; ++i) {
                // spread the grid so more rows sit on the rounded edges
                auto warp = [](float s) { float k = s * 2 - 1; return 0.5f * (std::sin(k * PI / 2)); };
                float su = warp(float(i) / n), sv = warp(float(j) / n);
                Vector3 p = Vector3Add(Vector3Add(Vector3Scale(N[f], 0.5f), Vector3Scale(U[f], su)), Vector3Scale(V[f], sv));
                Vector3 c{std::clamp(p.x, -inner, inner), std::clamp(p.y, -inner, inner), std::clamp(p.z, -inner, inner)};
                Vector3 d = Vector3Subtract(p, c);
                Vector3 nn = Vector3Length(d) > 1e-6f ? Vector3Normalize(d) : N[f];
                p = Vector3Add(c, Vector3Scale(nn, r));
                int k = f * side * side + j * side + i;
                m.vertices[k * 3] = p.x; m.vertices[k * 3 + 1] = p.y; m.vertices[k * 3 + 2] = p.z;
                m.normals[k * 3] = nn.x; m.normals[k * 3 + 1] = nn.y; m.normals[k * 3 + 2] = nn.z;
                m.texcoords[k * 2] = float(i) / n; m.texcoords[k * 2 + 1] = float(j) / n;
            }
    for (int f = 0; f < 6; ++f)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                unsigned short a = f * side * side + j * side + i, b = a + 1, c = a + side, d = c + 1;
                m.indices[t++] = a; m.indices[t++] = b; m.indices[t++] = d;
                m.indices[t++] = a; m.indices[t++] = d; m.indices[t++] = c;
            }
    UploadMesh(&m, false);
    return m;
}

Mesh buildLathe(const Vector2* pr, int count, int slices) {
    Mesh m{};
    int ring = slices + 1;
    m.vertexCount = count * ring;
    m.triangleCount = (count - 1) * slices * 2;
    m.vertices = (float*)MemAlloc(unsigned(m.vertexCount * 3 * sizeof(float)));
    m.normals = (float*)MemAlloc(unsigned(m.vertexCount * 3 * sizeof(float)));
    m.texcoords = (float*)MemAlloc(unsigned(m.vertexCount * 2 * sizeof(float)));
    m.indices = (unsigned short*)MemAlloc(unsigned(m.triangleCount * 3 * sizeof(unsigned short)));
    bool closed = Vector2Distance(pr[0], pr[count - 1]) < 1e-5f;
    for (int i = 0; i < count; ++i) {
        int ip = i > 0 ? i - 1 : (closed ? count - 2 : 0), in = i < count - 1 ? i + 1 : (closed ? 1 : count - 1);
        Vector2 t = Vector2Subtract(pr[in], pr[ip]);
        Vector2 nn = Vector2Normalize({t.y, -t.x});  // outward for a profile running bottom to top
        for (int s = 0; s <= slices; ++s) {
            float phi = float(s) / slices * 2 * PI, c = std::cos(phi), sn = std::sin(phi);
            int k = i * ring + s;
            m.vertices[k * 3] = pr[i].x * c; m.vertices[k * 3 + 1] = pr[i].y; m.vertices[k * 3 + 2] = pr[i].x * sn;
            m.normals[k * 3] = nn.x * c; m.normals[k * 3 + 1] = nn.y; m.normals[k * 3 + 2] = nn.x * sn;
            m.texcoords[k * 2] = float(s) / slices; m.texcoords[k * 2 + 1] = float(i) / (count - 1);
        }
    }
    int t = 0;
    for (int i = 0; i < count - 1; ++i)
        for (int s = 0; s < slices; ++s) {
            unsigned short a = (unsigned short)(i * ring + s), b = (unsigned short)(a + 1), c = (unsigned short)(a + ring),
                           d = (unsigned short)(c + 1);
            m.indices[t++] = a; m.indices[t++] = c; m.indices[t++] = b;
            m.indices[t++] = b; m.indices[t++] = c; m.indices[t++] = d;
        }
    UploadMesh(&m, false);
    return m;
}

Mesh buildTorus(float tube, int rings, int sides) {
    std::vector<Vector2> pr;
    float R = 0.5f - tube;
    for (int i = 0; i <= sides; ++i) {
        float a = -PI + float(i) / sides * 2 * PI;
        pr.push_back({R + tube * std::cos(a), tube * std::sin(a)});
    }
    pr.back() = pr.front();
    return buildLathe(pr.data(), int(pr.size()), rings);
}

namespace {
// Tapered capsule: radius 0.5 at the top, 0.4 at the bottom, gently bulged in between.
Mesh buildCapsule() {
    std::vector<Vector2> pr;
    const float rb = 0.4f, rt = 0.5f, cb = 0.2f, ct = 0.24f;
    for (int k = 0; k <= 10; ++k) {
        float a = -PI / 2 + float(k) / 10 * PI / 2;
        pr.push_back({rb * std::cos(a), -0.5f + cb + cb * std::sin(a)});
    }
    for (int k = 1; k < 10; ++k) {
        float f = float(k) / 10;
        pr.push_back({rb + (rt - rb) * f + 0.03f * std::sin(f * PI), -0.5f + cb + (1 - cb - ct) * f});
    }
    for (int k = 0; k <= 10; ++k) {
        float a = float(k) / 10 * PI / 2;
        pr.push_back({rt * std::cos(a), 0.5f - ct + ct * std::sin(a)});
    }
    pr.back().x = 0;
    return buildLathe(pr.data(), int(pr.size()), 48);
}
// Rocket bell: inside surface (facing in), lip, outside, then a cap on the throat.
Mesh buildBell() {
    std::vector<Vector2> pr;
    pr.push_back({0, 0.34f});
    for (int k = 0; k <= 12; ++k) {
        float f = float(k) / 12;
        pr.push_back({0.14f + 0.32f * std::pow(f, 1.5f), 0.32f - 0.82f * f});
    }
    for (int k = 0; k <= 12; ++k) {
        float f = 1 - float(k) / 12;
        pr.push_back({0.2f + 0.3f * std::pow(f, 1.5f), -0.5f + 0.82f * (1 - f) + (k == 0 ? 0.0f : 0.0f)});
    }
    pr.push_back({0.2f, 0.5f});
    pr.push_back({0.0f, 0.5f});
    return buildLathe(pr.data(), int(pr.size()), 40);
}

}  // namespace

void Gfx::makeAlienGround(Color dark, Color light) {
    if (alien.id) UnloadTexture(alien);
    gAlienDark = dark;
    gAlienLight = light;
    alien = finishTexture(makeImage(1024, 1024, alienFn), true);
}

Texture2D finishTexture(Image img, bool repeat) {
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    SetTextureFilter(t, TEXTURE_FILTER_ANISOTROPIC_16X);
    SetTextureWrap(t, repeat ? TEXTURE_WRAP_REPEAT : TEXTURE_WRAP_CLAMP);
    return t;
}

static bool fileExists(const std::string& p) { return FileExists(p.c_str()); }

bool Gfx::findAssets() {
    // Find the assets folder: next to the program, one level up, or the source tree.
    std::string app = GetApplicationDirectory();
    const char* env = std::getenv("MARTIAN_SEAS_ASSETS");
    std::vector<std::string> tries = {env ? env : "", app + "assets", app + "../Resources/assets" /* macOS .app bundle */,
                                      app + "../assets", app + "../../assets", "assets", "../assets"};
#ifdef MARTIAN_SEAS_SOURCE_ASSETS
    tries.push_back(MARTIAN_SEAS_SOURCE_ASSETS);
#endif
    for (auto& t : tries)
        if (!t.empty() && fileExists(t + "/textures/mars.jpg")) { assets = t; break; }
    if (assets.empty()) {
        TraceLog(LOG_ERROR, "Martian Seas: cannot find the assets folder (set MARTIAN_SEAS_ASSETS)");
        return false;
    }

    return true;
}

void Gfx::loadCommon() {
    // Your textures
    mars = finishTexture(LoadImage(assetPath("textures/mars.jpg").c_str()), true);
    nebula = finishTexture(LoadImage(assetPath("textures/nebula.jpg").c_str()), false);
    // Generated textures
    sand = finishTexture(makeImage(2048, 2048, sandFn), true);
    rock = finishTexture(makeImage(1024, 1024, rockFn), true);
    ice = finishTexture(makeImage(1024, 1024, iceFn), true);
    cliff = finishTexture(makeImage(1024, 1024, cliffFn), true);
    metal = finishTexture(makeImage(1024, 1024, metalFn), true);
    sandSurf = finishTexture(makeImage(2048, 2048, sandSurfFn), true);
    iceSurf = finishTexture(makeImage(1024, 1024, iceSurfFn), true);
    rockSurf = finishTexture(makeImage(1024, 1024, rockSurfFn), true);
    cliffSurf = finishTexture(makeImage(1024, 1024, cliffSurfFn), true);
    metalSurf = finishTexture(makeImage(1024, 1024, metalSurfFn), true);
    groundLayers = finishTexture(makeImage(1024, 1024, groundLayersFn), true);
    groundNoise = finishTexture(makeImage(512, 512, groundNoiseFn), true);
    glass = finishTexture(makeImage(512, 512, glassFn), true);
    glow = finishTexture(makeImage(256, 256, glowFn), false);
    white = finishTexture(GenImageColor(4, 4, WHITE), true);

    cube = buildRoundCube(0.24f, 16);  // model parts: well rounded, nothing reads as a plain block
    cubeSoft = buildRoundCube(0.3f, 16);
    limb = buildRoundCube(0.48f, 18);
    sharpCube = GenMeshCube(1, 1, 1);
    cylinder = GenMeshCylinder(1, 1, 64);
    sphere = buildSphere(96, 192);
    sphereLow = buildSphere(32, 56);
    capsule = buildCapsule();
    torus = buildTorus(0.1f, 64, 18);
    bell = buildBell();

    // Fonts are loaded big and drawn smaller, so text stays sharp at any size.
    // Every letter the translations use: ASCII, Latin-1 and Latin Extended-A
    // (Spanish, French, German, Portuguese...), Cyrillic, and a few symbols.
    std::vector<int> cps;
    for (int c = 32; c < 127; ++c) cps.push_back(c);
    for (int c = 0xA0; c <= 0x17F; ++c) cps.push_back(c);
    for (int c = 0x400; c <= 0x45F; ++c) cps.push_back(c);
    for (int c : {0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x201E, 0x2026, 0x2022, 0x2665}) cps.push_back(c);
    font = LoadFontEx(assetPath("fonts/MartianMono-Medium.ttf").c_str(), 96, cps.data(), int(cps.size()));
    bold = LoadFontEx(assetPath("fonts/MartianMono-Bold.ttf").c_str(), 144, cps.data(), int(cps.size()));
    display = LoadFontEx(assetPath("fonts/Anton-Regular.ttf").c_str(), 200, cps.data(), int(cps.size()));
    cond = LoadFontEx(assetPath("fonts/FiraSansExtraCondensed-SemiBold.ttf").c_str(), 96, cps.data(), int(cps.size()));
    condBold = LoadFontEx(assetPath("fonts/FiraSansExtraCondensed-Black.ttf").c_str(), 144, cps.data(), int(cps.size()));
    for (Font* f : {&font, &bold, &display, &cond, &condBold}) {
        GenTextureMipmaps(&f->texture);
        SetTextureFilter(f->texture, TEXTURE_FILTER_TRILINEAR);
    }
}

Texture2D Gfx::surfFor(Texture2D tex) const {
    if (tex.id == 0) return Texture2D{};
    if (tex.id == sand.id || (alien.id && tex.id == alien.id)) return sandSurf;
    if (tex.id == ice.id) return iceSurf;
    if (tex.id == rock.id) return rockSurf;
    if (tex.id == cliff.id) return cliffSurf;
    if (tex.id == metal.id) return metalSurf;
    return Texture2D{};
}

void Gfx::unloadCommon() {
    if (alien.id) UnloadTexture(alien);
    for (Texture2D* t : {&mars, &nebula, &sand, &ice, &rock, &cliff, &metal, &glass, &glow, &white, &sandSurf, &iceSurf, &rockSurf,
                         &cliffSurf, &metalSurf, &groundLayers, &groundNoise})
        UnloadTexture(*t);
    for (Mesh* m : {&cube, &cubeSoft, &limb, &sharpCube, &cylinder, &sphere, &sphereLow, &capsule, &torus, &bell}) UnloadMesh(*m);
    for (Font* f : {&font, &bold, &display, &cond, &condBold}) UnloadFont(*f);
}

void Gfx::setPostView(const Camera3D& cam, Vector3 toSun, Vector3 rayColor, float nearPlane, float farPlane, bool ao, float dust) {
    nearFar_ = {nearPlane, farPlane};
    float sw = float(std::max(1, GetScreenWidth())), sh = float(std::max(1, GetScreenHeight()));
    float th = std::tan(cam.fovy * DEG2RAD * 0.5f);
    tanHalf_ = {th * sw / sh, th};
    aoOn_ = ao && fancy ? 1.0f : 0.0f;
    rayColor_ = rayColor;
    Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    // camera to world: columns right, up, back and the position (for the dust march)
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, cam.up)), up = Vector3CrossProduct(right, fwd);
    camRot_ = Matrix{right.x, up.x, -fwd.x, cam.position.x, right.y, up.y, -fwd.y, cam.position.y,
                     right.z, up.z, -fwd.z, cam.position.z, 0, 0, 0, 1};
    cine_ = fancy && cinematic ? 1.0f : 0.0f;
    if (const char* f = std::getenv("MARTIAN_SEAS_VIVID_FLIP")) {  // for screenshots: switch the colour style once, after this many seconds
        static bool done = false;
        if (!done && GetTime() > std::atof(f)) vivid = !vivid, done = true;
    }
    dust_ = std::clamp(dust, 0.0f, 0.99f);
    autoExp_ = postFx ? 1.0f : 0.0f;  // world scenes meter their own exposure
    float facing = Vector3DotProduct(fwd, toSun);
    sunOn_ = 0;
    if (fancy && facing > 0.05f && Vector3Length(rayColor) > 0.001f) {
        Vector2 sp = GetWorldToScreenEx(Vector3Add(cam.position, Vector3Scale(toSun, 100)), cam, int(sw), int(sh));
        sunUV_ = {sp.x / sw, sp.y / sh};  // from the top left
        sunOn_ = std::min(1.0f, (facing - 0.05f) * 3);
    }
}

// ---------------------------------------------------------------------------
// The physically based sky (the same sums as the OpenGL sky shader, fewer steps)
// ---------------------------------------------------------------------------
Atmosphere marsAtmosphere() {
    // Thin CO2 scatters little; the dust does nearly everything. It soaks up blue
    // (a butterscotch sky by day) but throws blue light forward much more than
    // red, so the sky right around a setting sun turns blue.
    Atmosphere A;
    A.on = true;
    A.planetR = 3390, A.top = 60;
    A.rayleigh = {2.3e-4f, 5.4e-4f, 1.3e-3f};
    A.rayleighH = 11.1f;
    A.mieScatter = {0.046f, 0.024f, 0.022f};
    A.mieAbsorb = {0.008f, 0.024f, 0.028f};
    A.mieH = 11;
    A.mieG = {0.6f, 0.68f, 0.9f};
    A.multi = 0.35f;
    A.intensity = 9;
    A.ground = {0.32f, 0.13f, 0.06f};
    return A;
}

namespace {
constexpr float kPi = 3.14159265f;
// Where a ray from o along unit d meets a sphere of radius r around the origin (near, far); none: far < 0.
Vector2 raySphere(Vector3 o, Vector3 d, float r) {
    float b = Vector3DotProduct(o, d), c = Vector3DotProduct(o, o) - r * r, h = b * b - c;
    if (h < 0) return {-1, -1};
    h = std::sqrt(h);
    return {-b - h, -b + h};
}
float hg(float c, float g) { return (1 - g * g) / (4 * kPi * std::pow(std::max(1e-4f, 1 + g * g - 2 * g * c), 1.5f)); }
Vector3 vexp(Vector3 v) { return {std::exp(v.x), std::exp(v.y), std::exp(v.z)}; }
Vector3 extinction(const Atmosphere& A, float odR, float odM) {
    Vector3 m = Vector3Add(A.mieScatter, A.mieAbsorb);
    return vexp({-(A.rayleigh.x * odR + m.x * odM), -(A.rayleigh.y * odR + m.y * odM), -(A.rayleigh.z * odR + m.z * odM)});
}
constexpr float kViewAlt = 0.05f;  // the viewer stands 50 m up: the ground, in the sky's terms
// Optical depth (gas, dust) from p toward the sun to the top of the air; none if the planet is in the way.
bool sunDepth(const Atmosphere& A, Vector3 p, Vector3 toSun, int n, float& odR, float& odM) {
    if (raySphere(p, toSun, A.planetR).x > 0) return false;
    float tl = raySphere(p, toSun, A.planetR + A.top).y, dl = tl / n;
    odR = odM = 0;
    for (int j = 0; j < n; ++j) {
        float h = Vector3Length(Vector3Add(p, Vector3Scale(toSun, dl * (j + 0.5f)))) - A.planetR;
        odR += std::exp(-h / A.rayleighH) * dl;
        odM += std::exp(-h / A.mieH) * dl;
    }
    return true;
}
}  // namespace

Vector3 atmoSunTransmittance(const Atmosphere& A, Vector3 toSun) {
    float odR, odM;
    if (!sunDepth(A, {0, A.planetR + kViewAlt, 0}, Vector3Normalize(toSun), 32, odR, odM)) return {0, 0, 0};
    return extinction(A, odR, odM);
}

Vector3 atmoRadiance(const Atmosphere& A, Vector3 dir, Vector3 toSun) {
    if (!A.on) return {0, 0, 0};
    const int N = 16, NL = 6;
    dir = Vector3Normalize(dir);
    toSun = Vector3Normalize(toSun);
    Vector3 o{0, A.planetR + kViewAlt, 0};
    float tmax = raySphere(o, dir, A.planetR + A.top).y;
    float g0 = raySphere(o, dir, A.planetR).x;
    bool ground = g0 > 0;
    if (ground) tmax = g0;
    float ds = tmax / N, odR = 0, odM = 0, c = Vector3DotProduct(dir, toSun);
    float pr = 3 / (16 * kPi) * (1 + c * c);
    Vector3 pm{hg(c, A.mieG.x), hg(c, A.mieG.y), hg(c, A.mieG.z)};
    float up = std::clamp((toSun.y + 0.1f) * 3, 0.0f, 1.0f);
    Vector3 msT = extinction(A, 0, A.mieH * 0.6f);
    Vector3 L{};
    for (int i = 0; i < N; ++i) {
        Vector3 p = Vector3Add(o, Vector3Scale(dir, ds * (i + 0.5f)));
        float h = Vector3Length(p) - A.planetR;
        float dR = std::exp(-h / A.rayleighH), dM = std::exp(-h / A.mieH);
        Vector3 Tv = extinction(A, odR + dR * ds * 0.5f, odM + dM * ds * 0.5f);
        odR += dR * ds, odM += dM * ds;
        float sR, sM;
        Vector3 Ts = sunDepth(A, p, toSun, NL, sR, sM) ? extinction(A, sR, sM) : Vector3{0, 0, 0};
        Vector3 sc{A.rayleigh.x * dR * pr + A.mieScatter.x * dM * pm.x, A.rayleigh.y * dR * pr + A.mieScatter.y * dM * pm.y,
                   A.rayleigh.z * dR * pr + A.mieScatter.z * dM * pm.z};
        Vector3 ms = Vector3Scale(Vector3Add(Vector3Scale(A.rayleigh, dR), Vector3Scale(A.mieScatter, dM)), A.multi / (4 * kPi) * up);
        L = Vector3Add(L, Vector3Scale(Vector3Multiply(Tv, Vector3Add(Vector3Multiply(Ts, sc), Vector3Multiply(ms, msT))), ds));
    }
    if (ground) {  // the ground far off, lit by the sun and seen through the air
        Vector3 Tv = extinction(A, odR, odM), Ts = atmoSunTransmittance(A, toSun);
        L = Vector3Add(L, Vector3Scale(Vector3Multiply(Vector3Multiply(Tv, Ts), A.ground), std::max(toSun.y, 0.0f) / kPi));
    }
    return Vector3Scale(L, A.intensity);
}

// For tuning on a signed build without rebuilding: MS_TUNE_<NAME>=value overrides a default.
float tune(const char* name, float def) {
    char key[64];
    std::snprintf(key, sizeof key, "MS_TUNE_%s", name);
    const char* v = std::getenv(key);
    return v ? float(std::atof(v)) : def;
}

void Gfx::updateSky(SceneLight& L) {
    skyLutReady_ = false;
    if (!L.atmo.on || L.space) return;
    static const float skyK = tune("SKY", 0.75f), sunK = tune("SUN", 2.1f);
    L.atmo.intensity *= skyK;
    const Atmosphere& A = L.atmo;
    Vector3 toSun = Vector3Normalize(Vector3Negate(Vector3Length(L.skySun) > 0 ? L.skySun : L.sunDir));
    float day = std::clamp((toSun.y + 0.12f) / 0.34f, 0.0f, 1.0f);
    day = day * day * (3 - 2 * day);
    float keep = L.legacySky;  // the doomsday sky keeps its own colours
    auto gam = [](Vector3 v) { return Vector3{std::pow(std::max(v.x, 0.0f), 1 / 2.2f), std::pow(std::max(v.y, 0.0f), 1 / 2.2f), std::pow(std::max(v.z, 0.0f), 1 / 2.2f)}; };
    auto mix = [&](Vector3 oldV, Vector3 newV) { return Vector3Lerp(newV, oldV, keep); };
    // Sunlight after its trip through the air (night keeps the soft moonlight the scene set).
    Vector3 T = atmoSunTransmittance(A, toSun);
    Vector3 sun = gam(Vector3Scale(T, sunK));
    L.sunColor = mix(L.sunColor, Vector3Lerp(L.sunColor, sun, day));
    // The sky straight up, at the horizon side-on to the sun, and the haze colour.
    Vector3 zen = atmoRadiance(A, {0.02f, 1, 0}, toSun);
    Vector3 side = Vector3Normalize(Vector3CrossProduct(Vector3{0, 1, 0}, Vector3{toSun.x, 0, toSun.z}));
    if (Vector3Length(side) < 0.5f) side = {1, 0, 0};
    Vector3 hz = atmoRadiance(A, Vector3Normalize(Vector3Add(side, Vector3{0, 0.04f, 0})), toSun);
    Vector3 top = gam(Vector3Scale(zen, 0.9f)), horizon = gam(Vector3Scale(hz, 0.9f));
    L.skyTop = mix(L.skyTop, Vector3Lerp(L.skyTop, top, day));
    L.skyHorizon = mix(L.skyHorizon, Vector3Lerp(L.skyHorizon, horizon, day));
    L.fogColor = mix(L.fogColor, Vector3Scale(L.skyHorizon, 0.95f));
    L.ambient = mix(L.ambient, Vector3Lerp(L.ambient, gam(Vector3Scale(Vector3Add(zen, hz), 0.55f)), day));
    renderSkyLut(L);
}

// Frame timing for before-and-after comparisons: MARTIAN_SEAS_BENCH=seconds
// prints the average and worst frame times (after 3 seconds of settling).
void benchFrame(float dt) {
    static const float secs = std::getenv("MARTIAN_SEAS_BENCH") ? float(std::atof(std::getenv("MARTIAN_SEAS_BENCH"))) : 0.0f;
    if (secs <= 0) return;
    static double t = 0, sum = 0, worst = 0;
    static int n = 0;
    static bool done = false;
    t += dt;
    if (done || t < 3) return;
    sum += dt, worst = std::max(worst, double(dt)), ++n;
    if (t >= 3 + secs) {
        std::fprintf(stderr, "bench: %d frames, average %.2f ms (%.1f fps), worst %.2f ms\n", n, sum / n * 1000, n / sum, worst * 1000);
        done = true;
    }
}

float Gfx::nextQuality(float q, int dir) {
    static const float kLevels[] = {0.75f, 1.0f, 1.5f, 2.0f};
    int i = 0;
    while (i < 3 && kLevels[i] < q - 0.01f) ++i;
    i = std::clamp(i + (dir > 0 ? 1 : -1), 0, 3);
    return std::min(kLevels[i], kMaxQuality);
}

void Gfx::adaptQuality(float dt) {
    // If frames take too long for a few seconds, draw fewer pixels: a level at
    // a time down to Low, then the costly effects go.
    if (dt > 1.0f / 40) slowTime += dt;
    else slowTime = std::max(0.0f, slowTime - dt * 0.5f);
    if (slowTime > 3 && (ssaa > 0.76f || fancy)) {
        if (ssaa > 0.76f) ssaa = nextQuality(ssaa, -1);
        else fancy = false;  // last: the reflections, light shafts, ambient occlusion and moving lights
        slowTime = 0;
        fastTime = 0;
    }
    // ...and go back up once frames are quick again (a slow moment while loading
    // should not leave the picture soft for the rest of the game).
    if (dt < 1.0f / 70) fastTime += dt;
    else fastTime = 0;
    if (fastTime > 8 && (ssaa < kMaxQuality - 0.01f || !fancy)) {
        if (!fancy) fancy = true;
        else ssaa = nextQuality(ssaa, 1);
        fastTime = 0;
    }
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------
static const char* kInfinity = "\xE2\x88\x9E";  // the font has no infinity sign: it is drawn

void Gfx::text(const std::string& s, float x, float y, float size, Color c, bool isBold) const {
    float k = ui();
    if (s == kInfinity) {  // two loops side by side
        float r = size * 0.2f, cy = (y + size * 0.55f) * k, th = std::max(1.5f, size * (isBold ? 0.075f : 0.06f)) * k;
        for (int i = 0; i < 2; ++i)
            DrawRing({(x + r + i * r * 1.8f) * k, cy}, r * k - th, r * k, 0, 360, 28, c);
        return;
    }
    DrawTextEx(isBold ? bold : font, s.c_str(), {x * k, y * k}, size * k, size * k * 0.02f, c);
}
float Gfx::textWidth(const std::string& s, float size, bool isBold) const {
    if (s == kInfinity) return size * 0.2f * 3.8f;
    float k = ui();
    return MeasureTextEx(isBold ? bold : font, s.c_str(), size * k, size * k * 0.02f).x / k;
}
namespace {
bool hasCyrillic(const std::string& s) {  // Anton has no Cyrillic letters (they are two bytes starting 0xD0-0xD1)
    for (unsigned char ch : s)
        if (ch == 0xD0 || ch == 0xD1) return true;
    return false;
}
}  // namespace
void Gfx::textFace(Face f, const std::string& s, float x, float y, float size, Color c, float spacing) const {
    float k = ui();
    const Font* fp = f == FACE_DISPLAY ? (hasCyrillic(s) ? &condBold : &display) : f == FACE_COND ? &cond : &condBold;
    if (!fp->texture.id) fp = &bold;  // the font file is missing: still show the words
    DrawTextEx(*fp, s.c_str(), {x * k, y * k}, size * k, size * k * spacing, c);
}
float Gfx::textFaceWidth(Face f, const std::string& s, float size, float spacing) const {
    float k = ui();
    const Font* fp = f == FACE_DISPLAY ? (hasCyrillic(s) ? &condBold : &display) : f == FACE_COND ? &cond : &condBold;
    if (!fp->texture.id) fp = &bold;
    return MeasureTextEx(*fp, s.c_str(), size * k, size * k * spacing).x / k;
}
void Gfx::textCentered(const std::string& s, float cx, float y, float size, Color c, bool isBold) const {
    text(s, cx - textWidth(s, size, isBold) / 2, y, size, c, isBold);
}
void Gfx::panel(float x, float y, float w, float h, Color c) const {
    float k = ui();
    DrawRectangleRounded({x * k, y * k, w * k, h * k}, 0.18f, 8, c);
}
