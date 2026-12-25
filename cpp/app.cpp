// Martian Seas: the window, menus, HUD and the game loop for every mode.
#include <algorithm>
#include <ctime>
#include <deque>
#include <functional>
#include <set>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#if !defined(_WIN32)
#include <sys/stat.h>
#endif
#include <fstream>
#include <sstream>
#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif

#include "i18n.hpp"
#include "accounts.hpp"
#include "game.hpp"
#include "gfx.hpp"
#include "models.hpp"
#include "net.hpp"
#include "online.hpp"
#include "censor.hpp"
#include "voice.hpp"
#include "touch.hpp"
#include "scene.hpp"
#include "space.hpp"
#include "world.hpp"

namespace {

constexpr int kDefaultPort = 47100;
enum class Next { Menu, Quit, ToSpace, ToMars };

bool gQuit = false;  // the window was closed
const Color kGold{255, 210, 90, 255}, kDim{170, 165, 175, 255}, kText{240, 236, 230, 255}, kBad{255, 95, 75, 255};
const Color kGood{100, 225, 120, 255}, kSky{120, 190, 235, 255};

struct Settings {
    float sensitivity = 0.0025f;
    bool invertY = false;
    bool autoQuality = true;
    bool showFps = false;
    int camMode = CAM_FIRST;
    int spaceCam = SCAM_CHASE;
    bool chatOn = true;        // multiplayer text chat
    bool voiceOn = true;       // multiplayer voice chat (hold Q)
    float voiceVolume = 1.0f;  // others' voices, 0..2
    int doom = 1;              // doomsday rocket: 0 never, 1 sometimes, 2 often
} settings;

// ---------------------------------------------------------------------------
// Small helpers (sizes are 1080p units; gfx scales them to the window)
// ---------------------------------------------------------------------------
float K() { return gfx.ui(); }
// The largest size, up to `size`, at which s fits in `width` (1080p units).
float fitSize(const std::string& s, float size, float width, bool isBold = false) {
    float w = gfx.textWidth(s, size, isBold);
    return w > width ? size * width / w : size;
}
float RW() { return GetScreenWidth() / K(); }  // window width in 1080p units
void rect(float x, float y, float w, float h, Color c) { DrawRectangleRec({x * K(), y * K(), w * K(), h * K()}, c); }
void frame(float x, float y, float w, float h, Color c, float th = 2) { DrawRectangleLinesEx({x * K(), y * K(), w * K(), h * K()}, th * K(), c); }
bool mouseIn(float x, float y, float w, float h) {
    Vector2 m = GetMousePosition();
    return m.x >= x * K() && m.x <= (x + w) * K() && m.y >= y * K() && m.y <= (y + h) * K();
}
Color fade(Color c, float a) { c.a = (unsigned char)(c.a * std::clamp(a, 0.0f, 1.0f)); return c; }

std::string mmss(float s) {
    int t = std::max(0, int(std::ceil(s)));
    char b[16];
    std::snprintf(b, sizeof b, "%d:%02d", t / 60, t % 60);
    return b;
}

std::string sanitizeName(const std::string& in) {
    std::string out;
    for (char ch : in) {
        if (out.size() >= 12) break;
        if (ch == ' ') out += '_';
        else if (ch > 32 && ch < 127) out += ch;
    }
    if (!out.empty() && !nameAllowed(out)) return "Player";  // the auto-censor keeps names clean too
    return out.empty() ? "Player" : out;
}

void bar(float x, float y, float w, float h, float frac, Color c, const std::string& label) {
    rect(x, y, w, h, {0, 0, 0, 140});
    rect(x + 2, y + 2, (w - 4) * std::clamp(frac, 0.0f, 1.0f), h - 4, c);
    gfx.text(label, x + 8, y + (h - 22) / 2, 22, kText, true);
}

// ---------------------------------------------------------------------------
// Menus: drawn over a slow fly-by of Mars
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// The logo: Mars with a blue sea rippling across its southern half, a golden
// ring round it, and the name. The emblem is painted once into a texture.
// ---------------------------------------------------------------------------
float lnoise(float x, float y) {
    auto h = [](int i, int j) {
        uint32_t n = uint32_t(i) * 374761393u + uint32_t(j) * 668265263u;
        n = (n ^ (n >> 13)) * 1274126177u;
        return float((n ^ (n >> 16)) & 0xffff) / 65535.0f;
    };
    int i = int(std::floor(x)), j = int(std::floor(y));
    float fx = x - i, fy = y - j;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = h(i, j) + (h(i + 1, j) - h(i, j)) * fx, b = h(i, j + 1) + (h(i + 1, j + 1) - h(i, j + 1)) * fx;
    return a + (b - a) * fy;
}
float lfbm(float x, float y) {
    float v = 0, a = 0.5f;
    for (int o = 0; o < 5; ++o) { v += a * lnoise(x, y); x = x * 2.03f + 7.1f; y = y * 2.03f + 3.7f; a *= 0.5f; }
    return v;
}

Texture2D emblemTexture() {
    static Texture2D tex{};
    if (tex.id) return tex;
    const int W = 720, H = 440;
    const float cx = W / 2.0f, cy = H / 2.0f, R = 160;
    const float ringA = 330, ringB = 78, tilt = -0.22f;
    Image img = GenImageColor(W, H, BLANK);
    Color* px = (Color*)img.data;
    auto over = [](Vector4 dst, Vector4 src) {  // straight-alpha "over"
        float a = src.w + dst.w * (1 - src.w);
        if (a < 1e-5f) return Vector4{0, 0, 0, 0};
        return Vector4{(src.x * src.w + dst.x * dst.w * (1 - src.w)) / a, (src.y * src.w + dst.y * dst.w * (1 - src.w)) / a,
                       (src.z * src.w + dst.z * dst.w * (1 - src.w)) / a, a};
    };
    float cl = std::cos(tilt), sl = std::sin(tilt);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float d = std::sqrt(dx * dx + dy * dy);
            // ring coordinates
            float u = dx * cl + dy * sl, v = -dx * sl + dy * cl;
            float e = std::sqrt((u / ringA) * (u / ringA) + (v / ringB) * (v / ringB));
            float band = std::fabs(e - 1) / 0.055f;
            Vector4 ring{0, 0, 0, 0};
            if (band < 1.4f) {
                float a = std::clamp(1.4f - band, 0.0f, 1.0f);
                float stripe = 0.75f + 0.25f * std::sin(e * 260);
                ring = {1.0f * stripe, 0.78f * stripe, 0.32f * stripe, a * 0.95f};
            }
            Vector4 col{0, 0, 0, 0};
            // halo
            if (d > R) {
                float g = std::exp(-(d - R) / 14.0f);
                col = {1.0f, 0.5f, 0.3f, g * 0.75f};
            }
            if (v < 0) col = over(col, ring);  // far half of the ring, behind the planet
            if (d <= R + 1) {
                float nx = dx / R, ny = dy / R, nz = std::sqrt(std::max(0.0f, 1 - nx * nx - ny * ny));
                float diff = std::max(0.0f, -0.52f * nx - 0.5f * ny + 0.69f * nz);
                float lat = ny;  // + is south (down)
                float n = lfbm(nx * 3.2f + 5, ny * 3.2f / std::max(nz, 0.3f) + 2);
                Vector3 c;
                float coast = n + lat * 0.55f;
                if (coast > 0.6f) {  // the sea
                    float waves = 0.5f + 0.5f * std::sin((ny + 0.04f * std::sin(nx * 14)) * 70);
                    c = {0.08f + 0.12f * waves, 0.36f + 0.16f * waves, 0.66f + 0.14f * waves};
                    float shore = std::clamp((coast - 0.6f) / 0.03f, 0.0f, 1.0f);
                    c = Vector3Lerp({0.95f, 0.85f, 0.6f}, c, shore);  // a pale beach line
                    // glint of the sun on the water
                    float hx = nx + 0.3f, hy = ny + 0.28f;
                    c = Vector3Add(c, Vector3Scale({1, 0.95f, 0.85f}, std::exp(-(hx * hx + hy * hy) * 18) * 0.7f));
                } else {
                    float k = 0.55f + 0.6f * n;
                    c = {0.86f * k, 0.36f * k, 0.2f * k};
                    if (lat < -0.86f + 0.1f * n) c = {0.95f, 0.93f, 0.92f};  // polar cap
                    float crater = lnoise(nx * 9 + 30, ny * 9 + 30);
                    if (crater > 0.8f) c = Vector3Scale(c, 0.8f);
                }
                c = Vector3Scale(c, 0.18f + 0.95f * diff);
                float rim = std::pow(1 - nz, 3.0f);
                c = Vector3Add(c, Vector3Scale({1.0f, 0.55f, 0.35f}, rim * 0.6f));
                float a = std::clamp(R + 1 - d, 0.0f, 1.0f);
                col = over(col, {c.x, c.y, c.z, a});
            }
            if (v >= 0) col = over(col, ring);  // near half, in front
            px[y * W + x] = {(unsigned char)(std::clamp(col.x, 0.0f, 1.0f) * 255), (unsigned char)(std::clamp(col.y, 0.0f, 1.0f) * 255),
                             (unsigned char)(std::clamp(col.z, 0.0f, 1.0f) * 255), (unsigned char)(std::clamp(col.w, 0.0f, 1.0f) * 255)};
        }
    tex = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&tex);
    SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
    return tex;
}

// The emblem with the name beside it. x, y: top-left, or the centre top when centred.
// Returns the width used.
float drawLogo(float x, float y, float s, float t, bool centred, bool tagline = true) {
    const float eh = 215 * s, ew = eh * 720 / 440.0f;
    const float ts = 112 * s;
    float tw = gfx.textWidth("MARTIAN ", ts, true), tw2 = gfx.textWidth("SEAS", ts, true);
    float total = ew * 0.9f + tw + tw2;
    if (centred) x -= total / 2;
    float k = K();
    Texture2D em = emblemTexture();
    float bob = std::sin(t * 0.8f) * 3 * s;
    DrawTexturePro(em, {0, 0, float(em.width), float(em.height)}, {x * k, (y + bob) * k, ew * k, eh * k}, {0, 0}, 0, WHITE);
    float tx = x + ew * 0.9f, ty = y + eh * 0.5f - ts * 0.62f;
    // soft shadow, then the words
    for (int i = 3; i >= 1; --i) gfx.text("MARTIAN SEAS", tx + i * 2 * s, ty + i * 3 * s, ts, {0, 0, 0, 70}, true);
    gfx.text("MARTIAN ", tx, ty, ts, kGold, true);
    Color sea{110, 195, 255, 255};
    gfx.text("SEAS", tx + tw, ty, ts, sea, true);
    // a wave running under SEAS
    float wy = ty + ts * 1.08f, x0 = tx + tw, x1 = x0 + tw2;
    Vector2 prev{};
    for (int i = 0; i <= 48; ++i) {
        float wx = x0 + (x1 - x0) * i / 48.0f;
        Vector2 q{wx * k, (wy + std::sin(wx / (14 * s) - t * 3) * 5 * s) * k};
        if (i) DrawLineEx(prev, q, 4 * s * k, fade(sea, 0.85f));
        prev = q;
    }
    if (tagline) gfx.text(tr("a shooter on the red planet"), tx + 4 * s, wy + 18 * s, 30 * s, kDim);
    return total;
}

struct Backdrop {
    Space space{7};
    SpaceView view;
    float time = 0;
    bool start = false;  // the start screen draws its own big logo
    void draw() {
        float dt = std::min(0.05f, GetFrameTime());
        time += dt;
        space.autopilot(dt);
        view.render(space, SCAM_COCKPIT, time, false, 0, dt);
        if (settings.autoQuality) gfx.adaptQuality(dt);
        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        int sw = GetScreenWidth(), sh = GetScreenHeight();
        if (start) {
            DrawRectangleGradientV(0, 0, sw, sh / 3, {5, 3, 8, 170}, {5, 3, 8, 60});
            DrawRectangleGradientV(0, sh / 3, sw, sh - sh / 3, {5, 3, 8, 60}, {5, 3, 8, 225});
            return;
        }
        // vignette on the left for the menu
        DrawRectangleGradientH(0, 0, int(sw * 0.55f), sh, {5, 3, 8, 215}, {5, 3, 8, 0});
        drawLogo(70, 60, 0.62f, time, false);
    }
};
Backdrop* gBack = nullptr;

// Set while a multiplayer match is open: keeps the match (network and world)
// running behind menus, called once per menu frame.
std::function<void(float)> gMenuTick;

#if defined(__EMSCRIPTEN__)
constexpr bool kWebDemo = true;  // the browser demo on the GitHub Pages site
#else
constexpr bool kWebDemo = false;
#endif

#if defined(__EMSCRIPTEN__)
// In a browser the game hands control back once a frame, so the page can show it.
EM_ASYNC_JS(void, webNextFrame, (), { await new Promise(function(r) { requestAnimationFrame(r); }); });
#endif

bool closing() {
#if defined(__EMSCRIPTEN__)
    webNextFrame();
#else
    if (WindowShouldClose()) gQuit = true;
#endif
    touch::poll();
    static bool inTick = false;
    if (gMenuTick && !inTick) {
        inTick = true;
        gMenuTick(std::min(0.05f, GetFrameTime()));
        inTick = false;
    }
    return gQuit;
}

// Runs a match's menu tick only while commonKeys (and the menus it opens) runs.
struct MenuTickScope {
    explicit MenuTickScope(std::function<void(float)> f) { gMenuTick = std::move(f); }
    ~MenuTickScope() { gMenuTick = nullptr; }
};

// Show one frame first, so the key that opened a screen does not also act on it.
void freshFrame() {
    gBack->draw();
    EndDrawing();
    while (GetCharPressed() > 0) {}
}

struct Menu {
    // Returns the chosen index, or -1 to go back.
    // notes: an optional line per item, shown beside the one picked
    static int choose(const std::string& title, const std::vector<std::string>& items, int sel = 0,
                      const std::vector<std::string>& notes = {}) {
        EnableCursor();
        freshFrame();
        while (!closing()) {
            int n = int(items.size());
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = (sel + n - 1) % n;
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = (sel + 1) % n;
            if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_KP_ENTER)) return sel;
            for (int i = 0; i < n && i < 9; ++i) if (IsKeyPressed(KEY_ONE + i)) return i;
            if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) return -1;
            gBack->draw();
            float x = 90, y = 300;
            gfx.text(title, x, y, 40, kText, true);
            y += 70;
            // Rows 62 apart, closer when there are many, so the last stays above the footer.
            float step = std::min(62.0f, (1080 - 110 - y) / float(n));
            for (int i = 0; i < n; ++i) {
                float ry = y + i * step;
                bool hover = mouseIn(x - 10, ry - 6, 620, step - 6);
                if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) sel = i;
                if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { EndDrawing(); return i; }
                bool on = i == sel;
                if (on) {
                    rect(x - 10, ry - 6, 620, step - 6, {255, 210, 90, 40});
                    rect(x - 10, ry - 6, 6, step - 6, kGold);
                }
                gfx.text(items[size_t(i)], x + 16, ry, fitSize(items[size_t(i)], std::min(34.0f, step - 22), 590, on), on ? kGold : kText, on);
                if (on && size_t(i) < notes.size()) gfx.text(notes[size_t(i)], x + 650, ry + 8, 26, kDim);
            }
            gfx.text(tr("Up/Down or mouse to choose    Enter select    Esc back"), 90, 1080 - 70, 22, kDim);
            EndDrawing();
        }
        return -1;
    }

    // Text entry. Returns false if cancelled.
    static bool ask(const std::string& label, std::string& value, bool secret = false, size_t maxLen = 40) {
        EnableCursor();
        freshFrame();
        while (!closing()) {
            for (int ch = GetCharPressed(); ch > 0; ch = GetCharPressed())
                if (ch >= 32 && ch < 127 && value.size() < maxLen) value += char(ch);
            if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !value.empty()) value.pop_back();
            int k = touch::keyboard(value, int(maxLen), secret);  // touch screens: the on-screen keyboard
            if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || k > 0) return true;
            if (IsKeyPressed(KEY_ESCAPE) || k < 0) return false;
            gBack->draw();
            gfx.text(label, 90, 330, 36, kText, true);
            rect(90, 400, 760, 70, {0, 0, 0, 160});
            frame(90, 400, 760, 70, kGold);
            std::string shown = secret ? std::string(value.size(), '*') : value;
            while (shown.size() > 34 && gfx.textWidth(shown, 38) > 720) shown.erase(0, 1);  // long paths: show the end
            if (std::fmod(GetTime(), 1.0) < 0.5) shown += "_";
            gfx.text(shown, 110, 414, 38, kGold);
            if (touch::active()) touch::drawKeyboard();
            else gfx.text(tr("Type, then Enter    Esc cancel"), 90, 1080 - 70, 22, kDim);
            EndDrawing();
        }
        return false;
    }

    static void tell(const std::string& text) { show({text}); }
    // One frame saying what the game is waiting for (before a call to the online server).
    static void busy(const std::string& text) {
        freshFrame();
        gBack->draw();
        gfx.text(text, 90, 330, 36, kText, true);
        EndDrawing();
    }

    // Several lines; the first is the heading. Waits for a key or click.
    static void show(const std::vector<std::string>& lines) {
        EnableCursor();
        freshFrame();
        while (!closing()) {
            if (GetKeyPressed() != 0 || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;
            gBack->draw();
            float y = 320;
            float h = 60 + 46.0f * lines.size();
            float w = 900;  // wider for long lines (a file path), up to the screen's edge
            for (size_t i = 0; i < lines.size(); ++i) w = std::max(w, gfx.textWidth(lines[i], i == 0 ? 36 : 30, i == 0) + 60);
            w = std::min(w, RW() - 140);
            rect(70, y - 30, w, h, {0, 0, 0, 150});
            for (size_t i = 0; i < lines.size(); ++i) {
                float size = i == 0 ? 36 : 30;
                while (size > 16 && gfx.textWidth(lines[i], size, i == 0) > w - 60) size -= 1;
                gfx.text(lines[i], 100, y + i * 46, size, i == 0 ? kGold : kText, i == 0);
            }
            gfx.text(tr("Press any key"), 90, 1080 - 70, 22, kDim);
            EndDrawing();
        }
    }
};

// ---------------------------------------------------------------------------
// Who is playing. Guests play without saving anything.
// ---------------------------------------------------------------------------
struct Profile {
    Profile(AccountStore& s, Online& o) : store(s), online(o) {}
    AccountStore& store;
    Online& online;
    std::string name = "Guest";
    bool guest = true;
    bool onlineAcct = false;   // logged in to an account on the online server
    std::string ownerAccount;  // from main.cpp; empty = nobody

    void becomeGuest() {
        if (onlineAcct) online.logout();
        name = "Guest";
        guest = true;
        onlineAcct = false;
        pending = Stats();
    }

    // Only the owner's account, logged in on this computer or online, gets the Owner Gun.
    bool isOwner() const {
        if (guest || ownerAccount.empty()) return false;
        if (onlineAcct) {  // the server's username, which is always lower case
            std::string owner = ownerAccount;
            for (auto& ch : owner) ch = char(std::tolower((unsigned char)ch));
            return online.username() == owner;
        }
        if (name.size() != ownerAccount.size()) return false;
        for (size_t i = 0; i < name.size(); ++i)
            if (std::tolower((unsigned char)name[i]) != std::tolower((unsigned char)ownerAccount[i])) return false;
        return true;
    }
    Stats pending;  // earned since the last save

    void save() {
        if (guest) { pending = Stats(); return; }
        if (onlineAcct) {  // sent in the background
            online.queueStats(pending);
            pending = Stats();
            return;
        }
        bool any = pending.kills || pending.deaths || pending.matches || pending.wins || pending.playSeconds > 0 ||
                   !pending.landmarks.empty() || !pending.planets.empty();
        std::string err;
        if (any && store.addStats(name, pending, err)) pending = Stats();
    }
};

// Turns what happens to one player in a match into account stats.
struct MatchTracker {
    int lastKills = 0, lastDeaths = 0;
    bool wasOver = false;
    void update(const World& w, int myId, Profile& prof) {
        if (myId < 0 || size_t(myId) >= w.players.size()) return;
        const Player& me = w.players[size_t(myId)];
        if (me.kills < lastKills || me.deaths < lastDeaths) lastKills = lastDeaths = 0;  // new match
        prof.pending.kills += me.kills - lastKills;
        prof.pending.deaths += me.deaths - lastDeaths;
        lastKills = me.kills;
        lastDeaths = me.deaths;
        bool over = w.over();
        if (over && !wasOver) {
            prof.pending.matches++;
            if (w.winnerId == myId || (w.mode == Mode::TDM && w.winnerTeam == me.team)) prof.pending.wins++;
            prof.save();
        }
        wasOver = over;
    }
};

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------
std::vector<int> carried(const Player& me) {
    std::vector<int> out;
    for (int g = 0; g < GUN_COUNT; ++g)
        if (me.has(g) && (g != GUN_OWNER || me.owner)) out.push_back(g);
    return out;
}

// 1-9 and 0 pick a carried gun; the mouse wheel, E and R go up and down the list.
int gunInput(const Player* me) {
    if (!me) return -1;
    std::vector<int> mine = carried(*me);
    if (mine.empty()) return -1;
    for (int i = 0; i < 10; ++i) {
        int key = i == 9 ? KEY_ZERO : KEY_ONE + i;
        if (IsKeyPressed(key)) return i < int(mine.size()) ? mine[size_t(i)] : -1;
    }
    int step = 0;
    float wheel = GetMouseWheelMove();
    if (wheel > 0 || IsKeyPressed(KEY_E) || touch::pressed(touch::GUN)) step = 1;
    if (wheel < 0 || IsKeyPressed(KEY_R)) step = -1;
    if (!step) return -1;
    int at = int(std::find(mine.begin(), mine.end(), me->gun) - mine.begin());
    int n = int(mine.size());
    return mine[size_t(((at + step) % n + n) % n)];
}

struct Look {
    float yaw = 0, pitch = 0;
    bool set = false;
};

Input readInput(Look& look, bool captured) {
    Input in;
    if (captured) {
        Vector2 d = GetMouseDelta();
        look.yaw = wrapAngle(look.yaw + d.x * settings.sensitivity);
        look.pitch = std::clamp(look.pitch - d.y * settings.sensitivity * (settings.invertY ? -1 : 1), -1.45f, 1.45f);
    }
    // touch screens: drag to look
    Vector2 td = touch::look();
    float ts = 0.0055f * settings.sensitivity / 0.0025f;
    look.yaw = wrapAngle(look.yaw + td.x * ts);
    look.pitch = std::clamp(look.pitch - td.y * ts * (settings.invertY ? -1 : 1), -1.45f, 1.45f);
    // arrow keys also look around
    float dt = GetFrameTime();
    look.yaw = wrapAngle(look.yaw + float(IsKeyDown(KEY_RIGHT) - IsKeyDown(KEY_LEFT)) * 2.4f * dt);
    look.pitch = std::clamp(look.pitch + float(IsKeyDown(KEY_UP) - IsKeyDown(KEY_DOWN)) * 1.6f * dt, -1.45f, 1.45f);
    Vector2 st = touch::stick();
    in.move = std::clamp(float(IsKeyDown(KEY_W) - IsKeyDown(KEY_S)) - st.y, -1.0f, 1.0f);
    in.strafe = std::clamp(float(IsKeyDown(KEY_D) - IsKeyDown(KEY_A)) + st.x, -1.0f, 1.0f);
    in.useAngle = true;
    in.angle = look.yaw;
    in.pitch = look.pitch;
    in.fire = (captured && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) || touch::held(touch::FIRE);
    in.up = IsKeyDown(KEY_SPACE) || touch::held(touch::JUMP);
    in.down = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_C) || touch::held(touch::DOWN);
    in.glide = IsKeyPressed(KEY_G) || touch::pressed(touch::WING);
    in.use = IsKeyPressed(KEY_F) || touch::pressed(touch::USE);
    in.helper = IsKeyPressed(KEY_B) || touch::pressed(touch::ROVER);
    return in;
}

const Player* findPlayer(const World& w, int id) {
    return (id >= 0 && size_t(id) < w.players.size()) ? &w.players[size_t(id)] : nullptr;
}

// Who to look through: yourself, or someone still alive if you are out.
int viewTarget(const World& w, int myId) {
    const Player* me = findPlayer(w, myId);
    if (!me || w.mode != Mode::LMS || me->alive || me->lives > 0) return myId;
    for (auto& p : w.players) if (p.alive) return p.id;
    return myId;
}

Color teamCol(const World& w, const Player& p) {
    if (w.mode == Mode::TDM) return p.team == 0 ? Color{235, 100, 60, 255} : Color{80, 150, 245, 255};
    return p.human ? kGold : kText;
}

// ---------------------------------------------------------------------------
// HUD
// ---------------------------------------------------------------------------
struct Hud {
    float camToast = 0;
    std::string toast;
    bool scores = false;

    void minimap(const World& w, const SurfaceView& sv, int myId, float yaw) {
        const Player* me = findPlayer(w, myId);
        if (!me) return;
        float size = 280, x = 30, y = 30;
        float span = w.mode == Mode::Explore ? 40.0f : 40.0f;  // cells shown across
        rect(x - 4, y - 4, size + 8, size + 8, {0, 0, 0, 150});
        // the part of the map around you
        float cx = me->x, cy = me->y;
        Rectangle src{(cx - span / 2) * 4, (cy - span / 2) * 4, span * 4, span * 4};
        BeginScissorMode(int(x * K()), int(y * K()), int(size * K()), int(size * K()));
        DrawTexturePro(sv.minimap, src, {x * K(), y * K(), size * K(), size * K()}, {0, 0}, 0, WHITE);
        auto dot = [&](float px, float py, float r, Color c) {
            float sx = x + (px - cx + span / 2) / span * size, sy = y + (py - cy + span / 2) / span * size;
            DrawCircleV({sx * K(), sy * K()}, r * K(), c);
        };
        for (auto& v : w.vehicles)
            if (v.alive) dot(v.x, v.y, 6, {kVehicles[v.kind].r, kVehicles[v.kind].g, kVehicles[v.kind].b, 255});
        for (auto& l : w.landmarks) dot(l.x, l.y, 6, l.found ? kGold : Color{160, 160, 160, 255});
        for (auto& pk : w.pickups)
            if (pk.timer <= 0) dot(pk.x, pk.y, 3.5f, pk.gun < 0 ? Color{240, 60, 60, 255} : Color{kGuns[pk.gun].r, kGuns[pk.gun].g, kGuns[pk.gun].b, 255});
        for (auto& p : w.players) {
            if (!p.alive || p.id == myId) continue;
            bool friendOrSeen = !w.enemies(*me, p) || p.flash > 0 || w.los3(me->x, me->y, me->z + kEye, p.x, p.y, p.z + 0.6f);
            if (friendOrSeen) dot(p.x, p.y, 5, w.enemies(*me, p) ? kBad : kSky);
        }
        // you: an arrow
        float sx = (x + size / 2) * K(), sy = (y + size / 2) * K(), r = 11 * K();
        Vector2 a{sx + std::cos(yaw) * r, sy + std::sin(yaw) * r};
        Vector2 b{sx + std::cos(yaw + 2.5f) * r * 0.8f, sy + std::sin(yaw + 2.5f) * r * 0.8f};
        Vector2 c{sx + std::cos(yaw - 2.5f) * r * 0.8f, sy + std::sin(yaw - 2.5f) * r * 0.8f};
        DrawTriangle(a, c, b, WHITE);
        DrawTriangle(a, b, c, WHITE);
        EndScissorMode();
        frame(x - 4, y - 4, size + 8, size + 8, {255, 210, 90, 120});
    }

    void nameTags(const World& w, const Camera3D& cam, int viewId) {
        const Player* me = findPlayer(w, viewId);
        for (auto& p : w.players) {
            if (!p.alive || p.id == viewId) continue;
            if (p.vehicle >= 0 && size_t(p.vehicle) < w.vehicles.size() && kVehicles[w.vehicles[size_t(p.vehicle)].kind].armored) continue;
            Vector3 head = to3(p.x, p.y, p.z + 1.25f);
            Vector3 to = Vector3Subtract(head, cam.position);
            float d = Vector3Length(to);
            Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
            if (d > 28 || Vector3DotProduct(to, fwd) <= 0) continue;
            if (w.castShot(cam.position.x, cam.position.z, cam.position.y, std::atan2(to.z, to.x), std::atan2(to.y, std::hypot(to.x, to.z)), d) < d - 0.3f)
                continue;
            Vector2 s = GetWorldToScreenEx(head, cam, GetScreenWidth(), GetScreenHeight());
            float size = std::clamp(30 - d * 0.6f, 16.0f, 30.0f);
            Color c = me && w.enemies(*me, p) ? kBad : teamCol(w, p);
            float tw = gfx.textWidth(p.name, size, true);
            gfx.text(p.name, s.x / K() - tw / 2, s.y / K() - size, size, c, true);
            if (w.mode != Mode::Explore) {
                rect(s.x / K() - 30, s.y / K() + 4, 60, 6, {0, 0, 0, 160});
                rect(s.x / K() - 30, s.y / K() + 4, 60 * std::clamp(p.hp / 100.0f, 0.0f, 1.0f), 6, c);
            }
        }
    }

    void crosshair(const Player& me, int camMode) {
        float cx = RW() / 2, cy = 540;
        Color c = me.hitMark > 0 ? kBad : Color{255, 255, 255, 220};
        float g = 7, l = 12;
        if (camMode == CAM_TOP || camMode == CAM_ORBIT) return;
        rect(cx - g - l, cy - 1.5f, l, 3, c);
        rect(cx + g, cy - 1.5f, l, 3, c);
        rect(cx - 1.5f, cy - g - l, 3, l, c);
        rect(cx - 1.5f, cy + g, 3, l, c);
        if (me.hitMark > 0) {
            for (int s = 0; s < 4; ++s) {
                float a = PI / 4 + s * PI / 2;
                DrawLineEx({(cx + std::cos(a) * 12) * K(), (cy + std::sin(a) * 12) * K()},
                           {(cx + std::cos(a) * 22) * K(), (cy + std::sin(a) * 22) * K()}, 3 * K(), WHITE);
            }
        }
    }

    // Health, jetpack fuel, vehicle.
    void status(const World& w, const Player& me) {
        float x = 40, y = 1080 - 150;
        Color hc = me.hp > 60 ? kGood : me.hp > 30 ? Color{240, 200, 60, 255} : kBad;
        bar(x, y, 380, 40, me.hp / 100.0f, hc, "HP " + std::to_string(std::max(0, me.hp)));
        {  // rover bots: how many are out, and when the next one is ready
            int out = w.helpersOf(me.id);
            std::string rb = trf("Rover bots {0}/{1}", {std::to_string(out), std::to_string(World::kMaxHelpers)});
            gfx.text(rb, x + 400, y + 2, 20, kSky, true);
            if (out >= World::kMaxHelpers) {
            } else if (me.helperCool > 0) {
                gfx.text(trf("Rover bot in {0} s", {std::to_string(int(std::ceil(me.helperCool)))}), x + 400, y + 26, 20, kDim);
            } else {
                gfx.text(tr("B  deploy a rover bot"), x + 400, y + 26, 20, kGold, true);
            }
        }
        bar(x, y + 50, 380, 30, me.fuel, me.thrusting ? Color{255, 150, 60, 255} : Color{230, 160, 90, 200},
            me.gliding ? std::string(tr("WINGSUIT")) + "  " + std::to_string(int(me.glideSpeed * 3.6f)) + " km/h" : std::string(tr("JETPACK")));
        if (me.vehicle >= 0 && size_t(me.vehicle) < w.vehicles.size()) {
            const Vehicle& v = w.vehicles[size_t(me.vehicle)];
            const VehicleInfo& vi = kVehicles[v.kind];
            std::string label = std::string(vi.name) + "  " + std::to_string(int(std::fabs(v.speed) * 10)) + " km/h";
            if (vi.flies) label += "  " + trf("alt {0} m", {std::to_string(int(v.z * 2))});
            bar(x, y - 50, 380, 40, v.hp / vi.hp, Color{kSky.r, kSky.g, kSky.b, 220}, label);
        }
        if (w.mode == Mode::LMS) {
            std::string lives = std::string(tr("Lives")) + "  ";
            for (int i = 0; i < std::max(0, me.lives); ++i) lives += "\xE2\x99\xA5";  // U+2665, a heart per life
            gfx.text(lives, x, y - 95, 28, kBad, true);
        }
    }

    void guns(const Player& me) {
        std::vector<int> mine = carried(me);
        float y = 1080 - 50 - 40.0f * mine.size(), x = RW() - 430;
        for (size_t slot = 0; slot < mine.size(); ++slot) {
            int g = mine[slot];
            bool on = g == me.gun;
            Color gc{kGuns[g].r, kGuns[g].g, kGuns[g].b, 255};
            float yy = y + slot * 40;
            rect(x, yy, 400, 36, on ? Color{0, 0, 0, 170} : Color{0, 0, 0, 90});
            rect(x, yy, 6, 36, gc);
            std::string ammo = me.ammo[g] < 0 ? "\xE2\x88\x9E" : std::to_string(me.ammo[g]);  // U+221E infinity
            gfx.text(std::to_string((slot + 1) % 10), x + 16, yy + 6, 22, kDim, true);
            gfx.text(kGuns[g].name, x + 46, yy + 5, 24, on ? gc : fade(kText, 0.75f), on);
            gfx.text(ammo, x + 400 - 14 - gfx.textWidth(ammo, 24, true), yy + 5, 24, on ? kText : kDim, true);
        }
    }

    void top(const World& w, const Player& me, const std::string& netInfo) {
        std::string s;
        if (w.mode == Mode::FFA) {
            const Player* lead = &w.players[0];
            for (auto& p : w.players) if (p.kills > lead->kills) lead = &p;
            s = trf("Leader {0}  {1}/{2}", {lead->name, std::to_string(lead->kills), std::to_string(World::kTarget[0])});
        } else if (w.mode == Mode::TDM) {
            s = trf("Ares {0} - {1} Olympus   (to {2}, you are {3})", {std::to_string(w.teamScore[0]), std::to_string(w.teamScore[1]),
                                                                       std::to_string(World::kTarget[1]), me.team == 0 ? "Ares" : "Olympus"});
        } else {
            int standing = 0;
            for (auto& p : w.players) standing += (p.alive || p.lives > 0);
            s = trf("Standing {0}", {std::to_string(standing)});
        }
        std::string head = std::string(modeName(w.mode)) + (w.globe.mars() ? "" : " - " + w.globe.name) + "    " + s + "    " + mmss(w.timeLeft) + "    K " +
                           std::to_string(me.kills) + "  D " + std::to_string(me.deaths);
        float tw = gfx.textWidth(head, 28, true);
        rect(RW() / 2 - tw / 2 - 20, 20, tw + 40, 46, {0, 0, 0, 140});
        gfx.textCentered(head, RW() / 2, 28, 28, kText, true);
        if (!netInfo.empty()) gfx.textCentered(netInfo, RW() / 2, 74, 20, kSky);
    }

    void feed(const World& w) {
        float y = 30;
        for (auto it = w.feed.rbegin(); it != w.feed.rend(); ++it) {
            float a = std::min(1.0f, it->ttl);
            float tw = gfx.textWidth(it->text, 24);
            rect(RW() - tw - 50, y - 4, tw + 24, 36, fade({0, 0, 0, 130}, a));
            gfx.text(it->text, RW() - tw - 38, y, 24, fade(kGold, a));
            y += 42;
        }
    }

    void prompts(const World& w, const Player& me, bool nearLander) {
        std::string p;
        if (me.vehicle >= 0) {
            const Vehicle& v = w.vehicles[size_t(me.vehicle)];
            p = tr(me.seat == 0 ? (kVehicles[v.kind].flies ? "W/S throttle  A/D turn  Space up  Ctrl down  F get out"
                                                           : "W/S drive  A/D steer  Ctrl handbrake  F get out")
                                : "Riding along - shoot away!  F get out");
        } else {
            for (auto& v : w.vehicles) {
                if (!v.alive) continue;
                if (std::hypot(v.x - me.x, v.y - me.y) < kVehicles[v.kind].radius + 1.3f && std::fabs(v.z - me.z) < 1.6f) {
                    p = trf(v.driver() < 0 ? "F  drive the {0}" : "F  ride in the {0}", {kVehicles[v.kind].name});
                    break;
                }
            }
            if (p.empty() && me.z - w.groundAt(me.x, me.y) > 1.5f && !me.gliding) p = tr("G  open the wingsuit");
            if (me.gliding) p = tr("Look down: dive for speed   Look up: climb   Turn to steer   Space: rocket boost   G: close");
        }
        if (nearLander) p = tr("U  launch the lander into space!");
        if (!p.empty()) {
            float tw = gfx.textWidth(p, 26, true);
            rect(RW() / 2 - tw / 2 - 16, 700, tw + 32, 44, {0, 0, 0, 140});
            gfx.textCentered(p, RW() / 2, 708, 26, kGold, true);
        }
    }

    void overlay(const World& w, int myId) {
        const Player* me = findPlayer(w, myId);
        if (me && !me->alive && !w.over() && w.mode != Mode::Explore) {
            rect(0, 0, RW(), 1080, {120, 0, 0, 60});
            const Player* k = findPlayer(w, me->killedBy);
            if (w.mode == Mode::LMS && me->lives <= 0) gfx.textCentered(tr("ELIMINATED - spectating"), RW() / 2, 360, 48, kBad, true);
            else {
                gfx.textCentered(k ? trf("You were taken out by {0}", {k->name}) : std::string(tr("You died")), RW() / 2, 360, 48, kBad, true);
                gfx.textCentered(trf("Back in {0}", {std::to_string(int(std::ceil(std::max(0.0f, me->respawn))))}), RW() / 2, 420, 32, kText);
            }
        }
        if (w.over()) {
            gfx.textCentered(w.winner, RW() / 2, 150, 54, kGold, true);
            gfx.textCentered(trf("Next match in {0}", {std::to_string(int(std::ceil(w.overTimer)))}), RW() / 2, 215, 28, kDim);
        }
        if ((scores || w.over()) && w.mode != Mode::Explore) {
            std::vector<const Player*> order;
            for (auto& p : w.players) order.push_back(&p);
            std::sort(order.begin(), order.end(), [&](const Player* a, const Player* b) {
                if (w.mode == Mode::TDM && a->team != b->team) return a->team < b->team;
                if (w.mode == Mode::LMS && a->lives != b->lives) return a->lives > b->lives;
                return a->kills > b->kills;
            });
            float x = RW() / 2 - 400, y = 280;
            rect(x, y, 800, 70 + 44.0f * order.size(), {0, 0, 0, 180});
            gfx.text(tr("NAME"), x + 30, y + 18, 24, kDim, true);
            gfx.text(w.mode == Mode::TDM ? tr("TEAM") : "", x + 330, y + 18, 24, kDim, true);
            gfx.text("K", x + 520, y + 18, 24, kDim, true);
            gfx.text("D", x + 600, y + 18, 24, kDim, true);
            if (w.mode == Mode::LMS) gfx.text(tr("LIVES"), x + 680, y + 18, 24, kDim, true);
            y += 60;
            for (auto* p : order) {
                Color c = p->id == myId ? kGold : teamCol(w, *p);
                gfx.text(p->name + (p->human ? std::string() : std::string("  ") + tr("(bot)")), x + 30, y, 28, c, p->id == myId);
                if (w.mode == Mode::TDM) gfx.text(p->team == 0 ? "Ares" : "Olympus", x + 330, y, 28, c);
                gfx.text(std::to_string(p->kills), x + 520, y, 28, c);
                gfx.text(std::to_string(p->deaths), x + 600, y, 28, c);
                if (w.mode == Mode::LMS) gfx.text(std::to_string(std::max(0, p->lives)), x + 680, y, 28, c);
                y += 44;
            }
        }
    }

    void explore(const World& w, const Player& me, float yaw) {
        const Landmark* goal = nullptr;
        float bd = 1e9f;
        for (auto& l : w.landmarks)
            if (!l.found) {
                float d = std::hypot(l.x - me.x, l.y - me.y);
                if (d < bd) { bd = d; goal = &l; }
            }
        float tod = std::fmod(w.clock / 240.0f + 0.25f, 1.0f) * 24;
        char clock[16];
        std::snprintf(clock, sizeof clock, "%02d:%02d", int(tod), int(std::fmod(tod, 1.0f) * 60));
        std::string day = std::to_string(int(w.clock / 240) + 1);
        std::string buf = (w.globe.mars() ? std::string(tr("Explore Mars")) : trf("Explore {0}", {w.globe.name})) + "    " +
                          trf("Discovered {0}/{1}", {std::to_string(w.foundCount()), std::to_string(w.landmarks.size())}) + "    " +
                          (w.globe.mars() ? trf("Sol {0}", {day}) : trf("Day {0}", {day})) + "  " + clock;
        float tw = gfx.textWidth(buf, 28, true);
        rect(RW() / 2 - tw / 2 - 20, 20, tw + 40, 46, {0, 0, 0, 140});
        gfx.textCentered(buf, RW() / 2, 28, 28, kText, true);
        if (goal) {
            // the signal arrow points to the nearest landmark
            float rel = wrapAngle(std::atan2(goal->y - me.y, goal->x - me.x) - yaw);
            float cx = RW() / 2, cy = 125;
            Vector2 c{cx * K(), cy * K()};
            float r = 26 * K(), a = rel - PI / 2;
            Vector2 p1{c.x + std::cos(a) * r, c.y + std::sin(a) * r};
            Vector2 p2{c.x + std::cos(a + 2.5f) * r * 0.7f, c.y + std::sin(a + 2.5f) * r * 0.7f};
            Vector2 p3{c.x + std::cos(a - 2.5f) * r * 0.7f, c.y + std::sin(a - 2.5f) * r * 0.7f};
            DrawCircleV(c, r * 1.25f, {0, 0, 0, 140});
            DrawTriangle(p1, p3, p2, kGold);
            DrawTriangle(p1, p2, p3, kGold);
            gfx.textCentered(trf("Signal  {0} m", {std::to_string(int(bd * 2))}), cx, 165, 24, kGold, true);
        } else {
            gfx.textCentered(tr("Everything on this map found!"), RW() / 2, 90, 26, kGold, true);
        }
        for (auto& l : w.landmarks)
            if (std::hypot(l.x - me.x, l.y - me.y) < 4.5f) gfx.textCentered(l.name, RW() / 2, 300, 44, kGold, true);
    }

    void help(bool explore, bool multiplayer = false) {
        std::string h = explore ? tr("WASD move  Mouse look  Space jump/jetpack  G wingsuit  F vehicles  V camera  Esc menu")
                                : tr("WASD move  Mouse aim  Click fire  Space jump/jetpack  G wingsuit  F vehicles  1-9/wheel guns  V camera  Tab scores  Esc menu");
        if (multiplayer) h += std::string("  ") + tr("Ctrl+T chat  Q talk");
        if (touch::active()) return;  // the buttons say it
        gfx.textCentered(h, RW() / 2, 1080 - 34, fitSize(h, 20, RW() - 40), fade(kDim, 0.9f));
    }

    void camToastDraw(float dt) {
        if (camToast <= 0) return;
        camToast -= dt;
        float tw = gfx.textWidth(toast, 30, true);
        rect(RW() / 2 - tw / 2 - 20, 600, tw + 40, 50, fade({0, 0, 0, 160}, camToast));
        gfx.textCentered(toast, RW() / 2, 609, 30, fade(kText, camToast), true);
    }
    void say(const std::string& s) { toast = s; camToast = 2; }
};

void fpsCorner() {
    if (!settings.showFps) return;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%d fps  %.1fx", GetFPS(), gfx.ssaa);
    gfx.text(buf, RW() - 170, 1080 - 34, 20, kDim);
}

// "Label: value" for menus.
std::string opt(const char* label, const std::string& value) { return std::string(tr(label)) + ": " + value; }
std::string onOff(bool on) { return tr(on ? "on" : "off"); }
std::string qualityName() { return tr(gfx.ssaa >= 2 ? "Ultra (4K supersampled)" : gfx.ssaa >= 1.5f ? "High" : "Standard"); }

// Every language, each written in itself, so anyone can find their own.
void languageMenu() {
    std::vector<std::string> items;
    for (int i = 0; i < LANG_COUNT; ++i) items.push_back(langName(i));
    int c = Menu::choose(std::string(tr("Language")) + (gLang == LANG_EN ? "" : " / Language"), items, gLang);
    if (c >= 0 && c < LANG_COUNT && c != gLang) {
        gLang = c;
        saveLanguage();
    }
}

void chatAndVoiceMenu();
bool gChatAsked = false;  // "Chat" was chosen in the Esc menu: open the chat box

// The in-game menu (Esc). Returns true to leave the match. players: the
// multiplayer players list (chat, voice and moderation), if this is one.
bool pauseMenu(bool space, const std::function<void()>& players = nullptr) {
    EnableCursor();
    int sel = 0;
    enum { RESUME, SAY, CAMERA, GRAPHICS, MOUSE, INVERT, FULLSCREEN, FPS, TOUCH, LANGUAGE, PLAYERS, CHAT, LEAVE };
    for (;;) {
        if (closing()) return true;
        std::vector<std::string> items;
        std::vector<int> ids;
        auto add = [&](int id, const std::string& text) { ids.push_back(id); items.push_back(text); };
        add(RESUME, tr("Resume"));
        if (players && settings.chatOn) add(SAY, tr("Chat (Ctrl+T)"));
        if (players) add(PLAYERS, tr("Players: mute, report, kick"));
        add(CAMERA, opt("Camera", space ? spaceCamName(settings.spaceCam) : camName(settings.camMode)));
        add(GRAPHICS, opt("Graphics", qualityName()));
        add(MOUSE, opt("Mouse speed", std::to_string(int(settings.sensitivity * 4000 + 0.5f))));
        add(INVERT, opt("Invert mouse", onOff(settings.invertY)));
        add(FULLSCREEN, opt("Fullscreen", onOff(IsWindowFullscreen() || IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE))));
        add(FPS, opt("Show FPS", onOff(settings.showFps)));
        add(TOUCH, opt("Touch controls", touch::modeName(touch::mode)));
        add(LANGUAGE, opt("Language", langName(gLang)));
        if (players) add(CHAT, tr("Chat and voice"));
        add(LEAVE, tr("Leave"));
        int c = Menu::choose(tr("Paused"), items, sel);
        if (c < 0) return gQuit;
        sel = c;
        switch (ids[size_t(c)]) {
            case RESUME: return gQuit;
            case SAY: gChatAsked = true; return gQuit;
            case TOUCH: touch::mode = (touch::mode + 1) % touch::MODE_COUNT; break;
            case CAMERA:
                if (space) settings.spaceCam = (settings.spaceCam + 1) % SCAM_COUNT;
                else settings.camMode = (settings.camMode + 1) % CAM_COUNT;
                break;
            case GRAPHICS:
                gfx.ssaa = gfx.ssaa >= 2 ? 1.0f : gfx.ssaa >= 1.5f ? 2.0f : 1.5f;
                settings.autoQuality = false;
                break;
            case MOUSE: settings.sensitivity = settings.sensitivity >= 0.005f ? 0.00125f : settings.sensitivity + 0.00125f; break;
            case INVERT: settings.invertY = !settings.invertY; break;
            case FULLSCREEN: ToggleBorderlessWindowed(); break;
            case FPS: settings.showFps = !settings.showFps; break;
            case LANGUAGE: languageMenu(); break;
            case PLAYERS: players(); break;
            case CHAT: chatAndVoiceMenu(); break;
            case LEAVE: return true;
        }
    }
}

// ---------------------------------------------------------------------------
// Chat, voice and moderation in multiplayer games
//
// Everything goes through the host, which is also the moderator: it runs every
// message through the auto-censor, limits how fast anyone can post, and can
// mute, kick or ban players. Each player can also mute anyone (chat and voice)
// just for themselves, and report them.
//
// Lines on the wire (one per line, like the rest of the game's protocol):
//   client -> host   SAY text | VOX packet | REPORT id reason
//   host -> clients  CHAT id text | VOX id packet | SYS code [name] | KICK | BANNED
// ---------------------------------------------------------------------------
std::string lowerName(std::string s) {
    for (auto& ch : s) ch = char(std::tolower((unsigned char)ch));
    return s;
}

// One line of text a player typed, made safe: printable, no line breaks, at most 100 letters.
std::string cleanChat(const std::string& in) {
    std::string out;
    int letters = 0;
    for (size_t i = 0; i < in.size() && letters < 100; ++i) {
        unsigned char c = (unsigned char)in[i];
        if (c < 32 || c == 127) continue;
        if ((c & 0xC0) != 0x80) ++letters;
        out += char(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out[0] == ' ') out.erase(0, 1);
    return out;
}

// A list of lower-case names (and, for bans, addresses) kept in a file next to the accounts.
struct NameList {
    std::string file;
    std::set<std::string> items;
    explicit NameList(const char* name) : file(name) { load(); }
    std::string path() const { return dataDir() + "/" + file; }
    void load() {
        items.clear();
        std::ifstream in(path());
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty() && line[0] != '#') items.insert(line);
        }
    }
    void save() const {
        makeDirs(dataDir());
        std::ofstream out(path(), std::ios::trunc);
        for (auto& i : items) out << i << "\n";
    }
    bool has(const std::string& s) const { return items.count(s) > 0; }
    void set(const std::string& s, bool on) {
        if (on) items.insert(s);
        else items.erase(s);
        save();
    }
};

const char* reportReason(int r) {
    static const char* names[] = {"Cheating", "Abusive chat", "Abusive voice", "Offensive name", "Spam"};
    return names[std::clamp(r, 0, 4)];
}

struct Social {
    bool active = false;   // in a multiplayer game
    bool hosting = false;
    bool typing = false;
    std::string draft;
    struct Line { std::string text; Color color; double at; };
    std::vector<Line> lines;
    std::deque<std::string> history;  // the last lines as plain text, kept with reports
    NameList mutes{"muted.txt"};      // muted by me, kept between games
    std::string voiceNote;            // why voice is limited, if it is

    void begin(bool host) {
        gChatAsked = false;
        active = true;
        hosting = host;
        lines.clear();
        history.clear();
        typing = false;
        voiceNote.clear();
        if (settings.voiceOn) {
            std::string err;
            if (voice::start(err)) voice::setVolume(settings.voiceVolume);
            voiceNote = err;
        }
    }
    void end() {
        voice::stop();
        active = typing = false;
    }

    void add(const std::string& text, Color color) {
        lines.push_back({text, color, GetTime()});
        if (lines.size() > 40) lines.erase(lines.begin());
        history.push_back(text);
        if (history.size() > 30) history.pop_front();
    }
    void chat(const World& w, int id, const std::string& text) {
        const Player* p = findPlayer(w, id);
        std::string name = p ? p->name : "?";
        if (mutes.has(lowerName(name))) return;
        if (settings.chatOn) add(name + ": " + text, kText);
    }
    // A host's notice, by code, in this player's language.
    void system(const std::string& code, const std::string& name) {
        std::string t = code == "muted"     ? trf("{0} was muted by the host.", {name})
                        : code == "unmuted" ? trf("{0} can talk again.", {name})
                        : code == "kicked"  ? trf("{0} was removed by the host.", {name})
                        : code == "banned"  ? trf("{0} was banned by the host.", {name})
                        : code == "youmuted" ? std::string(tr("The host has muted you."))
                        : code == "slow"    ? std::string(tr("Slow down: wait a moment before sending more."))
                                            : std::string();
        if (!t.empty()) add(t, kDim);
    }

    // Keys: Ctrl+T (or the Chat button, or Chat in the Esc menu) opens the chat box,
    // Enter sends, Esc closes; Q (or the Talk button) held talks.
    // Returns true, with the text in `send`, when a message is ready.
    bool openKeyHeld = false;  // T opened the box and is still down
    bool update(std::string& send) {
        if (!active) return false;
        if (!typing) {
            voice::setTalking(voice::running() && settings.voiceOn && (IsKeyDown(KEY_Q) || touch::held(touch::TALK)));
            bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
            if (settings.chatOn && ((ctrl && IsKeyPressed(KEY_T)) || touch::pressed(touch::CHAT) || gChatAsked)) {
                gChatAsked = false;
                typing = true;
                openKeyHeld = IsKeyDown(KEY_T);
                draft.clear();
                while (GetCharPressed() > 0) {}  // not the T that opened it
            }
            return false;
        }
        voice::setTalking(false);
        for (int ch = GetCharPressed(); ch > 0; ch = GetCharPressed()) {
            if (ch < 32 || ch == 127 || draft.size() > 300) continue;
            if (openKeyHeld && (ch == 't' || ch == 'T')) continue;  // key repeat of the T that opened the box
            unsigned cp = unsigned(ch);
            if (cp < 0x80) draft += char(cp);
            else if (cp < 0x800) { draft += char(0xC0 | (cp >> 6)); draft += char(0x80 | (cp & 0x3F)); }
            else { draft += char(0xE0 | (cp >> 12)); draft += char(0x80 | ((cp >> 6) & 0x3F)); draft += char(0x80 | (cp & 0x3F)); }
        }
        if (openKeyHeld && !IsKeyDown(KEY_T)) openKeyHeld = false;  // after this frame's characters, which may be repeats
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !draft.empty()) {
            do draft.pop_back(); while (!draft.empty() && ((unsigned char)draft.back() & 0xC0) == 0x80);
            if (!draft.empty() && ((unsigned char)draft.back() & 0xC0) == 0xC0) draft.pop_back();
        }
        int k = touch::keyboard(draft, 300);  // touch screens: the on-screen keyboard
        if (IsKeyPressed(KEY_ESCAPE) || k < 0) { typing = false; return false; }
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || k > 0) {
            typing = false;
            send = cleanChat(draft);
            return !send.empty();
        }
        return false;
    }

    void draw(const World& w) {
        if (!active) return;
        float x = 40, y = 1080 - 200;
        if (touch::active()) y = typing ? touch::keyboardTop() - 70 : 640;  // clear of the joystick and the keyboard
        if (typing) {
            rect(x - 10, y, 760, 46, {0, 0, 0, 170});
            frame(x - 10, y, 760, 46, kGold);
            std::string shown = std::string(tr("Say:")) + " " + draft + (std::fmod(GetTime(), 1.0) < 0.5 ? "_" : "");
            gfx.text(shown, x + 4, y + 9, fitSize(shown, 26, 740), kGold);
        }
        // the last few lines, fading after 15 s (all of them while typing)
        double now = GetTime();
        int shown = 0;
        float ly = y - 34;
        for (auto it = lines.rbegin(); it != lines.rend() && shown < (typing ? 10 : 6); ++it) {
            float age = float(now - it->at);
            float a = typing ? 1.0f : std::clamp(15.0f - age, 0.0f, 1.0f);
            if (a <= 0) break;
            float tw = std::min(740.0f, gfx.textWidth(it->text, 24));
            rect(x - 10, ly - 3, tw + 20, 32, fade({0, 0, 0, 120}, a));
            gfx.text(it->text, x, ly, fitSize(it->text, 24, 740), fade(it->color, a));
            ly -= 34;
            ++shown;
        }
        // who is talking
        std::string talk;
        for (auto& p : w.players)
            if (p.human && voice::speaking(p.id)) talk += (talk.empty() ? "" : ", ") + p.name;
        if (voice::talking()) {
            float lv = std::clamp(voice::micLevel() * 3, 0.0f, 1.0f);
            rect(x - 10, y + 52, 260, 30, {0, 0, 0, 150});
            rect(x - 6, y + 56, 252 * lv, 22, {110, 220, 120, 160});
            gfx.text(tr("Talking..."), x + 4, y + 55, 22, kGood);
        } else if (!talk.empty()) {
            std::string t = trf("Talking: {0}", {talk});
            rect(x - 10, y + 52, gfx.textWidth(t, 22) + 20, 30, {0, 0, 0, 150});
            gfx.text(t, x, y + 55, 22, kGood);
        }
        if (typing) touch::drawKeyboard();
    }
};
Social gSocial;

// Reports are kept on the reporter's computer (and the host's, when it comes
// from another player) in reports.txt, with the last chat lines, and sent to
// the online server too when the reporter is logged in there.
void fileReport(Profile* prof, const std::string& reporter, const std::string& target, int reason, const std::deque<std::string>& context) {
    makeDirs(dataDir());
    std::ofstream out(dataDir() + "/reports.txt", std::ios::app);
    char when[40];
    std::time_t now = std::time(nullptr);
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    out << "=== " << when << "  " << reporter << " reported " << target << ": " << reportReason(reason) << "\n";
    for (auto& l : context) out << "    " << l << "\n";
    if (prof && prof->onlineAcct) {
        std::string err;
        prof->online.report(target, reportReason(reason), context, err);
    }
}

// The players list in the pause menu: mute and report anyone; the host can also
// mute for everyone, kick and ban. hostActions(id, action) does the host's part
// (0 mute for everyone, 1 kick, 2 ban); sendReport(id, reason) tells the host.
void playersMenu(const World& w, int myId, Profile& prof, const std::function<bool(int)>& serverMuted,
                 const std::function<void(int, int)>& hostActions, const std::function<void(int, int)>& sendReport) {
    for (;;) {
        std::vector<const Player*> people;
        std::vector<std::string> items;
        for (auto& p : w.players)
            if (p.human && p.id != myId) {
                people.push_back(&p);
                std::string tags;
                if (gSocial.mutes.has(lowerName(p.name))) tags += std::string("  (") + tr("muted") + ")";
                if (serverMuted(p.id)) tags += std::string("  (") + tr("muted by host") + ")";
                items.push_back(p.name + tags);
            }
        if (people.empty()) { Menu::tell(tr("No other players here yet.")); return; }
        items.push_back(tr("Back"));
        int c = Menu::choose(tr("Players"), items);
        if (c < 0 || c >= int(people.size())) return;
        int id = people[size_t(c)]->id;
        std::string name = people[size_t(c)]->name;
        bool muted = gSocial.mutes.has(lowerName(name));
        std::vector<std::string> acts = {tr(muted ? "Unmute (chat and voice)" : "Mute (chat and voice)"), tr("Report")};
        if (gSocial.hosting) {
            acts.push_back(tr(serverMuted(id) ? "Let them talk again (everyone)" : "Mute for everyone"));
            acts.push_back(tr("Kick"));
            acts.push_back(tr("Ban"));
        }
        acts.push_back(tr("Back"));
        int a = Menu::choose(name, acts);
        if (a == 0) {
            gSocial.mutes.set(lowerName(name), !muted);
        } else if (a == 1) {
            std::vector<std::string> reasons;
            for (int r = 0; r < 5; ++r) reasons.push_back(tr(reportReason(r)));
            reasons.push_back(tr("Back"));
            int r = Menu::choose(trf("Report {0} for", {name}), reasons);
            if (r < 0 || r >= 5) continue;
            Menu::busy(tr("Saving..."));
            fileReport(&prof, prof.name, name, r, gSocial.history);
            if (!gSocial.hosting) sendReport(id, r);
            Menu::tell(trf(gSocial.hosting ? "Thanks. {0} was reported; the report is saved on this computer." : "Thanks. {0} was reported to the host.", {name}));
        } else if (gSocial.hosting && a >= 2 && a <= 4) {
            if (a >= 3 && Menu::choose(trf(a == 3 ? "Remove {0} from this game?" : "Ban {0} from your games?", {name}), {tr("Yes"), tr("No")}) != 0)
                continue;
            hostActions(id, a - 2);
            if (a >= 3) return;
        }
    }
}

// Bans made while hosting: "name:<name>" and "ip:<address> <name>" lines.
bool isBanned(const NameList& bans, const std::string& name, const std::string& addr) {
    if (bans.has("name:" + lowerName(name))) return true;
    if (addr.empty()) return false;
    std::string ip = "ip:" + addr;
    for (auto& b : bans.items)
        if (b == ip || b.rfind(ip + " ", 0) == 0) return true;
    return false;
}

void bannedMenu() {
    for (;;) {
        NameList bans("bans.txt");
        std::vector<std::string> names;
        for (auto& b : bans.items)
            if (b.rfind("name:", 0) == 0) names.push_back(b.substr(5));
        if (names.empty()) { Menu::tell(tr("You have not banned anyone.")); return; }
        names.push_back(tr("Back"));
        int m = Menu::choose(tr("Banned players (choose to lift the ban)"), names);
        if (m < 0 || m == int(names.size()) - 1) return;
        std::string who = names[size_t(m)];
        std::vector<std::string> drop;
        for (auto& b : bans.items) {
            size_t sp = b.rfind(' ');
            if (b == "name:" + who || (b.rfind("ip:", 0) == 0 && sp != std::string::npos && b.substr(sp + 1) == who)) drop.push_back(b);
        }
        for (auto& d : drop) bans.set(d, false);
    }
}

void chatAndVoiceMenu() {
    int sel = 0;
    for (;;) {
        std::vector<std::string> items = {
            opt("Text chat", onOff(settings.chatOn)),
            opt("Voice chat", onOff(settings.voiceOn)),
            opt("Voice volume", std::to_string(int(settings.voiceVolume * 100 + 0.5f)) + "%"),
            tr("Muted players"),
            tr("Banned players"),
            tr("Back"),
        };
        int c = Menu::choose(tr("Chat and voice"), items, sel,
                             {tr("Ctrl+T to type in a multiplayer game"), tr("hold Q to talk in a multiplayer game"), "", tr("unmute people you muted"),
                              tr("people banned from games you host"), ""});
        if (c < 0 || c == 5) return;
        if (c == 4) { sel = c; bannedMenu(); continue; }
        sel = c;
        if (c == 0) settings.chatOn = !settings.chatOn;
        else if (c == 1) {
            settings.voiceOn = !settings.voiceOn;
            if (!settings.voiceOn) voice::stop();
        } else if (c == 2) {
            settings.voiceVolume = settings.voiceVolume >= 1.99f ? 0.0f : settings.voiceVolume + 0.25f;
            voice::setVolume(settings.voiceVolume);
        } else if (c == 3) {
            for (;;) {
                std::vector<std::string> names(gSocial.mutes.items.begin(), gSocial.mutes.items.end());
                if (names.empty()) { Menu::tell(tr("You have not muted anyone.")); break; }
                names.push_back(tr("Back"));
                int m = Menu::choose(tr("Muted players (choose to unmute)"), names);
                if (m < 0 || m == int(names.size()) - 1) break;
                gSocial.mutes.set(names[size_t(m)], false);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Drawing a frame of the surface game
// ---------------------------------------------------------------------------
void drawSurfaceFrame(SurfaceView& sv, Hud& hud, const World& w, int myId, const Look& look, float time, float dt,
                      const std::string& netInfo, bool nearLander) {
    int viewId = viewTarget(w, myId);
    const Player& vp = w.players[size_t(viewId)];
    float yaw = viewId == myId ? look.yaw : vp.a, pitch = viewId == myId ? look.pitch : vp.pitch;
    sv.render(w, viewId, settings.camMode, yaw, pitch, time, dt);
    if (settings.autoQuality) gfx.adaptQuality(dt);
    BeginDrawing();
    ClearBackground(BLACK);
    gfx.present();
    if (w.doomT > World::kDoomBlow - 0.1f) {  // the blast's flash, and the white-out as Mars goes
        float f = std::max(0.0f, 1 - (w.doomT - World::kDoomBlow) / 1.2f);
        float end = std::clamp((w.doomT - (World::kDoomEnd - 2.5f)) / 2.5f, 0.0f, 1.0f);
        if (w.doomDone) end = std::max(0.0f, 1 - (w.doomT - World::kDoomEnd) / 3);
        float a = std::max(f, end);
        if (a > 0) DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), fade({255, 236, 205, 255}, a));
    }
    const Player& me = w.players[size_t(myId)];
    hud.nameTags(w, sv.camera, viewId);
    hud.minimap(w, sv, viewId, yaw);
    if (w.mode == Mode::Explore) {
        hud.explore(w, me, yaw);
        hud.status(w, me);
    } else {
        if (me.alive) hud.crosshair(me, settings.camMode);
        hud.top(w, me, netInfo);
        hud.feed(w);
        hud.status(w, me);
        hud.guns(me);
        hud.overlay(w, myId);
    }
    if (me.alive) hud.prompts(w, me, nearLander);
    if (w.mode == Mode::Explore) hud.feed(w);
    gSocial.draw(w);
    if (!gSocial.typing) touch::draw();
    hud.help(w.mode == Mode::Explore, gSocial.active);
    hud.camToastDraw(dt);
    fpsCorner();
    if (me.hurt > 0) rect(0, 0, RW(), 1080, {200, 0, 0, (unsigned char)(me.hurt * 200)});
    EndDrawing();
}

// Keys every surface game shares. Returns false to leave.
bool commonKeys(Hud& hud, bool& captured, bool space = false, const std::function<void()>& players = nullptr) {
    bool tch = touch::active();
    if (tch && captured) {  // touch screens: the pointer stays free for the buttons
        EnableCursor();
        captured = false;
    }
    if (IsKeyPressed(KEY_V) || touch::pressed(touch::CAMERA)) {
        if (space) { settings.spaceCam = (settings.spaceCam + 1) % SCAM_COUNT; hud.say(opt("Camera", spaceCamName(settings.spaceCam))); }
        else { settings.camMode = (settings.camMode + 1) % CAM_COUNT; hud.say(opt("Camera", camName(settings.camMode))); }
    }
    if (IsKeyPressed(KEY_F1)) settings.showFps = !settings.showFps;
    if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();
    hud.scores = IsKeyDown(KEY_TAB) || touch::held(touch::SCORES);
    if (IsKeyPressed(KEY_ESCAPE) || touch::pressed(touch::MENU)) {
        if (pauseMenu(space, players)) return false;
        if (!touch::active()) {
            DisableCursor();
            captured = true;
        }
    }
    if (!tch && !captured && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { DisableCursor(); captured = true; }
    return !closing();
}

// ---------------------------------------------------------------------------
// Single player, hosting, and Explore Mars all run the simulation here.
// ---------------------------------------------------------------------------
struct Remote {
    Conn conn;
    Input input;
    std::string addr;           // for bans
    std::deque<double> said;    // when they last chatted, for the rate limit
    std::string lastSaid;
    double lastSaidAt = 0;
    bool muted = false;         // muted by the host, for everyone
    double closeAt = 0;         // kicked or banned: close once the message is out
};

void loadingFrame(const std::string& what) {
    for (int i = 0; i < 2; ++i) {
        gBack->draw();
        gfx.text(what, 90, 330, 40, kText, true);
        EndDrawing();
    }
}

// Where on Mars a game takes place: one of the named sites, or any lat/lon.
struct Where {
    int site = -1;
    float lat = 0, lon = 0;
    Globe globe;  // Mars unless you pick (or land on) another world
};

// One trip through a solar system: you keep the same system while you hop
// between Explore Space and the worlds you land on.
struct Trip {
    uint32_t seed = 0;        // the solar system (0: make a new one)
    Globe from;               // the world you last took off from
    Where landing;            // where the ship came down
    std::vector<std::string> found;
    bool marsGone = false;    // the doomsday rocket got it
    bool escaped = false;     // ... and you just got away from it
};
Trip gTrip;

Where randomWhere() {
    // even over the globe: latitude from the arcsine of a uniform number
    float u = GetRandomValue(-10000, 10000) / 10000.0f;
    Where wh;
    wh.lat = std::round(std::asin(u) * 180 / PI * 10) / 10;
    wh.lon = GetRandomValue(-1800, 1799) / 10.0f;
    return wh;
}

// Another world: a moon of Mars or a planet nobody has named yet.
bool pickOtherWorld(Where& out) {
    struct W { int style; const char* label; } worlds[] = {
        {GLOBE_MOON, "Phobos - the moon of Mars"},
        {STYLE_ROCKY, "A rocky world"},
        {STYLE_ICE, "A frozen world"},
        {STYLE_LAVA, "A volcanic world"},
        {STYLE_OCEAN, "A world of shallow seas"},
    };
    std::vector<std::string> items, notes;
    std::vector<Globe> globes;
    for (auto& w : worlds) {
        Globe g = w.style == GLOBE_MOON ? Globe{GLOBE_MOON, 11, "Phobos"} : randomGlobe(w.style);
        globes.push_back(g);
        items.push_back(tr(w.label));
        float gr = g.gravity() / kGravity;
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.1f", gr);
        notes.push_back(w.style == GLOBE_MOON ? std::string(tr("tiny gravity, Mars hangs in the sky"))
                                              : trf("{0} - gravity {1}x Mars", {g.name, buf}));
    }
    int c = Menu::choose(tr("Which world?"), items, 0, notes);
    if (c < 0) return false;
    out = randomWhere();
    out.globe = globes[size_t(c)];
    return true;
}

// Returns false if cancelled.
bool pickWhere(Where& out) {
    std::vector<std::string> items, notes;
    for (int i = 0; i < kSiteCount; ++i) {
        items.push_back(kSites[i].name);
        notes.push_back(std::string(tr(kSites[i].blurb)) + "  (" + siteLabel(kSites[i].lat, kSites[i].lon) + ")");
    }
    items.push_back(tr("Anywhere - a random spot"));
    notes.push_back(tr("any latitude and longitude on the planet"));
    items.push_back(tr("Another world..."));
    notes.push_back(tr("Phobos, or a planet from beyond Mars"));
    while (true) {
        int c = Menu::choose(tr("Where on Mars?"), items, 0, notes);
        if (c < 0) return false;
        if (c < kSiteCount) { out = Where{}; out.site = c; }
        else if (c == kSiteCount) out = randomWhere();
        else if (!pickOtherWorld(out)) continue;
        return true;
    }
}

Next runLocal(Mode mode, Profile& prof, int port, const std::string& greeting, Where where = randomWhere()) {
    loadingFrame(mode != Mode::Explore ? tr("Building the arena...") : where.globe.mars() ? tr("Landing on Mars...")
                                                                                  : trf("Landing on {0}...", {where.globe.name}));
    World w;
    uint32_t seed = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0x7fffffff);
    w.generate(seed, mode, where.site, where.lat, where.lon, where.globe);
    {
        std::string at = w.siteName;
        if (where.site >= 0) at += " (" + siteLabel(w.lat, w.lon) + ")";
        w.addFeed(trf(mode == Mode::Explore ? "Landed at {0} - {1}" : "Battle at {0} - {1}", {at, tr(w.style.blurb)}), 8);
    }
    w.doomRate = settings.doom;
    w.setupPlayers(prof.name, prof.isOwner() && mode != Mode::Explore);
    if (!greeting.empty()) w.addFeed(greeting, 6);

    int lfd = -1;
    std::vector<Remote> remotes;
    std::string netInfo;
    if (port > 0) {
        std::string err;
        lfd = netListen(port, err);
        if (lfd < 0) { Menu::tell(trf("Could not host on port {0}: {1}", {std::to_string(port), err})); return Next::Menu; }
        w.addFeed(tr("Server up - friends can join now"), 6);
    }

    // --- chat, voice and moderation (when hosting)
    NameList bans("bans.txt");  // "name:<name>" and "ip:<address> <name>" lines
    if (lfd >= 0) gSocial.begin(true);
    auto broadcast = [&](const std::string& line, int except) {
        for (auto& r : remotes)
            if (r.conn.playerId >= 0 && r.conn.playerId != except && r.closeAt == 0) r.conn.out += line;
    };
    auto hostChat = [&](int id, const std::string& text) {
        std::string t = censorText(text);
        gSocial.chat(w, id, t);
        broadcast("CHAT " + std::to_string(id) + " " + t + "\n", -1);
    };
    auto remoteFor = [&](int id) -> Remote* {
        for (auto& r : remotes) if (r.conn.playerId == id) return &r;
        return nullptr;
    };
    auto notice = [&](const std::string& code, const std::string& name) {
        gSocial.system(code, name);
        broadcast("SYS " + code + " " + name + "\n", -1);
    };
    auto hostAction = [&](int id, int action) {
        Remote* r = remoteFor(id);
        const Player* p = findPlayer(w, id);
        if (!r || !p) return;
        std::string name = p->name;
        if (action == 0) {
            r->muted = !r->muted;
            notice(r->muted ? "muted" : "unmuted", name);
            return;
        }
        if (action == 2) {
            bans.set("name:" + lowerName(name), true);
            if (!r->addr.empty()) bans.set("ip:" + r->addr + " " + lowerName(name), true);
        }
        r->conn.out += action == 2 ? "BANNED\n" : "KICK\n";
        r->closeAt = GetTime() + 0.5;
        w.humanLeave(id);
        r->conn.playerId = -1;
        notice(action == 2 ? "banned" : "kicked", name);
    };
    std::function<void()> players;
    if (lfd >= 0)
        players = [&] {
            playersMenu(w, 0, prof, [&](int id) { Remote* r = remoteFor(id); return r && r->muted; }, hostAction, [](int, int) {});
        };

    SurfaceView sv;
    sv.build(w);
    Hud hud;
    Look look;
    look.yaw = w.players[0].a;
    bool captured = true;
    DisableCursor();
    Next result = Next::Menu;
    double lastSnap = 0;
    std::vector<Input> inputs;
    MatchTracker tracker;
    float time = 0;
    bool wasAlive = true;
    hud.say(opt("Camera", camName(settings.camMode)) + "   " + tr("(V to change)"));

    bool typing = false;
    // Network and simulation; active is false while the host is in a menu.
    auto serve = [&](float dt, bool active) {
            // --- network: accept, read inputs, handle leavers
            if (lfd >= 0) {
                std::string addr;
                for (int fd; (fd = netAccept(lfd, &addr)) >= 0;) {
                    Remote r;
                    r.conn.fd = fd;
                    r.addr = addr;
                    remotes.push_back(r);
                }
                for (auto& r : remotes) {
                    netPump(r.conn);
                    if (r.closeAt > 0) {  // kicked: say nothing more, close soon
                        r.conn.in.clear();
                        if (GetTime() > r.closeAt) r.conn.closed = true;
                    }
                    std::string line;
                    while (netLine(r.conn, line)) {
                        if (line.rfind("JOIN ", 0) == 0 && r.conn.playerId < 0) {
                            std::string name = sanitizeName(line.substr(5));
                            bans.load();  // may have changed in the menu
                        if (isBanned(bans, name, r.addr)) {
                                r.conn.out += "BANNED\n";
                                r.closeAt = GetTime() + 0.5;
                                continue;
                            }
                            int id = w.humanJoin(name);
                            if (id < 0) { r.conn.out += "FULL\n"; continue; }
                            r.conn.playerId = id;
                            r.conn.out += "HELLO " + std::to_string(id) + " " + std::to_string(w.seed) + " " + std::to_string(int(w.mode)) + " " +
                                          std::to_string(w.site) + " " + std::to_string(w.lat) + " " + std::to_string(w.lon) + " " +
                                          std::to_string(w.globe.style) + " " + std::to_string(w.globe.seed) + " " + w.globe.name + "\n";
                        } else if (line.rfind("IN ", 0) == 0) {
                            std::istringstream is(line.substr(3));
                            int f = 0, g = -1, up = 0, down = 0, glide = 0, use = 0, helper = 0;
                            float pitch = 0;
                            is >> r.input.move >> r.input.strafe >> r.input.angle >> f >> g >> pitch >> up >> down >> glide >> use >> helper;
                            r.input.fire = f != 0;
                            r.input.pitch = pitch;
                            r.input.up = up;
                            r.input.down = down;
                            if (glide) r.input.glide = true;  // kept until the next step uses it
                            if (use) r.input.use = true;
                            if (helper) r.input.helper = true;
                            if (g >= 0) r.input.gun = g;
                            r.input.useAngle = true;
                        } else if (line.rfind("SAY ", 0) == 0 && r.conn.playerId >= 0) {
                            std::string text = cleanChat(line.substr(4));
                            double now = GetTime();
                            while (!r.said.empty() && now - r.said.front() > 10) r.said.pop_front();
                            if (text.empty()) continue;
                            if (r.muted) { r.conn.out += "SYS youmuted\n"; continue; }
                            // at most 5 messages in 10 seconds, and not the same one twice in a row quickly
                            if (r.said.size() >= 5 || (text == r.lastSaid && now - r.lastSaidAt < 4)) { r.conn.out += "SYS slow\n"; continue; }
                            r.said.push_back(now);
                            r.lastSaid = text;
                            r.lastSaidAt = now;
                            hostChat(r.conn.playerId, text);
                        } else if (line.rfind("VOX ", 0) == 0 && r.conn.playerId >= 0) {
                            std::string pk = line.substr(4);
                            if (r.muted || pk.size() > 1200) continue;
                            broadcast("VOX " + std::to_string(r.conn.playerId) + " " + pk + "\n", r.conn.playerId);
                            const Player* p = findPlayer(w, r.conn.playerId);
                            if (p && settings.voiceOn && !gSocial.mutes.has(lowerName(p->name))) voice::play(r.conn.playerId, pk);
                        } else if (line.rfind("REPORT ", 0) == 0 && r.conn.playerId >= 0) {
                            std::istringstream is(line.substr(7));
                            int target = -1, reason = 0;
                            is >> target >> reason;
                            const Player* from = findPlayer(w, r.conn.playerId);
                            const Player* who = findPlayer(w, target);
                            if (from && who) fileReport(nullptr, from->name, who->name, reason, gSocial.history);
                        }
                    }
                    if (r.conn.closed) {
                        if (r.conn.playerId >= 0) w.humanLeave(r.conn.playerId);
                        netClose(r.conn);
                    }
                }
                remotes.erase(std::remove_if(remotes.begin(), remotes.end(), [](const Remote& r) { return r.conn.fd < 0; }), remotes.end());
                int humans = 1 + int(std::count_if(remotes.begin(), remotes.end(), [](const Remote& r) { return r.conn.playerId >= 0; }));
                static std::vector<std::string> addrs = localAddresses();
                netInfo = trf("Hosting on port {0}", {std::to_string(port)}) + (addrs.empty() ? "" : "  " + trf("(others join at {0})", {addrs[0]})) +
                          "   " + trf("people {0}   bots {1}", {std::to_string(humans), std::to_string(World::kMaxPlayers - humans)});
            }

            // --- simulate
            inputs.assign(w.players.size(), Input());
            const Player& me = w.players[0];
            if (me.alive && !wasAlive) { look.yaw = me.a; look.pitch = 0; }  // face where you spawned
            wasAlive = me.alive;
            inputs[0] = active ? readInput(look, captured) : Input();
            if (active) inputs[0].gun = gunInput(&me);
            if (active && typing) {  // keys are for the chat box; keep facing and aim
                Input keep;
                keep.angle = inputs[0].angle;
                keep.useAngle = inputs[0].useAngle;
                keep.turn = inputs[0].turn;
                keep.pitch = inputs[0].pitch;
                inputs[0] = keep;
            }
            for (auto& r : remotes)
                if (r.conn.playerId >= 0) {
                    inputs[size_t(r.conn.playerId)] = r.input;
                    r.input.gun = -1;
                    r.input.glide = r.input.use = r.input.helper = false;
                }
            w.step(dt, inputs);

            // --- account stats
            prof.pending.playSeconds += dt;
            if (mode == Mode::Explore) {
                for (auto& l : w.landmarks) if (l.found) prof.pending.landmarks.insert(l.name);
            } else {
                tracker.update(w, 0, prof);
            }

            if (lfd >= 0 && voice::running()) {
                std::vector<std::string> packets;
                voice::takePackets(packets);
                for (auto& pk : packets) broadcast("VOX 0 " + pk + "\n", 0);
            }
            if (lfd >= 0 && GetTime() - lastSnap > 1.0 / 30) {
                lastSnap = GetTime();
                std::string snap = w.snapshot();
                for (auto& r : remotes) {
                    if (r.conn.playerId < 0) continue;
                    if (r.conn.out.size() > (1u << 20)) { r.conn.closed = true; continue; }  // too far behind
                    r.conn.out += snap;
                    netPump(r.conn);
                }
            }
    };

    while (true) {
        float dt = std::min(0.05f, GetFrameTime());
        time += dt;
        const Player& me0 = w.players[0];
        bool nearLander = false;
        for (auto& l : w.landmarks)
            if (l.kind == LM_LANDER && std::hypot(l.x - me0.x, l.y - me0.y) < 3) nearLander = true;
        {
            touch::Scene ts;
            ts.vehicle = me0.vehicle >= 0;
            ts.chat = gSocial.active && settings.chatOn;
            ts.talk = gSocial.active && settings.voiceOn && voice::running();
            ts.lander = nearLander;
            ts.explore = mode == Mode::Explore;
            touch::gameFrame(ts);
        }
        bool wasTyping = gSocial.typing;
        std::string said;
        if (gSocial.update(said)) hostChat(0, said);
        typing = wasTyping || gSocial.typing;
        if (typing) {
            if (closing()) break;
        } else {
            MenuTickScope scope([&](float mdt) { if (lfd >= 0) serve(mdt, false); });
            if (!commonKeys(hud, captured, false, players)) break;
        }
        if (!typing && nearLander && (IsKeyPressed(KEY_U) || touch::pressed(touch::LAUNCH))) {
            gTrip.from = w.globe;
            result = Next::ToSpace;
            break;
        }
        if (w.mode == Mode::Explore && w.doomDone && w.doomT > World::kDoomEnd + 1.5f) {
            // Mars is gone: the lander's autopilot gets you off just in time
            gTrip.from = Globe{};
            gTrip.marsGone = true;
            gTrip.escaped = true;
            result = Next::ToSpace;
            break;
        }

        serve(dt, true);
        drawSurfaceFrame(sv, hud, w, 0, look, time, dt, netInfo, nearLander);
    }
    EnableCursor();
    if (lfd >= 0) gSocial.end();
    for (auto& r : remotes) netClose(r.conn);
    netCloseFd(lfd);
    prof.save();
    return result;
}

// ---------------------------------------------------------------------------
// Joining someone else's game
// ---------------------------------------------------------------------------
Next runJoin(const std::string& host, int port, Profile& prof) {
    loadingFrame(trf("Connecting to {0} ...", {host + ":" + std::to_string(port)}));
    std::string err;
    Conn conn;
    conn.fd = netConnect(host, port, err);
    if (conn.fd < 0) { Menu::tell(trf("Could not connect: {0}", {err})); return Next::Menu; }
    conn.out = "JOIN " + sanitizeName(prof.name) + "\n";

    int myId = -1;
    uint32_t seed = 0;
    int mode = 0, site = 0;
    float lat = 0, lon = 0;
    Globe globe;
    double deadline = GetTime() + 6;
    while (myId < 0) {
        netPump(conn);
        std::string line;
        while (netLine(conn, line)) {
            if (line == "FULL") { netClose(conn); Menu::tell(tr("That game is full.")); return Next::Menu; }
            if (line == "BANNED") { netClose(conn); Menu::tell(tr("You are banned from this game.")); return Next::Menu; }
            if (line.rfind("HELLO ", 0) == 0) {
                std::istringstream is(line.substr(6));
                is >> myId >> seed >> mode;
                if (!(is >> site >> lat >> lon)) { site = 0; lat = lon = 0; }  // an older host
                int gs = GLOBE_MARS;
                uint32_t gseed = 0;
                if (is >> gs >> gseed) {  // another world (hosts from before 1.0.1 only know Mars)
                    globe.style = std::clamp(gs, -1, int(GLOBE_MOON));
                    globe.seed = gseed;
                    globe.name = globeNameFor(globe.style, gseed);  // the name follows from the seed
                }
                break;
            }
        }
        if (conn.closed || GetTime() > deadline) { netClose(conn); Menu::tell(tr("No answer from the host.")); return Next::Menu; }
        if (closing() || IsKeyPressed(KEY_ESCAPE)) { netClose(conn); return Next::Menu; }
        gBack->draw();
        gfx.text(trf("Connecting to {0} ...", {host}), 90, 330, 40, kText, true);
        EndDrawing();
    }

    World w;
    w.generate(seed, Mode(std::clamp(mode, 0, 2)), std::clamp(site, -1, kSiteCount - 1), lat, lon, globe);
    w.setupPlayers("x");
    SurfaceView sv;
    sv.build(w);
    Hud hud;
    Look look;
    bool captured = true, wasAlive = false;
    DisableCursor();
    std::vector<std::string> pending;
    std::string lost;
    MatchTracker tracker;
    float time = 0;
    bool haveSnap = false;
    gSocial.begin(false);
    bool typing = false;
    // Network: read the host's lines and send ours. active is false while in a
    // menu (then we stand still). Returns false once the connection is over.
    auto talk = [&](float dt, bool active) -> bool {
        if (!lost.empty()) return false;
        netPump(conn);
        std::string line;
        while (netLine(conn, line)) {
            if (line == "E") { w.applySnapshot(pending); pending.clear(); haveSnap = true; }
            else if (line.rfind("CHAT ", 0) == 0 || line.rfind("VOX ", 0) == 0) {
                bool isChat = line[0] == 'C';
                size_t a = isChat ? 5 : 4, b = line.find(' ', a);
                if (b == std::string::npos) continue;
                int id = std::atoi(line.c_str() + a);
                std::string rest = line.substr(b + 1);
                if (isChat) gSocial.chat(w, id, rest);
                else if (const Player* p = findPlayer(w, id); p && settings.voiceOn && !gSocial.mutes.has(lowerName(p->name))) voice::play(id, rest);
            } else if (line.rfind("SYS ", 0) == 0) {
                std::string rest = line.substr(4);
                size_t sp = rest.find(' ');
                gSocial.system(rest.substr(0, sp), sp == std::string::npos ? "" : rest.substr(sp + 1));
            } else if (line == "KICK") { lost = tr("The host removed you from the game."); return false; }
            else if (line == "BANNED") { lost = tr("The host banned you from their games."); return false; }
            else pending.push_back(line);
        }
        if (conn.closed) { lost = tr("Lost connection to the host."); return false; }
        if (voice::running()) {
            std::vector<std::string> packets;
            voice::takePackets(packets);
            for (auto& pk : packets) conn.out += "VOX " + pk + "\n";
        }
        const Player* me = findPlayer(w, myId);
        int wantGun = active && !typing ? gunInput(me) : -1;
        Input in = active ? readInput(look, captured) : Input();
        if (active && typing) {  // keys are for the chat box
            Input keep;
            keep.pitch = in.pitch;
            in = keep;
        }
        prof.pending.playSeconds += dt;
        if (haveSnap) tracker.update(w, myId, prof);
        if (me && haveSnap) {
            if (!look.set || (me->alive && !wasAlive)) { look.yaw = me->a; look.pitch = 0; look.set = true; }
            wasAlive = me->alive;
        }
        char buf[160];
        std::snprintf(buf, sizeof buf, "IN %.2f %.2f %.4f %d %d %.4f %d %d %d %d %d\n", in.move, in.strafe, look.yaw, int(in.fire), wantGun,
                      look.pitch, int(in.up), int(in.down), int(in.glide), int(in.use), int(in.helper));
        conn.out += buf;
        netPump(conn);
        return true;
    };
    std::function<void()> players = [&] {
        playersMenu(w, myId, prof, [](int) { return false; }, [](int, int) {},
                    [&](int id, int reason) { conn.out += "REPORT " + std::to_string(id) + " " + std::to_string(reason) + "\n"; });
    };
    while (true) {
        float dt = std::min(0.05f, GetFrameTime());
        time += dt;
        {
            const Player* mj = findPlayer(w, myId);
            touch::Scene ts;
            ts.vehicle = mj && mj->vehicle >= 0;
            ts.chat = settings.chatOn;
            ts.talk = settings.voiceOn && voice::running();
            touch::gameFrame(ts);
        }
        bool wasTyping = gSocial.typing;
        std::string said;
        if (gSocial.update(said)) conn.out += "SAY " + said + "\n";
        typing = wasTyping || gSocial.typing;
        if (typing) {
            if (closing()) break;
        } else {
            MenuTickScope scope([&](float mdt) { talk(mdt, false); });
            if (!commonKeys(hud, captured, false, players)) break;
        }
        if (!talk(dt, true)) break;
        const Player* me = findPlayer(w, myId);

        if (me && haveSnap) {
            drawSurfaceFrame(sv, hud, w, myId, look, time, dt, trf("Connected to {0}", {host + ":" + std::to_string(port)}), false);
        } else {
            gBack->draw();
            gfx.text(tr("Waiting for the host..."), 90, 330, 40, kText, true);
            EndDrawing();
        }
    }
    EnableCursor();
    gSocial.end();
    netClose(conn);
    prof.save();
    if (!lost.empty()) Menu::tell(lost);
    return Next::Menu;
}

// ---------------------------------------------------------------------------
// Explore Space
// ---------------------------------------------------------------------------
Next runSpace(Profile& prof, bool fresh = false) {
    loadingFrame(tr("Generating the solar system..."));
    if (fresh || gTrip.seed == 0) {
        gTrip = Trip{};
        gTrip.seed = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0x7fffffff) | 1;
    }
    Space s(gTrip.seed);
    s.marsGone = gTrip.marsGone;
    s.doomRate = settings.doom;
    s.markFound(gTrip.found);
    s.launchFrom(gTrip.from.mars() ? 0 : s.find(gTrip.from.style == GLOBE_MOON ? BODY_MOON : BODY_PLANET, gTrip.from.seed));
    if (gTrip.escaped) {  // you watch it fall apart from the ship
        gTrip.escaped = false;
        s.shatterMars(4);
        s.message = tr("Your lander blasted off just in time. Mars is gone...");
        s.messageT = 7;
    }
    SpaceView view;
    view.build(s);
    Hud hud;
    bool captured = true;
    DisableCursor();
    Next result = Next::Menu;
    float time = 0;
    hud.say(opt("Camera", spaceCamName(settings.spaceCam)) + "   " + tr("(V to change)"));
    while (true) {
        float dt = std::min(0.05f, GetFrameTime());
        time += dt;
        {
            touch::Scene ts;
            ts.space = true;
            touch::gameFrame(ts);
        }
        if (!commonKeys(hud, captured, true)) break;
        SpaceInput in;
        if (captured) {
            Vector2 d = GetMouseDelta();
            s.steer(-d.x * settings.sensitivity, -d.y * settings.sensitivity * (settings.invertY ? -1 : 1));
        }
        {  // touch screens: drag to steer, the stick for thrust and turning
            Vector2 td = touch::look();
            float ts = 2.2f * settings.sensitivity;
            s.steer(-td.x * ts, -td.y * ts * (settings.invertY ? -1 : 1));
        }
        Vector2 st = touch::stick();
        float boost = IsKeyDown(KEY_LEFT_SHIFT) || touch::held(touch::BOOST) ? 3.0f : 1.0f;
        in.thrust = std::clamp(float(IsKeyDown(KEY_W) - IsKeyDown(KEY_S)) - st.y, -1.0f, 1.0f) * boost;
        in.yaw = std::clamp(float(IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) - float(IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) - st.x, -1.0f, 1.0f);
        in.pitch = float(IsKeyDown(KEY_UP) - IsKeyDown(KEY_DOWN));
        in.brake = IsKeyDown(KEY_SPACE) || touch::held(touch::BRAKE);
        in.assist = !IsKeyDown(KEY_LEFT_ALT);
        s.update(dt, in);
        if (s.marsGone) gTrip.marsGone = true;
        prof.pending.playSeconds += dt;
        for (auto& n : s.foundNames()) prof.pending.planets.insert(n);
        if (s.landed) {
            const Body& b = s.bodies()[size_t(std::max(0, s.landedOn))];
            Where wh;
            wh.lat = std::round(s.landLat * 10) / 10;
            wh.lon = std::round(s.landLon * 10) / 10;
            if (b.kind == BODY_MOON) wh.globe = Globe{GLOBE_MOON, b.seed, b.name};
            else if (b.kind == BODY_PLANET) wh.globe = Globe{b.style, b.seed, b.name};
            gTrip.landing = wh;
            gTrip.found = s.foundNames();
            result = Next::ToMars;
            break;
        }

        view.render(s, settings.spaceCam, time, true, std::max(0.0f, in.thrust), dt);
        if (settings.autoQuality) gfx.adaptQuality(dt);
        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        // markers on every world you can find
        Vector3 fwd{s.forward().x, s.forward().y, s.forward().z};
        for (auto& b : s.bodies()) {
            if (b.kind == BODY_ASTEROID) continue;
            Vector3 c{b.c.x, b.c.y, b.c.z};
            Vector3 to = Vector3Subtract(c, view.camera.position);
            float d = Vector3Length(to);
            if (Vector3DotProduct(to, Vector3Subtract(view.camera.target, view.camera.position)) <= 0) continue;
            Vector3 near = Vector3Add(view.camera.position, Vector3Scale(to, 100 / d));
            Vector2 sp = GetWorldToScreenEx(near, view.camera, GetScreenWidth(), GetScreenHeight());
            Color col = b.found ? kGold : kSky;
            DrawCircleLinesV(sp, 8 * K(), col);
            gfx.text(b.name + "  " + distStr(std::max(0.0f, d - b.r)), sp.x / K() + 14, sp.y / K() - 12, 22, col, true);
        }
        (void)fwd;
        std::string buf = std::string(tr("Explore Space")) + "    " + trf("Speed {0}", {std::to_string(int(s.speed() + 0.5f))}) + "    " +
                          trf("Nearest {0}", {s.nearestInfo()}) + "    " +
                          trf("Discovered {0}/{1}", {std::to_string(s.found()), std::to_string(s.total())});
        float tw = gfx.textWidth(buf, 28, true);
        rect(RW() / 2 - tw / 2 - 20, 20, tw + 40, 46, {0, 0, 0, 140});
        gfx.textCentered(buf, RW() / 2, 28, 28, kText, true);
        if (s.messageT > 0) gfx.textCentered(s.message, RW() / 2, 300, 44, fade(kGold, s.messageT), true);
        if (settings.spaceCam == SCAM_COCKPIT) {
            float cx = RW() / 2;
            DrawCircleLinesV({cx * K(), 540 * K()}, 18 * K(), {255, 255, 255, 160});
        }
        if (touch::active()) touch::draw();
        else
            gfx.textCentered(tr("Mouse steer  W/S thrust  Shift boost  A/D turn  Space brake  Alt drift  V camera  Esc menu    Fly into a planet or moon to land"),
                             RW() / 2, 1080 - 34, 20, kDim);
        hud.camToastDraw(dt);
        fpsCorner();
        EndDrawing();
    }
    EnableCursor();
    prof.save();
    return result;
}

std::string playTime(double s) {
    int m = int(s / 60);
    char b[32];
    std::snprintf(b, sizeof b, "%dh %02dm", m / 60, m % 60);
    return b;
}

// Online stats already added from an account on this computer, so they are not
// added twice: one line per "server<TAB>online user<TAB>local account".
std::string importedPath() { return dataDir() + "/online_imported.txt"; }

void showStats(const std::string& who, const Stats& s) {
    char kd[32];
    std::snprintf(kd, sizeof kd, "%.2f", s.deaths ? double(s.kills) / double(s.deaths) : double(s.kills));
    auto row = [](const char* label, const std::string& v) { return std::string(tr(label)) + "    " + v; };
    Menu::show({trf("Stats for {0}", {who}), row("Matches played", std::to_string(s.matches)), row("Matches won", std::to_string(s.wins)),
                row("Kills", std::to_string(s.kills)), row("Deaths", std::to_string(s.deaths)), row("Kill/death ratio", kd),
                row("Landmarks found", std::to_string(s.landmarks.size()) + " / 8"),
                row("Worlds visited", std::to_string(s.planets.size())), row("Time played", playTime(s.playSeconds))});
}

// Adds the stats of an account on this computer to the online account, once.
void importLocalStats(Profile& prof, std::string localName) {
    if (localName.empty() && !Menu::ask(tr("Name of the account on this computer"), localName)) return;
    const Account* a = prof.store.get(localName);
    if (!a) { Menu::tell(tr("There is no account with that name on this computer.")); return; }
    std::string lname = a->name;
    for (auto& ch : lname) ch = char(std::tolower((unsigned char)ch));
    std::string mark = prof.online.serverLabel() + "\t" + prof.online.username() + "\t" + lname;
    {
        std::ifstream in(importedPath());
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line == mark) { Menu::tell(trf("The stats of {0} were already added.", {a->name})); return; }
        }
    }
    std::string pw, err;
    if (!Menu::ask(trf("Password of {0} on this computer", {a->name}), pw, true)) return;
    if (!prof.store.login(a->name, pw, err)) { Menu::tell(err); return; }
    a = prof.store.get(localName);
    if (!a) return;
    prof.online.queueStats(a->stats);
    makeDirs(dataDir());
    std::ofstream(importedPath(), std::ios::app) << mark << "\n";
    Menu::tell(trf("Added the stats of {0} to your online account.", {a->name}));
}

// ---------------------------------------------------------------------------
// Stay logged in. autologin.txt holds one line:
//   local<TAB>name<TAB>proof    proof: a hash of the account's salted password
//                               hash, so changing the password ends it
//   online<TAB>host:port<TAB>refresh token   the online server's session token
// No password is kept. Log out (or Stay logged in: off) deletes the file.
// ---------------------------------------------------------------------------
std::string autologinPath() { return dataDir() + "/autologin.txt"; }

std::string localLoginProof(const Account& a) { return sha256Hex(a.salt + "|" + a.hash + "|stay-logged-in"); }

std::vector<std::string> readAutologin() {
    std::ifstream in(autologinPath());
    std::string line;
    std::getline(in, line);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::vector<std::string> f;
    std::stringstream ss(line);
    std::string field;
    while (std::getline(ss, field, '\t')) f.push_back(field);
    f.resize(3);
    return f;
}

void forgetLogin() { std::remove(autologinPath().c_str()); }

bool loginRemembered(Profile& prof) {
    auto f = readAutologin();
    if (prof.guest) return false;
    if (prof.onlineAcct) return f[0] == "online" && f[1] == prof.online.serverLabel();
    std::string a = f[1], b = prof.name;
    for (auto& ch : a) ch = char(std::tolower((unsigned char)ch));
    for (auto& ch : b) ch = char(std::tolower((unsigned char)ch));
    return f[0] == "local" && a == b;
}

void rememberLogin(Profile& prof) {
    std::string line;
    if (prof.onlineAcct) {
        std::string token = prof.online.refreshToken();
        if (token.empty()) return;
        line = "online\t" + prof.online.serverLabel() + "\t" + token;
    } else if (const Account* a = prof.store.get(prof.name)) {
        line = "local\t" + a->name + "\t" + localLoginProof(*a);
    } else {
        return;
    }
    makeDirs(dataDir());
    std::string path = autologinPath(), tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << line << "\n";
        if (!out) return;
    }
#if !defined(_WIN32)
    chmod(tmp.c_str(), 0600);  // only this user can read the session token
#endif
    std::remove(path.c_str());
    std::rename(tmp.c_str(), path.c_str());
}

// After a login: offer to stay logged in.
void offerStayLoggedIn(Profile& prof) {
    if (Menu::choose(tr("Stay logged in on this computer?"), {tr("Yes"), tr("No")}, 0,
                     {tr("the game logs you in when it starts"), tr("ask for the password every time")}) == 0)
        rememberLogin(prof);
    else
        forgetLogin();
}

// When the game starts.
void autoLogin(Profile& prof) {
    auto f = readAutologin();
    if (f[0] == "local") {
        const Account* a = prof.store.get(f[1]);
        if (!a || f[2].empty() || f[2] != localLoginProof(*a)) { forgetLogin(); return; }  // password changed or account gone
        prof.name = a->name;
        prof.guest = false;
        prof.onlineAcct = false;
        prof.pending = Stats();
    } else if (f[0] == "online") {
        OnlineServer server = loadOnlineServer();
        if (!server.on() || server.label() != f[1] || f[2].empty()) return;  // another server now: keep it for later
        Menu::busy(trf("Logging in to {0}...", {server.label()}));
        std::string err;
        Online::Result r = prof.online.resume(server, f[2], err);
        if (r == Online::REFUSED) { forgetLogin(); Menu::tell(err); return; }
        if (r != Online::OK) { Menu::tell(trf("Could not log you in: {0}", {err})); return; }  // offline: try again next time
        prof.name = prof.online.displayName();
        prof.guest = false;
        prof.onlineAcct = true;
        prof.pending = Stats();
        rememberLogin(prof);  // the server may have given a new token
    }
}

// ---------------------------------------------------------------------------
// Export and import (.msacct files)
// ---------------------------------------------------------------------------
#if defined(__EMSCRIPTEN__)
EM_JS(void, msDownload, (const char* name, const char* text), {
    var blob = new Blob([UTF8ToString(text)], {type: 'text/plain'});
    var a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = UTF8ToString(name);
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(function() { URL.revokeObjectURL(a.href); }, 10000);
});
EM_JS_DEPS(msPickFileDeps, "$stringToNewUTF8");
// A small panel over the game with a file chooser (browsers only open one from a real click).
EM_ASYNC_JS(char*, msPickFile, (const char* title, const char* cancelLabel), {
    if (document.fullscreenElement) { try { await document.exitFullscreen(); } catch (e) {} }
    var text = await new Promise(function(resolve) {
        var box = document.createElement('div');
        box.style.cssText = 'position:fixed;inset:0;z-index:10;display:flex;align-items:center;justify-content:center;background:#000a;font:16px system-ui,sans-serif;color:#eee';
        var panel = document.createElement('div');
        panel.style.cssText = 'background:#14121c;border:1px solid #ffcd5a;border-radius:10px;padding:22px;display:flex;flex-direction:column;gap:14px;max-width:90vw';
        var h = document.createElement('div');
        h.textContent = UTF8ToString(title);
        var input = document.createElement('input');
        input.type = 'file';
        input.accept = '.msacct,.txt';
        var cancel = document.createElement('button');
        cancel.textContent = UTF8ToString(cancelLabel);
        cancel.style.cssText = 'font:15px system-ui,sans-serif;padding:6px 12px;align-self:flex-end';
        panel.append(h, input, cancel);
        box.append(panel);
        document.body.append(box);
        function done(t) { box.remove(); resolve(t); }
        cancel.onclick = function() { done(null); };
        input.onchange = function() {
            var file = input.files[0];
            if (!file || file.size > 1000000) { done(null); return; }
            file.text().then(done, function() { done(null); });
        };
    });
    return text === null ? 0 : stringToNewUTF8(text);
});
#endif

std::string userFolder(const char* sub) {
#if defined(_WIN32)
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    std::string h = home ? home : ".";
    return sub ? h + "/" + sub : h;
}

bool isDir(const std::string& p) {
    std::error_code ec;
    return std::filesystem::is_directory(p, ec);
}

// Saves the file where people look for it: Documents (or the home folder).
// In the browser it is downloaded. Fills where with what to tell the player.
bool saveAccountFile(const AccountFile& f, std::string& where) {
    std::string name = "MartianSeas-" + f.account.name + ".msacct";
    std::string text = writeAccountFile(f);
#if defined(__EMSCRIPTEN__)
    msDownload(name.c_str(), text.c_str());
    where = trf("your downloads, as {0}", {name});
    return true;
#else
    std::string dir = isDir(userFolder("Documents")) ? userFolder("Documents") : userFolder(nullptr);
    std::string path = dir + "/" + name;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) { where = trf("could not write {0}", {path}); return false; }
    where = path;
    return true;
#endif
}

// Lets the player pick an export file. Returns false if they went back.
bool pickAccountFile(AccountFile& f) {
    std::string text, err;
#if defined(__EMSCRIPTEN__)
    char* got = msPickFile(tr("Choose a Martian Seas account file (.msacct)"), tr("Cancel"));
    if (!got) return false;
    text = got;
    free(got);
#else
    // Files in the usual places, newest first, then "type a path".
    std::vector<std::pair<std::filesystem::file_time_type, std::string>> found;
    std::set<std::string> seen;
    for (const char* sub : {"Documents", "Downloads", "Desktop", (const char*)nullptr}) {
        std::error_code ec;
        std::string dir = userFolder(sub);
        if (!isDir(dir)) continue;
        for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
            if (it->path().extension() != ".msacct") continue;
            std::string p = it->path().string();
            if (!seen.insert(p).second) continue;
            std::error_code e2;
            found.push_back({std::filesystem::last_write_time(it->path(), e2), p});
        }
    }
    std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.first > b.first; });
    if (found.size() > 8) found.resize(8);
    std::vector<std::string> items, notes;
    for (auto& fp : found) {
        items.push_back(std::filesystem::path(fp.second).filename().string());
        notes.push_back(std::filesystem::path(fp.second).parent_path().string());
    }
    items.push_back(tr("Type the file's path"));
    items.push_back(tr("Back"));
    int c = Menu::choose(tr("Choose an account file (.msacct)"), items, 0, notes);
    if (c < 0 || c == int(items.size()) - 1) return false;
    std::string path;
    if (c < int(found.size())) path = found[size_t(c)].second;
    else if (!Menu::ask(tr("Path of the account file"), path, false, 400) || path.empty()) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) { Menu::tell(trf("could not read {0}", {path})); return false; }
    std::stringstream ss;
    ss << in.rdbuf();
    text = ss.str();
#endif
    if (!readAccountFile(text, f, err)) { Menu::tell(err); return false; }
    return true;
}

void exportLocalAccount(Profile& prof) {
    prof.save();
    const Account* a = prof.store.get(prof.name);
    if (!a) { Menu::tell(tr("Could not read your account.")); return; }
    AccountFile f;
    f.id = randomHex(16);
    f.source = "local";
    f.account = *a;
    std::string where;
    if (saveAccountFile(f, where))
        Menu::show({tr("Account exported"), trf("Saved to {0}", {where}),
                    tr("On the other computer: Log in -> Import an account from a file."),
                    tr("It opens with the same password. Keep the file private.")});
    else
        Menu::tell(where);
}

void exportOnlineAccount(Profile& prof) {
    prof.save();
    Menu::busy(tr("Loading your stats..."));
    Stats s;
    std::string err;
    if (!prof.online.fetchStats(s, err)) { Menu::tell(err); return; }
    AccountFile f;
    f.id = randomHex(16);
    f.source = "online " + prof.online.serverLabel();
    f.account.name = prof.name;
    f.account.stats = s;
    std::string where;
    if (saveAccountFile(f, where))
        Menu::show({tr("Stats exported"), trf("Saved to {0}", {where}),
                    tr("Import it as an account on a computer that can't reach the server,"),
                    tr("or add it to an account on another online server.")});
    else
        Menu::tell(where);
}

// Logged out: the file becomes (or updates) an account on this computer, and logs in to it.
bool importAccountToComputer(Profile& prof) {
    AccountFile f;
    if (!pickAccountFile(f)) return false;
    Account in = f.account;
    const Account* here = prof.store.get(in.name);
    std::string pw, again, err;
    if (f.hasPassword()) {
        if (!Menu::ask(trf("Password of {0}", {in.name}), pw, true)) return false;
        if (!passwordMatches(in, pw)) { Menu::tell(tr("Wrong password.")); return false; }
    }
    if (here) {
        // Already on this computer: its stats are brought up to date, its password stays.
        if (!passwordMatches(*here, pw)) {
            std::string pw2;
            if (!Menu::ask(trf("Password of {0} on this computer", {here->name}), pw2, true)) return false;
            if (!passwordMatches(*here, pw2)) { Menu::tell(tr("Wrong password.")); return false; }
        }
    } else if (!f.hasPassword()) {
        // Stats of an online account: it needs a password here.
        if (!Menu::ask(trf("Pick a password for {0} on this computer", {in.name}), pw, true) ||
            !Menu::ask(tr("Type the password again"), again, true))
            return false;
        if (pw != again) { Menu::tell(tr("The passwords did not match.")); return false; }
        if (pw.size() < 4) { Menu::tell(tr("Password must be at least 4 characters.")); return false; }
        setPassword(in, pw);
    }
    if (!prof.store.importAccount(in, err)) { Menu::tell(err); return false; }
    if (prof.onlineAcct) prof.online.logout();
    prof.name = prof.store.canonicalName(in.name);
    prof.guest = false;
    prof.onlineAcct = false;
    prof.pending = Stats();
    Menu::tell(here ? trf("Updated {0} with the stats from the file.", {prof.name}) : trf("Imported {0}. Welcome back!", {prof.name}));
    return true;
}

// Logged in online: adds a file's stats to the online account, once per file.
void importFileToOnline(Profile& prof) {
    AccountFile f;
    if (!pickAccountFile(f)) return;
    std::string lname = f.account.name;
    for (auto& ch : lname) ch = char(std::tolower((unsigned char)ch));
    if (f.source == "online " + prof.online.serverLabel() && lname == prof.online.username()) {
        Menu::tell(tr("Those stats came from this account: they are already in it."));
        return;
    }
    std::string mark = prof.online.serverLabel() + "\t" + prof.online.username() + "\tfile:" + f.id;
    {
        std::ifstream in(importedPath());
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line == mark) { Menu::tell(trf("The stats of {0} were already added.", {f.account.name})); return; }
        }
    }
    if (f.hasPassword()) {
        std::string pw;
        if (!Menu::ask(trf("Password of {0}", {f.account.name}), pw, true)) return;
        if (!passwordMatches(f.account, pw)) { Menu::tell(tr("Wrong password.")); return; }
    }
    if (Menu::choose(trf("Add the stats of {0} to your online account?", {f.account.name}), {tr("Yes"), tr("No")}) != 0) return;
    prof.online.queueStats(f.account.stats);
    makeDirs(dataDir());
    std::ofstream(importedPath(), std::ios::app) << mark << "\n";
    Menu::tell(trf("Added the stats of {0} to your online account.", {f.account.name}));
}

// Log in, create an account, or play as a guest. Returns false to quit.
bool welcome(Profile& prof) {
    for (;;) {
        OnlineServer server = loadOnlineServer();
        int c = 0;
        bool useOnline = false;
        if (server.on()) {
            // Two kinds of account: kept on the online server, or kept on this computer.
            int k = Menu::choose(tr("Log in to keep your stats"),
                                 {tr("Log in online"), tr("Create an online account"), tr("Log in on this computer"),
                                  tr("Create an account on this computer"), tr("Import an account from a file"), tr("Play as guest"), tr("Back")},
                                 0,
                                 {trf("stats kept on {0}", {server.label()}), trf("stats kept on {0}", {server.label()}),
                                  tr("stats kept on this computer only"), tr("stats kept on this computer only"),
                                  tr("exported from another computer"), "", ""});
            if (k < 0 || k == 6) return false;
            if (k == 5) { forgetLogin(); prof.becomeGuest(); return true; }
            if (k == 4) {
                if (importAccountToComputer(prof)) { offerStayLoggedIn(prof); return true; }
                continue;
            }
            c = k % 2;
            useOnline = k < 2;
        } else {
            c = Menu::choose(tr("Log in to keep your stats"),
                             {tr("Log in"), tr("Create account"), tr("Import an account from a file"), tr("Play as guest"), tr("Back")}, 0,
                             {tr("accounts are kept on this computer"), tr("accounts are kept on this computer"),
                              tr("exported from another computer"), "", ""});
            if (c < 0 || c == 4) return false;
            if (c == 3) { forgetLogin(); prof.becomeGuest(); return true; }
            if (c == 2) {
                if (importAccountToComputer(prof)) { offerStayLoggedIn(prof); return true; }
                continue;
            }
        }
        std::string name, pw, pw2, err;
        if (!Menu::ask(tr(c == 0 ? "Account name" : "Pick an account name (3-12 letters, numbers, _ -)"), name)) continue;
        if (!Menu::ask(tr(useOnline && c == 1 ? "Password (at least 8 characters)" : "Password"), pw, true)) continue;
        if (c == 1) {
            if (!Menu::ask(tr("Type the password again"), pw2, true)) continue;
            if (pw != pw2) { Menu::tell(tr("The passwords did not match.")); continue; }
        }
        if (useOnline) {
            Menu::busy(trf("Connecting to {0}...", {server.label()}));
            Online::Result r = c == 0 ? prof.online.login(server, name, pw, err) : prof.online.create(server, name, pw, err);
            if (r == Online::REFUSED) { Menu::tell(err); continue; }
            if (r == Online::OK) {
                prof.name = prof.online.displayName();
                prof.guest = false;
                prof.onlineAcct = true;
                prof.pending = Stats();
                if (c == 1) {
                    Menu::tell(trf("Account created. Welcome, {0}!", {prof.name}));
                    if (prof.store.get(name) &&
                        Menu::choose(trf("This computer has an account called {0}. Add its stats to your online account?", {prof.store.canonicalName(name)}),
                                     {tr("Yes"), tr("No")}) == 0)
                        importLocalStats(prof, name);
                }
                offerStayLoggedIn(prof);
                return true;
            }
            Menu::tell(err);
            if (Menu::choose(tr("The online server can't be reached. Use an account on this computer instead?"),
                             {tr("Yes"), tr("No")}) != 0)
                continue;
        }
        if (c == 0) {
            if (!prof.store.login(name, pw, err)) { Menu::tell(err); continue; }
        } else {
            if (!prof.store.create(name, pw, err)) { Menu::tell(err); continue; }
            Menu::tell(trf("Account created. Welcome, {0}!", {name}));
        }
        if (prof.onlineAcct) prof.online.logout();
        prof.name = prof.store.canonicalName(name);
        prof.guest = false;
        prof.onlineAcct = false;
        prof.pending = Stats();
        offerStayLoggedIn(prof);
        return true;
    }
}

bool onlineAccountMenu(Profile& prof) {
    for (;;) {
        bool stay = loginRemembered(prof);
        int c = Menu::choose(trf("Account: {0} (online, {1})", {prof.name, prof.online.serverLabel()}),
                             {tr("My stats"), tr("Change password"), tr("Add stats from this computer"), tr("Log out"), tr("Delete account"),
                              opt("Stay logged in", tr(stay ? "on" : "off")), tr("Export to a file"), tr("Add stats from a file"), tr("Back")});
        if (c < 0 || c == 8) return true;
        if (c == 5) { if (stay) forgetLogin(); else rememberLogin(prof); continue; }
        if (c == 6) { exportOnlineAccount(prof); continue; }
        if (c == 7) { importFileToOnline(prof); continue; }
        std::string err;
        if (c == 0) {
            prof.save();
            Menu::busy(tr("Loading your stats..."));
            Stats s;
            if (!prof.online.fetchStats(s, err)) { Menu::tell(err); continue; }
            showStats(prof.name, s);
        } else if (c == 1) {
            std::string oldPw, newPw, again;
            if (!Menu::ask(tr("Current password"), oldPw, true) || !Menu::ask(tr("New password"), newPw, true) ||
                !Menu::ask(tr("New password again"), again, true))
                continue;
            if (newPw != again) { Menu::tell(tr("The new passwords did not match.")); continue; }
            Menu::busy(tr("Saving..."));
            Menu::tell(prof.online.changePassword(oldPw, newPw, err) ? std::string(tr("Password changed.")) : err);
        } else if (c == 2) {
            importLocalStats(prof, "");
        } else if (c == 3) {
            prof.save();
            forgetLogin();
            Menu::busy(tr("Saving..."));
            return false;
        } else if (c == 4) {
            std::string pw;
            if (!Menu::ask(trf("Type your password to delete {0} for good", {prof.name}), pw, true)) continue;
            Menu::busy(tr("Deleting..."));
            if (!prof.online.remove(pw, err)) { Menu::tell(err); continue; }
            forgetLogin();
            prof.pending = Stats();
            Menu::tell(tr("Account deleted."));
            return false;
        }
    }
}

// Returns false when the player logged out (or deleted the account).
bool accountMenu(Profile& prof) {
    if (prof.guest) {
        int c = Menu::choose(tr("Playing as a guest - nothing is saved"), {tr("Log in or create an account"), tr("Back")});
        return c != 0;
    }
    if (prof.onlineAcct) return onlineAccountMenu(prof);
    for (;;) {
        bool stay = loginRemembered(prof);
        int c = Menu::choose(trf("Account: {0}", {prof.name}), {tr("My stats"), tr("Change password"), tr("Log out"), tr("Delete account"),
                                                               opt("Stay logged in", tr(stay ? "on" : "off")), tr("Export to a file"), tr("Back")});
        if (c < 0 || c == 6) return true;
        if (c == 4) { if (stay) forgetLogin(); else rememberLogin(prof); continue; }
        if (c == 5) { exportLocalAccount(prof); continue; }
        std::string err;
        if (c == 0) {
            prof.save();
            const Account* a = prof.store.get(prof.name);
            if (!a) { Menu::tell(tr("Could not read your account.")); continue; }
            showStats(a->name, a->stats);
        } else if (c == 1) {
            std::string oldPw, newPw, again;
            if (!Menu::ask(tr("Current password"), oldPw, true) || !Menu::ask(tr("New password"), newPw, true) ||
                !Menu::ask(tr("New password again"), again, true))
                continue;
            if (newPw != again) { Menu::tell(tr("The new passwords did not match.")); continue; }
            bool ok = prof.store.changePassword(prof.name, oldPw, newPw, err);
            if (ok && stay) rememberLogin(prof);  // the old proof ends with the old password
            Menu::tell(ok ? std::string(tr("Password changed.")) : err);
        } else if (c == 2) {
            prof.save();
            forgetLogin();
            return false;
        } else if (c == 3) {
            std::string pw;
            if (!Menu::ask(trf("Type your password to delete {0} for good", {prof.name}), pw, true)) continue;
            if (!prof.store.remove(prof.name, pw, err)) { Menu::tell(err); continue; }
            forgetLogin();
            prof.pending = Stats();
            Menu::tell(tr("Account deleted."));
            return false;
        }
    }
}

void onlineServerMenu() {
    OnlineServer s = loadOnlineServer();
    std::string addr = s.on() ? s.label() : "";
    if (!Menu::ask(tr("Online server: like https://game.example.com, or 192.168.1.20:7350 at home (empty: off)"), addr, false, 200)) return;
    OnlineServer n = s;
    std::string err;
    if (!parseServerAddress(addr, n, err)) { Menu::tell(err); return; }
    if (n.on()) {
        std::string key = n.key;
        if (!Menu::ask(tr("Server key (the server's socket.server_key)"), key)) return;
        n.key = key.empty() ? "defaultkey" : key;
    }
    if (n.on()) {
        Menu::busy(trf("Connecting to {0}...", {n.label()}));
        if (!checkOnlineServer(n, err) &&
            Menu::choose(err, {tr("Use it anyway"), tr("Back")}, 1, {tr("for a server that is not running yet"), ""}) != 0)
            return;
    }
    if (!saveOnlineServer(n, err)) { Menu::tell(err); return; }
    Menu::tell(n.on() ? trf("Online accounts now use {0}. Log in to use them.", {n.label()}) : std::string(tr("Online accounts are off.")));
}

void settingsMenu() {
    int sel = 0;
    for (;;) {
        std::vector<std::string> items = {
            opt("Language", langName(gLang)),
            opt("Graphics", qualityName()),
            opt("Auto quality", onOff(settings.autoQuality)),
            opt("Camera on foot", camName(settings.camMode)),
            opt("Camera in space", spaceCamName(settings.spaceCam)),
            opt("Mouse speed", std::to_string(int(settings.sensitivity * 4000 + 0.5f))),
            opt("Invert mouse", onOff(settings.invertY)),
            opt("Fullscreen", onOff(IsWindowFullscreen() || IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE))),
            opt("Show FPS", onOff(settings.showFps)),
            opt("Touch controls", touch::modeName(touch::mode)),
            opt("Doomsday rocket", tr(settings.doom == 0 ? "never" : settings.doom == 1 ? "sometimes" : "often")),
            tr("Chat and voice"),
            opt("Online server", [] {
                OnlineServer o = loadOnlineServer();
                return o.on() ? o.label() : std::string(tr("off"));
            }()),
            tr("Back"),
        };
        if (kWebDemo) items.erase(items.begin() + 11, items.begin() + 13);  // no multiplayer in the browser demo
        int c = Menu::choose(tr("Settings"), items, kWebDemo && sel >= 11 ? sel - 2 : sel);
        if (kWebDemo && c >= 11) c += 2;
        if (c < 0 || c == 13) return;
        sel = c;
        switch (c) {
            case 0: languageMenu(); break;
            case 1: gfx.ssaa = gfx.ssaa >= 2 ? 1.0f : gfx.ssaa >= 1.5f ? 2.0f : 1.5f; settings.autoQuality = false; break;
            case 2: settings.autoQuality = !settings.autoQuality; break;
            case 3: settings.camMode = (settings.camMode + 1) % CAM_COUNT; break;
            case 4: settings.spaceCam = (settings.spaceCam + 1) % SCAM_COUNT; break;
            case 5: settings.sensitivity = settings.sensitivity >= 0.005f ? 0.00125f : settings.sensitivity + 0.00125f; break;
            case 6: settings.invertY = !settings.invertY; break;
            case 7: ToggleBorderlessWindowed(); break;
            case 8: settings.showFps = !settings.showFps; break;
            case 9: touch::mode = (touch::mode + 1) % touch::MODE_COUNT; break;
            case 10: settings.doom = (settings.doom + 1) % 3; break;
            case 11: chatAndVoiceMenu(); break;
            case 12: onlineServerMenu(); break;
        }
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Start screen: the logo and every option on one screen
// ---------------------------------------------------------------------------
enum class Start { FFA, TDM, LMS, Host, Join, Mars, Space, Account, Settings, Language, Quit };

struct StartTile {
    std::string title, sub;
    Start act;
    Color accent;
};

Start startScreen(const Profile& prof, int& sel) {
    std::vector<std::pair<std::string, std::vector<StartTile>>> rows = {
        {tr("BATTLE THE BOTS"),
         {{tr("Free For All"), tr("first to 15 kills"), Start::FFA, {240, 150, 60, 255}},
          {tr("Team Deathmatch"), tr("Ares vs. Olympus, first to 30"), Start::TDM, {230, 90, 70, 255}},
          {tr("Last Man Standing"), tr("3 lives, last one wins"), Start::LMS, {200, 110, 230, 255}}}},
        {tr("MULTIPLAYER"),
         {{tr("Host a game"), tr("friends join, bots fill the rest"), Start::Host, {120, 190, 235, 255}},
          {tr("Join a game"), tr("connect to a host"), Start::Join, {90, 160, 230, 255}}}},
        {tr("EXPLORE"),
         {{tr("Explore Mars"), tr("landmarks, day and night"), Start::Mars, {230, 120, 60, 255}},
          {tr("Explore Space"), tr("planets, moons, a black hole"), Start::Space, {150, 120, 240, 255}}}},
        {"",
         {{tr(prof.guest ? "Log in" : "Account"), prof.guest ? std::string(tr("guest now: log in to save stats")) : trf(prof.onlineAcct ? "signed in online as {0}" : "signed in as {0}", {prof.name}),
           Start::Account, {100, 225, 120, 255}},
          {tr("Settings"), tr("graphics, cameras, mouse"), Start::Settings, {170, 165, 175, 255}},
          {tr("Language"), langName(gLang), Start::Language, {240, 200, 90, 255}},
          {tr("Quit"), tr("back to Earth"), Start::Quit, {255, 95, 75, 255}}}},
    };
    if (kWebDemo) {  // the browser demo: no multiplayer, and the tab is closed instead of quitting
        rows.erase(rows.begin() + 1);
        rows.back().second.pop_back();
    }
    // flatten for selection
    std::vector<std::pair<int, int>> idx;
    for (int r = 0; r < int(rows.size()); ++r)
        for (int c = 0; c < int(rows[size_t(r)].second.size()); ++c) idx.push_back({r, c});
    sel = std::clamp(sel, 0, int(idx.size()) - 1);
    gBack->start = true;
    EnableCursor();
    freshFrame();
    struct Restore { ~Restore() { gBack->start = false; } } restore;
    const float rowW = 1260, tileH = 92, gap = 18;
    while (!closing()) {
        int r = idx[size_t(sel)].first, c = idx[size_t(sel)].second;
        auto pick = [&](int rr, int cc) {
            int n = int(rows[size_t(rr)].second.size());
            cc = std::clamp(cc, 0, n - 1);
            for (size_t i = 0; i < idx.size(); ++i)
                if (idx[i].first == rr && idx[i].second == cc) sel = int(i);
        };
        auto colFor = [&](int from, int to) {  // keep roughly the same horizontal spot when changing rows
            float f = (c + 0.5f) / rows[size_t(from)].second.size();
            return int(f * rows[size_t(to)].second.size());
        };
        int nr = int(rows.size());
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) pick((r + nr - 1) % nr, colFor(r, (r + nr - 1) % nr));
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) pick((r + 1) % nr, colFor(r, (r + 1) % nr));
        if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) sel = (sel + int(idx.size()) - 1) % int(idx.size());
        if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) sel = (sel + 1) % int(idx.size());
        r = idx[size_t(sel)].first; c = idx[size_t(sel)].second;
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_KP_ENTER)) return rows[size_t(r)].second[size_t(c)].act;

        gBack->draw();
        float t = gBack->time;
        float W = RW(), x0 = W / 2 - rowW / 2;
        drawLogo(W / 2, 46, 1.0f, t, true);
        float y = 340;
        bool clicked = false;
        Start clickedAct = Start::Quit;
        for (int rr = 0; rr < nr; ++rr) {
            const auto& row = rows[size_t(rr)];
            if (!row.first.empty()) gfx.text(row.first, x0 + 4, y, 20, kDim, true);
            y += 30;
            int n = int(row.second.size());
            float tw = (rowW - gap * (n - 1)) / n;
            for (int cc = 0; cc < n; ++cc) {
                const StartTile& tile = row.second[size_t(cc)];
                float tx = x0 + cc * (tw + gap);
                bool hover = mouseIn(tx, y, tw, tileH);
                if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) pick(rr, cc);
                if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { clicked = true; clickedAct = tile.act; }
                bool on = idx[size_t(sel)].first == rr && idx[size_t(sel)].second == cc;
                float pulse = 0.5f + 0.5f * std::sin(t * 4);
                rect(tx, y, tw, tileH, on ? Color{40, 28, 30, 225} : Color{16, 11, 15, 200});
                if (on) rect(tx, y, tw, tileH, fade(tile.accent, 0.10f + 0.06f * pulse));
                rect(tx, y, 6, tileH, tile.accent);
                frame(tx, y, tw, tileH, on ? kGold : Color{255, 255, 255, 28}, on ? 2.5f : 1.5f);
                gfx.text(tile.title, tx + 26, y + 14, fitSize(tile.title, 32, tw - 40, true), on ? kGold : kText, true);
                gfx.text(tile.sub, tx + 27, y + 56, fitSize(tile.sub, 20, tw - 40), on ? kText : kDim);
            }
            y += tileH + gap + 6;
        }
        // footer
        std::string who = prof.guest ? std::string(tr("Playing as a guest")) : trf(prof.onlineAcct ? "Signed in online as {0}" : "Signed in as {0}", {prof.name});
        gfx.text(who, 40, 1080 - 56, 22, prof.guest ? kDim : kGood);
        gfx.textCentered(tr("Arrows or mouse to choose    Enter to start"), W / 2, 1080 - 56, 22, kDim);
#ifdef MARTIAN_SEAS_VULKAN
        std::string ver = "C++ / Vulkan build";
#else
        std::string ver = "C++ / raylib build";
#endif
        gfx.text(ver, W - 40 - gfx.textWidth(ver, 20), 1080 - 54, 20, {120, 115, 125, 255});
        EndDrawing();
        if (clicked) return clickedAct;
    }
    return Start::Quit;
}

int runGame(const std::string& ownerAccount) {
    loadLanguage();
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1280, 720, "Martian Seas");
    if (!IsWindowReady()) return 1;
    SetWindowMinSize(640, 360);
    SetExitKey(KEY_NULL);  // Esc opens the menu instead of quitting
#if !defined(__EMSCRIPTEN__)  // in a browser the page sizes the game
    {
        int m = GetCurrentMonitor();
        int mw = GetMonitorWidth(m), mh = GetMonitorHeight(m);
        if (mw >= 1920 && mh >= 1080 + 80) SetWindowSize(1920, 1080);
        else if (mw > 0 && mh > 0) SetWindowSize(int(mw * 0.85f), int(mw * 0.85f * 9 / 16));
        if (mw > 0) SetWindowPosition((mw - GetScreenWidth()) / 2, std::max(30, (mh - GetScreenHeight()) / 2));
    }
    SetTargetFPS(240);
#endif
    if (!gfx.init()) { CloseWindow(); return 1; }
#if !defined(__APPLE__) && !defined(__EMSCRIPTEN__)
    // The title bar and taskbar icon. (On macOS the app bundle's icon is used.)
    {
        Image icon = LoadImage(gfx.assetPath("icon/martian_seas.png").c_str());
        if (icon.data) {
            SetWindowIcon(icon);
            UnloadImage(icon);
        }
    }
#endif

    {
        Backdrop back;
        gBack = &back;
        AccountStore store;
        Online online;
        Profile prof(store, online);
        prof.ownerAccount = ownerAccount;
        autoLogin(prof);  // "Stay logged in"
        std::string host = "127.0.0.1";
        std::string portStr = std::to_string(kDefaultPort);
        const std::vector<std::string> modes = {modeName(Mode::FFA), modeName(Mode::TDM), modeName(Mode::LMS)};

        {
            Next next = Next::Menu;
            int sel = 0;
            // For testing: MARTIAN_SEAS_START=mars|space|ffa|moon|rocky|ice|lava|ocean jumps straight in.
            if (const char* st = std::getenv("MARTIAN_SEAS_START")) {
                std::string a = st;
                Where wh = randomWhere();
                int style = a == "moon" ? GLOBE_MOON : a == "rocky" ? STYLE_ROCKY : a == "ice" ? STYLE_ICE : a == "lava" ? STYLE_LAVA
                          : a == "ocean" ? STYLE_OCEAN : GLOBE_MARS - 1;
                if (a == "space") next = runSpace(prof, true);
                else if (a == "ffa") next = runLocal(Mode::FFA, prof, -1, "", wh);
                else if (a == "mars") next = runLocal(Mode::Explore, prof, -1, "", wh);
                else if (style >= GLOBE_MARS) {
                    wh.globe = style == GLOBE_MOON ? Globe{GLOBE_MOON, 11, "Phobos"} : randomGlobe(style);
                    next = runLocal(Mode::Explore, prof, -1, "", wh);
                }
            }
            while (!gQuit) {
                if (next == Next::ToSpace) { next = runSpace(prof); continue; }
                if (next == Next::ToMars) {
                    next = runLocal(Mode::Explore, prof, -1, trf("Touchdown on {0}!", {gTrip.landing.globe.name}), gTrip.landing);
                    continue;
                }
                Start act = startScreen(prof, sel);
                if (gQuit) break;
                Where wh;
                switch (act) {
                    case Start::FFA: case Start::TDM: case Start::LMS: {
                        Mode m = act == Start::FFA ? Mode::FFA : act == Start::TDM ? Mode::TDM : Mode::LMS;
                        gTrip = Trip{};
                        if (pickWhere(wh)) next = runLocal(m, prof, -1, "", wh);
                        break;
                    }
                    case Start::Host: case Start::Join: {
                        if (prof.guest) {  // guests pick a name for the match; accounts use their own
                            std::string n = prof.name;
                            if (!Menu::ask(tr("Your name in this game"), n)) break;
                            prof.name = sanitizeName(n);
                        }
                        if (act == Start::Host) {
                            int m = Menu::choose(tr("Host - pick a mode"), modes);
                            if (m < 0 || !pickWhere(wh) || !Menu::ask(tr("Port"), portStr)) break;
                            next = runLocal(Mode(m), prof, std::atoi(portStr.c_str()), "", wh);
                        } else {
                            if (!Menu::ask(tr("Host address"), host) || !Menu::ask(tr("Port"), portStr)) break;
                            next = runJoin(host, std::atoi(portStr.c_str()), prof);
                        }
                        break;
                    }
                    case Start::Mars:
                        gTrip = Trip{};
                        if (pickWhere(wh)) next = runLocal(Mode::Explore, prof, -1, "", wh);
                        break;
                    case Start::Space: next = runSpace(prof, true); break;
                    case Start::Account:
                        if (prof.guest) welcome(prof);
                        else if (!accountMenu(prof)) prof.becomeGuest();
                        break;
                    case Start::Settings: settingsMenu(); break;
                    case Start::Language: languageMenu(); break;
                    case Start::Quit: gQuit = true; break;
                }
            }
        }
        prof.save();
        if (prof.onlineAcct && loginRemembered(prof)) rememberLogin(prof);  // keep the newest session token
        gBack = nullptr;
    }
    gfx.unload();
    CloseWindow();
    return 0;
}
