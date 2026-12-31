#include "i18n.hpp"
#include "world.hpp"
#include "body.hpp"
#include "accounts.hpp"
#include "gunlook.hpp"
#include "clip.hpp"

#include "addons.hpp"
#include "shop.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <queue>
#include <sstream>

static constexpr float PI = 3.14159265f;

const char* modeName(Mode m) {
    switch (m) {
        case Mode::FFA: return tr("Free For All");
        case Mode::TDM: return tr("Team Deathmatch");
        case Mode::LMS: return tr("Last Man Standing");
        case Mode::Explore: return tr("Explore Mars");
        case Mode::GunGame: return tr("Gun Game");
        case Mode::Hill: return tr("King of the Hill");
        case Mode::Survival: return tr("Survival");
    }
    return "?";
}

float wallHeight(int type) {
    switch (type) {
        case ROCK: return 1.0f;
        case METAL: return 1.3f;
        case GLASS: return 1.3f;
        case CLIFF: return 2.6f;
        case TOWER: return 2.7f;
        case SKYSCRAPER: return 4.6f;
        case BORDER: return 3.2f;
        default: return 1.0f;
    }
}

float wallTop(int type) {
    if (type == EMPTY) return 0;
    if (type == BORDER) return 1e6f;
    return wallHeight(type) * 1.6f;
}

float wrapAngle(float a) {
    while (a > PI) a -= 2 * PI;
    while (a < -PI) a += 2 * PI;
    return a;
}

static const char* kBotNames[] = {"Rusty", "Dusty", "Tharsis", "Hellas", "Valles", "Gale", "Jezero",
                                  "Elysium", "Utopia", "Arcadia", "Crater", "Regolith", "Dune", "Noctis"};

// ---------------------------------------------------------------------------
// Map generation
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Places on Mars
// ---------------------------------------------------------------------------
//                       name                   lat      lon    hills crat canyon dunes mound mesas maze slope ice
const SiteStyle kSites[kSiteCount] = {
    {"Jezero Crater",        18.4f,   77.6f, 0.35f, 0.6f, 0.0f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f, false, "an old lake bed ringed by crater walls"},
    {"Gale Crater",          -5.4f,  137.8f, 0.30f, 0.4f, 0.0f, 0.4f, 1.0f, 0.0f, 0.0f, 0.0f, false, "Mount Sharp rises in layered terraces"},
    {"Valles Marineris",    -13.9f,  -59.2f, 0.35f, 0.2f, 1.0f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, false, "a canyon deeper than any on Earth"},
    {"Olympus Mons",         18.6f, -134.0f, 0.40f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, false, "lava slopes of the biggest volcano known"},
    {"Hellas Planitia",     -42.4f,   70.5f, 0.25f, 0.2f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, "a vast low basin of drifting dunes"},
    {"Utopia Planitia",      49.7f,  118.0f, 0.15f, 1.0f, 0.0f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f, false, "flat plains peppered with craters"},
    {"Noctis Labyrinthus",   -6.9f, -102.0f, 0.30f, 0.15f, 0.0f, 0.1f, 0.0f, 0.3f, 1.0f, 0.0f, false, "a maze of collapsed valleys"},
    {"North Polar Cap",      85.0f,    0.0f, 0.30f, 0.1f, 0.0f, 0.5f, 0.0f, 0.6f, 0.0f, 0.0f, true, "layered ice and frozen dust"},
    // from the shop
    {"Arsia Mons",           -8.3f, -120.5f, 0.35f, 0.2f, 0.0f, 0.1f, 0.0f, 0.0f, 0.0f, 0.8f, false, "a caldera ringed by steep lava walls"},
    {"Medusae Fossae",       -3.2f, -163.0f, 0.20f, 0.1f, 0.0f, 0.7f, 0.0f, 0.9f, 0.0f, 0.0f, false, "wind-carved ridges and long dunes"},
    {"Elysium Planitia",      3.0f,  154.7f, 0.12f, 0.5f, 0.0f, 0.2f, 0.0f, 0.0f, 0.0f, 0.2f, false, "smooth lava plains where InSight listened"},
    {"Hebes Chasma",         -1.1f,  -76.2f, 0.30f, 0.1f, 0.8f, 0.1f, 1.0f, 0.0f, 0.0f, 0.0f, false, "a closed canyon with a mesa in the middle"},
    {"Argyre Basin",        -49.7f,  -43.4f, 0.35f, 0.8f, 0.0f, 0.2f, 0.0f, 0.3f, 0.0f, 0.0f, true, "a frosty impact basin in the far south"},
    {"South Polar Cap",     -86.0f,    0.0f, 0.25f, 0.15f, 0.0f, 0.3f, 0.0f, 0.4f, 0.3f, 0.0f, true, "ice pits and frozen cliffs at the bottom of Mars"},
    // civilization: places people have built (also from the shop)
    {"New Ares City",        22.0f,  -40.0f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, "towers and streets of the biggest city on Mars", CITY_DOWNTOWN},
    {"Olympus Spaceport",    15.0f, -128.0f, 0.06f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.1f, false, "landing pads, hangars and a control tower", CITY_SPACEPORT},
    {"Hellas Dome Colony",  -38.0f,   66.0f, 0.08f, 0.0f, 0.0f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, false, "glass domes full of farms", CITY_DOMES},
    {"Old Jezero Town",      18.6f,   77.0f, 0.10f, 0.05f, 0.0f, 0.1f, 0.0f, 0.0f, 0.0f, 0.0f, false, "the first settlement: little houses round a square", CITY_TOWN},
};

std::string siteLabel(float lat, float lon) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.1f%c %.1f%c", std::fabs(lat), lat >= 0 ? 'N' : 'S', std::fabs(lon), lon >= 0 ? 'E' : 'W');
    return buf;
}

SiteStyle randomSite(float lat, float lon) {
    // The same coordinates always give the same kind of ground.
    Rng r(uint32_t(int(lat * 10 + 900) * 7919 + int(lon * 10 + 1800)));
    SiteStyle st{};
    st.name = tr("Uncharted ground");
    st.lat = lat; st.lon = lon;
    st.hills = r.uni(0.2f, 0.6f);
    st.craters = r.uni(0.15f, 1.0f);
    st.dunes = r.uni(0.0f, 0.8f);
    if (r.uni() < 0.25f) st.canyon = r.uni(0.5f, 1.0f);
    else if (r.uni() < 0.2f) st.mound = r.uni(0.5f, 1.0f);
    if (r.uni() < 0.3f) st.mesas = r.uni(0.3f, 1.0f);
    if (r.uni() < 0.15f) st.maze = r.uni(0.5f, 1.0f);
    if (r.uni() < 0.2f) st.slope = r.uni(0.4f, 1.0f);
    st.ice = std::fabs(lat) > 75;
    st.blurb = st.ice ? tr("frozen polar ground") : tr("somewhere nobody has walked before");
    return st;
}

// ---------------------------------------------------------------------------
// Other worlds
// ---------------------------------------------------------------------------
std::string globeName(uint32_t seed) {  // "Zorvax Prime", "Kelu-7", ...
    static const char* a[] = {"Ka", "Zor", "Vel", "Ny", "Thr", "Ix", "Ol", "Qua", "Sel", "Dra", "Mo", "Ery", "Pha", "Tu"};
    static const char* b[] = {"vax", "lun", "ria", "ton", "mis", "dor", "eth", "anu", "ox", "ira", "ul", "ek"};
    static const char* c[] = {"", "", " Prime", " Major", " Minor", "-7", "-9", " II", " IV"};
    Rng r(seed);
    return std::string(a[r.range(0, 13)]) + b[r.range(0, 11)] + c[r.range(0, 8)];
}

std::string globeNameFor(int style, uint32_t seed) {
    if (style == GLOBE_MARS) return "Mars";
    if (style == GLOBE_MOON) return seed == 22 ? "Deimos" : "Phobos";
    return globeName(seed);
}

Globe randomGlobe(int style) {
    Globe g;
    g.style = style;
    g.seed = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()) * 2654435761u ^ uint32_t(style * 7919);
    g.name = globeName(g.seed);
    return g;
}

float Globe::gravity() const {
    Rng r(seed);
    switch (style) {
        case GLOBE_MARS: return kGravity;
        case GLOBE_MOON: return kGravity * 0.3f;
        case STYLE_ICE: return kGravity * r.uni(0.85f, 1.2f);
        case STYLE_LAVA: return kGravity * r.uni(1.1f, 1.4f);
        case STYLE_OCEAN: return kGravity * r.uni(1.0f, 1.3f);
        default: return kGravity * r.uni(0.6f, 1.3f);
    }
}

// The kind of ground at one spot on another world.
static SiteStyle globeSite(const Globe& g, float lat, float lon) {
    SiteStyle st = randomSite(lat, lon);
    Rng r(g.seed ^ uint32_t(int(lat * 10 + 900) * 7919 + int(lon * 10 + 1800)));
    st.ice = false;
    switch (g.style) {
        case GLOBE_MOON:
            st.hills = r.uni(0.1f, 0.25f); st.craters = r.uni(1.2f, 1.8f); st.dunes = 0;
            st.canyon = st.maze = st.mesas = 0; st.mound = 0;
            st.blurb = tr("grey dust and craters - and you weigh almost nothing");
            break;
        case STYLE_ICE:
            st.ice = true; st.dunes = r.uni(0.2f, 0.7f); st.craters *= 0.4f;
            st.mesas = r.uni() < 0.6f ? r.uni(0.5f, 1.0f) : 0;
            st.blurb = tr("ice plains and frozen ridges");
            break;
        case STYLE_LAVA:
            st.mesas = r.uni(0.4f, 1.0f); st.craters *= 0.3f; st.dunes *= 0.2f;
            st.slope = r.uni(0.0f, 0.6f);
            if (r.uni() < 0.5f) st.mound = r.uni(0.6f, 1.0f);
            st.blurb = tr("black basalt over glowing cracks");
            break;
        case STYLE_OCEAN:
            st.hills = r.uni(0.25f, 0.45f); st.dunes = r.uni(0.3f, 0.8f); st.craters *= 0.15f;
            st.canyon = 0; st.maze = 0;
            st.blurb = tr("a shoreline under a blue-green sky");
            break;
        default:
            st.hills *= r.uni(0.8f, 1.6f);
            st.blurb = tr("bare rock under a strange sky");
            break;
    }
    return st;
}

namespace {
float fbmW(float x, float y, int oct) {  // 0..1
    float v = 0, a = 0.5f, norm = 0;
    for (int i = 0; i < oct; ++i) { v += a * vnoise(x, y); norm += a; x = x * 2.03f + 17.1f; y = y * 2.03f + 5.3f; a *= 0.5f; }
    return v / norm;
}
float smoothstepf(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
}  // namespace

float World::siteHeight(float x, float y) const {
    const SiteStyle& st = style;
    float X = x + ox_, Y = y + oy_;
    float h = st.hills * 7.0f * (fbmW(X * 0.03f, Y * 0.03f, 5) - 0.5f) * 2;
    h += st.dunes * (0.55f * std::sin(X * 0.32f + 3 * fbmW(X * 0.04f, Y * 0.04f, 2)) + 0.25f * std::sin(Y * 0.21f + X * 0.05f));
    h += st.slope * (x - W * 0.5f) * 0.14f;
    if (st.mound > 0) {  // a layered mountain in one corner
        float d = std::hypot(x - W * 0.92f, y - H * 0.88f) / (W * 0.45f);
        float m = 13 * st.mound * std::exp(-d * d * 1.4f);
        h += m + 0.28f * std::sin(m * 4.8f);
    }
    if (st.canyon > 0) {  // a winding trench across the map
        float line = H * 0.5f + 7 * std::sin(x * 0.07f + ox_ * 0.01f);
        float w = smoothstepf(11, 6, std::fabs(y - line));
        h += st.canyon * (6 - 9 * w);
    }
    if (st.maze > 0) {  // trenches along the noise's mid line
        float n = fbmW(X * 0.045f + 40, Y * 0.045f + 11, 3);
        h += st.maze * (4 * smoothstepf(0.02f, 0.09f, std::fabs(n - 0.5f)) - 2);
    }
    if (st.mesas > 0) h += st.mesas * 4.5f * smoothstepf(0.56f, 0.62f, fbmW(X * 0.05f + 3, Y * 0.05f + 9, 3));
    for (const auto& c : craters_) {
        float d = std::hypot(x - c.x, y - c.y) / c.r;
        if (d > 1.8f) continue;
        h += c.r * (-0.28f * std::max(0.0f, 1 - d * d) + 0.1f * std::exp(-(d - 1) * (d - 1) / 0.06f));
    }
    return h;
}

float World::terrain(float x, float y) const {
    if (hgt_.empty()) return 0;
    x = std::clamp(x, 0.0f, float(W) - 1e-4f);
    y = std::clamp(y, 0.0f, float(H) - 1e-4f);
    int ix = int(x), iy = int(y);
    float fx = x - ix, fy = y - iy;
    const float* row0 = &hgt_[size_t(iy) * (W + 1)];
    const float* row1 = row0 + (W + 1);
    float a = row0[ix] + (row0[ix + 1] - row0[ix]) * fx, b = row1[ix] + (row1[ix + 1] - row1[ix]) * fx;
    return a + (b - a) * fy;
}

float World::topAt(int x, int y) const {
    uint8_t c = cell(x, y);
    if (c == EMPTY) return pieceTop_.empty() ? -1e9f : pieceTop_[size_t(y) * W + x];  // a barricade, or open ground
    if (c == BORDER) return 1e6f;
    return base_[size_t(y) * W + x] + wallTop(c);
}

void World::generate(uint32_t s, Mode m, int siteIdx, float la, float lo, const Globe& gl) {
    seed = s;
    mode = m;
    globe = gl;
    if (globe.style == STYLE_GAS) globe.style = STYLE_ROCKY;  // nowhere to stand
    gravity = globe.gravity();
    jump = kJump * std::pow(gravity / kGravity, 0.35f);
    if (!globe.mars()) siteIdx = -1;  // the named sites are all on Mars
    Rng r(s);
    bool explore = m == Mode::Explore;
    W = H = explore ? 96 : 48;
    cells.assign(size_t(W) * H, EMPTY);

    // Where on Mars: shape the ground for this place.
    site = siteIdx;
    if (siteIdx >= 0 && siteIdx < kSiteCount) { style = kSites[siteIdx]; lat = style.lat; lon = style.lon; siteName = style.name; }
    else if (!globe.mars()) { lat = la; lon = lo; style = globeSite(globe, la, lo); siteName = globe.name + " " + siteLabel(la, lo); }
    else { lat = la; lon = lo; style = randomSite(la, lo); siteName = siteLabel(la, lo); }
    {
        Rng g(uint32_t(int(lat * 10 + 900) * 7919 + int(lon * 10 + 1800)) ^ (s * 2654435761u) ^ globe.seed);
        ox_ = g.uni(0, 500); oy_ = g.uni(0, 500);
        craters_.clear();
        int n = int(std::round(style.craters * 10));
        for (int i = 0; i < n; ++i) craters_.push_back({g.uni(-8.0f, W + 8.0f), g.uni(-8.0f, H + 8.0f), g.uni(3.5f, 11.0f)});
        hgt_.assign(size_t(W + 1) * (H + 1), 0);
        for (int y = 0; y <= H; ++y)
            for (int x = 0; x <= W; ++x) hgt_[size_t(y) * (W + 1) + x] = siteHeight(float(x), float(y));
        // shift so the middle of the map sits at height 0 (keeps numbers small)
        float mid = hgt_[size_t(H / 2) * (W + 1) + W / 2];
        for (auto& v : hgt_) v -= mid;
        hOffset_ = mid;
    }
    std::vector<std::array<int, 4>> flats;  // building footprints, levelled later
    for (int x = 0; x < W; ++x) { cells[x] = BORDER; cells[size_t(H - 1) * W + x] = BORDER; }
    for (int y = 0; y < H; ++y) { cells[size_t(y) * W] = BORDER; cells[size_t(y) * W + W - 1] = BORDER; }
    auto set = [&](int x, int y, uint8_t v) { if (x > 0 && y > 0 && x < W - 1 && y < H - 1) cells[size_t(y) * W + x] = v; };
    auto get = [&](int x, int y) { return cell(x, y); };

    // Habitat buildings: walls of metal with glass windows and doorways.
    auto building = [&](int bx, int by, int bw, int bh) {
        flats.push_back({bx, by, bw, bh});
        for (int x = bx; x < bx + bw; ++x)
            for (int y = by; y < by + bh; ++y) {
                bool edge = x == bx || y == by || x == bx + bw - 1 || y == by + bh - 1;
                if (edge) set(x, y, (r.range(0, 3) == 0 && (x + y) % 2) ? GLASS : METAL);
                else set(x, y, EMPTY);
            }
        for (int d = 0; d < 2; ++d) {  // two doorways, two cells wide
            int side = r.range(0, 3);
            if (side < 2) {
                int x = bx + r.range(1, bw - 3), y = side == 0 ? by : by + bh - 1;
                set(x, y, EMPTY); set(x + 1, y, EMPTY);
            } else {
                int y = by + r.range(1, bh - 3), x = side == 2 ? bx : bx + bw - 1;
                set(x, y, EMPTY); set(x, y + 1, EMPTY);
            }
        }
    };
    auto blob = [&](int cx, int cy, int rad, uint8_t type) {
        for (int y = cy - rad; y <= cy + rad; ++y)
            for (int x = cx - rad; x <= cx + rad; ++x) {
                float d = std::hypot(float(x - cx), float(y - cy));
                if (d <= rad + r.uni(-0.6f, 0.4f) && get(x, y) == EMPTY) set(x, y, type);
            }
    };

    decor.clear();
    // Is this patch of ground still open (with a margin)?
    auto clear = [&](int x0, int y0, int w0, int h0, int m) {
        for (int y = y0 - m; y < y0 + h0 + m; ++y)
            for (int x = x0 - m; x < x0 + w0 + m; ++x)
                if (x < 1 || y < 1 || x >= W - 1 || y >= H - 1 || get(x, y) != EMPTY) return false;
        return true;
    };
    auto fill = [&](int x0, int y0, int w0, int h0, uint8_t type) {
        for (int y = y0; y < y0 + h0; ++y)
            for (int x = x0; x < x0 + w0; ++x) set(x, y, type);
        flats.push_back({x0, y0, w0, h0});
    };
    auto nearMiddle = [&](float x, float y, float rad) { return std::hypot(x - W * 0.5f, y - H * 0.5f) < rad; };
    if (style.city == CITY_DOWNTOWN) {
        // a grid of blocks between streets three cells wide; towers, habitats and little parks
        const int street = 3, blk = 7;
        for (int by = 3; by + 4 < H - 2; by += blk + street)
            for (int bx = 3; bx + 4 < W - 2; bx += blk + street) {
                int bw = std::min(blk, W - 3 - bx), bh = std::min(blk, H - 3 - by);
                if (bw < 4 || bh < 4) continue;
                decor.push_back({bx - street * 0.5f, by - street * 0.5f, 0, DEC_LAMP});  // a lamp at each crossing
                flats.push_back({bx, by, bw, bh});
                if (nearMiddle(bx + bw * 0.5f, by + bh * 0.5f, blk)) {  // the square in the middle, with a statue
                    fill(bx + bw / 2, by + bh / 2, 1, 1, TOWER);
                    decor.push_back({bx + bw / 2 + 0.5f, by + bh / 2 + 0.5f, 0, DEC_STATUE});
                    continue;
                }
                int roll = r.range(0, 9);
                if (roll < 3) {  // one skyscraper
                    fill(bx + 1, by + 1, bw - 2, bh - 2, SKYSCRAPER);
                } else if (roll < 5) {  // two towers with an alley between
                    int half = (bw - 2) / 2;
                    fill(bx + 1, by + 1, half - 1 + 1, bh - 2, TOWER);
                    fill(bx + 1 + half + 1, by + 1, bw - 2 - half - 1, bh - 2, r.range(0, 1) ? TOWER : SKYSCRAPER);
                } else if (roll < 8) {  // a habitat you can walk into
                    building(bx, by, bw, bh);
                } else {  // a park: farm rows and a lamp
                    decor.push_back({bx + bw * 0.5f, by + bh * 0.5f, bw * 0.4f, DEC_FARM});
                    decor.push_back({bx + 1.0f, by + 1.0f, 0, DEC_LAMP});
                }
            }
    } else if (style.city == CITY_SPACEPORT) {
        // landing pads first, then hangars, the control tower and fuel tanks around them
        struct Pad { float x, y, r; };
        std::vector<Pad> pads = {{W * 0.28f, H * 0.3f, 4.5f}, {W * 0.72f, H * 0.3f, 4.5f}, {W * 0.5f, H * 0.74f, 5.5f}};
        if (explore) pads.push_back({W * 0.2f, H * 0.75f, 5}), pads.push_back({W * 0.8f, H * 0.7f, 5});
        for (auto& p : pads) {
            decor.push_back({p.x, p.y, p.r, DEC_PAD});
            for (int k = 0; k < 4; ++k)
                decor.push_back({p.x + std::cos(k * PI / 2 + PI / 4) * (p.r + 0.8f), p.y + std::sin(k * PI / 2 + PI / 4) * (p.r + 0.8f), 0, DEC_LAMP});
            int x0 = int(p.x - p.r), y0 = int(p.y - p.r);
            flats.push_back({x0, y0, int(p.r * 2), int(p.r * 2)});
        }
        auto offPads = [&](int x0, int y0, int w0, int h0) {
            for (auto& p : pads)
                if (x0 < p.x + p.r + 2 && x0 + w0 > p.x - p.r - 2 && y0 < p.y + p.r + 2 && y0 + h0 > p.y - p.r - 2) return false;
            return true;
        };
        auto place = [&](int w0, int h0, int tries, const std::function<void(int, int)>& put) {
            for (int t = 0; t < tries; ++t) {
                int x0 = r.range(2, W - w0 - 3), y0 = r.range(2, H - h0 - 3);
                if (offPads(x0, y0, w0, h0) && clear(x0, y0, w0, h0, 1) && !nearMiddle(x0 + w0 * 0.5f, y0 + h0 * 0.5f, 4)) { put(x0, y0); return; }
            }
        };
        place(3, 3, 300, [&](int x, int y) { fill(x, y, 3, 3, SKYSCRAPER); });  // the control tower
        for (int i = 0; i < (explore ? 7 : 3); ++i) place(10, 7, 200, [&](int x, int y) { building(x, y, 10, 7); });  // hangars
        for (int i = 0; i < (explore ? 10 : 5); ++i) place(2, 2, 100, [&](int x, int y) { fill(x, y, 2, 2, TOWER); });  // fuel tanks
        for (int i = 0; i < 14; ++i) blob(r.range(2, W - 3), r.range(2, H - 3), 0, ROCK);
    } else if (style.city == CITY_DOMES) {
        // glass domes with doors, farms inside, and a hub in the middle
        int domes = explore ? 14 : 6;
        for (int i = 0, tries = 0; i < domes && tries < 400; ++tries) {
            int R = r.range(4, 6), cx = r.range(R + 2, W - R - 3), cy = r.range(R + 2, H - R - 3);
            if (!clear(cx - R, cy - R, 2 * R + 1, 2 * R + 1, 1) || nearMiddle(float(cx), float(cy), R + 4)) continue;
            for (int y = cy - R; y <= cy + R; ++y)
                for (int x = cx - R; x <= cx + R; ++x) {
                    float d = std::hypot(float(x - cx), float(y - cy));
                    if (d > R - 0.5f && d <= R + 0.5f) set(x, y, GLASS);
                }
            float da = r.uni(0, PI);  // two doors, opposite each other
            for (int k = 0; k < 2; ++k) {
                float a = da + k * PI;
                for (int s = -1; s <= 1; ++s) {
                    int x = int(std::round(cx + std::cos(a) * R - std::sin(a) * s * 0.8f)), y = int(std::round(cy + std::sin(a) * R + std::cos(a) * s * 0.8f));
                    if (get(x, y) == GLASS) set(x, y, EMPTY);
                }
            }
            flats.push_back({cx - R, cy - R, 2 * R + 1, 2 * R + 1});
            decor.push_back({cx + 0.5f, cy + 0.5f, R + 0.5f, DEC_DOME});
            decor.push_back({cx + 0.5f, cy + 0.5f, R * 0.55f, DEC_FARM});
            ++i;
        }
        building(W / 2 - 4, H / 2 + 3, 9, 6);  // the hub
        for (int i = 0; i < 8; ++i) decor.push_back({r.uni(3, W - 3.0f), r.uni(3, H - 3.0f), 0, DEC_LAMP});
        for (int i = 0; i < 18; ++i) blob(r.range(2, W - 3), r.range(2, H - 3), 0, ROCK);
    } else if (style.city == CITY_TOWN) {
        // the old town: a square with a monument, little houses and a few taller blocks round it
        int sq = 6;
        fill(W / 2, H / 2 - 3, 1, 1, TOWER);  // the monument
        decor.push_back({W / 2 + 0.5f, H / 2 - 2.5f, 0, DEC_STATUE});
        for (int k = 0; k < 4; ++k) decor.push_back({W / 2 + 0.5f + std::cos(k * PI / 2) * sq, H / 2 + 0.5f + std::sin(k * PI / 2) * sq, 0, DEC_LAMP});
        int houses = explore ? 50 : 16;
        for (int i = 0, tries = 0; i < houses && tries < 600; ++tries) {
            int bw = r.range(4, 6), bh = r.range(4, 5), x0 = r.range(2, W - bw - 3), y0 = r.range(2, H - bh - 3);
            if (!clear(x0, y0, bw, bh, 1) || nearMiddle(x0 + bw * 0.5f, y0 + bh * 0.5f, sq + 3)) continue;
            if (r.range(0, 4) == 0) fill(x0 + 1, y0 + 1, bw - 2, bh - 2, TOWER);  // a block of flats
            else building(x0, y0, bw, bh);
            if (r.range(0, 2) == 0) decor.push_back({x0 - 0.6f, y0 - 0.6f, 0, DEC_LAMP});
            ++i;
        }
        for (int i = 0; i < 4; ++i) decor.push_back({r.uni(4, W - 4.0f), r.uni(4, H - 4.0f), r.uni(1.5f, 2.5f), DEC_FARM});
    } else if (!explore) {
        for (int i = 0; i < 5; ++i) {
            int bw = r.range(6, 9), bh = r.range(5, 8);
            building(r.range(2, W - bw - 3), r.range(2, H - bh - 3), bw, bh);
        }
        for (int i = 0; i < 28; ++i) blob(r.range(2, W - 3), r.range(2, H - 3), r.range(0, 1), ROCK);
        for (int i = 0; i < 3; ++i) blob(r.range(4, W - 5), r.range(4, H - 5), 2, CLIFF);
    } else {  // Explore Mars in the wild
        for (int i = 0; i < 14; ++i) blob(r.range(4, W - 5), r.range(4, H - 5), r.range(2, 5), CLIFF);
        for (int i = 0; i < 140; ++i) blob(r.range(2, W - 3), r.range(2, H - 3), r.range(0, 1), ROCK);
        // Home base in the middle
        int cx = W / 2, cy = H / 2;
        for (int y = cy - 7; y <= cy + 7; ++y) for (int x = cx - 7; x <= cx + 7; ++x) set(x, y, EMPTY);
        building(cx - 4, cy - 3, 9, 7);
    }

    // Level the ground under buildings, easing into the land around them.
    for (const auto& f : flats) {
        int x0 = f[0], y0 = f[1], x1 = f[0] + f[2], y1 = f[1] + f[3];
        float sum = 0;
        int cnt = 0;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) { sum += hgt_[size_t(y) * (W + 1) + x]; ++cnt; }
        float level = sum / cnt;
        const int M = 4;
        for (int y = std::max(0, y0 - M); y <= std::min(H, y1 + M); ++y)
            for (int x = std::max(0, x0 - M); x <= std::min(W, x1 + M); ++x) {
                float dx = float(std::max({x0 - x, 0, x - x1})), dy = float(std::max({y0 - y, 0, y - y1}));
                float w = 1 - smoothstepf(0.5f, float(M), std::hypot(dx, dy));
                float& h = hgt_[size_t(y) * (W + 1) + x];
                h += (level - h) * w;
            }
    }
    base_.assign(size_t(W) * H, 0);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float* r0 = &hgt_[size_t(y) * (W + 1) + x];
            base_[size_t(y) * W + x] = 0.25f * (r0[0] + r0[1] + r0[W + 1] + r0[W + 2]);
        }

    // Keep only the area reachable from the middle; seal off the rest.
    int startIdx = -1;
    {
        float best = 1e9f;
        for (int y = 1; y < H - 1; ++y)
            for (int x = 1; x < W - 1; ++x)
                if (get(x, y) == EMPTY) {
                    float d = std::hypot(float(x - W / 2), float(y - H / 2));
                    if (d < best) { best = d; startIdx = y * W + x; }
                }
        std::vector<char> seen(cells.size(), 0);
        std::queue<int> q;
        q.push(startIdx);
        seen[size_t(startIdx)] = 1;
        while (!q.empty()) {
            int c = q.front(); q.pop();
            int x = c % W, y = c / W;
            const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k) {
                int nx = x + dx[k], ny = y + dy[k];
                if (get(nx, ny) != EMPTY) continue;
                int ni = ny * W + nx;
                if (!seen[size_t(ni)]) { seen[size_t(ni)] = 1; q.push(ni); }
            }
        }
        free_.clear();
        for (size_t i = 0; i < cells.size(); ++i) {
            if (cells[i] != EMPTY) continue;
            if (!seen[i]) cells[i] = ROCK;
            else free_.push_back(int(i));
        }
    }
    // lamps and statues only where there is open ground (or the statue's plinth) under them
    decor.erase(std::remove_if(decor.begin(), decor.end(), [&](const Decor& d) {
        uint8_t c = cell(int(std::floor(d.x)), int(std::floor(d.y)));
        return d.kind == DEC_LAMP ? c != EMPTY : d.kind == DEC_STATUE ? c != TOWER : false;
    }), decor.end());
    startX = startIdx % W + 0.5f;
    startY = startIdx / W + 0.5f;

    auto randomFree = [&](float minDistFromStart) {
        for (int tries = 0; tries < 500; ++tries) {
            int c = free_[size_t(r.range(0, int(free_.size()) - 1))];
            float x = c % W + 0.5f, y = c / W + 0.5f;
            if (std::hypot(x - startX, y - startY) >= minDistFromStart) return std::make_pair(x, y);
        }
        int c = free_[0];
        return std::make_pair(c % W + 0.5f, c / W + 0.5f);
    };

    pickups.clear();
    landmarks.clear();
    if (!explore) {
        for (int i = 0; i < 6; ++i) { auto p = randomFree(0); pickups.push_back({p.first, p.second, 0, -1}); }
        for (int i = 0; i < 8; ++i) {  // weapon crates
            auto p = randomFree(0);
            int total = 0;
            for (auto& g : kGuns) total += g.crateWeight;
            int roll = r.range(0, total - 1), gun = GUN_DUST;
            for (int g = 0; g < GUN_COUNT; ++g) { if (roll < kGuns[g].crateWeight) { gun = g; break; } roll -= kGuns[g].crateWeight; }
            pickups.push_back({p.first, p.second, 0, gun});
        }
        pumps.clear();
        if (m == Mode::Survival)
            for (int i = 0; i < 4; ++i) {  // pumpjacks, spread out over the map
                std::pair<float, float> p;
                for (int tries = 0; tries < 200; ++tries) {
                    p = randomFree(6);
                    bool ok = !solid(p.first + 1, p.second) && !solid(p.first - 1, p.second);
                    for (auto& o : pumps) if (std::hypot(o.x - p.first, o.y - p.second) < 14) ok = false;
                    if (ok) break;
                }
                pumps.push_back({p.first, p.second, r.uni(0, 2 * PI), 0});
            }
    } else {
        struct Def { int kind; const char* name; };
        const Def defs[] = {
            {LM_LANDER, "Ares Lander"},      {LM_ROVER, "Abandoned Rover"}, {LM_MONOLITH, "Red Monolith"},
            {LM_FLAG, "First Flag"},         {LM_ICE, "Ice Spring"},        {LM_BEACON, "Signal Beacon"},
            {LM_DISH, "Deep Dish Array"},    {LM_SKULL, "Fossil Bed"},
        };
        for (const auto& d : defs) {
            std::pair<float, float> p;
            for (int tries = 0; tries < 200; ++tries) {
                // The lander is close to home; everything else is out in the wild.
                p = d.kind == LM_LANDER ? randomFree(9) : randomFree(18);
                if (d.kind == LM_LANDER && std::hypot(p.first - startX, p.second - startY) > 16) continue;
                bool ok = true;
                for (auto& l : landmarks) if (std::hypot(l.x - p.first, l.y - p.second) < 14) ok = false;
                if (ok) break;
            }
            landmarks.push_back({p.first, p.second, d.kind, d.name, false});
        }
    }
    placeVehicles(r);
}

void World::setupPlayers(const std::string& humanName, bool ownerHere) {
    players.clear();
    botNames_.assign(std::begin(kBotNames), std::end(kBotNames));
    Rng r(seed ^ 0xB07);
    for (size_t i = botNames_.size(); i > 1; --i) std::swap(botNames_[i - 1], botNames_[size_t(r.range(0, int(i) - 1))]);
    int n = mode == Mode::Explore ? 1 : kMaxPlayers;
    for (int i = 0; i < n; ++i) {
        Player p;
        p.id = i;
        p.human = i == 0;
        p.name = i == 0 ? humanName : botNames_[size_t(i - 1)];
        p.team = mode == Mode::TDM ? i % 2 : 0;
        p.owner = i == 0 && ownerHere;
        if (i > 0 && r.range(0, 2) > 0) {  // bots show off the shop's suits (not the limited ones)
            p.suit = r.range(1, kSuitCount);
            if (suitItem(p.suit)->limited) p.suit = 0;
        }
        players.push_back(p);
    }
    newMatch();
}

// ---------------------------------------------------------------------------
// Kitbashing in a match: parts off knocked-out players' guns, snapped onto
// your own gun there and then, and barricades placed into the world
// ---------------------------------------------------------------------------
int partCount(int slot) {
    static const int n[kPartSlots] = {GB_COUNT, GBR_COUNT, GS_COUNT, GG_COUNT, GSI_COUNT, GM_COUNT, GMZ_COUNT, GX_COUNT};
    return slot >= 0 && slot < kPartSlots ? n[slot] : 1;
}

std::string partName(int part) {
    static const char* slotNames[kPartSlots] = {"body", "barrel", "stock", "grip", "sight", "magazine", "muzzle", "extra"};
    static const char* const* names[kPartSlots] = {kGunBodyNames, kGunBarrelNames, kGunStockNames, kGunGripNames,
                                                    kGunSightNames, kGunMagNames, kGunMuzzleNames, kGunExtraNames};
    int slot = std::clamp(part >> 4, 0, kPartSlots - 1), v = std::clamp(part & 15, 0, partCount(slot) - 1);
    return std::string(tr(names[slot][v])) + " (" + tr(slotNames[slot]) + ")";
}

void World::kitSnap(Player& p, int i) {
    if (i < 0 || i >= kBagSize || p.bag[i] < 0 || !p.alive) return;
    const int part = p.bag[i], slot = std::clamp(part >> 4, 0, kPartSlots - 1), v = std::clamp(part & 15, 0, partCount(slot) - 1);
    GunLook g;
    const GunLook* cur = p.gunLook.empty() ? nullptr : gunLookFor(p.gunLook);
    if (cur) g = *cur;
    else g.name = kGuns[p.gun].name;
    if (!isCustomGun(p.gun)) g.gun = p.gun;
    g.model.clear();  // the parts show, not an imported model
    int* slots[kPartSlots] = {&g.body, &g.barrel, &g.stock, &g.grip, &g.sight, &g.mag, &g.muzzle, &g.extra};
    *slots[slot] = v;
    std::string recipe = encodeGunLook(g);
    if (recipe.size() > kMaxGunLookRecipe || !gunLookFor(recipe)) return;
    // this gun's own look is replaced; a look for every gun stays for the others
    auto& list = p.gunLooks;
    auto at = std::find(list.begin(), list.end(), p.gunLook);
    if (cur && cur->gun == g.gun && at != list.end()) *at = recipe;
    else list.insert(list.begin(), recipe);
    if (list.size() > 16) list.resize(16);
    p.gunLook = pickGunLook(list, p.gun);
    p.bag[i] = -1;
    p.gunAnim = GA_INSPECT, p.gunAnimT = 0;  // turn it over to admire it
    if (p.human) addFeed(trf("{0} snapped a {1} onto the {2}", {p.name, partName(part), tr(kGuns[p.gun].name)}), 3);
}

void World::kitPlace(Player& p) {
    if (!p.alive) return;
    int i = kBagSize - 1;
    while (i >= 0 && p.bag[i] < 0) --i;
    if (i < 0) {
        if (p.human) addFeed(tr("A barricade takes a part: knock someone out and pick one up."), 3);
        return;
    }
    int cx = int(std::floor(p.x + std::cos(p.a) * 1.5f)), cy = int(std::floor(p.y + std::sin(p.a) * 1.5f));
    if (cell(cx, cy) != EMPTY || topAt(cx, cy) > -1e8f) return;
    float gz = terrain(cx + 0.5f, cy + 0.5f);
    if (std::fabs(gz - p.z) > 1.2f) return;
    for (auto& q : players)
        if (q.alive && std::fabs(q.x - (cx + 0.5f)) < 0.85f && std::fabs(q.y - (cy + 0.5f)) < 0.85f) return;  // someone stands there
    int mine = 0;
    for (auto& pc : pieces) mine += pc.owner == p.id;
    if (mine >= kMaxPieces)  // the oldest goes
        for (size_t k = 0; k < pieces.size(); ++k)
            if (pieces[k].owner == p.id) { pieces.erase(pieces.begin() + long(k)); break; }
    unsigned char c[3] = {200, 200, 210};
    if (const GunLook* g = p.gunLook.empty() ? nullptr : gunLookFor(p.gunLook)) c[0] = g->main[0], c[1] = g->main[1], c[2] = g->main[2];
    pieces.push_back({cx, cy, p.id, kPieceLife, c[0], c[1], c[2], std::fabs(std::cos(p.a)) > std::fabs(std::sin(p.a)) ? 1 : 0});
    p.bag[i] = -1;
    piecesChanged();
    if (p.human) addFeed(tr("Barricade up"), 2);
}

void World::breakPieces(float x, float y, float r) {
    size_t n = pieces.size();
    pieces.erase(std::remove_if(pieces.begin(), pieces.end(),
                                [&](const Piece& pc) { return std::hypot(pc.x + 0.5f - x, pc.y + 0.5f - y) < r + 0.5f; }),
                 pieces.end());
    if (pieces.size() != n) {
        effects.push_back({FX_BLAST, x, y, x, y, 0.4f, GUN_REGOLITH, terrain(x, y) + 0.7f, terrain(x, y) + 0.7f});
        piecesChanged();
    }
}

void World::piecesChanged() {
    if (pieces.empty()) { pieceTop_.clear(); return; }
    pieceTop_.assign(size_t(W) * size_t(H), -1e9f);
    for (const Piece& pc : pieces)
        if (pc.x >= 0 && pc.y >= 0 && pc.x < W && pc.y < H)
            pieceTop_[size_t(pc.y) * W + pc.x] = terrain(pc.x + 0.5f, pc.y + 0.5f) + kPieceHeight;
}

bool rulesGunAllowed(int gun) { return gun >= 0 && gun < GUN_COUNT && gun != GUN_OWNER; }

std::string encodeRules(const Rules& r) {
    std::string n;
    for (char ch : r.name) n += ch == ',' || ch == '\n' || ch == '\r' ? ' ' : ch;
    return "M1," + n + "," + std::to_string(r.base) + "," + std::to_string(r.target) + "," + std::to_string(r.lives) + "," +
           std::to_string(r.minutes) + "," + std::to_string(r.gravity) + "," + std::to_string(r.damage) + "," + std::to_string(r.weapons) + "," +
           std::to_string(r.gun) + "," + (r.grenades ? "1" : "0") + "," + (r.regen ? "1" : "0") + "," + std::to_string(r.paradox) + "," +
           std::to_string(r.doom);
}

bool decodeRules(const std::string& s, Rules& r) {
    r = Rules{};
    std::vector<std::string> v;
    std::string cur;
    for (char ch : s) { if (ch == ',') v.push_back(cur), cur.clear(); else cur += ch; }
    v.push_back(cur);
    if (v.size() != 14 || v[0] != "M1") return false;
    auto num = [&](size_t i, int lo, int hi) { return std::clamp(std::atoi(v[i].c_str()), lo, hi); };
    Rules o;
    o.name = v[1].substr(0, 32);
    for (char& ch : o.name) if (static_cast<unsigned char>(ch) < 32) ch = ' ';
    if (o.name.empty()) return false;
    o.base = num(2, 0, int(Mode::Hill));
    if (o.base == int(Mode::Explore)) o.base = int(Mode::FFA);
    o.target = num(3, 0, 300);
    o.lives = num(4, 0, 20);
    o.minutes = num(5, 0, 30);
    o.gravity = num(6, 20, 250);
    o.damage = num(7, 25, 400);
    o.weapons = num(8, 0, WEAPONS_COUNT - 1);
    o.gun = num(9, 0, GUN_COUNT - 1);
    if (!rulesGunAllowed(o.gun)) o.gun = GUN_REGOLITH;
    o.grenades = v[10] != "0";
    o.regen = v[11] != "0";
    o.paradox = num(12, -1, 2);
    o.doom = num(13, -1, 2);
    r = o;
    return true;
}

int World::target(int i) const {
    if (rules.on()) {
        if (i == 2 && rules.lives > 0) return rules.lives;
        if (i < 2 && rules.target > 0) return rules.target;
    }
    return kTarget[std::clamp(i, 0, 2)];
}

void World::applyRules() {
    if (!rules.on()) return;
    gravity = globe.gravity() * rules.gravity / 100.0f;
    jump = kJump * std::pow(gravity / kGravity, 0.35f);
    if (rules.doom >= 0) doomRate = rules.doom;
    if (rules.paradox >= 0) paradoxRate = rules.paradox;
}

void World::newMatch() {
    rng_ = Rng(uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()) ^ seed);
    teamScore[0] = teamScore[1] = 0;
    timeLeft = rules.on() && rules.minutes > 0 ? rules.minutes * 60.0f : mode == Mode::LMS ? 360 : 300;
    overTimer = 0;
    winner.clear();
    winnerId = winnerTeam = -1;
    feed.clear();
    effects.clear();
    helpers.clear();
    grenades.clear();
    for (auto& pk : pickups) pk.timer = 0;
    drops.clear();
    if (!free_.empty()) {  // King of the Hill: the open ground nearest the middle of the map
        float bd = 1e9f;
        for (int c : free_) {
            float x = c % W + 0.5f, y = c / W + 0.5f, d = std::hypot(x - W / 2.0f, y - H / 2.0f);
            if (d < bd) { bd = d; hillX = x; hillY = y; }
        }
    }
    pieces.clear();
    piecesChanged();
    for (auto& p : players) {
        for (int& x : p.bag) x = -1;
        p.level = 0;
        p.hillTime = 0;
        p.streak = p.bobStreak = 0;
        p.kills = p.deaths = 0;
        p.lives = target(2);
        p.alive = false;
        p.killedBy = -1;
        spawn(p);
    }
    for (auto& v : vehicles) {
        v.x = v.spawnX; v.y = v.spawnY; v.a = v.spawnA; v.z = groundAt(v.x, v.y, kVehicles[v.kind].radius * 0.8f); v.speed = v.vz = 0;
        v.hp = float(kVehicles[v.kind].hp); v.alive = true; v.respawn = 0;
        for (int& s : v.seats) s = -1;
    }
    if (mode == Mode::Explore) {
        Player& p = players[0];
        p.x = startX; p.y = startY; p.a = -PI / 2; p.z = groundAt(p.x, p.y);
        clock = 40;  // start mid-morning
        if (const char* c = std::getenv("MARTIAN_SEAS_CLOCK")) clock = float(std::atof(c));  // for screenshots
    }
    // Will the doomsday rocket fly this time?
    doomT = -1;
    doomDone = false;
    meteors_.clear();
    doomIn = -1;
    wave = 0;
    waveOn = false;
    waveT = 0;
    invHp = 0;
    invHpMax = 1;
    colony = 100;
    for (auto& pj : pumps) pj.oil = 30;
    for (auto& p : players) p.oil = 0, p.up = 0;
    if (mode == Mode::Survival) {
        for (auto& p : players) p.team = 0;
        addFeed(tr("Worlds are falling on Mars: shoot them down!"), 8);
        addFeed(tr("Oil from pumpjacks, U to upgrade weapons"), 8);
        if (const char* e = std::getenv("MARTIAN_SEAS_WAVE")) {  // for testing: "wave,seconds" starts there
            wave = std::clamp(std::atoi(e) - 1, 0, kWaves - 1);
            const char* c = std::strchr(e, ',');
            waveT = (wave == 0 ? kFirstBreak : kWaveBreak) + 1;
            testWaveT_ = c ? float(std::atof(c + 1)) : 0;
        }
    }
    if (globe.mars() && doomRate > 0 && mode != Mode::Survival) {
        if (mode == Mode::Explore) doomIn = doomRate == 2 ? rng_.uni(60, 150) : rng_.uni(300, 600);
        else if (rng_.uni() < (doomRate == 2 ? 0.8f : 0.3f)) doomIn = rng_.uni(60, 220);
    }
    if (const char* e = std::getenv("MARTIAN_SEAS_DOOM")) doomIn = std::max(0.1f, float(std::atof(e)));  // for testing
    // Time paradoxes: the first one comes a while into the match
    paradox = PARA_NONE;
    paraT = paraLen = 0;
    paraHero = -1;
    past.clear();
    paraIn = paradoxRate == 0 ? -1 : paradoxRate == 2 ? rng_.uni(25, 60) : rng_.uni(50, 130);
    if (const char* e = std::getenv("MARTIAN_SEAS_PARADOX")) {  // for testing: "kind[,seconds]" (kind 1-6)
        const char* c = std::strchr(e, ',');
        paraIn = c ? std::max(0.1f, float(std::atof(c + 1))) : 7;
    }
}

bool World::enemies(const Player& a, const Player& b) const {
    if (a.id == b.id || mode == Mode::Explore || mode == Mode::Survival) return false;
    return mode != Mode::TDM || a.team != b.team;
}

void World::spawn(Player& p) {
    float bestScore = -1e9f, bx = startX, by = startY;
    for (int i = 0; i < 24 && !free_.empty(); ++i) {
        int c = free_[size_t(rng_.range(0, int(free_.size()) - 1))];
        float x = c % W + 0.5f, y = c / W + 0.5f;
        float nearest = 40;
        for (auto& q : players)
            if (q.alive && enemies(p, q)) nearest = std::min(nearest, std::hypot(q.x - x, q.y - y));
        float score = nearest;
        if (mode == Mode::TDM) score += ((p.team == 0) == (x < W / 2.0f)) ? 10 : 0;
        if (score > bestScore) { bestScore = score; bx = x; by = y; }
    }
    p.x = bx; p.y = by;
    p.a = std::atan2(H / 2.0f - by, W / 2.0f - bx);
    p.z = groundAt(bx, by); p.vz = p.vx = p.vy = 0; p.pitch = 0;
    p.fuel = 1; p.gliding = false; p.thrusting = false;
    p.vehicle = p.seat = -1;
    p.hp = 100;
    p.alive = true;
    armPlayer(p);
    p.respawn = 0;
    p.hurt = p.flash = 0;
    p.shield = 1.5f;  // a moment of spawn protection
    p.grenades = rules.on() && !rules.grenades ? 0 : kStartGrenades;
    p.meleeT = p.meleeCool = p.throwCool = 0;
    p.emote = 0;
    p.emoteT = 0;
    p.enemy = -1;
    p.hasGoal = false;
    p.path.clear();
}

// ---------------------------------------------------------------------------
// Rays
// ---------------------------------------------------------------------------
float World::cast(float px, float py, float ang, int* type, float* u, int* side) const {
    float dx = std::cos(ang), dy = std::sin(ang);
    int mx = int(std::floor(px)), my = int(std::floor(py));
    float ddx = dx == 0 ? 1e30f : std::fabs(1 / dx), ddy = dy == 0 ? 1e30f : std::fabs(1 / dy);
    int sx, sy;
    float tx, ty;
    if (dx < 0) { sx = -1; tx = (px - mx) * ddx; } else { sx = 1; tx = (mx + 1 - px) * ddx; }
    if (dy < 0) { sy = -1; ty = (py - my) * ddy; } else { sy = 1; ty = (my + 1 - py) * ddy; }
    for (int i = 0; i < 400; ++i) {
        int s;
        float d;
        if (tx < ty) { d = tx; tx += ddx; mx += sx; s = 0; }
        else { d = ty; ty += ddy; my += sy; s = 1; }
        uint8_t c = cell(mx, my);
        if (c != EMPTY) {
            if (type) *type = c;
            if (u) {
                float hit = s == 0 ? py + d * dy : px + d * dx;
                *u = hit - std::floor(hit);
            }
            if (side) *side = s;
            return d;
        }
    }
    return 100;
}

bool World::los(float x0, float y0, float x1, float y1) const {
    float d = std::hypot(x1 - x0, y1 - y0);
    return cast(x0, y0, std::atan2(y1 - y0, x1 - x0)) >= d;
}

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------
void World::movePlayer(Player& p, float dx, float dy) {
    if (!blockedAt(p.x + dx, p.y, p.z, 0.25f)) p.x += dx;
    else p.vx = 0;
    if (!blockedAt(p.x, p.y + dy, p.z, 0.25f)) p.y += dy;
    else p.vy = 0;
}

// Everyone starts each life with the Bob Gun; the owner also gets the Owner Gun.
void World::armPlayer(Player& p) {
    for (int g = 0; g < GUN_SLOTS; ++g) p.ammo[g] = 0;
    if (mode == Mode::GunGame) {  // only the gun your place on the ladder gives you, and it never runs out
        int g = kGunLadder[std::clamp(p.level, 0, kGunLadderSize - 1)];
        p.ammo[g] = -1;
        p.gun = g;
        return;
    }
    if (rules.on() && rules.weapons != WEAPONS_CRATES) {  // a custom mode: everyone has the same
        if (rules.weapons == WEAPONS_FISTS) { p.gun = GUN_BOB; return; }  // no gun: fists and grenades
        int g = rules.weapons == WEAPONS_ONE && rulesGunAllowed(rules.gun) ? rules.gun : GUN_BOB;
        p.ammo[g] = -1;
        p.gun = g;
        return;
    }
    p.ammo[GUN_BOB] = -1;
    p.gun = GUN_BOB;
    if (p.kitSec >= 0 && p.kitSec < GUN_SLOTS && isSecondary(p.kitSec)) p.ammo[p.kitSec] = kGuns[p.kitSec].ammo;
    if (p.kitGun >= 0 && p.kitGun < GUN_SLOTS && (kitGunAllowed(p.kitGun) || isCustomGun(p.kitGun))) {  // bought in the shop
        p.ammo[p.kitGun] = kGuns[p.kitGun].ammo;
        p.gun = p.kitGun;
    }
    if (p.kitGun == GUN_OWNER) p.ammo[GUN_OWNER] = -1;
    if (p.owner) { p.ammo[GUN_OWNER] = -1; p.gun = GUN_OWNER; }
}

void World::setBody(int id, const std::string& recipe) {
    if (id < 0 || size_t(id) >= players.size()) return;
    players[size_t(id)].body = bodyFor(recipe) ? recipe : "";
}

bool Player::uses(const std::string& hash) const {
    auto in = [&](const std::string& r) {
        for (auto& h : recipeAssets(r)) if (h == hash) return true;
        if (const GunLook* g = gunLookFor(r)) return g->model == hash;
        return false;
    };
    if (in(body) || in(emoteNow)) return true;
    for (auto& e : emotes) if (in(e)) return true;
    for (auto& g : gunLooks) if (in(g)) return true;
    return false;
}

void askAssets(std::string& out, const std::vector<std::string>& recipes) {
    for (const std::string& r : recipes) {
        auto hs = recipeAssets(r);
        if (const GunLook* g = gunLookFor(r)) if (!g->model.empty()) hs.push_back(g->model);
        for (auto& h : hs)
            if (modelPath(h).empty()) out += "MGET " + h + "\n";
    }
}

void touchClips(const World& w) {
    for (const Player& p : w.players) {
        if (p.id < 0) continue;
        for (const std::string& r : p.gunLooks)  // (the host knows them all; a guest sees the one in use)
            for (auto& h : recipeAssets(r)) clipFor(h);
        for (auto& h : recipeAssets(p.gunLook)) clipFor(h);  // (a look's own model is asked for when it is drawn)
        if (const CustomBody* b = bodyFor(p.body))
            if (!b->walkClip.empty()) clipFor(b->walkClip);
        for (const std::string& e : p.emotes)
            for (auto& h : recipeAssets(e)) clipFor(h);
    }
}

void World::setGunLooks(int id, const std::vector<std::string>& recipes) {
    if (id < 0 || size_t(id) >= players.size()) return;
    Player& p = players[size_t(id)];
    p.gunLooks.clear();
    for (const std::string& r : recipes)
        if (gunLookFor(r) && p.gunLooks.size() < size_t(kMaxGunLooks)) p.gunLooks.push_back(r);
    p.gunLook = pickGunLook(p.gunLooks, p.gun);
}

void World::setEmotes(int id, const std::vector<std::string>& recipes) {
    if (id < 0 || size_t(id) >= players.size()) return;
    Player& p = players[size_t(id)];
    for (int i = 0; i < kMaxEmotes; ++i) {
        const std::string r = size_t(i) < recipes.size() ? recipes[size_t(i)] : "";
        p.emotes[i] = emoteFor(r) ? r : "";
    }
}

void World::setCustom(int id, const std::string& gun, const std::string& suit, const std::string& skin) {
    if (id < 0 || size_t(id) >= players.size() || id >= kCustomSlots) return;
    Player& p = players[size_t(id)];
    p.custom[0] = applyGun(id, gun) ? gun : "";
    p.custom[1] = applySuit(id, suit) ? suit : "";
    p.custom[2] = applySkin(id, skin) ? skin : "";
}

void World::setKit(int id, int suit, int gun, int hidden, int secondary, int gunSkin) {
    if (id < 0 || size_t(id) >= players.size()) return;
    Player& p = players[size_t(id)];
    // "my custom one" becomes this player's own slot, if they brought one
    const int mine = GUN_COUNT + id;
    bool cg = id < kCustomSlots && !p.custom[0].empty();
    if (suit == kSuitCount + 1) suit = id < kCustomSlots && !p.custom[1].empty() ? customSuitNumber(id) : 0;
    else if (suit > kSuitCount) suit = 0;
    if (gunSkin == kGunSkinCount + 1) gunSkin = id < kCustomSlots && !p.custom[2].empty() ? customSkinNumber(id) : 0;
    else if (gunSkin > kGunSkinCount) gunSkin = 0;
    if (gun == GUN_COUNT) gun = cg && !isSecondary(mine) ? mine : -1;
    if (secondary == GUN_COUNT) secondary = cg && isSecondary(mine) ? mine : -1;
    p.suit = std::clamp(suit, 0, kSuitNumbers);
    p.hidden = hidden & kAllSuitParts;
    p.gunSkin = std::clamp(gunSkin, 0, kGunSkinNumbers);
    p.kitSec = secondary >= 0 && (secondary < GUN_COUNT || secondary == mine) && isSecondary(secondary) ? secondary : -1;
    if (mode == Mode::GunGame) return;
    if (p.alive && p.kitSec >= 0 && !p.has(p.kitSec)) p.ammo[p.kitSec] = kGuns[p.kitSec].ammo;
    int was = p.kitGun;
    p.kitGun = kitGunAllowed(gun) || (gun == mine && cg) ? gun : -1;
    if (p.alive && p.kitGun >= 0 && p.kitGun != was && !p.has(p.kitGun)) {  // the new gun right away
        p.ammo[p.kitGun] = kGuns[p.kitGun].ammo;
        if (!p.owner) p.gun = p.kitGun;
    }
}

int World::rollCrate() {
    int total = 0;
    for (auto& g : kGuns) total += g.crateWeight;
    int roll = rng_.range(0, total - 1);
    for (int g = 0; g < GUN_COUNT; ++g) { if (roll < kGuns[g].crateWeight) return g; roll -= kGuns[g].crateWeight; }
    return GUN_DUST;
}

void World::damage(Player& v, int amount, Player& p, int gun) {
    if (!v.alive || !enemies(p, v)) return;
    p.hitMark = 0.15f;
    if (v.shield > 0) return;
    if (rules.on() && rules.damage != 100) amount = std::max(1, int(std::lround(amount * rules.damage / 100.0f)));
    v.hp -= amount;
    v.hurt = 0.35f;
    if (!v.human && v.enemy < 0) { v.enemy = p.id; v.think = 0; v.react = 0.25f; }
    if (v.hp <= 0) kill(v, &p, gun);
}

void World::fire(Player& p) {
    if (!p.has(p.gun) || (p.gun == GUN_OWNER && !p.mayOwnerGun())) p.gun = p.mayOwnerGun() ? p.bestGun() : GUN_BOB;
    const int gun = p.gun;
    const GunInfo& g = kGuns[gun];
    const bool surv = mode == Mode::Survival;
    const float mul = surv ? upgradeMul(p.up) : 1.0f;
    p.cooldown = g.cooldown * (p.human ? 1.0f : 1.3f) * (surv ? 1 - 0.04f * p.up : 1.0f);
    p.flash = 0.09f;
    p.shield = 0;  // shooting ends spawn protection
    p.gunAnim = GA_FIRE, p.gunAnimT = 0;  // a gun look's Fire animation
    if (p.ammo[gun] > 0 && !surv && --p.ammo[gun] == 0) p.gun = p.bestGun();  // Survival: oil, not ammo  // out of ammo: next best gun

    const float eye = p.z + kEye;
    for (int pellet = 0; pellet < g.pellets; ++pellet) {
        float aim = p.a + rng_.uni(-g.spread, g.spread);
        float pitch = p.pitch + rng_.uni(-g.spread, g.spread) * 0.6f;
        if (!p.human) {  // bots are not perfect shots (steadier at the giant targets of Survival)
            float e = surv ? 0.3f : 1.0f;
            aim += rng_.uni(-0.05f, 0.05f) * e;
            pitch += rng_.uni(-0.04f, 0.04f) * e;
        }
        float cp = std::cos(pitch), sp = std::sin(pitch);
        float dx = std::cos(aim) * cp, dy = std::sin(aim) * cp, dz = sp;  // 3D direction
        float wallT = castShot(p.x, p.y, eye, aim, pitch, g.range);
        // Everyone (and every vehicle) the shot passes through, nearest first.
        struct Hit { float t; Player* pl; Vehicle* v; Helper* hb = nullptr; };
        std::vector<Hit> hits;
        auto test = [&](float cx, float cy, float z0, float h, float rad, float& tOut) {
            float rx = cx - p.x, ry = cy - p.y;
            float hlen = std::hypot(dx, dy);
            if (hlen < 1e-4f) return false;
            float th = (rx * dx + ry * dy) / (hlen * hlen);  // t where the ray passes closest (2D)
            if (th < 0.1f || th > wallT) return false;
            float px = p.x + dx * th - cx, py = p.y + dy * th - cy;
            if (px * px + py * py > rad * rad) return false;
            float hz = eye + dz * th;
            if (hz < z0 - 0.1f || hz > z0 + h + 0.1f) return false;
            tOut = th;
            return true;
        };
        for (auto& q : players) {
            if (!q.alive || !enemies(p, q)) continue;
            if (q.vehicle >= 0 && kVehicles[vehicles[size_t(q.vehicle)].kind].armored) continue;
            float t;
            if (test(q.x, q.y, q.z, 1.0f, 0.32f, t)) hits.push_back({t, &q, nullptr});
        }
        for (auto& v : vehicles) {
            if (!v.alive || (v.seats[0] < 0 && v.seats[1] < 0 && v.seats[2] < 0 && v.seats[3] < 0)) continue;
            bool foe = false;
            for (int sIdx : v.seats) if (sIdx >= 0 && enemies(p, players[size_t(sIdx)])) foe = true;
            if (!foe || p.vehicle == v.id) continue;
            const VehicleInfo& vi = kVehicles[v.kind];
            float t;
            if (test(v.x, v.y, v.z, vi.height, vi.radius, t)) hits.push_back({t, nullptr, &v});
        }
        for (auto& hb : helpers) {
            if (hb.hp <= 0 || hb.owner == p.id || !enemies(p, players[size_t(hb.owner)])) continue;
            float t;
            if (test(hb.x, hb.y, hb.z, 0.75f, 0.42f, t)) hits.push_back({t, nullptr, nullptr, &hb});
        }
        std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.t < b.t; });
        float endT = wallT;
        if (!g.pierce && !hits.empty()) { hits.resize(1); endT = hits[0].t; }
        // Anti-cheat: right after a big sudden turn, aim that passes within 4 cm of
        // someone's middle. People land a flick like that now and then; four in about
        // a minute is an aimbot.
        if (p.human && pellet == 0 && p.snapWindow > 0 && !hits.empty() && hits[0].pl) {
            const Player& q = *hits[0].pl;
            float d = std::hypot(q.x - p.x, q.y - p.y);
            float off = d * std::sin(std::fabs(wrapAngle(std::atan2(q.y - p.y, q.x - p.x) - p.a)));
            if (d > 4 && off < 0.04f) {
                p.snapWindow = 0;
                p.snapScore += 1;
                if (p.snapScore >= 4) { cheaters.push_back(p.id); p.snapScore = 0; }
            }
        }
        for (auto& h : hits) {
            if (h.pl) damage(*h.pl, g.damage, p, gun);
            else if (h.hb) {
                h.hb->hp -= g.damage;
                p.hitMark = 0.15f;
                if (h.hb->hp <= 0) destroyHelper(*h.hb, &p);
            } else if (h.v->alive) {
                h.v->hp -= g.damage;
                p.hitMark = 0.15f;
                if (h.v->hp <= 0) destroyVehicle(*h.v, &p);
            }
        }

        if (surv) {
            // a falling rock in the way?
            Meteor* rock = nullptr;
            float rockT = endT;
            for (auto& m : meteors_) {
                if (m.hp <= 0 || m.t <= 0) continue;
                Vector3f c = rockPos(m);
                float ox = c.x - p.x, oy = c.y - p.y, oz = c.z - eye;
                float tc = ox * dx + oy * dy + oz * dz;
                if (tc < 0.2f || tc > rockT + kRockRadius) continue;
                float d2 = ox * ox + oy * oy + oz * oz - tc * tc;
                if (d2 > kRockRadius * kRockRadius * 1.6f) continue;
                float th = tc - std::sqrt(std::max(0.0f, kRockRadius * kRockRadius * 1.6f - d2));
                if (th < rockT) { rockT = std::max(0.2f, th); rock = &m; }
            }
            if (rock) {
                endT = rockT;
                rock->hp -= g.damage * mul;
                p.hitMark = 0.15f;
                if (rock->hp <= 0) {
                    Vector3f c = rockPos(*rock);
                    effects.push_back({FX_BLAST, c.x, c.y, c.x, c.y, 0.6f, GUN_PLASMA, c.z, c.z});
                    for (auto& e : effects)
                        if (e.kind == FX_ROCK && e.x == rock->x && e.y == rock->y) e.ttl = 0;
                    rock->t = -100;
                }
            } else if (invaderUp()) {  // nothing near: the world in the sky
                Vector3f c = invaderPos();
                float rad = invader().radius;
                float ox = c.x - p.x, oy = c.y - p.y, oz = c.z - eye;
                float tc = ox * dx + oy * dy + oz * dz;
                float d2 = ox * ox + oy * oy + oz * oz - tc * tc;
                if (tc > 0 && d2 < rad * rad) {
                    float th = tc - std::sqrt(rad * rad - d2);
                    // check for hills only inside the map: its edge counts as an endless wall
                    float hx = dx, hy = dy, out = 1e9f;
                    if (hx > 1e-4f) out = std::min(out, (W - 1.02f - p.x) / hx);
                    if (hx < -1e-4f) out = std::min(out, (1.02f - p.x) / hx);
                    if (hy > 1e-4f) out = std::min(out, (H - 1.02f - p.y) / hy);
                    if (hy < -1e-4f) out = std::min(out, (1.02f - p.y) / hy);
                    float probe = std::max(0.1f, std::min({th, out, 120.0f}));
                    if (castShot(p.x, p.y, eye, aim, pitch, probe) >= probe - 0.05f) {  // not behind a hill
                        invHp -= g.damage * mul;
                        p.hitMark = 0.15f;
                        endT = std::min(th, 400.0f);
                    }
                }
            }
        }

        float et = endT - 0.05f;
        float ex = p.x + dx * et, ey = p.y + dy * et, ez = eye + dz * et;
        if (g.laser) effects.push_back({FX_BEAM, ex, ey, p.x, p.y, 0.25f, gun, ez, eye});
        if (g.blast > 0) {
            effects.push_back({gun == GUN_BLACKHOLE ? FX_IMPLODE : FX_BLAST, ex, ey, ex, ey, 0.6f, gun, ez, ez});
            breakPieces(ex, ey, g.blast);
            for (auto& q : players) {
                if (!q.alive || !enemies(p, q)) continue;
                float d = std::sqrt((q.x - ex) * (q.x - ex) + (q.y - ey) * (q.y - ey) + (q.z + 0.5f - ez) * (q.z + 0.5f - ez));
                if (d > g.blast || !los3(ex, ey, ez, q.x, q.y, q.z + 0.5f)) continue;
                if (g.pull > 0 && d > 0.01f && q.vehicle < 0) {  // the black hole drags you in
                    float k = std::min(d, g.pull * (1 - d / g.blast) + 0.2f) / d;
                    movePlayer(q, (ex - q.x) * k, (ey - q.y) * k);
                }
                damage(q, int(g.blastDamage * (1 - 0.5f * d / g.blast)), p, gun);
            }
            for (auto& v : vehicles) {
                if (!v.alive) continue;
                float d = std::hypot(v.x - ex, v.y - ey);
                if (d > g.blast + kVehicles[v.kind].radius) continue;
                bool foe = false;
                for (int sIdx : v.seats) if (sIdx >= 0 && enemies(p, players[size_t(sIdx)])) foe = true;
                if (!foe) continue;
                v.hp -= g.blastDamage;
                if (v.hp <= 0) destroyVehicle(v, &p);
            }
            for (auto& hb : helpers) {
                if (hb.hp <= 0 || hb.owner == p.id || !enemies(p, players[size_t(hb.owner)])) continue;
                if (std::hypot(hb.x - ex, hb.y - ey) > g.blast + 0.4f) continue;
                hb.hp -= g.blastDamage;
                if (hb.hp <= 0) destroyHelper(hb, &p);
            }
        }
    }
}

void World::melee(Player& p) {
    p.meleeT = 0.35f;
    p.meleeCool = 0.6f;
    p.shield = 0;
    float best = 1e9f;
    Player* hit = nullptr;
    Helper* hitBot = nullptr;
    auto inFront = [&](float x, float y, float z, float& d) {
        d = std::hypot(x - p.x, y - p.y);
        if (d > kMeleeRange || std::fabs(z - p.z) > 1.1f) return false;
        float off = std::fabs(wrapAngle(std::atan2(y - p.y, x - p.x) - p.a));
        return off < 0.9f || d < 0.5f;
    };
    for (auto& q : players) {
        float d;
        if (!q.alive || !enemies(p, q) || q.vehicle >= 0 || !inFront(q.x, q.y, q.z, d)) continue;
        if (d < best) { best = d; hit = &q; hitBot = nullptr; }
    }
    for (auto& hb : helpers) {
        float d;
        if (hb.hp <= 0 || hb.owner == p.id || !enemies(p, players[size_t(hb.owner)]) || !inFront(hb.x, hb.y, hb.z, d)) continue;
        if (d < best) { best = d; hitBot = &hb; hit = nullptr; }
    }
    if (hit) {
        damage(*hit, kMeleeDamage, p, GUN_MELEE);
        if (hit->alive) {  // knocked back a step
            float k = 0.45f / std::max(best, 0.1f);
            movePlayer(*hit, (hit->x - p.x) * k, (hit->y - p.y) * k);
        }
    } else if (hitBot) {
        hitBot->hp -= kMeleeDamage;
        p.hitMark = 0.15f;
        if (hitBot->hp <= 0) destroyHelper(*hitBot, &p);
    }
}

void World::throwGrenade(Player& p) {
    p.grenades--;
    p.throwCool = 0.8f;
    p.meleeT = 0.3f;  // the throwing arm uses the same swing
    p.shield = 0;
    float pitch = std::clamp(p.pitch + (p.human ? 0.18f : 0.0f), -0.6f, 1.3f);
    Grenade g;
    float cp = std::cos(pitch);
    g.vx = std::cos(p.a) * cp * kGrenadeSpeed + p.vx * 0.5f;
    g.vy = std::sin(p.a) * cp * kGrenadeSpeed + p.vy * 0.5f;
    g.vz = std::sin(pitch) * kGrenadeSpeed + p.vz * 0.5f;
    g.x = p.x + std::cos(p.a) * 0.35f;
    g.y = p.y + std::sin(p.a) * 0.35f;
    g.z = p.z + kEye;
    g.fuse = kGrenadeFuse;
    g.owner = p.id;
    if (solid(g.x, g.y)) { g.x = p.x; g.y = p.y; }
    grenades.push_back(g);
}

void World::stepGrenades(float dt) {
    for (auto& g : grenades) {
        g.fuse -= dt;
        for (int sub = 0; sub < 3; ++sub) {
            float h = dt / 3;
            g.vz -= gravity * h;
            float nx = g.x + g.vx * h, ny = g.y + g.vy * h, nz = g.z + g.vz * h;
            // walls: bounce off whatever stands taller than the grenade
            if (topAt(int(std::floor(nx)), int(std::floor(g.y))) > nz) { g.vx = -g.vx * 0.5f; nx = g.x; }
            if (topAt(int(std::floor(g.x)), int(std::floor(ny))) > nz) { g.vy = -g.vy * 0.5f; ny = g.y; }
            float ground = groundAt(nx, ny, 0.05f);
            if (nz < ground + 0.08f) {  // the ground: bounce, losing most of the speed
                nz = ground + 0.08f;
                if (g.vz < 0) g.vz = -g.vz * 0.35f;
                g.vx *= 0.6f;
                g.vy *= 0.6f;
            }
            g.x = nx; g.y = ny; g.z = nz;
        }
    }
    for (size_t i = 0; i < grenades.size();) {
        if (grenades[i].fuse > 0) { ++i; continue; }
        Grenade g = grenades[i];
        grenades.erase(grenades.begin() + long(i));
        explodeGrenade(g);
    }
}

void World::explodeGrenade(const Grenade& g) {
    effects.push_back({FX_BLAST, g.x, g.y, g.x, g.y, 0.7f, GUN_REGOLITH, g.z, g.z});
    breakPieces(g.x, g.y, kGrenadeRadius * 0.7f);
    if (g.owner < 0 || size_t(g.owner) >= players.size()) return;
    Player& by = players[size_t(g.owner)];
    for (auto& q : players) {
        if (!q.alive) continue;
        float d = std::sqrt((q.x - g.x) * (q.x - g.x) + (q.y - g.y) * (q.y - g.y) + (q.z + 0.5f - g.z) * (q.z + 0.5f - g.z));
        if (d > kGrenadeRadius || !los3(g.x, g.y, g.z + 0.2f, q.x, q.y, q.z + 0.5f)) continue;
        if (q.vehicle < 0 && d > 0.05f) {  // the blast throws people
            float k = 0.6f * (1 - d / kGrenadeRadius) / d;
            movePlayer(q, (q.x - g.x) * k, (q.y - g.y) * k);
            q.vz = std::max(q.vz, 2.5f * (1 - d / kGrenadeRadius));
        }
        if (q.vehicle >= 0 && kVehicles[vehicles[size_t(q.vehicle)].kind].armored) continue;
        damage(q, int(kGrenadeDamage * (1 - 0.6f * d / kGrenadeRadius)), by, GUN_GRENADE);
    }
    for (auto& v : vehicles) {
        if (!v.alive || std::hypot(v.x - g.x, v.y - g.y) > kGrenadeRadius + kVehicles[v.kind].radius) continue;
        bool foe = false;
        for (int sIdx : v.seats) if (sIdx >= 0 && enemies(by, players[size_t(sIdx)])) foe = true;
        if (!foe) continue;
        v.hp -= kGrenadeDamage * 0.6f;
        if (v.hp <= 0) destroyVehicle(v, &by);
    }
    for (auto& hb : helpers) {
        if (hb.hp <= 0 || hb.owner == by.id || !enemies(by, players[size_t(hb.owner)])) continue;
        if (std::hypot(hb.x - g.x, hb.y - g.y) > kGrenadeRadius + 0.4f) continue;
        hb.hp -= kGrenadeDamage;
        if (hb.hp <= 0) destroyHelper(hb, &by);
    }
}

void World::kill(Player& v, Player* k, int gun) {
    static const char* verbs[] = {"{0} vaporized {1}", "{0} zapped {1}", "{0} blasted {1}", "{0} dusted {1}", "{0} fried {1}", "{0} melted {1}"};
    v.alive = false;
    v.hp = 0;
    v.deaths++;
    v.respawn = 3;
    v.killedBy = k ? k->id : -1;
    v.streak = v.bobStreak = 0;
    v.regenT = 0;
    v.emote = 0;
    v.emoteT = 0;
    effects.push_back({FX_DEATH, v.x, v.y, v.x, v.y, 1.6f, v.id, v.z + 0.5f, v.z});
    leaveVehicle(v);
    v.gliding = false;
    if (mode != Mode::Explore) {  // what they carried: a health kit and an ammo reload
        float sx = -std::sin(v.a) * 0.35f, sy = std::cos(v.a) * 0.35f;
        for (int kind : {DROP_HEALTH, DROP_AMMO}) {
            float dx = kind == DROP_HEALTH ? sx : -sx, dy = kind == DROP_HEALTH ? sy : -sy;
            float x = v.x + dx, y = v.y + dy;
            if (blockedAt(x, y, terrain(x, y), 0.15f)) x = v.x, y = v.y;
            drops.push_back({x, y, kDropLife, kind});
        }
        if (rng_.uni() < 0.6f) {  // a gun part off their gun, for kitbashing
            int slot = rng_.range(0, kPartSlots - 1), value = rng_.range(0, partCount(slot) - 1);
            if (const GunLook* g = v.gunLook.empty() ? nullptr : gunLookFor(v.gunLook); g && g->model.empty()) {
                const int vals[kPartSlots] = {g->body, g->barrel, g->stock, g->grip, g->sight, g->mag, g->muzzle, g->extra};
                value = std::clamp(vals[slot], 0, partCount(slot) - 1);
            }
            drops.push_back({v.x - std::cos(v.a) * 0.4f, v.y - std::sin(v.a) * 0.4f, kDropLife, DROP_PART, slot * 16 + value});
        }
        if (drops.size() > 24) drops.erase(drops.begin(), drops.begin() + 2);
    }
    if (mode == Mode::LMS) v.lives--;
    if (k) {
        k->kills++;
        k->streak++;
        k->bobStreak = gun == GUN_BOB ? k->bobStreak + 1 : 0;
        if (k->streak == 5 || k->streak == 10 || (k->streak > 10 && k->streak % 5 == 0))
            addFeed(trf("{0} is on a {1} knockout streak!", {k->name, std::to_string(k->streak)}), 5);
        if (k->bobStreak == 5) addFeed(trf("{0}: 5 in a row with the Bob Gun!", {k->name}), 5);
        if (mode == Mode::TDM) teamScore[k->team]++;
        if (mode == Mode::GunGame && k->alive) {
            k->level++;
            if (k->level < kGunLadderSize) {
                armPlayer(*k);
                if (k->human) addFeed(trf("{0} moves up to the {1}", {k->name, tr(kGuns[kGunLadder[k->level]].name)}), 3);
            }
            if (gun == GUN_MELEE && v.level > 0) v.level--;  // knocked out by a melee hit: down a gun
        }
        if (gun == GUN_HELPER) {
            addFeed(trf("{0}'s rover bot got {1}", {k->name, v.name}));
        } else if (gun == GUN_MELEE) {
            addFeed(trf("{0} knocked out {1}", {k->name, v.name}) + " [" + tr("Melee") + "]");
        } else if (gun == GUN_GRENADE) {
            addFeed(trf("{0} blew up {1}", {k->name, v.name}) + " [" + tr("Grenade") + "]");
        } else {
            const char* how = gun >= 0 ? kGuns[gun].name : kVehicles[std::clamp(-1 - gun, 0, VEH_COUNT - 1)].name;
            if (gun < 0) addFeed(trf("{0} ran over {1}", {k->name, v.name}) + " [" + how + "]");
            else addFeed(trf(verbs[rng_.range(0, 5)], {k->name, v.name}) + " [" + how + "]");
        }
    }
    if (mode == Mode::LMS && v.lives <= 0) addFeed(trf("{0} is out!", {v.name}));
}

void World::checkWin() {
    if (mode == Mode::Explore || mode == Mode::Survival || over()) return;
    bool done = false;
    if (mode == Mode::FFA) {
        for (auto& p : players) if (p.kills >= target(0)) done = true;
        if (done || timeLeft <= 0) {
            const Player* best = &players[0];
            for (auto& p : players) if (p.kills > best->kills) best = &p;
            winner = trf("{0} wins with {1} kills!", {best->name, std::to_string(best->kills)});
            winnerId = best->id;
            done = true;
        }
    } else if (mode == Mode::TDM) {
        if (teamScore[0] >= target(1) || teamScore[1] >= target(1) || timeLeft <= 0) {
            done = true;
            if (teamScore[0] == teamScore[1]) winner = tr("It's a draw!");
            else {
                winnerTeam = teamScore[0] > teamScore[1] ? 0 : 1;
                winner = trf("Team {0} wins!", {winnerTeam == 0 ? "Ares" : "Olympus"});
            }
        }
    } else if (mode == Mode::GunGame) {
        const Player* best = &players[0];
        for (auto& p : players) if (p.level > best->level || (p.level == best->level && p.kills > best->kills)) best = &p;
        if (best->level >= kGunLadderSize || timeLeft <= 0) {
            done = true;
            winner = best->level >= kGunLadderSize ? trf("{0} made it through every gun!", {best->name}) : trf("Time! {0} wins.", {best->name});
            winnerId = best->id;
        }
    } else if (mode == Mode::Hill) {
        const Player* best = &players[0];
        for (auto& p : players) if (p.hillTime > best->hillTime) best = &p;
        if (best->hillTime >= hillTarget() || timeLeft <= 0) {
            done = true;
            winner = trf("{0} is King of the Hill!", {best->name});
            winnerId = best->id;
        }
    } else if (mode == Mode::LMS) {
        int standing = 0;
        const Player* last = nullptr;
        for (auto& p : players) if (p.alive || p.lives > 0) { standing++; last = &p; }
        if (standing <= 1 || timeLeft <= 0) {
            done = true;
            if (standing == 1) { winner = trf("{0} is the last one standing!", {last->name}); winnerId = last->id; }
            else {
                const Player* best = &players[0];
                for (auto& p : players)
                    if (p.lives > best->lives || (p.lives == best->lives && p.kills > best->kills)) best = &p;
                winner = trf("Time! {0} wins.", {best->name});
                winnerId = best->id;
            }
        }
    }
    if (done) {
        overTimer = 8;
        addFeed(winner, 8);
    }
}

// ---------------------------------------------------------------------------
// The doomsday rocket
// ---------------------------------------------------------------------------
void World::startDoom() {
    if (!globe.mars() || doomT >= 0 || doomDone) return;
    float a = players.empty() ? rng_.uni(0, 2 * PI) : players[0].a + rng_.uni(-0.5f, 0.5f);  // where the host can see it
    doomX = W * 0.5f + std::cos(a) * 260;
    doomY = H * 0.5f + std::sin(a) * 260;
    doomT = 0;
    doomIn = -1;
    addFeed(tr("A giant rocket is lifting off on the horizon!"), 7);
}

Vector3f World::doomRocketAt(float tt) const {
    float t = std::max(0.0f, std::min(tt, kDoomBlow));
    float wob = std::max(0.0f, t - 9) / (kDoomBlow - 9);  // it starts to wobble, then tumble
    float side = 26 * wob * wob * std::sin(t * 1.7f);
    float cx = doomX - W * 0.5f, cy = doomY - H * 0.5f, l = std::max(1.0f, std::hypot(cx, cy));
    return {doomX - cy / l * side, doomY + cx / l * side, 0.55f * t * t + 2 * t};
}

void World::crush(Player& v, int amount) {
    if (!v.alive || v.shield > 0) return;
    v.hp -= amount;
    v.hurt = 0.35f;
    if (mode == Mode::Explore) v.hp = std::max(v.hp, 10);  // exploring is never deadly: it only knocks you about
    if (v.hp <= 0) {
        kill(v, nullptr, GUN_BOB);
        addFeed(trf(mode == Mode::Survival ? "{0} was flattened by a falling rock" : "{0} was flattened by a falling piece of rocket", {v.name}));
    }
}

void World::stepRocks(float dt) {
    for (auto& m : meteors_) {  // debris already falling
        if (m.t <= -50) continue;  // shot to bits
        m.t -= dt;
        if (m.t > 0) continue;
        float z = terrain(m.x, m.y);
        effects.push_back({FX_BLAST, m.x, m.y, m.x, m.y, 0.6f, GUN_PLASMA, z + 0.3f, z + 0.3f});
        for (auto& p : players)
            if (p.alive && std::hypot(p.x - m.x, p.y - m.y) < 2.2f && p.z - z < 2.5f) crush(p, 45);
        if (m.hp > 0) colony = std::max(0.0f, colony - 0.3f);  // a rock that got through hurts the colony
    }
    meteors_.erase(std::remove_if(meteors_.begin(), meteors_.end(), [](const Meteor& m) { return m.t <= 0; }), meteors_.end());
}

// ---------------------------------------------------------------------------
// Survival
// ---------------------------------------------------------------------------
Vector3f World::invaderAt(float t) const {
    const Invader& iv = invader();
    float f = std::clamp(t / std::max(1.0f, iv.approach), 0.0f, 1.0f);
    float far = 1 - f;
    // it comes down beside the map, not on top of it: its surface reaches the edge as it lands
    float d = 620 * far + iv.radius + 36, h = 470 * far + iv.radius * 0.25f;
    return {W * 0.5f + std::cos(invA) * d, H * 0.5f + std::sin(invA) * d, h};
}

Vector3f World::rockPos(const Meteor& m) const {
    float u = std::clamp(1 - m.t / kRockFall, 0.0f, 1.0f);
    return {m.sx + (m.x - m.sx) * u, m.sy + (m.y - m.sy) * u, m.z0 + (m.zg - m.z0) * u};
}

void World::dropRock(bool fromWorld) {
    float x, y;
    const Player& near = players[size_t(rng_.range(0, int(players.size()) - 1))];
    if (near.alive && rng_.uni() < 0.6f) { x = near.x + rng_.uni(-7, 7); y = near.y + rng_.uni(-7, 7); }
    else { x = rng_.uni(1, W - 1.0f); y = rng_.uni(1, H - 1.0f); }
    x = std::clamp(x, 1.0f, W - 1.0f);
    y = std::clamp(y, 1.0f, H - 1.0f);
    Meteor m{x, y, kRockFall};
    m.zg = terrain(x, y) + 0.4f;
    float a = invA + rng_.uni(-0.5f, 0.5f), back = 40;
    if (fromWorld) {  // shed by the world coming in, from its side of the sky
        Vector3f c = invaderPos();
        float dx = c.x - x, dy = c.y - y, l = std::max(1.0f, std::hypot(dx, dy));
        a = std::atan2(dy, dx) + rng_.uni(-0.25f, 0.25f);
        back = std::min(l, 45.0f);
    }
    m.sx = x + std::cos(a) * back;
    m.sy = y + std::sin(a) * back;
    m.z0 = m.zg + 55;
    m.hp = 60 + 6.0f * wave;
    meteors_.push_back(m);
    effects.push_back({FX_ROCK, m.x, m.y, m.sx, m.sy, kRockFall, invader().style, m.zg, m.z0});
}

void World::nextWave() {
    wave++;
    waveOn = false;
    waveT = 0;
    if (wave >= kWaves) {
        wave = kWaves - 1;
        winner = tr("Earth is gone. Mars survived every attack!");
        winnerTeam = 0;
        winnerId = -1;
        overTimer = 12;
        addFeed(winner, 12);
        return;
    }
    const Invader& iv = invader();
    addFeed(trf("Wave {0}: {1} from {2} is next", {std::to_string(wave + 1), tr(iv.name), tr(iv.from)}), 6);
}

void World::stepSurvival(float dt) {
    if (mode != Mode::Survival || over()) return;
    if (colony <= 0) {  // a world, or enough falling rocks, got through
        winner = trf("Mars has fallen on wave {0}.", {std::to_string(wave + 1)});
        winnerTeam = winnerId = -1;
        overTimer = 12;
        addFeed(winner, 12);
        return;
    }
    for (auto& pj : pumps) pj.oil = std::min(kPumpCap, pj.oil + kPumpRate * dt);
    waveT += dt;
    const Invader& iv = invader();
    if (!waveOn) {
        if (waveT < (wave == 0 ? kFirstBreak : kWaveBreak)) return;
        waveOn = true;
        waveT = testWaveT_;
        testWaveT_ = 0;
        invA = rng_.uni(0, 2 * PI);
        int humans = 0;
        for (auto& p : players) humans += p.human;
        invHpMax = iv.hp * (1 + 0.3f * wave) * (1 + 0.15f * std::max(0, humans - 1));  // later and with more people: tougher
        invHp = invHpMax;
        if (iv.storm) addFeed(trf("A meteor storm from {0}! Shoot the rocks down!", {tr(iv.from)}), 6);
        else if (wave == kWaves - 1) addFeed(tr("EARTH is coming for Mars! Everyone, shoot!"), 8);
        else addFeed(trf("{0} is falling towards Mars! Shoot it to pieces!", {tr(iv.name)}), 6);
        return;
    }
    static const bool testAim = std::getenv("MARTIAN_SEAS_WAVE") != nullptr;
    if (testAim && !players.empty()) invA = players[0].a;  // for screenshots: always in front of you
    float rate = iv.rate * (iv.storm ? 1 + waveT / iv.approach : 1);
    if (rng_.uni() < rate * dt) dropRock(!iv.storm);
    if (iv.storm) {
        if (waveT >= iv.approach) {
            addFeed(trf("The storm from {0} is over", {tr(iv.from)}), 5);
            nextWave();
        }
    } else if (invHp <= 0) {
        Vector3f c = invaderPos();
        effects.push_back({FX_SHATTER, c.x, c.y, c.x, c.y, 4.0f, wave, c.z, c.z});
        addFeed(trf("{0} was blown to pieces!", {tr(iv.name)}), 6);
        for (int i = 0; i < 6; ++i) dropRock(true);  // some of the pieces still come down
        nextWave();
    } else if (waveT >= iv.approach) {
        float frac = std::clamp(invHp / invHpMax, 0.0f, 1.0f);
        colony = std::max(0.0f, colony - iv.impact * (0.3f + 0.7f * frac));
        Vector3f c = invaderPos();
        float ix = std::clamp(W * 0.5f + std::cos(invA) * 22, 1.0f, W - 1.0f), iy = std::clamp(H * 0.5f + std::sin(invA) * 22, 1.0f, H - 1.0f);
        effects.push_back({FX_IMPACT, ix, iy, c.x, c.y, 5.0f, wave, terrain(ix, iy), c.z});
        addFeed(trf("{0} crashed into Mars!", {tr(iv.name)}), 6);
        for (auto& p : players) {  // the whole map shakes; people are thrown about
            if (!p.alive) continue;
            float d = std::hypot(p.x - ix, p.y - iy) * 3;
            if (p.vehicle < 0) p.vz = std::max(p.vz, 4.0f);
            crush(p, d < iv.radius * 0.5f ? 200 : int(35 * (0.5f + frac)));
        }
        if (colony > 0) nextWave();
    }
}

// ---------------------------------------------------------------------------
// Time paradoxes
// ---------------------------------------------------------------------------
void World::remember() {
    // a new match, a jump in the clock (a guest's first snapshot): start again
    if (!past.empty() && (clock < past.back().clock - 0.01f || clock - past.back().clock > 5)) past.clear();
    if (!past.empty() && clock - past.back().clock < 0.1f) return;
    PastFrame f;
    f.clock = clock;
    for (const auto& p : players) f.who.push_back({p.x, p.y, p.z, p.a, p.walk, p.hp, p.alive, p.vehicle});
    past.push_back(std::move(f));
    while (past.size() > 2 && clock - past[1].clock > 9) past.pop_front();
}

const World::PastFrame* World::pastAt(float ago) const {
    float t = clock - ago;
    if (past.empty() || past.front().clock > t + 0.3f) return nullptr;  // not that far back yet
    const PastFrame* best = &past.front();
    for (const auto& f : past) {
        if (f.clock > t) break;
        best = &f;
    }
    return best;
}

float World::timeScale() const {
    if (paradox != PARA_SLOW && paradox != PARA_FAST) return 1;
    float to = paradox == PARA_SLOW ? 0.45f : 1.7f;
    float k = std::clamp(std::min(paraT, paraLen - paraT) / 0.8f, 0.0f, 1.0f);  // eases in and out
    return 1 + (to - 1) * k;
}

float World::seaNow() const {
    if (paradox != PARA_SEAS) return -1e9f;
    float k = std::clamp(std::min(paraT, paraLen - paraT) / 5.0f, 0.0f, 1.0f);  // five seconds to rise, five to drain
    if (k <= 0) return -1e9f;
    k = k * k * (3 - 2 * k);
    return paraSea - 3.5f * (1 - k);
}

void World::startParadox(int kind) {
    paradox = std::clamp(kind, 1, PARA_COUNT - 1);
    paraT = 0;
    paraHero = -1;
    static const float lengths[] = {0, 2.0f, 10, 10, 6, 15, 25};
    paraLen = lengths[paradox];
    if (const char* e = std::getenv("MARTIAN_SEAS_PARADOX"))  // for testing: "kind,seconds,into" starts it that far in
        if (const char* c = std::strchr(e, ','))
            if ((c = std::strchr(c + 1, ','))) paraT = std::clamp(float(std::atof(c + 1)), 0.0f, paraLen - 0.1f);
    switch (paradox) {
        case PARA_REWIND: addFeed(trf("Time paradox! Everyone is pulled {0} seconds back in time.", {"5"}), 6); break;
        case PARA_SLOW: addFeed(tr("Time paradox! Time is running slow."), 6); break;
        case PARA_FAST: addFeed(tr("Time paradox! Time is running fast."), 6); break;
        case PARA_FREEZE: {
            std::vector<int> alive;
            for (const auto& p : players) if (p.alive) alive.push_back(p.id);
            paraHero = alive.empty() ? 0 : alive[size_t(rng_.range(0, int(alive.size()) - 1))];
            addFeed(trf("Time paradox! Time stopped for everyone but {0}.", {players[size_t(paraHero)].name}), 6);
            break;
        }
        case PARA_ECHO: addFeed(tr("Time paradox! Echoes of the past walk among you."), 6); break;
        case PARA_SEAS: {
            // the ancient seas come back and fill the low ground
            std::vector<float> hs(hgt_);
            std::sort(hs.begin(), hs.end());
            paraSea = hs.empty() ? 0 : hs[hs.size() * 2 / 5] + 0.3f;
            addFeed(tr("Time paradox! The ancient seas are back."), 6);
            break;
        }
    }
}

void World::stepParadox(float dt) {
    if (paradox == PARA_NONE) {
        if (paraIn <= 0 || over() || doomT >= 0 || (paraIn -= dt) > 0) return;
        int kind = 0;
        if (const char* e = std::getenv("MARTIAN_SEAS_PARADOX")) kind = std::atoi(e);
        if (kind < 1 || kind >= PARA_COUNT) {
            int alive = 0;
            for (const auto& p : players) alive += p.alive;
            std::vector<int> can = {PARA_SLOW, PARA_FAST, PARA_SEAS};
            if (pastAt(kRewindBack)) can.push_back(PARA_REWIND);
            if (pastAt(kEchoBack)) can.push_back(PARA_ECHO);
            if (alive >= 2) can.push_back(PARA_FREEZE);
            kind = can[size_t(rng_.range(0, int(can.size()) - 1))];
        }
        startParadox(kind);
        return;
    }
    if (over()) { paradox = PARA_NONE; return; }
    float before = paraT;
    paraT += dt;
    if (paradox == PARA_REWIND && before < 0.6f && paraT >= 0.6f)  // the moment of the jump
        if (const PastFrame* f = pastAt(kRewindBack + 0.6f))
            for (auto& p : players) {
                if (size_t(p.id) >= f->who.size()) continue;
                const Past& then = f->who[size_t(p.id)];
                // only people who were up and on foot then and are now (the dead stay dead)
                if (!p.alive || !then.alive || p.vehicle >= 0 || then.vehicle >= 0) continue;
                p.x = then.x; p.y = then.y; p.z = then.z;
                if (!p.human) p.a = then.a;  // a person keeps looking where they look
                p.hp = std::max(1, then.hp);
                p.vx = p.vy = p.vz = 0;
                p.gliding = false;
            }
    if (paradox == PARA_REWIND && before < 0.6f && paraT >= 0.6f) grenades.clear();  // they were never thrown
    if (paraT >= paraLen) {
        if (paradox != PARA_REWIND) addFeed(tr("Time is back to normal."), 4);
        paradox = PARA_NONE;
        paraIn = paradoxRate == 2 ? rng_.uni(35, 75) : rng_.uni(80, 170);
        if (std::getenv("MARTIAN_SEAS_PARADOX")) paraIn = 4;
    }
}

void World::stepDoom(float dt) {
    if (!globe.mars()) return;
    if (doomT < 0) {
        if (doomIn > 0 && !over() && (doomIn -= dt) <= 0) startDoom();
        return;
    }
    float before = doomT;
    doomT += dt;
    auto crossed = [&](float t) { return before < t && doomT >= t; };
    if (crossed(9)) addFeed(tr("The rocket is wobbling... that doesn't look right."), 6);
    if (crossed(kDoomBlow)) addFeed(tr("The rocket exploded! Mars is breaking apart!"), 8);
    if (crossed(kDoomBlow + 8)) addFeed(tr("The ground is splitting open - hold on!"), 6);
    if (doomT > kDoomBlow + 3 && doomT < kDoomEnd) {
        // burning pieces of rocket rain down, more and more of them
        float rate = 1.5f + 5 * (doomT - kDoomBlow) / (kDoomEnd - kDoomBlow);
        if (rng_.uni() < rate * dt) {
            float x, y;
            const Player& near = players[size_t(rng_.range(0, int(players.size()) - 1))];
            if (near.alive && rng_.uni() < 0.6f) { x = near.x + rng_.uni(-6, 6); y = near.y + rng_.uni(-6, 6); }
            else { x = rng_.uni(1, W - 1.0f); y = rng_.uni(1, H - 1.0f); }
            x = std::clamp(x, 1.0f, W - 1.0f); y = std::clamp(y, 1.0f, H - 1.0f);
            float fall = 1.1f, z = terrain(x, y);
            float sx = x + (doomX - x) * 0.08f, sy = y + (doomY - y) * 0.08f;  // they come from the blast's side
            effects.push_back({FX_METEOR, x, y, sx, sy, fall, GUN_PLASMA, z, z + 40});
            meteors_.push_back({x, y, fall});
        }
    }
    if (crossed(kDoomEnd)) {
        doomDone = true;
        addFeed(tr("Mars has been destroyed!"), 8);
        if (mode != Mode::Explore && !over()) {
            winner = tr("Mars was destroyed - nobody wins! A new Mars forms...");
            winnerId = winnerTeam = -1;
            overTimer = 8;
            addFeed(winner, 8);
        }
    }
}

void World::step(float dt, std::vector<Input>& inputs) {
    stepParadox(dt);   // on the real clock
    dt *= timeScale();  // ... everything else on the paradox's
    clock += dt;
    remember();
    stepDoom(dt);
    for (auto& f : feed) f.ttl -= dt;
    while (!feed.empty() && feed.front().ttl <= 0) feed.pop_front();
    if (over()) {
        overTimer -= dt;
        if (overTimer <= 0) newMatch();
        return;
    }
    if (mode != Mode::Explore && mode != Mode::Survival) timeLeft -= dt;
    stepRocks(dt);
    stepSurvival(dt);
    for (auto& pk : pickups) {
        if (pk.timer <= 0) continue;
        pk.timer -= dt;
        if (pk.timer <= 0 && pk.gun >= 0) pk.gun = rollCrate();  // crates come back with a new gun
    }
    for (auto& e : effects) e.ttl -= dt;
    for (auto& d : drops) d.ttl -= dt;
    if (!pieces.empty()) {
        for (auto& pc : pieces) pc.ttl -= dt;
        size_t n = pieces.size();
        pieces.erase(std::remove_if(pieces.begin(), pieces.end(), [](const Piece& pc) { return pc.ttl <= 0; }), pieces.end());
        if (pieces.size() != n) piecesChanged();
    }
    drops.erase(std::remove_if(drops.begin(), drops.end(), [](const Drop& d) { return d.ttl <= 0; }), drops.end());
    if (paradox != PARA_FREEZE) stepGrenades(dt);  // a grenade hangs in the air while time stands still
    effects.erase(std::remove_if(effects.begin(), effects.end(), [](const Effect& e) { return e.ttl <= 0; }), effects.end());
    inputs.resize(players.size());

    for (size_t i = 0; i < players.size(); ++i) {
        Player& p = players[i];
        p.cooldown = std::max(0.0f, p.cooldown - dt);
        p.flash = std::max(0.0f, p.flash - dt);
        p.hurt = std::max(0.0f, p.hurt - dt);
        p.hitMark = std::max(0.0f, p.hitMark - dt);
        p.shield = std::max(0.0f, p.shield - dt);
        p.helperCool = std::max(0.0f, p.helperCool - dt);
        p.meleeT = std::max(0.0f, p.meleeT - dt);
        p.meleeCool = std::max(0.0f, p.meleeCool - dt);
        p.throwCool = std::max(0.0f, p.throwCool - dt);
        p.emoteT = std::max(0.0f, p.emoteT - dt);
        if (p.emoteT <= 0) p.emote = 0;
        if (!p.alive) {
            if (mode == Mode::LMS && p.lives <= 0) continue;
            p.respawn -= dt;
            if (p.respawn <= 0) spawn(p);
            continue;
        }
        Input& in = inputs[i];
        if (frozen(p)) {  // stopped in time, even in mid-air
            in = Input();
            continue;
        }
        if (!p.human) { in = Input(); botThink(p, in, dt); }
        // Anti-cheat: note a sudden big turn (over 20 degrees at once); a dead-on hit
        // right after one is what an aimbot does (see fire()).
        p.snapWindow = std::max(0.0f, p.snapWindow - dt);
        p.snapScore = std::max(0.0f, p.snapScore - dt / 15.0f);
        if (p.human && in.useAngle && std::fabs(wrapAngle(in.angle - p.a)) > 0.35f) p.snapWindow = 0.15f;
        if (in.useAngle) p.a = in.angle;
        else p.a += in.turn * dt * 2.4f;
        p.a = wrapAngle(p.a);
        p.pitch = std::clamp(in.pitch, -1.45f, 1.45f);
        if (in.use) enterOrExit(p);
        if (in.helper && p.human) spawnHelper(p);
        if (p.vehicle < 0) movePerson(p, in, dt);
        if (!p.alive) continue;  // a hard landing can kill
        // Emotes stop when you shoot, punch, throw, glide or get in something; you can walk while one plays.
        if (p.emoteT > 0 && (in.fire || in.melee || in.grenade || in.use || in.glide || p.vehicle >= 0 || p.gliding)) p.emoteT = 0, p.emote = 0;
        if (in.emote > 0 && in.emote <= kMaxEmotes && p.vehicle < 0 && !p.gliding)
            if (const CustomEmote* e = emoteFor(p.emotes[in.emote - 1])) {
                p.emote = in.emote;
                p.emoteT = p.emoteLen = e->length;
                p.emoteNow = p.emotes[in.emote - 1];
        }
        if (in.gun >= 0 && p.has(in.gun) && (in.gun != GUN_OWNER || p.mayOwnerGun())) p.gun = in.gun;
        if (in.swap) {  // to your best secondary, and back to your best main gun
            int to = isSecondary(p.gun) ? p.bestOf(false) : p.bestOf(true);
            if (to < 0 && isSecondary(p.gun)) to = GUN_BOB;
            if (to >= 0 && p.has(to)) p.gun = to;
        }
        // a gun look's animations: Equip on a new gun, Inspect when asked (not while shooting)
        if (p.gun != p.lastGun) {
            if (p.lastGun >= 0) p.gunAnim = GA_EQUIP, p.gunAnimT = 0;
            p.lastGun = p.gun;
            p.gunLook = pickGunLook(p.gunLooks, p.gun);
        }
        if (in.inspect && !in.fire && p.vehicle < 0) p.gunAnim = GA_INSPECT, p.gunAnimT = 0;
        if (p.gunAnim >= 0 && (p.gunAnimT += dt) > 10) p.gunAnim = -1;
        if (p.hp < 100 && p.hp > 0 && !(rules.on() && !rules.regen)) {  // health comes back slowly
            p.regenT += dt;
            while (p.regenT >= kRegenEvery && p.hp < 100) { p.regenT -= kRegenEvery; p.hp++; }
        } else {
            p.regenT = 0;
        }
        if (mode == Mode::Hill && std::hypot(p.x - hillX, p.y - hillY) < kHillRadius && p.z < terrain(hillX, hillY) + 3) {
            // the one nearest the flag is king and scores
            float mine = std::hypot(p.x - hillX, p.y - hillY);
            bool king = true;
            for (auto& o : players)
                if (&o != &p && o.alive && std::hypot(o.x - hillX, o.y - hillY) < mine) king = false;
            if (king) p.hillTime += dt;
        }
        for (auto& d : drops) {
            if (d.ttl <= 0 || std::hypot(d.x - p.x, d.y - p.y) > 0.7f || p.z > terrain(d.x, d.y) + 0.9f) continue;
            if (d.kind == DROP_PART) {  // into the bag, for kitbashing
                int i = 0;
                while (i < kBagSize && p.bag[i] >= 0) ++i;
                if (i == kBagSize) continue;
                p.bag[i] = d.part;
                if (p.human) addFeed(trf("{0} picked up a part: {1}", {p.name, partName(d.part)}), 3);
                else if (rng_.uni() < 0.7f) kitSnap(p, i);  // bots bolt it on there and then
            } else if (d.kind == DROP_HEALTH) {
                if (p.hp >= 100) continue;
                p.hp = std::min(100, p.hp + 35);
            } else {
                bool any = false;  // every gun that runs out gets at least a full load
                for (int g = 0; g < GUN_SLOTS; ++g)
                    if (p.ammo[g] > 0 && p.ammo[g] < kGuns[g].ammo) { p.ammo[g] = kGuns[g].ammo; any = true; }
                if (any) p.gunAnim = GA_RELOAD, p.gunAnimT = 0;
                if (!any && p.grenades >= kMaxGrenades) continue;
                p.grenades = std::min(kMaxGrenades, p.grenades + 1);
            }
            d.ttl = 0;
        }
        if (mode == Mode::Survival) {
            if (in.upgrade && p.up < kMaxUpgrade && p.oil >= kUpgradeCost[p.up]) {
                p.oil -= kUpgradeCost[p.up];
                p.up++;
                addFeed(trf("{0}'s weapons are now level {1}", {p.name, std::to_string(p.up + 1)}), 3);
            }
            if (p.vehicle < 0)
                for (auto& pj : pumps)
                    if (pj.oil > 0 && std::hypot(pj.x - p.x, pj.y - p.y) < kPumpReach && p.z < terrain(pj.x, pj.y) + 1.5f) {
                        float take = std::min(pj.oil, kCollectRate * dt);
                        pj.oil -= take;
                        p.oil += take;
                    }
        }
        if (in.fire && p.cooldown <= 0 && mode != Mode::Explore) fire(p);
        if (in.melee && p.meleeCool <= 0 && p.vehicle < 0 && mode != Mode::Explore) melee(p);
        if (in.kit >= 0 && in.kit < kBagSize) kitSnap(p, in.kit);
        else if (in.kit == kKitPlace && mode != Mode::Explore && p.vehicle < 0) kitPlace(p);
        if (in.grenade && p.grenades > 0 && p.throwCool <= 0 && p.vehicle < 0 && mode != Mode::Explore && !(rules.on() && !rules.grenades)) throwGrenade(p);

        for (auto& pk : pickups) {
            if (pk.timer > 0 || std::hypot(pk.x - p.x, pk.y - p.y) > 0.7f || p.z > terrain(pk.x, pk.y) + 0.9f) continue;
            if (pk.gun < 0) {
                if (p.hp >= 100 && p.grenades >= kMaxGrenades) continue;
                p.hp = std::min(100, p.hp + 50);
                p.grenades = std::min(kMaxGrenades, p.grenades + 1);  // medkits carry a grenade too
                pk.timer = 15;
            } else {
                if (mode == Mode::GunGame) continue;  // only the ladder's guns
                if (rules.on() && rules.weapons != WEAPONS_CRATES) continue;  // a custom mode's weapons only
                bool fresh = !p.has(pk.gun);
                p.ammo[pk.gun] = std::max(0, p.ammo[pk.gun]) + kGuns[pk.gun].ammo;
                p.gunAnim = GA_RELOAD, p.gunAnimT = 0;
                if (fresh && gunRank(pk.gun) > gunRank(p.gun)) p.gun = pk.gun;  // pick up something better: hold it
                if (p.human) addFeed(trf("{0} picked up the {1}", {p.name, kGuns[pk.gun].name}), 3);
                pk.timer = 20;
            }
        }
        for (auto& l : landmarks)
            if (!l.found && std::hypot(l.x - p.x, l.y - p.y) < 3.0f) {
                l.found = true;
                addFeed(trf("Discovered: {0}", {l.name}), 6);
            }
    }
    for (auto& v : vehicles) stepVehicle(v, dt, inputs);
    if (paradox != PARA_FREEZE) stepHelpers(dt);
    checkWin();
}

int World::foundCount() const {
    int n = 0;
    for (auto& l : landmarks) n += l.found;
    return n;
}

// ---------------------------------------------------------------------------
// Bots
// ---------------------------------------------------------------------------
bool World::findPath(int from, int to, std::vector<int>& out) const {
    out.clear();
    if (from == to) return true;
    std::vector<int> prev(cells.size(), -1);
    std::queue<int> q;
    q.push(from);
    prev[size_t(from)] = from;
    while (!q.empty()) {
        int c = q.front(); q.pop();
        if (c == to) break;
        int x = c % W, y = c / W;
        const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
        for (int k = 0; k < 4; ++k) {
            int nx = x + dx[k], ny = y + dy[k];
            if (cell(nx, ny) != EMPTY) continue;
            int ni = ny * W + nx;
            if (prev[size_t(ni)] < 0) { prev[size_t(ni)] = c; q.push(ni); }
        }
    }
    if (prev[size_t(to)] < 0) return false;
    for (int c = to; c != from; c = prev[size_t(c)]) out.push_back(c);  // back() = next step
    return true;
}

static float turnToward(float a, float want, float maxStep) {
    float d = wrapAngle(want - a);
    if (d > maxStep) d = maxStep;
    if (d < -maxStep) d = -maxStep;
    return wrapAngle(a + d);
}

void World::botThink(Player& p, Input& in, float dt) {
    p.think -= dt;
    p.react -= dt;
    p.strafeT -= dt;
    p.stuckT += dt;
    in.useAngle = true;
    in.angle = p.a;

    if (p.enemy >= 0 && (size_t(p.enemy) >= players.size() || !players[size_t(p.enemy)].alive)) p.enemy = -1;

    if (p.think <= 0) {
        p.think = 0.2f;
        int best = -1;
        float bd = 1e9f;
        for (auto& q : players) {
            if (!q.alive || !enemies(p, q)) continue;
            float d = std::hypot(q.x - p.x, q.y - p.y);
            if (d > 22) continue;
            float off = std::fabs(wrapAngle(std::atan2(q.y - p.y, q.x - p.x) - p.a));
            bool aware = off < 1.2f || d < 4 || (q.flash > 0 && d < 15) || q.id == p.enemy;
            if (!aware || !los3(p.x, p.y, p.z + kEye, q.x, q.y, q.z + 0.6f)) continue;
            if (d < bd) { bd = d; best = q.id; }
        }
        if (best >= 0 && best != p.enemy) {
            p.react = rng_.uni(0.5f, 0.9f);
            p.aimErr = rng_.uni(-0.35f, 0.35f);
        }
        if (best < 0 && p.enemy >= 0) {  // lost sight: go to where they were
            const Player& q = players[size_t(p.enemy)];
            p.goalX = q.x; p.goalY = q.y; p.hasGoal = true; p.path.clear();
        }
        p.enemy = best;
    }

    if (p.enemy >= 0) {
        const Player& q = players[size_t(p.enemy)];
        float trueA = std::atan2(q.y - p.y, q.x - p.x);
        p.aimErr *= std::max(0.0f, 1 - dt * 1.8f);
        float na = turnToward(p.a, trueA + p.aimErr, 2.6f * dt);
        in.angle = na;
        float d = std::hypot(q.x - p.x, q.y - p.y);
        in.pitch = std::atan2(q.z + 0.55f - (p.z + kEye), std::max(d, 0.1f)) + p.aimErr * 0.3f;
        if (p.strafeT > 1.4f && p.fuel > 0.6f) in.up = true;  // a jetpack hop now and then
        in.move = d > 7 ? 1.0f : d < 3 ? -0.6f : 0.0f;
        if (p.strafeT <= 0) { p.strafeDir = rng_.range(0, 1) ? 1 : -1; p.strafeT = rng_.uni(0.5f, 1.6f); }
        in.strafe = p.strafeDir * 0.8f;
        in.gun = p.bestGun();
        if (d > kGuns[in.gun].range * 0.8f) in.gun = GUN_BOB;  // too far for this gun
        if (p.react <= 0 && std::fabs(wrapAngle(trueA - na)) < 0.1f) in.fire = true;
        if (d < kMeleeRange * 0.9f && std::fabs(q.z - p.z) < 1.0f && p.react <= 0) in.melee = true;  // up close: punch
        if (p.grenades > 0 && d > 6 && d < 16 && p.react <= 0 && rng_.uni(0, 1) < dt * 0.15f) {
            // lob it: the angle that carries a throw this far
            float th = 0.5f * std::asin(std::min(1.0f, gravity * d / (kGrenadeSpeed * kGrenadeSpeed)));
            in.pitch = th;
            in.grenade = true;
        }
        return;
    }

    if (mode == Mode::Survival) {
        if (p.up < kMaxUpgrade && p.oil >= kUpgradeCost[p.up]) in.upgrade = true;
        in.gun = p.bestGun();
        auto aimAt = [&](Vector3f c, float tol) {
            float trueA = std::atan2(c.y - p.y, c.x - p.x);
            float na = turnToward(p.a, trueA, 2.6f * dt);
            in.angle = na;
            in.pitch = std::atan2(c.z - (p.z + kEye), std::max(0.1f, std::hypot(c.x - p.x, c.y - p.y)));
            if (std::fabs(wrapAngle(trueA - na)) < tol) in.fire = true;
        };
        const Meteor* best = nullptr;  // rocks first: they are about to land
        float bd = 32;
        for (auto& m : meteors_) {
            if (m.hp <= 0 || m.t <= 0) continue;
            Vector3f c = rockPos(m);
            float d = std::sqrt((c.x - p.x) * (c.x - p.x) + (c.y - p.y) * (c.y - p.y) + (c.z - p.z) * (c.z - p.z));
            if (d < bd && d < kGuns[in.gun].range && los3(p.x, p.y, p.z + kEye, c.x, c.y, c.z)) { bd = d; best = &m; }
        }
        if (best) { aimAt(rockPos(*best), 0.12f); return; }
        // between attacks everyone fetches oil; during one, only every third bot does
        bool wantOil = p.up < kMaxUpgrade && p.oil < kUpgradeCost[p.up] && (!invaderUp() || p.id % 3 == 0);
        if (wantOil && !p.hasGoal) {
            float pd = 1e9f;
            for (auto& pj : pumps) {
                float d = std::hypot(pj.x - p.x, pj.y - p.y);
                if (pj.oil > 25 && d < pd && d > kPumpReach * 0.6f) { pd = d; p.goalX = pj.x; p.goalY = pj.y; }
            }
            if (pd < 1e9f) { p.hasGoal = true; p.path.clear(); }
        }
        if (invaderUp() && !p.hasGoal) { aimAt(invaderPos(), 0.06f); return; }
        if (!p.hasGoal) return;  // between waves: wait here
    }
    // No one to fight: shoot an enemy rover bot if one is close and in sight.
    for (auto& hb : helpers) {
        if (hb.hp <= 0 || hb.owner < 0 || !enemies(p, players[size_t(hb.owner)])) continue;
        float d = std::hypot(hb.x - p.x, hb.y - p.y);
        if (d > 13 || !los3(p.x, p.y, p.z + kEye, hb.x, hb.y, hb.z + 0.4f)) continue;
        float trueA = std::atan2(hb.y - p.y, hb.x - p.x);
        float na = turnToward(p.a, trueA, 2.6f * dt);
        in.angle = na;
        in.pitch = std::atan2(hb.z + 0.4f - (p.z + kEye), std::max(d, 0.1f));
        in.gun = p.bestGun();
        if (d > kGuns[in.gun].range * 0.8f) in.gun = GUN_BOB;
        if (std::fabs(wrapAngle(trueA - na)) < 0.1f) in.fire = true;
        return;
    }

    // King of the Hill: most bots head for the hill.
    if (mode == Mode::Hill && !p.hasGoal && (p.id % 2 == 0 || rng_.range(0, 5) == 0)) {
        float a = rng_.uni(0, 6.2832f), r = rng_.uni(0, kHillRadius * 0.7f);
        p.goalX = hillX + std::cos(a) * r;
        p.goalY = hillY + std::sin(a) * r;
        p.hasGoal = true;
        p.path.clear();
    }
    // Wander, or go for a medkit when hurt.
    if (p.hp < 60) {
        float bd = 1e9f;
        for (auto& pk : pickups)
            if (pk.timer <= 0 && pk.gun < 0) {
                float d = std::hypot(pk.x - p.x, pk.y - p.y);
                if (d < bd) { bd = d; p.goalX = pk.x; p.goalY = pk.y; }
            }
        for (auto& dr : drops)  // or a health kit someone dropped
            if (dr.kind == DROP_HEALTH && dr.ttl > 3) {
                float d = std::hypot(dr.x - p.x, dr.y - p.y);
                if (d < bd) { bd = d; p.goalX = dr.x; p.goalY = dr.y; }
            }
        if (bd < 1e9f && !p.hasGoal) { p.hasGoal = true; p.path.clear(); }
    }
    if (!p.hasGoal && rng_.range(0, 2) == 0) {  // fetch a better gun
        float bd = 1e9f;
        for (auto& pk : pickups)
            if (pk.timer <= 0 && mode != Mode::GunGame && gunRank(pk.gun) > gunRank(p.bestGun())) {
                float d = std::hypot(pk.x - p.x, pk.y - p.y);
                if (d < bd) { bd = d; p.goalX = pk.x; p.goalY = pk.y; }
            }
        if (bd < 1e9f) { p.hasGoal = true; p.path.clear(); }
    }
    if (!p.hasGoal && !free_.empty()) {
        int c = free_[size_t(rng_.range(0, int(free_.size()) - 1))];
        p.goalX = c % W + 0.5f;
        p.goalY = c / W + 0.5f;
        p.hasGoal = true;
        p.path.clear();
    }
    if (!p.hasGoal) return;
    int here = int(p.y) * W + int(p.x), goal = int(p.goalY) * W + int(p.goalX);
    if (p.path.empty()) {
        if (here == goal || !findPath(here, goal, p.path) || p.path.empty()) { p.hasGoal = false; return; }
    }
    int n = p.path.back();
    float tx = n % W + 0.5f, ty = n / W + 0.5f;
    if (std::hypot(tx - p.x, ty - p.y) < 0.35f) {
        p.path.pop_back();
        if (p.path.empty()) { p.hasGoal = false; return; }
        n = p.path.back();
        tx = n % W + 0.5f;
        ty = n / W + 0.5f;
    }
    float want = std::atan2(ty - p.y, tx - p.x);
    in.angle = turnToward(p.a, want, 4.5f * dt);
    in.move = std::fabs(wrapAngle(want - in.angle)) < 0.7f ? 1.0f : 0.15f;

    if (p.z > terrain(p.x, p.y) + 0.05f && p.vz == 0 && p.path.size() > 0) in.move = 1.0f;  // walk off wall tops
    if (p.stuckT > 1.2f) {
        if (std::hypot(p.x - p.lastX, p.y - p.lastY) < 0.3f) { p.hasGoal = false; p.path.clear(); }
        p.stuckT = 0;
        p.lastX = p.x;
        p.lastY = p.y;
    }
}

// ---------------------------------------------------------------------------
// Multiplayer slots
// ---------------------------------------------------------------------------
int World::humanJoin(const std::string& name) {
    for (auto& p : players) {
        if (p.human) continue;
        p.human = true;
        p.name = name;
        p.kills = p.deaths = 0;
        p.enemy = -1;
        p.path.clear();
        p.suit = 0;  // their own, from a KIT line
        p.kitGun = -1;
        p.hidden = 0;
        p.snapScore = p.snapWindow = 0;
        for (auto& e : p.emotes) e.clear();  // theirs come in an EMOTES line
        p.body.clear();                       // and a BODY line
        p.gunLooks.clear();                   // and a GUNS line
        p.gunLook.clear();
        p.lookSent.clear();
        p.gunAnim = -1;
        p.emote = 0;
        p.emoteT = 0;
        addFeed(trf("{0} joined", {name}));
        return p.id;
    }
    return -1;
}

void World::humanLeave(int id) {
    if (id < 0 || size_t(id) >= players.size()) return;
    Player& p = players[size_t(id)];
    addFeed(trf("{0} left", {p.name}));
    leaveVehicle(p);
    helpers.erase(std::remove_if(helpers.begin(), helpers.end(), [&](const Helper& h) { return h.owner == id; }), helpers.end());
    p.helperCool = 0;
    p.kitGun = -1;
    p.hidden = 0;
    p.human = false;
    p.name = botNames_[size_t(id - 1) % botNames_.size()];
}

// ---------------------------------------------------------------------------
// Snapshots (host -> clients), one text line per item, ending with "E"
// ---------------------------------------------------------------------------
std::string World::snapshot() const {
    std::string s;
    char buf[256];
    std::snprintf(buf, sizeof buf, "S %d %.2f %.2f %d %d %.2f %d %d\n", int(mode), timeLeft, overTimer, teamScore[0],
                  teamScore[1], clock, winnerId, winnerTeam);
    s += buf;
    s += "W " + winner + "\n";
    if (doomT >= 0) {
        std::snprintf(buf, sizeof buf, "D %.2f %.1f %.1f %d\n", doomT, doomX, doomY, int(doomDone));
        s += buf;
    }
    if (paradox != PARA_NONE) {
        std::snprintf(buf, sizeof buf, "T %d %.2f %.2f %d %.2f\n", paradox, paraT, paraLen, paraHero, paraSea);
        s += buf;
    }
    for (auto& p : players) {
        std::snprintf(buf, sizeof buf, "P %d %d %d %d %.3f %.3f %.3f %d %d %d %d %.2f %.2f %.2f %.2f %.2f %d %d %d", p.id,
                      int(p.human), p.hp, int(p.alive), p.x, p.y, p.a, p.team, p.kills, p.deaths, p.lives, p.flash,
                      p.hurt, p.hitMark, p.shield, p.respawn, p.killedBy, p.gun, int(p.owner));
        s += buf;
        std::snprintf(buf, sizeof buf, " %.3f %.3f %.2f %d %d %d %.2f %.2f %d", p.z, p.pitch, p.fuel, int(p.gliding),
                      p.vehicle, p.seat, p.walk, p.glideSpeed, int(p.thrusting));
        s += buf;
        for (int g = 0; g < GUN_SLOTS; ++g) s += " " + std::to_string(p.ammo[g]);
        s += " " + p.name + "\n";
    }
    for (size_t i = 0; i < pickups.size(); ++i) {
        std::snprintf(buf, sizeof buf, "K %zu %.1f %d\n", i, pickups[i].timer, pickups[i].gun);
        s += buf;
    }
    for (auto& e : effects) {
        std::snprintf(buf, sizeof buf, "X %d %.2f %.2f %.2f %.2f %.2f %d %.2f %.2f\n", e.kind, e.x, e.y, e.x0, e.y0, e.ttl,
                      e.gun, e.z, e.z0);
        s += buf;
    }
    for (auto& v : vehicles) {
        std::snprintf(buf, sizeof buf, "V %d %d %.3f %.3f %.3f %.3f %.2f %.1f %d %.1f %d %d %d %d %.2f %.2f\n", v.id, v.kind,
                      v.x, v.y, v.z, v.a, v.speed, v.hp, int(v.alive), v.respawn, v.seats[0], v.seats[1], v.seats[2],
                      v.seats[3], v.wheel, v.steer);
        s += buf;
    }
    for (auto& h : helpers) {
        std::snprintf(buf, sizeof buf, "H %d %d %.3f %.3f %.3f %.3f %.3f %.1f %.2f %.2f\n", h.id, h.owner, h.x, h.y, h.z, h.a, h.turret, h.hp,
                      h.wheel, h.flash);
        s += buf;
    }
    for (auto& p : players)
        if (p.human) {
            std::snprintf(buf, sizeof buf, "C %d %.1f\n", p.id, p.helperCool);
            s += buf;
        }
    for (auto& p : players) {
        std::snprintf(buf, sizeof buf, "M %d %.2f %d %d %d %d %.1f %d %d %.2f\n", p.id, p.meleeT, p.grenades, p.streak, p.bobStreak, p.level,
                      p.hillTime, p.gunSkin, p.emote, p.emoteT);
        s += buf;
    }
    for (auto& p : players)  // an emote's recipe: at its start, then now and then (it's long)
        if (p.emoteT > 0 && !p.emoteNow.empty() && (p.emoteLen - p.emoteT < 0.5f || snapN_ % 10 == 0)) {
            std::snprintf(buf, sizeof buf, "Z %d %.2f ", p.id, p.emoteLen);
            s += buf + p.emoteNow + "\n";
        }
    if (mode == Mode::Survival) {
        std::snprintf(buf, sizeof buf, "Q %d %d %.2f %.1f %.1f %.2f %.4f\n", wave, int(waveOn), waveT, invHp, invHpMax, colony, invA);
        s += buf;
        for (size_t i = 0; i < pumps.size(); ++i) {
            std::snprintf(buf, sizeof buf, "O %zu %.1f\n", i, pumps[i].oil);
            s += buf;
        }
        for (auto& p : players) {
            std::snprintf(buf, sizeof buf, "L %d %.1f %d\n", p.id, p.oil, p.up);
            s += buf;
        }
    }
    for (auto& d : drops) {
        std::snprintf(buf, sizeof buf, "J %.2f %.2f %.1f %d %d\n", d.x, d.y, d.ttl, d.kind, d.part);
        s += buf;
    }
    for (auto& pc : pieces) {
        std::snprintf(buf, sizeof buf, "k %d %d %d %.1f %d %d %d %d\n", pc.x, pc.y, pc.owner, pc.ttl, pc.r, pc.g, pc.b, pc.side);
        s += buf;
    }
    for (auto& p : players)
        if (p.bag[0] >= 0 || p.bag[1] >= 0 || p.bag[2] >= 0 || p.bag[3] >= 0) {
            std::snprintf(buf, sizeof buf, "b %d %d %d %d %d\n", p.id, p.bag[0], p.bag[1], p.bag[2], p.bag[3]);
            s += buf;
        }
    for (auto& p : players)
        if (p.suit || p.hidden) {
            std::snprintf(buf, sizeof buf, "U %d %d %d\n", p.id, p.suit, p.hidden);
            s += buf;
        }
    for (auto& p : players) {  // gun looks: when one changes, and now and then for whoever just joined
        if (p.gunLook != p.lookSent || snapN_ % 20 == 0 || snapN_ < 30)
            if (!p.gunLook.empty() || !p.lookSent.empty()) s += "N " + std::to_string(p.id) + " " + (p.gunLook.empty() ? "-" : p.gunLook) + "\n";
        p.lookSent = p.gunLook;
        if (p.gunAnim >= 0) {
            std::snprintf(buf, sizeof buf, "A %d %d %.2f\n", p.id, p.gunAnim, p.gunAnimT);
            s += buf;
        }
    }
    if (snapN_ % 20 == 0 || snapN_ < 30)  // bodies too (and often at first, for whoever just joined)
        for (auto& p : players)
            if (!p.body.empty()) s += "B " + std::to_string(p.id) + " " + p.body + "\n";
    if (snapN_++ % 20 == 0)  // custom items now and then: they are long, and they hardly ever change
        for (auto& p : players)
            if (!p.custom[0].empty() || !p.custom[1].empty() || !p.custom[2].empty()) {
                s += "Y " + std::to_string(p.id);
                for (auto& x : p.custom) s += " " + (x.empty() ? std::string("-") : x);
                s += "\n";
            }
    for (auto& g : grenades) {
        std::snprintf(buf, sizeof buf, "G %.2f %.2f %.2f %.2f %d\n", g.x, g.y, g.z, g.fuse, g.owner);
        s += buf;
    }
    for (auto& f : feed) {
        std::snprintf(buf, sizeof buf, "F %.2f ", f.ttl);
        s += buf + f.text + "\n";
    }
    s += "E\n";
    return s;
}

void World::applySnapshot(const std::vector<std::string>& lines) {
    feed.clear();
    effects.clear();
    helpers.clear();
    grenades.clear();
    drops.clear();
    std::vector<Piece> hadPieces;
    hadPieces.swap(pieces);
    for (auto& p : players) for (int& x : p.bag) x = -1;  // a 'b' line for each bag with parts
    for (auto& p : players) p.suit = p.hidden = 0;  // a 'U' line below for each suit worn
    for (auto& p : players) p.gunAnim = -1;          // an 'A' line for each gun animation playing
    doomT = -1;
    doomDone = false;
    paradox = PARA_NONE;
    for (const auto& line : lines) {
        if (line.size() < 1) continue;
        std::istringstream in(line.substr(1));
        switch (line[0]) {
            case 'S': {
                int m;
                in >> m >> timeLeft >> overTimer >> teamScore[0] >> teamScore[1] >> clock >> winnerId >> winnerTeam;
                break;
            }
            case 'W': winner = line.size() > 2 ? line.substr(2) : ""; break;
            case 'T': {
                int k = 0;
                in >> k >> paraT >> paraLen >> paraHero >> paraSea;
                paradox = in.fail() ? PARA_NONE : std::clamp(k, 0, PARA_COUNT - 1);
                break;
            }
            case 'D': {
                int done = 0;
                in >> doomT >> doomX >> doomY >> done;
                doomDone = done;
                break;
            }
            case 'P': {
                int id, human, alive;
                in >> id;
                if (id < 0 || id >= kMaxPlayers) break;
                if (size_t(id) >= players.size()) players.resize(size_t(id) + 1);
                Player& p = players[size_t(id)];
                p.id = id;
                in >> human >> p.hp >> alive >> p.x >> p.y >> p.a >> p.team >> p.kills >> p.deaths >> p.lives >>
                    p.flash >> p.hurt >> p.hitMark >> p.shield >> p.respawn >> p.killedBy;
                int owner = 0;
                in >> p.gun >> owner;
                p.owner = owner;
                // the same order snapshot() writes them in: flight, then ammo, then the name
                int gliding = 0, thrust = 0;
                in >> p.z >> p.pitch >> p.fuel >> gliding >> p.vehicle >> p.seat >> p.walk >> p.glideSpeed >> thrust;
                p.gliding = gliding;
                p.thrusting = thrust;
                for (int g = 0; g < GUN_SLOTS; ++g) in >> p.ammo[g];
                in >> p.name;
                p.gun = std::clamp(p.gun, 0, GUN_SLOTS - 1);
                p.human = human;
                p.alive = alive;
                break;
            }
            case 'K': {
                size_t i;
                float t;
                int gun = -1;
                in >> i >> t >> gun;
                if (i < pickups.size()) { pickups[i].timer = t; pickups[i].gun = std::clamp(gun, -1, GUN_SLOTS - 1); }
                break;
            }
            case 'X': {
                Effect e{};
                in >> e.kind >> e.x >> e.y >> e.x0 >> e.y0 >> e.ttl >> e.gun >> e.z >> e.z0;
                e.gun = std::clamp(e.gun, 0, GUN_SLOTS - 1);
                effects.push_back(e);
                break;
            }
            case 'V': {
                Vehicle v;
                int alive = 1;
                in >> v.id >> v.kind >> v.x >> v.y >> v.z >> v.a >> v.speed >> v.hp >> alive >> v.respawn >> v.seats[0] >>
                    v.seats[1] >> v.seats[2] >> v.seats[3] >> v.wheel >> v.steer;
                if (v.id < 0 || v.id > 64) break;
                v.kind = std::clamp(v.kind, 0, VEH_COUNT - 1);
                v.alive = alive;
                if (size_t(v.id) >= vehicles.size()) vehicles.resize(size_t(v.id) + 1);
                vehicles[size_t(v.id)] = v;
                break;
            }
            case 'H': {
                Helper h;
                in >> h.id >> h.owner >> h.x >> h.y >> h.z >> h.a >> h.turret >> h.hp >> h.wheel >> h.flash;
                if (!in.fail() && h.owner >= 0 && size_t(h.owner) < players.size() && helpers.size() < 64) helpers.push_back(h);
                break;
            }
            case 'C': {
                int id = -1;
                float cool = 0;
                in >> id >> cool;
                if (id >= 0 && size_t(id) < players.size()) players[size_t(id)].helperCool = cool;
                break;
            }
            case 'Z': {
                int id = -1;
                float len = 0;
                std::string r;
                in >> id >> len >> r;
                if (!in.fail() && id >= 0 && size_t(id) < players.size() && emoteFor(r)) {
                    players[size_t(id)].emoteNow = r;
                    players[size_t(id)].emoteLen = std::clamp(len, 1.0f, 10.0f);
                }
                break;
            }
            case 'M': {
                int id = -1, n = 0, st = 0, bob = 0, lv = 0, skin = 0, emo = 0;
                float t = 0, hill = 0, emoT = 0;
                in >> id >> t >> n;
                bool ok = !in.fail();
                in >> st >> bob >> lv >> hill >> skin >> emo >> emoT;  // older hosts send only the first three
                if (ok && id >= 0 && size_t(id) < players.size()) {
                    Player& q = players[size_t(id)];
                    q.streak = st;
                    q.bobStreak = bob;
                    q.level = std::clamp(lv, 0, kGunLadderSize);
                    q.hillTime = hill;
                    q.gunSkin = std::clamp(skin, 0, kGunSkinNumbers);
                    q.emote = std::clamp(emo, 0, kMaxEmotes);
                    q.emoteT = q.emote ? std::clamp(emoT, 0.0f, 10.0f) : 0.0f;
                    players[size_t(id)].meleeT = t;
                    players[size_t(id)].grenades = std::clamp(n, 0, kMaxGrenades);
                }
                break;
            }
            case 'Q': {
                int wv = 0, on = 0;
                in >> wv >> on >> waveT >> invHp >> invHpMax >> colony >> invA;
                wave = std::clamp(wv, 0, kWaves - 1);
                waveOn = on;
                invHpMax = std::max(1.0f, invHpMax);
                break;
            }
            case 'O': {
                size_t i = 0;
                float oil = 0;
                in >> i >> oil;
                if (!in.fail() && i < pumps.size()) pumps[i].oil = oil;
                break;
            }
            case 'L': {
                int id = -1, upl = 0;
                float oil = 0;
                in >> id >> oil >> upl;
                if (!in.fail() && id >= 0 && size_t(id) < players.size()) players[size_t(id)].oil = oil, players[size_t(id)].up = std::clamp(upl, 0, kMaxUpgrade);
                break;
            }
            case 'J': {  // a dropped kit
                Drop d{};
                in >> d.x >> d.y >> d.ttl >> d.kind;
                if (in.fail()) break;
                if (!(in >> d.part)) d.part = -1;  // (older hosts send no part)
                drops.push_back(d);
                break;
            }
            case 'U': {
                int id = -1, suit = 0;
                in >> id >> suit;
                if (!in.fail() && id >= 0 && size_t(id) < players.size()) players[size_t(id)].suit = std::clamp(suit, 0, kSuitNumbers);
                break;
            }
            case 'N': {  // the look of the gun in someone's hands
                int id = -1;
                std::string r;
                in >> id >> r;
                if (!in.fail() && id >= 0 && size_t(id) < players.size()) players[size_t(id)].gunLook = r == "-" || !gunLookFor(r) ? "" : r;
                break;
            }
            case 'A': {  // a gun look's animation playing
                int id = -1, k = -1;
                float t = 0;
                in >> id >> k >> t;
                if (!in.fail() && id >= 0 && size_t(id) < players.size() && k >= 0 && k < GA_COUNT)
                    players[size_t(id)].gunAnim = k, players[size_t(id)].gunAnimT = t;
                break;
            }
            case 'B': {  // a custom body
                int id = -1;
                std::string r;
                in >> id >> r;
                if (!in.fail() && id >= 0 && size_t(id) < players.size() && players[size_t(id)].body != r) setBody(id, r);
                break;
            }
            case 'Y': {  // custom items (addons.hpp): gun, suit and skin recipes, "-" for none
                int id = -1;
                std::string r[3];
                in >> id >> r[0] >> r[1] >> r[2];
                if (in.fail() || id < 0 || size_t(id) >= players.size()) break;
                for (auto& x : r) if (x == "-") x.clear();
                Player& q = players[size_t(id)];
                if (q.custom[0] != r[0] || q.custom[1] != r[1] || q.custom[2] != r[2]) setCustom(id, r[0], r[1], r[2]);
                break;
            }
            case 'k': {  // a placed barricade
                Piece pc{};
                int r = 0, g = 0, b = 0;
                in >> pc.x >> pc.y >> pc.owner >> pc.ttl >> r >> g >> b >> pc.side;
                if (!in.fail() && pieces.size() < size_t(kMaxPlayers * kMaxPieces)) {
                    pc.r = (unsigned char)r, pc.g = (unsigned char)g, pc.b = (unsigned char)b;
                    pieces.push_back(pc);
                }
                break;
            }
            case 'b': {  // the parts in someone's bag
                int id = -1;
                in >> id;
                if (id < 0 || size_t(id) >= players.size()) break;
                for (int& x : players[size_t(id)].bag) { if (!(in >> x)) x = -1; x = std::clamp(x, -1, kPartSlots * 16 - 1); }
                break;
            }
            case 'G': {
                Grenade g;
                in >> g.x >> g.y >> g.z >> g.fuse >> g.owner;
                if (!in.fail() && grenades.size() < 64) grenades.push_back(g);
                break;
            }
            case 'F': {
                float ttl;
                in >> ttl;
                std::string rest;
                std::getline(in, rest);
                if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
                feed.push_back({rest, ttl});
                break;
            }
            default: break;
        }
    }
    {   // barricades: walls and shots see them (only when they change)
        bool same = hadPieces.size() == pieces.size();
        for (size_t i = 0; same && i < pieces.size(); ++i) same = hadPieces[i].x == pieces[i].x && hadPieces[i].y == pieces[i].y;
        if (!same) piecesChanged();
    }
    remember();  // echoes of the past need a guest to remember too
}
