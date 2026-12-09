#pragma once
// Sculpted meshes: a shape is described as a signed distance function (negative
// inside), shapes are blended with smooth unions, and the surface is meshed on a
// fine grid (surface nets) with each point pulled exactly onto the surface and
// normals taken from the field itself, so curved shapes come out truly smooth.
#include <algorithm>
#include <cmath>
#include <thread>
#include <vector>

#include "raylib.h"
#include "raymath.h"

namespace sdf {

inline float length2(float x, float y) { return std::sqrt(x * x + y * y); }
inline float len(Vector3 p) { return std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z); }

inline float sphere(Vector3 p, Vector3 c, float r) { return len(Vector3Subtract(p, c)) - r; }
inline float ellipsoid(Vector3 p, Vector3 c, Vector3 r) {
    Vector3 q = Vector3Subtract(p, c);
    float k0 = len({q.x / r.x, q.y / r.y, q.z / r.z});
    float k1 = len({q.x / (r.x * r.x), q.y / (r.y * r.y), q.z / (r.z * r.z)});
    return k1 > 1e-9f ? k0 * (k0 - 1) / k1 : -std::min({r.x, r.y, r.z});
}
inline float roundBox(Vector3 p, Vector3 c, Vector3 half, float r) {
    Vector3 q{std::fabs(p.x - c.x) - half.x + r, std::fabs(p.y - c.y) - half.y + r, std::fabs(p.z - c.z) - half.z + r};
    float out = len({std::max(q.x, 0.0f), std::max(q.y, 0.0f), std::max(q.z, 0.0f)});
    return out + std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f) - r;
}
// cone with rounded ends: radius ra at a, rb at b
inline float roundCone(Vector3 p, Vector3 a, Vector3 b, float ra, float rb) {
    Vector3 ba = Vector3Subtract(b, a), pa = Vector3Subtract(p, a);
    float l2 = Vector3DotProduct(ba, ba);
    float h = std::clamp(Vector3DotProduct(pa, ba) / l2, 0.0f, 1.0f);
    // close enough to exact for the gentle tapers used here
    return len(Vector3Subtract(pa, Vector3Scale(ba, h))) - (ra + (rb - ra) * h);
}
inline float capsule(Vector3 p, Vector3 a, Vector3 b, float r) { return roundCone(p, a, b, r, r); }
// ring around the Y axis through c
inline float torusY(Vector3 p, Vector3 c, float R, float r) {
    Vector3 q = Vector3Subtract(p, c);
    return length2(length2(q.x, q.z) - R, q.y) - r;
}
inline float smin(float a, float b, float k) {
    if (k <= 0) return std::min(a, b);
    float h = std::max(k - std::fabs(a - b), 0.0f) / k;
    return std::min(a, b) - h * h * k * 0.25f;
}
inline float smax(float a, float b, float k) { return -smin(-a, -b, k); }
// a soft ridge (positive bump) of height h and half-width w centred at x = c
inline float ridge(float x, float c, float w, float h) {
    float t = (x - c) / w;
    return h * std::exp(-t * t);
}

// Mesh the surface d(p) = 0 inside the box [lo, hi]. colour(p) paints each vertex.
template <class D, class C>
Mesh mesh(D d, C colour, Vector3 lo, Vector3 hi, float cell) {
    int nx = int(std::ceil((hi.x - lo.x) / cell)) + 1, ny = int(std::ceil((hi.y - lo.y) / cell)) + 1,
        nz = int(std::ceil((hi.z - lo.z) / cell)) + 1;
    auto P = [&](int i, int j, int k) { return Vector3{lo.x + i * cell, lo.y + j * cell, lo.z + k * cell}; };
    auto G = [&](int i, int j, int k) { return (size_t(k) * ny + j) * nx + i; };
    std::vector<float> v(size_t(nx) * ny * nz);
    int threads = int(std::max(1u, std::min(16u, std::thread::hardware_concurrency())));
    {
        std::vector<std::thread> pool;
        for (int t = 0; t < threads; ++t)
            pool.emplace_back([&, t] {
                for (int k = t; k < nz; k += threads)
                    for (int j = 0; j < ny; ++j)
                        for (int i = 0; i < nx; ++i) v[G(i, j, k)] = d(P(i, j, k));
            });
        for (auto& th : pool) th.join();
    }
    auto grad = [&](Vector3 p) {
        float h = cell * 0.3f;
        Vector3 g{d({p.x + h, p.y, p.z}) - d({p.x - h, p.y, p.z}), d({p.x, p.y + h, p.z}) - d({p.x, p.y - h, p.z}),
                  d({p.x, p.y, p.z + h}) - d({p.x, p.y, p.z - h})};
        float l = len(g);
        return l > 1e-12f ? Vector3Scale(g, 1 / l) : Vector3{0, 1, 0};
    };
    // one vertex per cell that the surface passes through
    int cx = nx - 1, cy = ny - 1, cz = nz - 1;
    auto C_ = [&](int i, int j, int k) { return (size_t(k) * cy + j) * cx + i; };
    std::vector<int> idx(size_t(cx) * cy * cz, -1);
    std::vector<size_t> cells;
    for (int k = 0; k < cz; ++k)
        for (int j = 0; j < cy; ++j)
            for (int i = 0; i < cx; ++i) {
                int in = 0;
                for (int c = 0; c < 8; ++c) in += v[G(i + (c & 1), j + ((c >> 1) & 1), k + ((c >> 2) & 1))] < 0;
                if (in == 0 || in == 8) continue;
                idx[C_(i, j, k)] = int(cells.size());
                cells.push_back(C_(i, j, k));
            }
    std::vector<Vector3> pos(cells.size()), nrm(cells.size());
    std::vector<Color> col(cells.size());
    {
        std::vector<std::thread> pool;
        for (int t = 0; t < threads; ++t)
            pool.emplace_back([&, t] {
                static const int E[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
                for (size_t n = size_t(t); n < cells.size(); n += size_t(threads)) {
                    size_t c = cells[n];
                    int i = int(c % size_t(cx)), j = int((c / size_t(cx)) % size_t(cy)), k = int(c / (size_t(cx) * cy));
                    Vector3 sum{0, 0, 0};
                    int cnt = 0;
                    for (auto& e : E) {
                        int a = e[0], b = e[1];
                        float va = v[G(i + (a & 1), j + ((a >> 1) & 1), k + ((a >> 2) & 1))];
                        float vb = v[G(i + (b & 1), j + ((b >> 1) & 1), k + ((b >> 2) & 1))];
                        if ((va < 0) == (vb < 0)) continue;
                        float t2 = va / (va - vb);
                        Vector3 pa = P(i + (a & 1), j + ((a >> 1) & 1), k + ((a >> 2) & 1));
                        Vector3 pb = P(i + (b & 1), j + ((b >> 1) & 1), k + ((b >> 2) & 1));
                        sum = Vector3Add(sum, Vector3Lerp(pa, pb, t2));
                        ++cnt;
                    }
                    Vector3 p = Vector3Scale(sum, 1.0f / cnt);
                    for (int it = 0; it < 3; ++it) p = Vector3Subtract(p, Vector3Scale(grad(p), d(p)));  // onto the surface
                    pos[n] = p;
                    nrm[n] = grad(p);
                    // colour: averaged over a small neighbourhood so painted edges are smooth, not stair-stepped
                    float r = 0, g = 0, bl = 0, al = 0;
                    const float o = cell * 0.8f;
                    const Vector3 offs[7] = {{0, 0, 0}, {o, 0, 0}, {-o, 0, 0}, {0, o, 0}, {0, -o, 0}, {0, 0, o}, {0, 0, -o}};
                    for (auto& of : offs) {
                        Color cc = colour(Vector3Add(p, of));
                        r += cc.r; g += cc.g; bl += cc.b; al += cc.a;
                    }
                    col[n] = {(unsigned char)(r / 7 + 0.5f), (unsigned char)(g / 7 + 0.5f), (unsigned char)(bl / 7 + 0.5f), (unsigned char)(al / 7 + 0.5f)};
                }
            });
        for (auto& th : pool) th.join();
    }
    std::vector<float> V, N;
    std::vector<unsigned char> Cc;
    auto tri = [&](int a, int b, int c) {
        Vector3 fn = Vector3CrossProduct(Vector3Subtract(pos[size_t(b)], pos[size_t(a)]), Vector3Subtract(pos[size_t(c)], pos[size_t(a)]));
        Vector3 avg = Vector3Add(Vector3Add(nrm[size_t(a)], nrm[size_t(b)]), nrm[size_t(c)]);
        if (Vector3DotProduct(fn, avg) < 0) std::swap(b, c);
        for (int q : {a, b, c}) {
            Vector3 p = pos[size_t(q)], n = nrm[size_t(q)];
            V.insert(V.end(), {p.x, p.y, p.z});
            N.insert(N.end(), {n.x, n.y, n.z});
            Color cq = col[size_t(q)];
            Cc.insert(Cc.end(), {cq.r, cq.g, cq.b, cq.a});
        }
    };
    auto quad = [&](int a, int b, int c, int e) {
        if (a < 0 || b < 0 || c < 0 || e < 0) return;
        tri(a, b, c);
        tri(a, c, e);
    };
    for (int k = 1; k < nz - 1; ++k)
        for (int j = 1; j < ny - 1; ++j)
            for (int i = 1; i < nx - 1; ++i) {
                bool s0 = v[G(i, j, k)] < 0;
                if (i < nx - 1 && s0 != (v[G(i + 1, j, k)] < 0) && i < cx)  // edge along x
                    quad(idx[C_(i, j - 1, k - 1)], idx[C_(i, j, k - 1)], idx[C_(i, j, k)], idx[C_(i, j - 1, k)]);
                if (j < ny - 1 && s0 != (v[G(i, j + 1, k)] < 0) && j < cy)  // along y
                    quad(idx[C_(i - 1, j, k - 1)], idx[C_(i, j, k - 1)], idx[C_(i, j, k)], idx[C_(i - 1, j, k)]);
                if (k < nz - 1 && s0 != (v[G(i, j, k + 1)] < 0) && k < cz)  // along z
                    quad(idx[C_(i - 1, j - 1, k)], idx[C_(i, j - 1, k)], idx[C_(i, j, k)], idx[C_(i - 1, j, k)]);
            }
    Mesh m{};
    m.vertexCount = int(V.size() / 3);
    m.triangleCount = m.vertexCount / 3;
    if (m.vertexCount == 0) return m;
    m.vertices = (float*)MemAlloc(unsigned(V.size() * sizeof(float)));
    m.normals = (float*)MemAlloc(unsigned(N.size() * sizeof(float)));
    m.colors = (unsigned char*)MemAlloc(unsigned(Cc.size()));
    std::copy(V.begin(), V.end(), m.vertices);
    std::copy(N.begin(), N.end(), m.normals);
    std::copy(Cc.begin(), Cc.end(), m.colors);
    UploadMesh(&m, false);
    return m;
}

}  // namespace sdf
