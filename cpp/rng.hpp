#pragma once
// Small deterministic RNG and hash helpers. The map is generated from a seed
// on both the host and every client, so this must behave identically on
// every platform (std:: distributions do not guarantee that).
#include <cmath>
#include <cstdint>

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed = 1) : s(seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull) {
        if (s == 0) s = 1;
        next();
    }
    uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    int range(int lo, int hi) { return lo + int(next() % uint64_t(hi - lo + 1)); }  // inclusive
    float uni() { return float(next() >> 40) / float(1u << 24); }
    float uni(float a, float b) { return a + (b - a) * uni(); }
};

inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}
inline float hash2(int x, int y) {
    return float(hash32(uint32_t(x) * 73856093u ^ hash32(uint32_t(y) * 19349663u)) & 0xFFFFFF) / float(0x1000000);
}
inline float hash3(int x, int y, int z) {
    return float(hash32(uint32_t(x) * 73856093u ^ hash32(uint32_t(y) * 19349663u ^ hash32(uint32_t(z) * 83492791u))) & 0xFFFFFF) /
           float(0x1000000);
}
// Smooth 2D value noise in [0,1).
inline float vnoise(float x, float y) {
    int ix = int(std::floor(x)), iy = int(std::floor(y));
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    float a = hash2(ix, iy), b = hash2(ix + 1, iy), c = hash2(ix, iy + 1), d = hash2(ix + 1, iy + 1);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}
