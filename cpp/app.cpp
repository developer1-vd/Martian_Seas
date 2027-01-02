// Martian Seas: the window, menus, HUD and the game loop for every mode.
#include <algorithm>
#include <ctime>
#include <deque>
#include <map>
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
#include <atomic>
#include <fstream>
#include <thread>
#include <tuple>
#include <sstream>
#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif

#include "i18n.hpp"
#include "accounts.hpp"
#include "addons.hpp"

#ifndef MARTIAN_SEAS_VERSION
#define MARTIAN_SEAS_VERSION "dev"
#endif
static const char* const kGameVersion = MARTIAN_SEAS_VERSION;
#include "game.hpp"
#include "gfx.hpp"
#include "models.hpp"
#include "net.hpp"
#include "online.hpp"
#include "censor.hpp"
#include "voice.hpp"
#include "sfx.hpp"
#include "gunlook.hpp"
#include "mesh.hpp"
#include "crash.hpp"
#include "json.hpp"
#include <csignal>
#include "rlgl.h"
#include "touch.hpp"
#include "scene.hpp"
#include "space.hpp"
#include "world.hpp"
#include "shop.hpp"
#include "pad.hpp"
#include "protected/integrity.hpp"

// Every screen reads keys through these, so a controller works them too (pad.hpp).
#define IsKeyPressed msKeyPressed
#define IsKeyDown msKeyDown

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
    float sfxVolume = 0.7f;    // gun shots, 0..2
    int doom = 1;              // doomsday rocket: 0 never, 1 sometimes, 2 often
    int paradox = 1;           // time paradoxes: the same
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

// While a surface match's pause menu is open: draws the match (its 3D, no HUD)
// for the menus to sit on, blurred; set by drawSurfaceFrame.
std::function<void(float dt)> gGameBack;
std::function<void()> gOverlay;  // drawn over a surface frame, under the FPS corner (the tutorial's card)
bool gGameBackOn = false;
double gGameBackT0 = 0;

struct Backdrop {
    Space space{7};
    SpaceView view;
    float time = 0;
    bool start = false;  // the start screen draws its own big logo
    void draw() {
        float dt = std::min(0.05f, GetFrameTime());
        time += dt;
        if (gGameBackOn && gGameBack) {
            gGameBack(dt);
            float t = float(GetTime() - gGameBackT0);
            gfx.menuBlur = 1 - std::pow(1 - std::clamp(t / 0.3f, 0.0f, 1.0f), 3.0f);  // eases in
            BeginDrawing();
            ClearBackground(BLACK);
            gfx.present();
            gfx.menuBlur = 0;
            int sw = GetScreenWidth(), sh = GetScreenHeight();
            DrawRectangleGradientH(0, 0, int(sw * 0.55f), sh, {5, 3, 8, 150}, {5, 3, 8, 0});
            return;
        }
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

// Quick clicks. raylib sees a click only if the button is still down when the
// next frame starts, so a click pressed and released within one frame (common
// when frames are slow, as in a browser) was lost. This sits in front of
// raylib's mouse-button handler and holds such a release back one frame, so
// every click shows up as pressed for at least one frame.
extern "C" {
typedef struct GLFWwindow GLFWwindow;
typedef void (*GLFWmousebuttonfun)(GLFWwindow*, int, int, int);
GLFWmousebuttonfun glfwSetMouseButtonCallback(GLFWwindow*, GLFWmousebuttonfun);
GLFWwindow* glfwGetCurrentContext(void);
#if !defined(__EMSCRIPTEN__)
void glfwGetCursorPos(GLFWwindow*, double*, double*);
void glfwGetWindowPos(GLFWwindow*, int*, int*);
// for fullscreen (values from glfw3.h)
typedef struct GLFWmonitor GLFWmonitor;
typedef struct GLFWvidmode { int width, height, redBits, greenBits, blueBits, refreshRate; } GLFWvidmode;
GLFWmonitor* glfwGetWindowMonitor(GLFWwindow*);
GLFWmonitor** glfwGetMonitors(int*);
const GLFWvidmode* glfwGetVideoMode(GLFWmonitor*);
void glfwSetWindowMonitor(GLFWwindow*, GLFWmonitor*, int, int, int, int, int);
void glfwGetWindowSize(GLFWwindow*, int*, int*);
int glfwGetWindowAttrib(GLFWwindow*, int);
void glfwSetWindowAttrib(GLFWwindow*, int, int);
void glfwRestoreWindow(GLFWwindow*);
void glfwMaximizeWindow(GLFWwindow*);
void glfwSwapInterval(int);
#define GLFW_DONT_CARE -1
#define GLFW_FALSE 0
#define GLFW_AUTO_ICONIFY 0x00020006
#define GLFW_MAXIMIZED 0x00020008
#endif
}
namespace clicks {
GLFWmousebuttonfun inner = nullptr;
GLFWwindow* win = nullptr;
bool tried = false;
unsigned frame = 1;                         // counts finished frames
unsigned pressedIn[8]{}, releaseFrom[8]{};  // when the button went down; a held-back release (0: none)
void onButton(GLFWwindow* w, int b, int action, int mods) {
    if (b < 0 || b >= 8) { inner(w, b, action, mods); return; }
    if (action == 1) {  // down
        if (releaseFrom[b]) { inner(w, b, 0, mods); releaseFrom[b] = 0; }
        pressedIn[b] = frame;
        inner(w, b, action, mods);
    } else if (action == 0 && pressedIn[b] == frame) {
        releaseFrom[b] = frame;  // no frame has seen it down yet: let it go after the next one
    } else {
        inner(w, b, action, mods);
    }
}
// After each frame (and its input polling).
void afterFrame() {
    if (!tried) {  // the OpenGL and browser builds; the Vulkan build does this in its own input code
        tried = true;
        win = glfwGetCurrentContext();
        if (win) {
            inner = glfwSetMouseButtonCallback(win, onButton);
            if (!inner) { glfwSetMouseButtonCallback(win, nullptr); win = nullptr; }
        }
    }
    if (win)
        for (int b = 0; b < 8; ++b)
            if (releaseFrom[b] && releaseFrom[b] < frame) { inner(win, b, 0, 0); releaseFrom[b] = 0; }
    ++frame;
}
}  // namespace clicks

// ---------------------------------------------------------------------------
// The game's own window bar. The system's title bar is switched off and this
// one is drawn on top of every screen instead: drag it to move the window,
// double-click it to maximize, and use its fullscreen, minimize, maximize and
// close buttons. The window's edges still resize it. It hides while the mouse
// is captured (in a match) and in fullscreen. Settings -> Window bar switches
// back to the system's bar (kept in window.txt in the data folder).
// ---------------------------------------------------------------------------
namespace winbar {
#if defined(__EMSCRIPTEN__)
constexpr bool kDesktop = false;  // in a browser the page is the window
#else
constexpr bool kDesktop = true;
#endif
bool own = true;     // the game's bar (false: the system's)
bool loaded = false;
enum { NONE, MOVE, SIZE, BUTTON };
int mode = NONE, edges = 0, pressedBtn = -1, cursorNow = MOUSE_CURSOR_DEFAULT;
Vector2 grab{}, startPos{};
float grabFrac = 0, grabY = 0;
int startW = 0, startH = 0;
double lastClick = -1;
enum { B_CLOSE, B_MAX, B_MIN, B_FULL, B_COUNT };

std::string file() { return dataDir() + "/window.txt"; }
void load() {
    loaded = true;
    std::ifstream f(file());
    std::string line;
    while (std::getline(f, line))
        if (line == "bar=system") own = false;
        else if (line == "bar=game") own = true;
}
void setOwn(bool on) {
    own = on;
    std::ofstream f(file());
    f << (on ? "bar=game" : "bar=system") << "\n";
}
bool fullscreen() {
#if !defined(__EMSCRIPTEN__)
    if (GLFWwindow* w = (GLFWwindow*)GetWindowHandle(); w && glfwGetWindowMonitor(w)) return true;
#endif
    return IsWindowFullscreen() || IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);
}
// Fullscreen on and off (the bar's button, F11 and the menus). On the desktop the
// window is handed to the screen it is on, at that screen's own resolution, as
// the system's own fullscreen. (raylib's borderless mode only moved and resized
// the window, which Wayland refuses and desktop panels stay on top of.)
struct { int x = 0, y = 0, w = 1280, h = 720; bool max = false; } before;
void toggleFullscreen() {
#if defined(__EMSCRIPTEN__)
    ToggleBorderlessWindowed();
#else
    GLFWwindow* w = (GLFWwindow*)GetWindowHandle();
    if (!w) return;
    if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE)) { ToggleBorderlessWindowed(); return; }
    if (glfwGetWindowMonitor(w)) {  // back to the window it was
        glfwSetWindowMonitor(w, nullptr, before.x, before.y, before.w, before.h, GLFW_DONT_CARE);
        if (before.max) glfwMaximizeWindow(w);
    } else {
        int count = 0, at = GetCurrentMonitor();
        GLFWmonitor** mons = glfwGetMonitors(&count);
        if (count <= 0) return;
        GLFWmonitor* mon = mons[at >= 0 && at < count ? at : 0];
        const GLFWvidmode* mode = glfwGetVideoMode(mon);
        if (!mode) return;
        before.max = glfwGetWindowAttrib(w, GLFW_MAXIMIZED);
        if (before.max) glfwRestoreWindow(w);
        glfwGetWindowPos(w, &before.x, &before.y);
        glfwGetWindowSize(w, &before.w, &before.h);
        glfwSetWindowAttrib(w, GLFW_AUTO_ICONIFY, GLFW_FALSE);  // alt-tab away without minimizing
        glfwSetWindowMonitor(w, mon, 0, 0, mode->width, mode->height, mode->refreshRate);
    }
    if (IsWindowState(FLAG_VSYNC_HINT)) glfwSwapInterval(1);
#endif
}
// The bar's height in pixels.
float height() { return std::max(26.0f, std::round(38 * K())); }
bool shown() { return kDesktop && own && loaded && !fullscreen() && !IsCursorHidden() && GetScreenHeight() > 0; }
// The mouse on the whole screen. Asked of the system right now: raylib's mouse
// position is from the last input event, measured from where the window was
// then, so a window being dragged would chase it and overshoot.
Vector2 globalMouse() {
#if !defined(__EMSCRIPTEN__)
    if (GLFWwindow* w = (GLFWwindow*)GetWindowHandle()) {
        int wx = 0, wy = 0;
        double mx = 0, my = 0;
        glfwGetWindowPos(w, &wx, &wy);
        glfwGetCursorPos(w, &mx, &my);
        return {float(wx + mx), float(wy + my)};
    }
#endif
    Vector2 w = GetWindowPosition(), m = GetMousePosition();
    return {w.x + m.x, w.y + m.y};
}
Rectangle button(int b) {
    float h = height(), w = std::round(h * 1.45f);
    return {GetScreenWidth() - w * (b + 1), 0, w, h};
}
void setCursor(int c) {
    if (c == cursorNow) return;
    cursorNow = c;
    SetMouseCursor(c);
}
void toggleMax() { if (IsWindowMaximized()) RestoreWindow(); else MaximizeWindow(); }
void drawIcon(int b, Rectangle r, Color c) {
    float cx = r.x + r.width / 2, cy = r.y + r.height / 2, s = std::round(r.height * 0.15f), th = std::max(1.0f, std::round(r.height / 26));
    auto line = [&](float x1, float y1, float x2, float y2) { DrawLineEx({x1, y1}, {x2, y2}, th, c); };
    auto box = [&](float x, float y, float w, float h) { DrawRectangleLinesEx({x, y, w, h}, th, c); };
    switch (b) {
        case B_CLOSE: line(cx - s, cy - s, cx + s, cy + s); line(cx - s, cy + s, cx + s, cy - s); break;
        case B_MIN: line(cx - s, cy, cx + s, cy); break;
        case B_MAX:
            if (IsWindowMaximized()) {
                float q = std::round(s * 0.5f);
                box(cx - s, cy - s + q, 2 * s - q, 2 * s - q);
                line(cx - s + q, cy - s, cx + s, cy - s);
                line(cx + s, cy - s, cx + s, cy + s - q);
            } else {
                box(cx - s, cy - s, 2 * s, 2 * s);
            }
            break;
        case B_FULL: {
            float k = std::round(s * 0.7f);
            for (int sx : {-1, 1})
                for (int sy : {-1, 1}) {
                    float x = cx + sx * s, y = cy + sy * s;
                    line(x, y, x - sx * k, y);
                    line(x, y, x, y - sy * k);
                }
            break;
        }
    }
}
// Which window edges (1 left, 2 right, 4 top, 8 bottom) the mouse is on.
int edgesAt(Vector2 m) {
    if (IsWindowMaximized()) return 0;
    float g = std::max(5.0f, std::round(7 * K()));
    int e = 0;
    if (m.x < g) e |= 1;
    if (m.x >= GetScreenWidth() - g) e |= 2;
    if (m.y < g * 0.6f) e |= 4;
    if (m.y >= GetScreenHeight() - g) e |= 8;
    return e;
}
int cursorFor(int e) {
    if ((e & 5) == 5 || (e & 10) == 10) return MOUSE_CURSOR_RESIZE_NWSE;
    if ((e & 6) == 6 || (e & 9) == 9) return MOUSE_CURSOR_RESIZE_NESW;
    if (e & 3) return MOUSE_CURSOR_RESIZE_EW;
    if (e & 12) return MOUSE_CURSOR_RESIZE_NS;
    return MOUSE_CURSOR_DEFAULT;
}

// Once a frame, just before it is shown.
void frame() {
    if (!kDesktop) return;
    if (!loaded) {
        load();
        if (const char* e = getenv("MARTIAN_SEAS_FULLSCREEN"); e && *e == '1') toggleFullscreen();  // for testing
    }
    // The system's bar off while the game's is in use (leaving fullscreen turns it back on).
    if (!fullscreen()) {
        if (own && !IsWindowState(FLAG_WINDOW_UNDECORATED)) SetWindowState(FLAG_WINDOW_UNDECORATED);
        if (!own && IsWindowState(FLAG_WINDOW_UNDECORATED)) ClearWindowState(FLAG_WINDOW_UNDECORATED);
    }
    if (!shown()) {
        mode = NONE;
        pressedBtn = -1;
        if (!IsCursorHidden()) setCursor(MOUSE_CURSOR_DEFAULT);
        return;
    }
    Vector2 m = GetMousePosition();
    float h = height();
    int W = GetScreenWidth();
    bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT), pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    int hover = -1;
    for (int b = 0; b < B_COUNT; ++b)
        if (Rectangle r = button(b); m.x >= r.x && m.x < r.x + r.width && m.y >= r.y && m.y < r.y + r.height) hover = b;
    int e = hover < 0 ? edgesAt(m) : 0;

    // Start a move, a resize or a button press.
    if (pressed && mode == NONE) {
        if (e) {
            mode = SIZE, edges = e, grab = globalMouse(), startPos = GetWindowPosition();
            startW = W, startH = GetScreenHeight();
        } else if (hover >= 0) {
            mode = BUTTON, pressedBtn = hover;
        } else if (m.y < h) {
            if (GetTime() - lastClick < 0.35) { toggleMax(); lastClick = -1; }
            else {
                lastClick = GetTime();
                mode = MOVE, grab = globalMouse(), grabFrac = m.x / std::max(1, W), grabY = m.y;
            }
        }
    }
    if (mode == MOVE) {
        Vector2 g = globalMouse();
        if (!down) mode = NONE;
        else if (std::fabs(g.x - grab.x) + std::fabs(g.y - grab.y) > 3) {
            if (IsWindowMaximized()) RestoreWindow();  // dragging a maximized window off its spot
            SetWindowPosition(int(g.x - grabFrac * GetScreenWidth()), int(g.y - grabY));
        }
    } else if (mode == SIZE) {
        if (!down) mode = NONE;
        else {
            Vector2 g = globalMouse();
            float dx = g.x - grab.x, dy = g.y - grab.y;
            int w = startW, hh = startH, x = int(startPos.x), y = int(startPos.y);
            if (edges & 2) w = startW + int(dx);
            if (edges & 8) hh = startH + int(dy);
            if (edges & 1) w = startW - int(dx);
            if (edges & 4) hh = startH - int(dy);
            w = std::max(w, 640), hh = std::max(hh, 360);
            if (edges & 1) x = int(startPos.x) + startW - w;
            if (edges & 4) y = int(startPos.y) + startH - hh;
            if (w != W || hh != GetScreenHeight()) SetWindowSize(w, hh);
            if (edges & 5) SetWindowPosition(x, y);
        }
    } else if (mode == BUTTON && !down) {
        int b = pressedBtn;
        mode = NONE, pressedBtn = -1;
        if (b == hover) switch (b) {
            case B_CLOSE: gQuit = true; break;
            case B_MAX: toggleMax(); break;
            case B_MIN: MinimizeWindow(); break;
            case B_FULL: toggleFullscreen(); return;
        }
    }
    setCursor(cursorFor(mode == SIZE ? edges : mode == NONE ? e : 0));

    // Draw: a dark strip with a thin orange line under it, the name on the left, the buttons on the right.
    Color accent{232, 93, 52, 255};
    DrawRectangleGradientV(0, 0, W, int(h), Color{8, 6, 12, 235}, Color{14, 10, 18, 215});
    DrawRectangle(0, int(h) - 1, W, 1, Color{accent.r, accent.g, accent.b, 90});
    float k = K(), pad = std::round(h * 0.42f), r = std::round(h * 0.2f);
    DrawCircleV({pad + r, h / 2}, r, accent);
    DrawCircleV({pad + r * 0.75f, h / 2 - r * 0.3f}, r * 0.35f, Color{255, 190, 150, 120});
    float ts = h * 0.46f / k;
    gfx.textFace(gfx.FACE_COND_BOLD, "MARTIAN SEAS", (pad + r * 2 + h * 0.35f) / k, (h / 2) / k - ts * 0.56f, ts, Color{236, 228, 218, 235}, 0.16f);
    for (int b = 0; b < B_COUNT; ++b) {
        Rectangle br = button(b);
        bool hot = hover == b && (mode == NONE || pressedBtn == b), held = pressedBtn == b && hover == b;
        if (hot) DrawRectangleRec(br, b == B_CLOSE ? Color{210, 48, 38, (unsigned char)(held ? 255 : 225)} : Color{255, 255, 255, (unsigned char)(held ? 46 : 26)});
        drawIcon(b, br, hot && b == B_CLOSE ? WHITE : Color{226, 218, 210, (unsigned char)(hot ? 255 : 190)});
    }
}
}  // namespace winbar
#define EndDrawing() (winbar::frame(), msEndDrawing(), clicks::afterFrame())  // (msEndDrawing also reads the controller)

// Mouse look. In a browser with the pointer locked, raylib counts only the last
// mouse movement of each frame and drops the rest, so turning felt slow and
// uneven. There the page adds up every movement instead.
#if defined(__EMSCRIPTEN__)
EM_JS(void, webLookInstall, (), {
    if (Module.msLook) return;
    Module.msLook = {x: 0, y: 0};
    document.addEventListener('mousemove', function(e) {
        if (!document.pointerLockElement) return;
        Module.msLook.x += e.movementX; Module.msLook.y += e.movementY;
    }, {capture: true, passive: true});
});
EM_JS(double, webLookTake, (int axis), {
    var l = Module.msLook; if (!l) return 0;
    var v = axis ? l.y : l.x;
    if (axis) l.y = 0; else l.x = 0;
    return v;
});
#endif
// How far the mouse moved this frame, for turning the camera.
Vector2 mouseLookDelta();
Vector2 padLook();
Vector2 lookDelta() { Vector2 d = mouseLookDelta(), p = padLook(); return {d.x + p.x, d.y + p.y}; }
Vector2 mouseLookDelta() {
#if defined(__EMSCRIPTEN__)
    static unsigned taken = 0;
    static Vector2 d{};
    webLookInstall();
    if (taken != clicks::frame) { taken = clicks::frame; d = {float(webLookTake(0)), float(webLookTake(1))}; }
    return d;
#else
    return GetMouseDelta();
#endif
}

// Set while a multiplayer match is open: keeps the match (network and world)
// running behind menus, called once per menu frame.
std::function<void(float)> gMenuTick;

#if defined(__EMSCRIPTEN__)
constexpr bool kWebDemo = true;  // the browser demo on the GitHub Pages site
#else
constexpr bool kWebDemo = false;
#endif

// The tamper check (cpp/protected): a modified copy of the game runs only in dev
// mode, turned on by the owner, a developer, a tester or an admin, and then plays
// bot matches only, with nothing saved.
bool gModified = false;
bool gDevMode = false;

#if defined(__EMSCRIPTEN__)
// In a browser the game hands control back once a frame, so the page can show it.
EM_ASYNC_JS(void, webNextFrame, (), { await new Promise(function(r) { requestAnimationFrame(r); }); });
#endif

bool closing() {
    static const char* testCrash = std::getenv("MARTIAN_SEAS_TEST_CRASH");  // for testing the crash report
    if (testCrash && !std::getenv("MARTIAN_SEAS_CRASHED") && GetTime() > std::atof(testCrash)) std::raise(SIGSEGV);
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

// ---------------------------------------------------------------------------
// The look of every menu: a frosted glass panel, a soft gold highlight that
// glides to the row you pick, values in chips, and key hints as keycaps
// (controller buttons when a controller is in use).
// ---------------------------------------------------------------------------
namespace ui {
const Color kGlass{12, 10, 18, 214}, kEdge{255, 255, 255, 30}, kChip{255, 255, 255, 20};
float ease(float t) { t = std::clamp(t, 0.0f, 1.0f); return 1 - (1 - t) * (1 - t) * (1 - t); }
void round(float x, float y, float w, float h, float r, Color c) {
    float m = std::min(w, h);
    if (m <= 0) return;
    DrawRectangleRounded({x * K(), y * K(), w * K(), h * K()}, std::min(1.0f, 2 * r / m), 8, c);
}
// The glass panel: dark, a hairline edge, a gold line along the top.
void panel(float x, float y, float w, float h, float a = 1) {
    round(x - 1.5f, y - 1.5f, w + 3, h + 3, 18, fade(kEdge, a));
    round(x, y, w, h, 17, fade(kGlass, a));
    DrawRectangleGradientH(int((x + 24) * K()), int(y * K()), int((w - 48) * K()), std::max(1, int(2 * K())), fade(kGold, a * 0.9f), fade(kGold, 0));
}
// A key or button, drawn as a keycap; returns its width.
float keycap(const std::string& k, float x, float y, float a = 1) {
    float w = std::max(30.0f, gfx.textWidth(k, 17, true) + 18);
    round(x, y, w, 30, 7, fade({255, 255, 255, 34}, a));
    round(x + 1, y + 1, w - 2, 26, 6, fade({24, 22, 30, 255}, a));
    gfx.textCentered(k, x + w / 2, y + 6, 17, fade(kText, a), true);
    return w;
}
// The hints at the bottom: pairs of key and what it does.
void hints(const std::vector<std::pair<std::string, std::string>>& h, float x = 90, float y = 1080 - 74) {
    for (const auto& [k, what] : h) {
        x += keycap(k, x, y) + 10;
        gfx.text(what, x, y + 5, 19, kDim);
        x += gfx.textWidth(what, 19) + 30;
    }
}
std::string selectKey() { return pad::active() ? pad::name(GAMEPAD_BUTTON_RIGHT_FACE_DOWN) : std::string("Enter"); }
std::string backKey() { return pad::active() ? pad::name(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT) : std::string("Esc"); }
// Words wrapped to a width, at most `lines` lines.
std::vector<std::string> wrap(const std::string& text, float size, float width, int lines = 3) {
    std::vector<std::string> out;
    std::string cur, word;
    auto flush = [&]() {
        if (word.empty()) return;
        std::string t = cur.empty() ? word : cur + " " + word;
        if (!cur.empty() && gfx.textWidth(t, size) > width) { out.push_back(cur); cur = word; }
        else cur = t;
        word.clear();
    };
    for (char ch : text) { if (ch == ' ') flush(); else word += ch; }
    flush();
    if (!cur.empty()) out.push_back(cur);
    if (int(out.size()) > lines) { out.resize(size_t(lines)); out.back() += "..."; }
    return out;
}
// A spinner, for waiting.
void spinner(float cx, float cy, float r) {
    float t = float(GetTime());
    DrawRing({cx * K(), cy * K()}, (r - 4) * K(), r * K(), 0, 360, 48, {255, 255, 255, 30});
    DrawRing({cx * K(), cy * K()}, (r - 4) * K(), r * K(), t * 300, t * 300 + 100, 24, kGold);
}
}  // namespace ui

struct Menu {
    // Returns the chosen index, or -1 to go back.
    // notes: an optional line per item, shown under the list for the one picked.
    // An item "Label: value" shows its value in a chip on the right.
    static int choose(const std::string& title, const std::vector<std::string>& items, int sel = 0,
                      const std::vector<std::string>& notes = {}) {
        EnableCursor();
        freshFrame();
        const int n = int(items.size());
        if (n == 0) return -1;
        sel = std::clamp(sel, 0, n - 1);
        const double opened = GetTime();
        bool anyNote = false;
        for (const auto& t : notes) anyNote |= !t.empty();
        float hiY = -1, scroll = -1;
        while (!closing()) {
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W) || IsKeyPressedRepeat(KEY_UP)) sel = (sel + n - 1) % n;
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S) || IsKeyPressedRepeat(KEY_DOWN)) sel = (sel + 1) % n;
            if (IsKeyPressed(KEY_PAGE_UP)) sel = std::max(0, sel - 8);
            if (IsKeyPressed(KEY_PAGE_DOWN)) sel = std::min(n - 1, sel + 8);
            if (IsKeyPressed(KEY_HOME)) sel = 0;
            if (IsKeyPressed(KEY_END)) sel = n - 1;
            if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_KP_ENTER)) return sel;
            for (int i = 0; i < n && i < 9; ++i) if (IsKeyPressed(KEY_ONE + i)) return i;
            if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) return -1;
            gBack->draw();
            const float dt = std::min(0.05f, GetFrameTime());
            const float in = ui::ease(float(GetTime() - opened) / 0.28f);
            // the panel
            const float px = 70, py = 220, pw = 720, noteH = anyNote ? 96 : 0;
            const float listTop = py + 104, listBot = 1080 - 120 - noteH;
            const float rowH = n > 14 ? 50 : 58;
            const int visible = std::max(1, int((listBot - listTop) / rowH));
            const float ph = std::min(1080 - 110 - py, (listTop - py) + std::min(n, visible) * rowH + 22 + noteH);
            ui::panel(px - (1 - in) * 24, py, pw, ph, in);
            gfx.text(title, px + 32 - (1 - in) * 24, py + 32, fitSize(title, 38, pw - 64, true), fade(kText, in), true);
            rect(px + 32, py + 88, pw - 64, 1, fade(ui::kEdge, in));
            // scrolling keeps the pick in view, gliding
            float want = std::clamp(std::floor(float(sel) - (visible - 1) / 2.0f), 0.0f, float(std::max(0, n - visible)));
            if (n <= visible) want = 0;
            float wheel = GetMouseWheelMove();
            if (wheel != 0 && mouseIn(px, py, pw, ph)) sel = std::clamp(sel - int(wheel), 0, n - 1);
            scroll = scroll < 0 ? want : scroll + (want - scroll) * std::min(1.0f, dt * 14);
            BeginScissorMode(int(px * K()), int(listTop * K()), int(pw * K()), int(visible * rowH * K()));
            float target = listTop + (sel - scroll) * rowH;
            hiY = hiY < 0 ? target : hiY + (target - hiY) * std::min(1.0f, dt * 18);
            // the highlight glides to the row picked
            DrawRectangleGradientH(int((px + 20) * K()), int((hiY + 4) * K()), int((pw - 40) * K()), int((rowH - 8) * K()), fade(kGold, 0.2f * in), fade(kGold, 0.02f * in));
            rect(px + 20, hiY + 10, 4, rowH - 20, fade(kGold, in));
            for (int i = 0; i < n; ++i) {
                float ry = listTop + (i - scroll) * rowH;
                if (ry < listTop - rowH || ry > listTop + visible * rowH) continue;
                float stagger = ui::ease(float(GetTime() - opened - 0.02 * std::min(i, 12)) / 0.3f);
                float ox = (1 - stagger) * 30;
                bool hover = mouseIn(px + 20, ry + 4, pw - 40, rowH - 8) && ry >= listTop - 1 && ry + rowH <= listTop + visible * rowH + 1;
                if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) sel = i;
                if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { EndScissorMode(); EndDrawing(); return i; }
                bool on = i == sel;
                const std::string& it = items[size_t(i)];
                Color tc = fade(on ? kGold : kText, stagger);
                size_t colon = it.find(": ");
                float fs = rowH > 52 ? 28 : 25;
                float ty = ry + (rowH - fs) / 2 - 2;
                if (colon != std::string::npos && colon > 0 && colon < 44) {  // "Label: value": the value in a chip
                    std::string label = it.substr(0, colon), value = it.substr(colon + 2);
                    float vs = fitSize(value, fs - 4, 300, on), vw = gfx.textWidth(value, vs, on) + 26;
                    float vx = px + pw - 44 - vw;
                    ui::round(vx, ry + 10, vw, rowH - 20, 9, fade(on ? Color{255, 210, 90, 46} : ui::kChip, stagger));
                    gfx.text(value, vx + 13, ry + (rowH - vs) / 2 - 2, vs, on ? fade(kGold, stagger) : fade(kText, stagger * 0.9f), on);
                    gfx.text(label, px + 44 + ox, ty, fitSize(label, fs, vx - px - 60, on), on ? tc : fade(kDim, stagger * 1.2f), on);
                } else {
                    gfx.text(it, px + 44 + ox, ty, fitSize(it, fs, pw - 90, on), tc, on);
                }
            }
            EndScissorMode();
            // more above or below
            auto arrow = [&](float y, bool up) {  // more above or below
                float cx = (px + pw / 2) * K(), cy = y * K(), r = 7 * K();
                if (up) DrawTriangle({cx, cy - r}, {cx - r, cy + r * 0.6f}, {cx + r, cy + r * 0.6f}, fade(kDim, in));
                else DrawTriangle({cx - r, cy - r * 0.6f}, {cx, cy + r}, {cx + r, cy - r * 0.6f}, fade(kDim, in));
            };
            if (scroll > 0.05f) arrow(listTop - 6, true);
            if (scroll < n - visible - 0.05f && n > visible) arrow(listTop + visible * rowH + 8, false);
            if (anyNote && size_t(sel) < notes.size() && !notes[size_t(sel)].empty()) {  // what the pick is
                float ny = py + ph - noteH - 4;
                rect(px + 32, ny, pw - 64, 1, fade(ui::kEdge, in));
                auto lines = ui::wrap(notes[size_t(sel)], 22, pw - 64, 3);
                for (size_t l = 0; l < lines.size(); ++l) gfx.text(lines[l], px + 32, ny + 16 + l * 26, 22, fade(kDim, in * 1.3f));
            }
            if (n > 1) {
                std::string count = std::to_string(sel + 1) + " / " + std::to_string(n);
                gfx.text(count, px + pw - 32 - gfx.textWidth(count, 18), py + 44, 18, fade(kDim, in));
            }
            ui::hints({{pad::active() ? "D-pad" : tr("Up/Down"), tr("choose")}, {ui::selectKey(), tr("select")}, {ui::backKey(), tr("back")}});
            EndDrawing();
        }
        return -1;
    }

    // Text entry. Returns false if cancelled.
    static bool ask(const std::string& label, std::string& value, bool secret = false, size_t maxLen = 40) {
        EnableCursor();
        freshFrame();
        const double opened = GetTime();
        while (!closing()) {
            for (int ch = GetCharPressed(); ch > 0; ch = GetCharPressed())
                if (ch >= 32 && ch < 127 && value.size() < maxLen) value += char(ch);
            if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !value.empty()) value.pop_back();
            bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) || IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);
            if (ctrl && IsKeyPressed(KEY_V))  // paste (a long key or address)
                if (const char* clip = GetClipboardText())
                    for (const char* c = clip; *c && value.size() < maxLen; ++c)
                        if (*c >= 32 && *c < 127) value += *c;
            int k = touch::keyboard(value, int(maxLen), secret);  // touch screens: the on-screen keyboard
            if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || k > 0) return true;
            if (IsKeyPressed(KEY_ESCAPE) || k < 0) return false;
            gBack->draw();
            float in = ui::ease(float(GetTime() - opened) / 0.25f);
            ui::panel(70, 270, 860, 230, in);
            gfx.text(label, 102, 300, fitSize(label, 32, 790, true), fade(kText, in), true);
            ui::round(100, 370, 800, 76, 12, fade({0, 0, 0, 150}, in));
            ui::round(100, 370, 800, 76, 12, fade({255, 210, 90, 26}, in));
            frame(100, 370, 800, 76, fade(kGold, in * 0.8f), 1.5f);
            std::string shown = secret ? std::string(value.size(), '*') : value;
            while (shown.size() > 34 && gfx.textWidth(shown, 36) > 750) shown.erase(0, 1);  // long paths: show the end
            gfx.text(shown, 124, 388, 36, kGold);
            if (std::fmod(GetTime(), 1.0) < 0.55) rect(126 + gfx.textWidth(shown, 36), 386, 3, 42, kGold);  // the caret
            std::string count = std::to_string(value.size()) + " / " + std::to_string(maxLen);
            gfx.text(count, 900 - gfx.textWidth(count, 17), 456, 17, kDim);
            if (touch::active()) touch::drawKeyboard();
            else ui::hints({{tr("Type"), ""}, {"Ctrl+V", tr("paste")}, {"Enter", tr("done")}, {"Esc", tr("cancel")}});
            EndDrawing();
        }
        return false;
    }

    static void tell(const std::string& text) { show({text}); }
    // One frame saying what the game is waiting for (before a call to the online server).
    static void busy(const std::string& text) {
        freshFrame();
        gBack->draw();
        float w = std::min(RW() - 140, gfx.textWidth(text, 30, true) + 140);
        ui::panel(70, 300, w, 110);
        ui::spinner(122, 355, 20);
        gfx.text(text, 164, 338, fitSize(text, 30, w - 120, true), kText, true);
        EndDrawing();
    }

    // Several lines; the first is the heading. Waits for a key or click.
    static void show(const std::vector<std::string>& lines) {
        EnableCursor();
        freshFrame();
        const double opened = GetTime();
        while (!closing()) {
            if (GetKeyPressed() != 0 || IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || pad::pressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN)) return;
            gBack->draw();
            float in = ui::ease(float(GetTime() - opened) / 0.25f);
            float w = 900;  // wider for long lines (a file path), up to the screen's edge
            for (size_t i = 0; i < lines.size(); ++i) w = std::max(w, gfx.textWidth(lines[i], i == 0 ? 34 : 26, i == 0) + 80);
            w = std::min(w, RW() - 140);
            float h = 70 + 44.0f * lines.size() + (lines.size() > 1 ? 14 : 0);
            float y = std::max(200.0f, 470 - h / 2);
            ui::panel(70 - (1 - in) * 20, y, w, h, in);
            for (size_t i = 0; i < lines.size(); ++i) {
                float size = i == 0 ? 34 : 26;
                while (size > 16 && gfx.textWidth(lines[i], size, i == 0) > w - 70) size -= 1;
                float ly = y + 34 + i * 44 + (i > 0 ? 14 : 0);
                gfx.text(lines[i], 104 - (1 - in) * 20, ly, size, fade(i == 0 ? kGold : kText, in), i == 0);
            }
            ui::hints({{pad::active() ? ui::selectKey() : tr("Any key"), tr("continue")}});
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
        wallet = Stats();
        walletFor.clear();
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

    // The account's saved stats as last read (for the shop: coins, what you own and
    // wear), not counting pending. Read again whenever the account changes.
    Stats wallet;
    std::string walletFor;  // the account it was read for ("" = not read)
    std::string who() const { return (onlineAcct ? "online:" : "local:") + name; }
    bool loadWallet(std::string& err) {
        if (guest) return false;
        save();
        Stats s;
        if (onlineAcct) {
            if (!online.fetchStats(s, err)) return false;
        } else {
            const Account* a = store.get(name);
            if (!a) { err = tr("Could not read your account."); return false; }
            s = a->stats;
            std::string mainName = a->main;
            if (!mainName.empty())  // a linked alt: its main's MarsCoin, MarsGems and items
                if (const Account* m = store.get(mainName)) overlayShared(s, m->stats);
        }
        wallet = s;
        walletFor = who();
        refundOldEmotes();
        return true;
    }
    // The emotes that were sold in the shop are gone (players make their own now):
    // what was spent on them comes back once. The server checks it (martian_seas.lua).
    long refunded = 0;  // shown once, then 0
    void refundOldEmotes() {
        if (wallet.owned.count(kEmoteRefundMark) || pending.owned.count(kEmoteRefundMark)) return;
        long back = 0;
        for (const OldEmote& e : kOldEmotes) if (wallet.owned.count(e.id)) back += e.price;
        if (back <= 0) return;
        if (!isOwner()) pending.spent -= back;  // the owner's MarsCoin were never taken
        pending.owned.insert(kEmoteRefundMark);
        refunded = isOwner() ? 0 : back;
        save();
    }
    // The emotes you made, slot 1 first ("" = empty).
    std::vector<std::string> emotes() const {
        const auto& src = !pending.emotes.empty() ? pending.emotes : wallet.emotes;
        std::vector<std::string> out(kMaxEmotes);
        for (size_t i = 0; i < src.size() && i < out.size(); ++i) out[i] = src[i] == "-" ? "" : src[i];
        return out;
    }
    // The custom body ("" the plain astronaut).
    std::string body() const {
        const std::string& b = !pending.body.empty() ? pending.body : wallet.body;
        return b == "-" ? std::string() : b;
    }
    void setBody(const std::string& recipe) {
        pending.body = recipe.empty() ? "-" : recipe;
        save();
    }
    // Gun looks (gunlook.hpp recipes) and the Animator's clips (clip.hpp text).
    std::vector<std::string> gunLooks() const { return listOf(!pending.guns.empty() ? pending.guns : wallet.guns); }
    std::vector<std::string> anims() const { return listOf(!pending.anims.empty() ? pending.anims : wallet.anims); }
    void setGunLooks(const std::vector<std::string>& list) {
        pending.guns = list.empty() ? std::vector<std::string>{"-"} : list;
        save();
    }
    // Keeps a clip (and puts it in the models folder). Its hash, "" if it is not a clip or there is no room.
    std::string addAnim(const std::string& text) {
        std::string hash;
        if (!storeClip(text, hash)) return "";
        auto all = anims();
        for (auto& a : all) if (clipHash(a) == hash) return hash;
        if (all.size() >= size_t(kMaxAnims)) all.erase(all.begin());  // the oldest goes
        all.push_back(text);
        pending.anims = all;
        save();
        return hash;
    }
    // Puts every clip of this account in the models folder, so games can send them.
    void storeAnims() const {
        std::string h;
        for (auto& a : anims()) storeClip(a, h);
    }
    static std::vector<std::string> listOf(const std::vector<std::string>& v) {
        std::vector<std::string> out;
        for (auto& x : v) if (x != "-" && !x.empty()) out.push_back(x);
        return out;
    }
    void setEmote(int slot, const std::string& recipe) {
        auto all = emotes();
        if (slot < 0 || slot >= kMaxEmotes) return;
        all[size_t(slot)] = recipe;
        pending.emotes.clear();
        for (auto& e : all) pending.emotes.push_back(e.empty() ? "-" : e);
        save();
    }
    bool walletReady() const { return !guest && walletFor == who(); }
    // The owner has unlimited MarsCoin and MarsGems, unless Account settings says not.
    static constexpr long kUnlimited = 999999;
    long flagsNow() const { long f = pending.flags >= 0 ? pending.flags : wallet.flags; return f < 0 ? 0 : f; }
    bool unlimited() const { return (isOwner() && !(flagsNow() & 1)) || testMode(); }
    // Test mode: a local account named "test" or "demo" has everything, unlimited
    // MarsCoin and MarsGems, and a daily reward every time. It can't go online
    // (the online server refuses those names), so none of it leaves this computer.
    bool testMode() const { return !guest && !onlineAcct && isTestAccountName(name); }
    long coins() const { return unlimited() ? kUnlimited : wallet.balance() + pending.coins - pending.spent; }
    long gems() const { return unlimited() ? kUnlimited : wallet.gemBalance() + pending.gems - pending.gemsSpent; }
    // Seconds left on a one-day item (0: none).
    long rentLeft(const std::string& id) const {
        long now = long(std::time(nullptr)), left = 0;
        for (const auto* set : {&wallet.rentals, &pending.rentals})
            for (const auto& r : *set) {
                size_t at = r.rfind('@');
                if (at != std::string::npos && r.compare(0, at, id) == 0 && r.size() > at + 1)
                    left = std::max(left, std::atol(r.c_str() + at + 1) - now);
            }
        return left;
    }
    bool owns(const std::string& id) const {
        if (unlimited() || wallet.owned.count(id) || pending.owned.count(id)) return true;
        return rentLeft(id) > 0;
    }
    std::string secondary() const { std::string s = pending.secondary.empty() ? wallet.secondary : pending.secondary; return s == "-" ? "" : s; }
    std::string gunskin() const { std::string s = pending.gunskin.empty() ? wallet.gunskin : pending.gunskin; return s == "-" ? "" : s; }
    long shieldsNow() const { long v = pending.shields >= 0 ? pending.shields : wallet.shields; return v < 0 ? 3 : v; }
    long streakNow() const { long v = pending.dailyStreak >= 0 ? pending.dailyStreak : wallet.dailyStreak; return std::max(0L, v); }
    long dailyDayNow() const { return pending.dailyDay >= 0 ? pending.dailyDay : wallet.dailyDay; }
    // What to wear and carry into a game: only items still owned (a day's use ends).
    std::string ifOwned(const std::string& id) const { return !id.empty() && owns(id) ? id : ""; }
    // A Workshop or add-on item (addons.hpp) counts as "my custom one": kSuitCount + 1,
    // GUN_COUNT or kGunSkinCount + 1. Only one custom gun goes into a game: the main one.
    const AddonItem* addon(const std::string& id) const { return addonItem(ifOwned(id)); }
    int kitSuit() const { return addon(skin()) ? kSuitCount + 1 : suitNumber(ifOwned(skin())); }
    int kitGun() const { return addon(weapon()) ? GUN_COUNT : kitGunOf(ifOwned(weapon())); }
    int kitSecondary() const { return addon(secondary()) ? (addon(weapon()) ? -1 : GUN_COUNT) : kitGunOf(ifOwned(secondary())); }
    int kitSkin() const { return addon(gunskin()) ? kGunSkinCount + 1 : gunSkinNumber(ifOwned(gunskin())); }
    std::string customGun() const {
        const AddonItem* a = addon(weapon());
        if (!a) a = addon(secondary());
        return a ? a->recipe : "";
    }
    std::string customSuit() const { const AddonItem* a = addon(skin()); return a ? a->recipe : ""; }
    std::string customSkin() const { const AddonItem* a = addon(gunskin()); return a ? a->recipe : ""; }
    // Earned in a game (guests earn nothing: nothing of theirs is kept).
    void earnGems(long g) { if (!guest) pending.gems += g; }
    std::string skin() const { std::string s = pending.skin.empty() ? wallet.skin : pending.skin; return s == "-" ? "" : s; }
    std::string weapon() const { std::string s = pending.weapon.empty() ? wallet.weapon : pending.weapon; return s == "-" ? "" : s; }
    int hidden() const { return int(std::max(0L, pending.hidden >= 0 ? pending.hidden : wallet.hidden)) & kAllSuitParts; }

    void save() {
        if (guest || gModified) { pending = Stats(); return; }  // a modified copy keeps nothing
        if (onlineAcct) {  // sent in the background
            if (walletReady()) addStatsTo(wallet, pending);
            online.queueStats(pending);
            pending = Stats();
            return;
        }
        std::string err;
        if (!statsEmpty(pending) && store.addStats(name, pending, err)) {
            if (walletReady()) addStatsTo(wallet, pending);
            pending = Stats();
        }
    }

    // Coins for the shop, earned by playing (guests earn none: nothing is kept).
    static constexpr long kCoinsKill = 10, kCoinsMatch = 15, kCoinsWin = 50, kCoinsFind = 20, kCoinsMinute = 1, kCoinsStreak = 25,
                          kCoinsBob = 5, kShieldPrice = 50, kMaxShields = 3;
    float coinClock = 0;
    std::set<std::string> rewarded;  // discoveries already paid for this session
    void earn(long c) { if (!guest) pending.coins += c; }
    void played(float dt) {
        pending.playSeconds += dt;
        coinClock += dt;
        while (coinClock >= 60) { coinClock -= 60; earn(kCoinsMinute); }
    }
    void discovered(const std::string& what) {
        if (rewarded.insert(what).second) earn(kCoinsFind);
    }
};

// Turns what happens to one player in a match into account stats.
struct MatchTracker {
    int lastKills = 0, lastDeaths = 0, lastStreak = 0, lastBob = 0;
    bool wasOver = false;
    void update(const World& w, int myId, Profile& prof) {
        if (myId < 0 || size_t(myId) >= w.players.size()) return;
        const Player& me = w.players[size_t(myId)];
        if (me.kills < lastKills || me.deaths < lastDeaths) lastKills = lastDeaths = 0;  // new match
        prof.pending.kills += me.kills - lastKills;
        prof.earn(Profile::kCoinsKill * (me.kills - lastKills));
        // streaks: MarsCoin for 5 knockouts and every 5 after; a MarsGem for 10, and for 5 in a row with the Bob Gun
        if (me.streak > lastStreak) {
            for (int k = lastStreak + 1; k <= me.streak; ++k) {
                if (k % 5 == 0) prof.earn(Profile::kCoinsStreak);
                if (k == 10) prof.earnGems(1);
            }
        }
        if (me.bobStreak > lastBob) {
            prof.earn(Profile::kCoinsBob * (me.bobStreak - lastBob));
            if (lastBob < 5 && me.bobStreak >= 5) prof.earnGems(1);
        }
        lastStreak = me.streak;
        lastBob = me.bobStreak;
        prof.pending.deaths += me.deaths - lastDeaths;
        lastKills = me.kills;
        lastDeaths = me.deaths;
        bool over = w.over();
        if (over && !wasOver) {
            prof.pending.matches++;
            prof.earn(Profile::kCoinsMatch);
            if (w.winnerId == myId || ((w.mode == Mode::TDM || w.mode == Mode::Survival) && w.winnerTeam == me.team))
                prof.pending.wins++, prof.earn(Profile::kCoinsWin);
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
    for (int g = 0; g < GUN_SLOTS; ++g)
        if (me.has(g) && (g != GUN_OWNER || me.mayOwnerGun())) out.push_back(g);
    std::stable_sort(out.begin(), out.end(), [](int a, int b) { return gunRank(a) < gunRank(b); });  // weakest first
    return out;
}

// 1-9 and 0 pick a carried gun; the mouse wheel, E and R go up and down the list.
bool emoteWheelOpen();
bool gKitOpen = false;  // the kitbash bar (K in a battle): the number keys snap parts on
int gunInput(const Player* me) {
    if (emoteWheelOpen() || IsKeyDown(KEY_H) || gKitOpen) return -1;  // the number keys pick an emote, or a part
    if (!me) return -1;
    std::vector<int> mine = carried(*me);
    if (mine.empty()) return -1;
    for (int i = 0; i < 10; ++i) {
        int key = i == 9 ? KEY_ZERO : KEY_ONE + i;
        if (IsKeyPressed(key)) return i < int(mine.size()) ? mine[size_t(i)] : -1;
    }
    int step = 0;
    float wheel = GetMouseWheelMove();
    if (wheel > 0 || IsKeyPressed(KEY_E) || touch::pressed(touch::GUN) || pad::pressed(GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) step = 1;
    if (wheel < 0 || IsKeyPressed(KEY_R) || pad::pressed(GAMEPAD_BUTTON_LEFT_FACE_LEFT)) step = -1;
    if (!step) return -1;
    int at = int(std::find(mine.begin(), mine.end(), me->gun) - mine.begin());
    int n = int(mine.size());
    return mine[size_t(((at + step) % n + n) % n)];
}

struct Look {
    float yaw = 0, pitch = 0;
    bool set = false;
};

bool chatTyping();

// For screenshots: MARTIAN_SEAS_LOOK="turn,tilt" in degrees turns the first view from where you face.
void startLook(Look& look) {
    static bool done = false;
    const char* lk = std::getenv("MARTIAN_SEAS_LOOK");
    if (done || !lk) return;
    done = true;
    float t = 0, p = 0;
    if (std::sscanf(lk, "%f,%f", &t, &p) >= 1) look.yaw = wrapAngle(look.yaw + t * DEG2RAD), look.pitch = std::clamp(p * DEG2RAD, -1.45f, 1.45f);
}

// The emote wheel: hold H, point the mouse at one and let go (or press its number).
// On a touch screen the Emote button opens it and a tap picks one.
struct EmoteWheel {
    const Profile* prof = nullptr;  // whose emotes: the ones they made
    std::string toast;
    double toastAt = -10;
    std::vector<std::string> mine;  // the emotes in the slots (read when the wheel opens)
    const CustomEmote* at(int e) const { return e >= 1 && size_t(e) <= mine.size() ? emoteFor(mine[size_t(e - 1)]) : nullptr; }
    int play(int e) {  // an empty slot only says where to make one
        if (e <= 0 || at(e)) return e;
        toast = tr("Make your own emotes in the Shop (Emotes)");
        toastAt = GetTime();
        return 0;
    }
    bool open = false;
    bool byTouch = false;  // opened with the Emote button: stays open until a tap
    int hover = 0;
    Vector2 aim{0, 0};
    static constexpr float kR = 300, kSlot = 62;

    void opened() {
        open = true; aim = {0, 0}; hover = 0;
        mine = prof && !prof->guest ? prof->emotes() : std::vector<std::string>(kMaxEmotes);
    }
    Vector2 centre() const { return {RW() / 2, 540}; }
    Vector2 slot(int e) const {  // emote 1 at the top, then clockwise
        float a = -PI / 2 + (e - 1) * (2 * PI / kMaxEmotes);
        return {centre().x + std::cos(a) * kR, centre().y + std::sin(a) * kR};
    }
    int pick(Vector2 d) const {  // which slot a direction from the centre points at
        if (d.x * d.x + d.y * d.y < 40 * 40) return 0;
        float a = std::atan2(d.y, d.x) + PI / 2;
        int i = int(std::floor(a / (2 * PI / kMaxEmotes) + 0.5f));
        return ((i % kMaxEmotes) + kMaxEmotes) % kMaxEmotes + 1;
    }
    // The emote chosen this frame (0: none).
    int update(bool captured) {
        if (chatTyping()) { open = false; return 0; }
        if (!open && IsKeyPressed(KEY_H)) { opened(); byTouch = false; }
        if (touch::pressed(touch::EMOTE)) {
            if (open) { open = false; return 0; }
            opened();
            byTouch = true;
            return 0;
        }
        if (!open) return 0;
        for (int i = 1; i <= kMaxEmotes; ++i)
            if (IsKeyPressed(KEY_ONE + i - 1)) { open = false; return play(i); }
        if (IsKeyPressed(KEY_ESCAPE)) { open = false; return 0; }
        if (captured) {
            Vector2 d = lookDelta();
            aim = {aim.x + d.x, aim.y + d.y};
            float len = std::hypot(aim.x, aim.y);
            if (len > 140) aim = {aim.x * 140 / len, aim.y * 140 / len};
            hover = pick(aim);
        } else {
            Vector2 m = GetMousePosition(), c = centre();
            hover = pick({m.x / K() - c.x, m.y / K() - c.y});
        }
        if (byTouch) {
            Vector2 tp;
            if (touch::tap(tp)) {
                Vector2 c = centre();
                int e = std::hypot(tp.x - c.x, tp.y - c.y) < kR + kSlot ? pick({tp.x - c.x, tp.y - c.y}) : 0;
                open = false;
                return play(e);
            }
            return 0;
        }
        if (!captured && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { open = false; return play(hover); }
        if (!IsKeyDown(KEY_H)) { open = false; return play(hover); }
        return 0;
    }
    void draw(float t) const {
        if (!open && GetTime() - toastAt < 3) {
            float a = std::clamp(float(3 - (GetTime() - toastAt)), 0.0f, 1.0f), w = gfx.textWidth(toast, 26, true) + 40;
            rect(RW() / 2 - w / 2, 700, w, 50, fade({12, 14, 22, 230}, a));
            gfx.textCentered(toast, RW() / 2, 712, 26, fade(kGold, a), true);
        }
        if (!open) return;
        Vector2 c = centre();
        float k = K();
        DrawCircleV({c.x * k, c.y * k}, (kR + kSlot + 26) * k, Color{8, 10, 18, 150});
        DrawRing({c.x * k, c.y * k}, (kR - kSlot - 22) * k, (kR - kSlot - 18) * k, 0, 360, 64, fade(kGold, 0.35f));
        for (int e = 1; e <= kMaxEmotes; ++e) {
            Vector2 s = slot(e);
            const CustomEmote* em = at(e);
            bool on = e == hover;
            DrawCircleV({s.x * k, s.y * k}, kSlot * k, on ? Color{40, 34, 22, 240} : Color{20, 22, 32, 230});
            DrawRing({s.x * k, s.y * k}, (kSlot - (on ? 4 : 2)) * k, kSlot * k, 0, 360, 48, on ? kGold : Color{90, 90, 110, 255});
            gfx.text(std::to_string(e), s.x - kSlot * 0.62f, s.y - kSlot * 0.8f, 16, kDim, true);
            if (!em) {
                gfx.textCentered("+", s.x, s.y - 20, 36, fade(kDim, 0.7f), true);
                continue;
            }
            // the face it shows, drawn flat (u is the wearer's right: our left)
            float sc = on ? 430 : 380, cy = s.y - 8;
            Color fc{em->color[0], em->color[1], em->color[2], 255};
            faceDots(em->face[emoteFaceAt(*em, t)], fc, [&](float u, float v, float d, Color col) {
                DrawCircleV({(s.x - u * sc) * k, (cy - v * sc) * k}, std::max(1.0f, d * sc * 0.5f * k), col);
            });
            gfx.textCentered(em->text, s.x, s.y + kSlot * 0.48f, fitSize(em->text, 18, kSlot * 1.7f, true), on ? kGold : kText, true);
        }
        const CustomEmote* h = at(hover);
        std::string mid = h ? h->text : hover ? std::string(tr("Empty")) : std::string(tr("Emotes"));
        float size = fitSize(mid, 34, 2 * (kR - kSlot - 34), true);
        gfx.textCentered(mid, c.x, c.y - size * 0.55f, size, hover ? kGold : kText, true);
        if (hover && !h) gfx.textCentered(tr("Make one in the Shop (Emotes)"), c.x, c.y + 26, 20, kDim, true);
    }
};
EmoteWheel gWheel;
bool emoteWheelOpen() { return gWheel.open; }

// The right stick turns you, faster the further it is pushed (in mouse pixels,
// so the sensitivity setting scales it too).
Vector2 padLook() {
    if (!pad::playing()) return {0, 0};
    Vector2 r = pad::rightStick();
    float dt = std::min(GetFrameTime(), 0.05f);
    auto curve = [](float v) { return v * std::fabs(v) * 0.6f + v * 0.4f; };  // fine aim near the middle
    const float speed = 3.2f / 0.0025f;  // radians a second at full tilt, at the usual sensitivity
    return {curve(r.x) * speed * dt, curve(r.y) * speed * 0.7f * dt};
}

Input readInput(Look& look, bool captured) {
    pad::gameplay();
    Input in;
    in.emote = gWheel.update(captured);
    const bool wheel = gWheel.open;
    if (captured && !wheel) {
        Vector2 d = lookDelta();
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
    in.fire = (captured && !wheel && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) || touch::held(touch::FIRE);
    in.up = IsKeyDown(KEY_SPACE) || touch::held(touch::JUMP);
    in.down = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_C) || touch::held(touch::DOWN);
    in.glide = IsKeyPressed(KEY_G) || touch::pressed(touch::WING);
    in.use = IsKeyPressed(KEY_F) || touch::pressed(touch::USE);
    in.helper = IsKeyPressed(KEY_B) || touch::pressed(touch::ROVER);
    in.melee = (captured && !wheel && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) || IsKeyPressed(KEY_X) || touch::pressed(touch::MELEE);
    in.grenade = IsKeyPressed(KEY_Z) || touch::pressed(touch::GRENADE);
    in.swap = IsKeyPressed(KEY_Q) || touch::pressed(touch::PISTOL);
    in.upgrade = IsKeyPressed(KEY_U) || touch::pressed(touch::UPGRADE);
    in.inspect = IsKeyPressed(KEY_I);  // look your gun over (a gun look's Inspect animation)
    if (IsKeyPressed(KEY_K) && !chatTyping()) gKitOpen = !gKitOpen;  // kitbashing: snap parts on, put barricades up
    if (gKitOpen) {
        for (int i = 0; i < kBagSize; ++i)
            if (IsKeyPressed(KEY_ONE + i)) in.kit = i, gKitOpen = false;
        if (IsKeyPressed(KEY_FIVE)) in.kit = kKitPlace, gKitOpen = false;
        if (IsKeyPressed(KEY_ESCAPE)) gKitOpen = false;
    }
    if (pad::connected() && !wheel) {  // a controller: the usual shooter layout
        using namespace pad;
        if (!captured) {  // (the mouse is free: the sticks still look around)
            Vector2 d = padLook();
            look.yaw = wrapAngle(look.yaw + d.x * settings.sensitivity);
            look.pitch = std::clamp(look.pitch - d.y * settings.sensitivity * (settings.invertY ? -1 : 1), -1.45f, 1.45f);
            in.angle = look.yaw, in.pitch = look.pitch;
        }
        Vector2 l = leftStick();
        in.move = std::clamp(in.move - l.y, -1.0f, 1.0f);
        in.strafe = std::clamp(in.strafe + l.x, -1.0f, 1.0f);
        in.fire |= trigger(true) > 0.4f;                                 // RT / R2
        in.up |= down(GAMEPAD_BUTTON_RIGHT_FACE_DOWN);                   // A / Cross: jump, jetpack
        in.down |= down(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);                // B / Circle: down, brake
        static bool ltWas = false;                                      // LT / L2: the wingsuit
        bool lt = trigger(false) > 0.5f;
        in.glide |= lt && !ltWas;
        ltWas = lt;
        in.use |= pressed(GAMEPAD_BUTTON_RIGHT_FACE_LEFT);               // X / Square: vehicles
        in.swap |= pressed(GAMEPAD_BUTTON_RIGHT_FACE_UP);                // Y / Triangle: pistol
        in.grenade |= pressed(GAMEPAD_BUTTON_LEFT_TRIGGER_1);            // LB / L1
        in.helper |= pressed(GAMEPAD_BUTTON_RIGHT_TRIGGER_1);            // RB / R1: rover bot
        in.melee |= pressed(GAMEPAD_BUTTON_RIGHT_THUMB);                 // RS / R3
        in.upgrade |= pressed(GAMEPAD_BUTTON_LEFT_FACE_UP);              // D-pad up: upgrade (Survival)
        in.inspect |= pressed(GAMEPAD_BUTTON_LEFT_FACE_UP);              //   or inspect the gun
    }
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

// The game calls its owner "Boss": on name tags, the scoreboard and the menu.
std::string gOwnerName;
bool isOwnerName(const std::string& n) {
    if (gOwnerName.empty() || n.size() != gOwnerName.size()) return false;
    for (size_t i = 0; i < n.size(); ++i)
        if (std::tolower((unsigned char)n[i]) != std::tolower((unsigned char)gOwnerName[i])) return false;
    return true;
}
std::string shownName(const std::string& n) { return isOwnerName(n) ? std::string(tr("Boss")) : n; }

struct Hud {
    float camToast = 0;
    std::string toast;
    bool scores = false;
    bool bigMap = false;  // M: the whole map

    // The Martian Seas look: slanted panels with a copper edge.
    static constexpr Color kPanel{14, 10, 12, 175}, kCopper{214, 124, 64, 255};
    // A filled polygon around p (screen pixels), drawn as a fan of triangles.
    static void poly(Vector2 p, int sides, float r, float rotDeg, Color c) {
        float a0 = rotDeg * PI / 180;
        for (int i = 0; i < sides; ++i) {
            float a = a0 + 2 * PI * i / sides, b = a0 + 2 * PI * (i + 1) / sides;
            Vector2 q1{p.x + std::cos(a) * r, p.y + std::sin(a) * r}, q2{p.x + std::cos(b) * r, p.y + std::sin(b) * r};
            DrawTriangle(p, q2, q1, c);
            DrawTriangle(p, q1, q2, c);
        }
    }
    static void slant(float x, float y, float w, float h, Color c, float skew = 14) {
        Vector2 a{(x + skew) * K(), y * K()}, b{(x + w + skew) * K(), y * K()}, cc{(x + w) * K(), (y + h) * K()}, d{x * K(), (y + h) * K()};
        DrawTriangle(a, d, cc, c);
        DrawTriangle(a, cc, b, c);
    }
    static void slantEdge(float x, float y, float w, float h, Color c, float skew = 14, float th = 2) {
        Vector2 a{(x + skew) * K(), y * K()}, b{(x + w + skew) * K(), y * K()}, cc{(x + w) * K(), (y + h) * K()}, d{x * K(), (y + h) * K()};
        DrawLineEx(a, b, th * K(), c); DrawLineEx(b, cc, th * K(), c); DrawLineEx(cc, d, th * K(), c); DrawLineEx(d, a, th * K(), c);
    }
    // A slanted bar: empty track, fill, a bright tip, a label on the left and a number on the right.
    static void meter(float x, float y, float w, float h, float frac, Color c, const std::string& label, const std::string& num) {
        frac = std::clamp(frac, 0.0f, 1.0f);
        slant(x, y, w, h, kPanel, h * 0.45f);
        if (frac > 0) {
            slant(x + 3, y + 3, (w - 6) * frac, h - 6, c, (h - 6) * 0.45f);
            slant(x + 3, y + 3, (w - 6) * frac, (h - 6) * 0.35f, fade(WHITE, 0.25f), (h - 6) * 0.45f * 0.35f);
        }
        slantEdge(x, y, w, h, fade(kCopper, 0.8f), h * 0.45f, 1.5f);
        float ts = h * 0.6f;
        if (!label.empty()) gfx.text(label, x + h * 0.45f + 10, y + (h - ts) / 2 - 1, ts, kText, true);
        if (!num.empty()) gfx.text(num, x + w - 8 - gfx.textWidth(num, ts, true), y + (h - ts) / 2 - 1, ts, kText, true);
    }

    // The map: north is up. With `whole`, the full map scaled into the box.
    void mapView(const World& w, const SurfaceView& sv, int myId, float yaw, float x, float y, float size, bool whole) {
        const Player* me = findPlayer(w, myId);
        if (!me) return;
        float span = whole ? float(std::max(w.W, w.H)) : 40.0f;  // cells across
        float cx = whole ? w.W * 0.5f : me->x, cy = whole ? w.H * 0.5f : me->y;
        rect(x - 6, y - 6, size + 12, size + 12, kPanel);
        Rectangle src{(cx - span / 2) * 4, (cy - span / 2) * 4, span * 4, span * 4};
        BeginScissorMode(int(x * K()), int(y * K()), int(size * K()), int(size * K()));
        rect(x, y, size, size, {20, 12, 10, 255});
        DrawTexturePro(sv.minimap, src, {x * K(), y * K(), size * K(), size * K()}, {0, 0}, 0, WHITE);
        float k = size / span;
        auto at = [&](float px, float py) { return Vector2{(x + (px - cx + span / 2) * k) * K(), (y + (py - cy + span / 2) * k) * K()}; };
        auto dot = [&](float px, float py, float r, Color c) {
            Vector2 p = at(px, py);
            DrawCircleV(p, (r + 1.5f) * K(), {0, 0, 0, 160});
            DrawCircleV(p, r * K(), c);
        };
        // grid lines every 8 cells, like a survey map
        for (int g = 0; g <= std::max(w.W, w.H); g += 8) {
            Vector2 a = at(float(g), 0), b = at(float(g), float(w.H)), c = at(0, float(g)), d = at(float(w.W), float(g));
            DrawLineEx(a, b, 1, {255, 255, 255, 22});
            DrawLineEx(c, d, 1, {255, 255, 255, 22});
        }
        for (auto& v : w.vehicles)
            if (v.alive) dot(v.x, v.y, whole ? 5 : 6, {kVehicles[v.kind].r, kVehicles[v.kind].g, kVehicles[v.kind].b, 255});
        for (auto& l : w.landmarks) {
            Vector2 p = at(l.x, l.y);
            float r = (whole ? 7 : 6) * K();
            Color c = l.found ? kGold : Color{200, 200, 200, 255};
            poly(p, 4, r + 2 * K(), 0, {0, 0, 0, 170});
            poly(p, 4, r, 0, c);
            if (whole && l.found) gfx.text(l.name, p.x / K() + 10, p.y / K() - 10, 18, kGold, true);
        }
        for (auto& pj : w.pumps) {  // pumpjacks: brighter the more oil they hold
            Vector2 p = at(pj.x, pj.y);
            float r = (whole ? 8 : 6) * K();
            poly(p, 3, r + 2 * K(), -90, {0, 0, 0, 170});
            poly(p, 3, r, -90, fade(Color{255, 170, 40, 255}, 0.35f + 0.65f * pj.oil / World::kPumpCap));
        }
        if (w.mode == Mode::Hill) {  // the hill: a pulsing gold ring
            Vector2 p = at(w.hillX, w.hillY);
            float r = World::kHillRadius * k * K();
            DrawCircleV(p, r, {255, 200, 80, 50});
            DrawRing(p, r - 2 * K(), r, 0, 360, 32, fade(Color{255, 200, 80, 255}, 0.6f + 0.4f * std::sin(GetTime() * 3)));
        }
        for (auto& d : w.drops) dot(d.x, d.y, 3, d.kind == DROP_HEALTH ? Color{255, 120, 120, 255} : Color{240, 200, 90, 255});
        for (auto& pk : w.pickups)
            if (pk.timer <= 0) dot(pk.x, pk.y, 3.5f, pk.gun < 0 ? Color{240, 60, 60, 255} : Color{kGuns[pk.gun].r, kGuns[pk.gun].g, kGuns[pk.gun].b, 255});
        for (auto& p : w.players) {
            if (!p.alive || p.id == myId) continue;
            bool friendOrSeen = !w.enemies(*me, p) || p.flash > 0 || w.los3(me->x, me->y, me->z + kEye, p.x, p.y, p.z + 0.6f);
            if (friendOrSeen) dot(p.x, p.y, 5, w.enemies(*me, p) ? kBad : kSky);
        }
        // you: an arrow with a view cone
        Vector2 c = at(me->x, me->y);
        float r = (whole ? 13 : 11) * K();
        Vector2 l1{c.x + std::cos(yaw - 0.45f) * r * 4, c.y + std::sin(yaw - 0.45f) * r * 4};
        Vector2 l2{c.x + std::cos(yaw + 0.45f) * r * 4, c.y + std::sin(yaw + 0.45f) * r * 4};
        DrawTriangle(c, l2, l1, {255, 255, 255, 40});
        DrawTriangle(c, l1, l2, {255, 255, 255, 40});
        Vector2 a{c.x + std::cos(yaw) * r, c.y + std::sin(yaw) * r};
        Vector2 b{c.x + std::cos(yaw + 2.5f) * r * 0.8f, c.y + std::sin(yaw + 2.5f) * r * 0.8f};
        Vector2 e{c.x + std::cos(yaw - 2.5f) * r * 0.8f, c.y + std::sin(yaw - 2.5f) * r * 0.8f};
        DrawTriangle(a, e, b, kGold);
        DrawTriangle(a, b, e, kGold);
        EndScissorMode();
        frame(x - 6, y - 6, size + 12, size + 12, fade(kCopper, 0.9f), 2);
        // corner brackets
        float q = 22;
        for (int i = 0; i < 4; ++i) {
            float bx = i % 2 ? x + size + 6 : x - 6, by = i / 2 ? y + size + 6 : y - 6, sx = i % 2 ? -1.0f : 1.0f, sy = i / 2 ? -1.0f : 1.0f;
            rect(std::min(bx, bx + sx * q), by - (sy < 0 ? 4 : 0), q, 4, kGold);
            rect(bx - (sx < 0 ? 4 : 0), std::min(by, by + sy * q), 4, q, kGold);
        }
        gfx.text("N", x + size / 2 - 6, y + 4, 20, kGold, true);
    }

    void minimap(const World& w, const SurfaceView& sv, int myId, float yaw) {
        float size = 250;
        mapView(w, sv, myId, yaw, RW() - size - 34, 30, size, false);
    }

    void fullMap(const World& w, const SurfaceView& sv, int myId, float yaw) {
        if (!bigMap) return;
        rect(0, 0, RW(), 1080, {6, 4, 6, 215});
        float size = 800, x = RW() / 2 - size / 2, y = 222;
        gfx.textCentered(w.siteName, RW() / 2, 138, 36, kText, true);
        gfx.textCentered(tr("M  close the map"), RW() / 2, 180, 20, kDim);
        mapView(w, sv, myId, yaw, x, y, size, true);
    }

    // Heading strip across the top. `goal`: a bearing to mark (landmark signal), or NaN.
    void compass(float yaw, float goal = NAN) {
        float w = 620, h = 34, x = RW() / 2 - w / 2, y = 16, cx = RW() / 2;
        float bearing = std::fmod(std::atan2(std::cos(yaw), -std::sin(yaw)) * 180 / PI + 360, 360.0f);
        slant(x, y, w, h, kPanel, 10);
        float ppd = w / 150;  // pixels per degree: 150 degrees across
        BeginScissorMode(int((x + 12) * K()), int(y * K()), int((w - 12) * K()), int(h * K()));
        static const char* names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        for (int d = 0; d < 360; d += 5) {
            float rel = std::fmod(d - bearing + 540, 360.0f) - 180;
            if (std::fabs(rel) > 80) continue;
            float px = cx + rel * ppd;
            float a = 1 - std::fabs(rel) / 85;
            if (d % 45 == 0) {
                std::string n = names[d / 45];
                gfx.textCentered(n, px, y + 5, 22, fade(d == 0 ? kBad : kText, a), true);
            } else if (d % 15 == 0) {
                rect(px - 1, y + h - 14, 2, 10, fade(kText, a * 0.8f));
                if (d % 30 == 0) gfx.textCentered(std::to_string(d), px, y + 3, 14, fade(kDim, a));
            } else {
                rect(px - 0.5f, y + h - 8, 1, 5, fade(kDim, a * 0.7f));
            }
        }
        if (!std::isnan(goal)) {
            float gb = std::fmod(goal * 180 / PI + 360, 360.0f);
            float rel = std::clamp(std::fmod(gb - bearing + 540, 360.0f) - 180, -72.0f, 72.0f);
            poly({(cx + rel * ppd) * K(), (y + h - 5) * K()}, 4, 7 * K(), 0, kGold);
        }
        EndScissorMode();
        slantEdge(x, y, w, h, fade(kCopper, 0.85f), 10, 1.5f);
        // your heading
        DrawTriangle({cx * K(), (y + h - 2) * K()}, {(cx + 8) * K(), (y + h + 9) * K()}, {(cx - 8) * K(), (y + h + 9) * K()}, kGold);
        char deg[8];
        std::snprintf(deg, sizeof deg, "%03d", int(bearing + 0.5f) % 360);
        gfx.textCentered(deg, cx, y + h + 10, 18, kGold, true);
    }

    // Small labelled chips in a row under the minimap.
    void chips(const std::vector<std::pair<std::string, Color>>& items) {
        float x = RW() - 34, y = 300;
        for (auto it = items.rbegin(); it != items.rend(); ++it) {
            float tw = gfx.textWidth(it->first, 22, true) + 28;
            x -= tw + 8;
            slant(x, y, tw, 34, kPanel, 8);
            rect(x + 2, y + 30, tw - 6, 3, it->second);
            gfx.text(it->first, x + 16, y + 6, 22, kText, true);
        }
    }

    void nameTags(const World& w, const Camera3D& cam, int viewId) {
        const Player* me = findPlayer(w, viewId);
        for (auto& p : w.players) {
            if (!p.alive) continue;
            const CustomEmote* em = p.emote > 0 && p.emoteT > 0 ? emoteFor(p.emoteNow) : nullptr;
            bool emoting = em && !em->text.empty();
            if (p.id == viewId && !emoting) continue;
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
            if (emoting) {  // what the emote says, in a bubble over the head
                const std::string& say = em->text;
                float ss = size * 0.95f, bw = gfx.textWidth(say, ss, true) + 24, by = s.y / K() - size - ss - 26;
                float a = std::clamp(std::min(p.emoteLen - p.emoteT, p.emoteT) / 0.25f, 0.0f, 1.0f);
                rect(s.x / K() - bw / 2, by, bw, ss + 14, fade({12, 14, 22, 230}, a));
                frame(s.x / K() - bw / 2, by, bw, ss + 14, fade(kGold, a), 2);
                gfx.textCentered(say, s.x / K(), by + 6, ss, fade(kText, a), true);
                if (p.id == viewId) continue;  // your own name stays off
            }
            Color c = me && w.enemies(*me, p) ? kBad : teamCol(w, p);
            const std::string nm = shownName(p.name);
            if (isOwnerName(p.name)) c = kGold;
            float tw = gfx.textWidth(nm, size, true);
            gfx.text(nm, s.x / K() - tw / 2, s.y / K() - size, size, c, true);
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

    // Bottom left: health (and spawn shield), jetpack or wingsuit, the vehicle you are in.
    void status(const World& w, const Player& me) {
        float x = 40, y = 1080 - 112;
        Color hc = me.hp > 60 ? kGood : me.hp > 30 ? Color{240, 200, 60, 255} : kBad;
        if (me.shield > 0) meter(x, y - 34, 300, 26, std::min(1.0f, me.shield / 3), kSky, tr("SHIELD"), "");
        meter(x, y, 440, 44, me.hp / 100.0f, hc, "", std::to_string(std::max(0, me.hp)));
        poly({(x + 34) * K(), (y + 22) * K()}, 4, 13 * K(), 45, {0, 0, 0, 120});  // a medical cross
        rect(x + 27, y + 18, 15, 8, WHITE);
        rect(x + 30.5f, y + 14.5f, 8, 15, WHITE);
        bool glide = me.gliding;
        meter(x, y + 52, 380, 28, me.fuel, me.thrusting ? Color{255, 150, 60, 255} : Color{230, 160, 90, 210},
              glide ? std::string(tr("WINGSUIT")) : std::string(tr("JETPACK")),
              glide ? std::to_string(int(me.glideSpeed * 3.6f)) + " km/h" : std::to_string(int(me.fuel * 100)) + "%");
        float above = y - (me.shield > 0 ? 44 : 10);
        if (me.vehicle >= 0 && size_t(me.vehicle) < w.vehicles.size()) {
            const Vehicle& v = w.vehicles[size_t(me.vehicle)];
            const VehicleInfo& vi = kVehicles[v.kind];
            std::string num = std::to_string(int(std::fabs(v.speed) * 10)) + " km/h";
            if (vi.flies) num += "  " + trf("alt {0} m", {std::to_string(int(v.z * 2))});
            above -= 40;
            meter(x, above, 440, 32, v.hp / vi.hp, Color{kSky.r, kSky.g, kSky.b, 220}, vi.name, num);
        }
        if (w.mode == Mode::Survival) {  // oil and the next weapon upgrade
            std::string what;
            Color wc = kDim;
            bool atPump = false;
            for (auto& pj : w.pumps)
                if (std::hypot(pj.x - me.x, pj.y - me.y) < World::kPumpReach) atPump = pj.oil > 0.5f;
            if (me.up >= kMaxUpgrade) what = tr("Weapons fully upgraded");
            else if (me.oil >= kUpgradeCost[me.up]) what = trf("U  upgrade weapons to level {0} ({1} oil)", {std::to_string(me.up + 2), std::to_string(kUpgradeCost[me.up])}), wc = kGold;
            else what = trf("Next upgrade: {0} oil - fetch it from the pumpjacks", {std::to_string(kUpgradeCost[me.up])});
            above -= 30;
            gfx.text(atPump ? std::string(tr("Pumping oil...")) + "   " + what : what, x + 4, above, 20, atPump ? Color{255, 170, 40, 255} : wc, true);
        }
        {  // rover bots: how many are out, and when the next one is ready
            int out = w.helpersOf(me.id);
            std::string rb = trf("Rover bots {0}/{1}", {std::to_string(out), std::to_string(World::kMaxHelpers)});
            std::string more = out >= World::kMaxHelpers ? "" : me.helperCool > 0 ? trf("Rover bot in {0} s", {std::to_string(int(std::ceil(me.helperCool)))})
                                                                                   : std::string(tr("B  deploy a rover bot"));
            above -= 30;
            gfx.text(rb, x + 4, above, 20, kSky, true);
            if (!more.empty()) gfx.text(more, x + 14 + gfx.textWidth(rb, 20, true), above, 20, me.helperCool > 0 ? kDim : kGold, me.helperCool <= 0);
        }
        {   // kitbashing: the gun parts you carry, and the bar K opens
            int n = 0;
            for (int b : me.bag) n += b >= 0;
            if (n > 0 || gKitOpen) {
                above -= 42;
                float bx = x + 4;
                gfx.text(gKitOpen ? std::string(tr("KITBASH")) : std::string(tr("PARTS")), bx, above + 6, 18, Color{90, 210, 255, 255}, true);
                bx += 110;
                for (int i = 0; i < kBagSize; ++i) {
                    bool has = me.bag[i] >= 0;
                    std::string label = has ? (gKitOpen ? std::to_string(i + 1) + "  " : "") + partName(me.bag[i]) : "-";
                    float wdt = has ? gfx.textWidth(label, 16, true) + 22 : 30;
                    rect(bx, above, wdt, 30, has ? Color{20, 44, 58, 220} : Color{0, 0, 0, 110});
                    frame(bx, above, wdt, 30, has ? Color{90, 210, 255, 200} : Color{90, 210, 255, 60}, 1.2f);
                    gfx.text(label, bx + 11, above + 6, 16, has ? kText : kDim, has);
                    bx += wdt + 6;
                }
                std::string hint = gKitOpen ? std::string(tr("1-4 snap onto your gun   5 place a barricade   K close")) : std::string(tr("K  kitbash"));
                gfx.text(hint, bx + 8, above + 6, 18, gKitOpen ? kGold : kDim, gKitOpen);
            }
        }
        if (w.mode == Mode::LMS) {
            std::string lives = std::string(tr("Lives")) + "  ";
            for (int i = 0; i < std::max(0, me.lives); ++i) lives += "\xE2\x99\xA5";  // U+2665, a heart per life
            gfx.text(lives, x + 4, above - 34, 28, kBad, true);
        }
    }

    // Bottom right: a bar of the guns you carry; the one in your hands stands up.
    void guns(const Player& me) {
        std::vector<int> mine = carried(me);
        float sw = 118, sh = 84, gap = 8;
        float x0 = RW() - 44 - mine.size() * (sw + gap), y0 = 1080 - 40 - sh;
        for (size_t slot = 0; slot < mine.size(); ++slot) {
            int g = mine[slot];
            bool on = g == me.gun;
            Color gc{kGuns[g].r, kGuns[g].g, kGuns[g].b, 255};
            float x = x0 + slot * (sw + gap), y = y0 - (on ? 10 : 0);
            slant(x, y, sw, sh, on ? Color{40, 26, 20, 215} : kPanel, 10);
            slant(x + 2, y + 2, sw - 4, 6, gc, 1);
            if (on) {
                slant(x, y, sw, sh, fade(gc, 0.18f), 10);
                slantEdge(x, y, sw, sh, kGold, 10, 2.5f);
            } else {
                slantEdge(x, y, sw, sh, fade(kCopper, 0.5f), 10, 1.2f);
            }
            gfx.text(std::to_string((slot + 1) % 10), x + 16, y + 12, 18, on ? kGold : kDim, true);
            std::string nm = kGuns[g].name;
            float ns = fitSize(nm, 20, sw - 26, true);
            gfx.text(nm, x + 12, y + 34, ns, on ? kText : fade(kText, 0.7f), true);
            std::string ammo = me.ammo[g] < 0 ? "\xE2\x88\x9E" : std::to_string(me.ammo[g]);  // U+221E infinity
            gfx.text(ammo, x + sw - 12 - gfx.textWidth(ammo, 24, true), y + sh - 30, 24, on ? gc : kDim, true);
        }
        // ammo: a bar for the gun in hand, above the gun bar
        {
            int g = me.gun;
            int cap = std::max(1, kGuns[g].ammo), left = me.ammo[g];
            float bw = 300, bx = RW() - 44 - bw, by = y0 - 50;
            Color gc{kGuns[g].r, kGuns[g].g, kGuns[g].b, 255};
            slant(bx, by, bw, 34, kPanel, 8);
            gfx.text(tr("AMMO"), bx + 14, by + 8, 16, kDim, true);
            float mx = bx + 70, mw = bw - 150;
            rect(mx, by + 12, mw, 10, {255, 255, 255, 30});
            float f = left < 0 ? 1.0f : std::clamp(float(left) / float(cap), 0.0f, 1.0f);
            Color fc = left < 0 ? gc : f < 0.25f ? kBad : gc;
            if (left >= 0 && f < 0.25f && std::fmod(GetTime(), 0.8) < 0.4) fc = fade(fc, 0.5f);
            rect(mx, by + 12, mw * f, 10, fc);
            for (int t = 1; t < 10; ++t) rect(mx + mw * t / 10.0f, by + 12, 1.5f, 10, {0, 0, 0, 90});  // ticks
            std::string n = left < 0 ? "\xE2\x88\x9E" : std::to_string(left) + "/" + std::to_string(cap);
            gfx.text(n, bx + bw - 14 - gfx.textWidth(n, 18, true), by + 8, 18, left >= 0 && f < 0.25f ? kBad : kText, true);
        }
        // grenades: a dot for each one carried, above the ammo bar
        float gx = RW() - 44 - 190, gy = y0 - 50 - 44;
        slant(gx, gy, 190, 34, kPanel, 8);
        gfx.text(tr("GRENADES"), gx + 14, gy + 8, 16, kDim, true);
        for (int i = 0; i < World::kMaxGrenades; ++i) {
            Vector2 c{(gx + 128 + i * 20) * K(), (gy + 17) * K()};
            if (i < me.grenades) DrawCircleV(c, 7 * K(), Color{150, 190, 90, 255});
            else DrawCircleLinesV(c, 7 * K(), fade(kDim, 0.6f));
        }
    }

    // Top: the compass, the match line under it, and chips under the minimap.
    void top(const World& w, const Player& me, const std::string& netInfo, float yaw) {
        compass(yaw);
        std::string s;
        Color sc = kGold;
        if (w.mode == Mode::FFA) {
            const Player* lead = &w.players[0];
            for (auto& p : w.players) if (p.kills > lead->kills) lead = &p;
            s = trf("Leader {0}  {1}/{2}", {lead->name, std::to_string(lead->kills), std::to_string(w.target(0))});
        } else if (w.mode == Mode::TDM) {
            s = trf("Ares {0} - {1} Olympus   (to {2}, you are {3})", {std::to_string(w.teamScore[0]), std::to_string(w.teamScore[1]),
                                                                       std::to_string(w.target(1)), me.team == 0 ? "Ares" : "Olympus"});
        } else if (w.mode == Mode::GunGame) {
            const Player* lead = &w.players[0];
            for (auto& p : w.players) if (p.level > lead->level) lead = &p;
            s = trf("Your gun {0}/{1}   Leader {2} {3}/{1}", {std::to_string(std::min(me.level + 1, kGunLadderSize)), std::to_string(kGunLadderSize),
                                                              lead->name, std::to_string(std::min(lead->level + 1, kGunLadderSize))});
        } else if (w.mode == Mode::Hill) {
            const Player* lead = &w.players[0];
            for (auto& p : w.players) if (p.hillTime > lead->hillTime) lead = &p;
            s = trf("Hill: you {0}s   Leader {1} {2}s / {3}s", {std::to_string(int(me.hillTime)), lead->name, std::to_string(int(lead->hillTime)),
                                                                std::to_string(int(w.hillTarget()))});
        } else if (w.mode == Mode::Survival) {
            const Invader& iv = w.invader();
            std::string wv = trf("Wave {0}/{1}", {std::to_string(w.wave + 1), std::to_string(kWaves)});
            if (!w.waveOn) {
                float left = (w.wave == 0 ? World::kFirstBreak : World::kWaveBreak) - w.waveT;
                s = wv + "   " + trf("{0} from {1} in {2} s", {tr(iv.name), tr(iv.from), std::to_string(int(std::ceil(std::max(0.0f, left))))});
            } else if (iv.storm) {
                s = wv + "   " + trf("Meteor storm from {0}: {1} s", {tr(iv.from), std::to_string(int(std::ceil(std::max(0.0f, iv.approach - w.waveT))))});
            } else {
                s = wv + "   " + trf("{0}: impact in {1} s", {tr(iv.name), std::to_string(int(std::ceil(std::max(0.0f, iv.approach - w.waveT))))});
            }
        } else {
            int standing = 0;
            for (auto& p : w.players) standing += (p.alive || p.lives > 0);
            s = trf("Standing {0}", {std::to_string(standing)});
        }
        std::string head = (w.rules.on() ? w.rules.name : std::string(modeName(w.mode))) + (w.globe.mars() ? "" : " - " + w.globe.name) + "   |   " + s;
        float tw = gfx.textWidth(head, 22, true);
        slant(RW() / 2 - tw / 2 - 22, 84, tw + 44, 32, kPanel, 8);
        gfx.textCentered(head, RW() / 2, 89, 22, kText, true);
        if (!netInfo.empty()) gfx.textCentered(netInfo, RW() / 2, 122, 18, kSky);
        if (w.mode == Mode::Survival) {  // the world coming in, and how much Mars can still take
            float bw = 520, bx = RW() / 2 - bw / 2, by = 128 + (netInfo.empty() ? 0 : 24);
            if (w.invaderUp()) {
                meter(bx, by, bw, 26, w.invHp / w.invHpMax, Color{235, 110, 60, 230}, tr(w.invader().name), std::to_string(int(std::max(0.0f, w.invHp))));
                by += 34;
            }
            Color cc = w.colony > 50 ? kGood : w.colony > 25 ? kGold : kBad;
            meter(bx, by, bw, 22, w.colony / 100, Color{cc.r, cc.g, cc.b, 200}, tr("Mars"), std::to_string(int(std::ceil(w.colony))) + "%");
            chips({{trf("OIL {0}", {std::to_string(int(me.oil))}), Color{255, 170, 40, 255}},
                   {trf("WEAPONS LV {0}", {std::to_string(me.up + 1)}), kGold}, {"K " + std::to_string(me.kills), kGood}});
            paradoxBadge(w, me, by + 34);
            return;
        }
        if (me.streak >= 2)
            chips({{mmss(w.timeLeft), w.timeLeft < 30 ? kBad : kCopper}, {"K " + std::to_string(me.kills), kGood}, {"D " + std::to_string(me.deaths), kBad},
                   {trf("STREAK {0}", {std::to_string(me.streak)}), me.streak >= 5 ? kGold : kText}});
        else
            chips({{mmss(w.timeLeft), w.timeLeft < 30 ? kBad : kCopper}, {"K " + std::to_string(me.kills), kGood}, {"D " + std::to_string(me.deaths), kBad}});
        (void)sc;
        paradoxBadge(w, me, netInfo.empty() ? 150 : 174);
    }

    // Under the top bar while time is wrong: what is going on and how long it has left.
    void paradoxBadge(const World& w, const Player& me, float y) {
        if (w.paradox == World::PARA_NONE || w.paradox == World::PARA_REWIND) return;
        std::string what = w.paradox == World::PARA_SLOW ? tr("Slow time")
                         : w.paradox == World::PARA_FAST ? tr("Fast time")
                         : w.paradox == World::PARA_FREEZE ? (me.id == w.paraHero ? tr("Time stopped - except for you!") : tr("Time stopped"))
                         : w.paradox == World::PARA_ECHO ? tr("Echoes of the past")
                                                         : tr("The ancient seas");
        std::string s = trf("TIME PARADOX: {0}  {1} s", {what, std::to_string(int(std::ceil(std::max(0.0f, w.paraLen - w.paraT))))});
        float tw = gfx.textWidth(s, 20, true);
        slant(RW() / 2 - tw / 2 - 20, y, tw + 40, 30, Color{40, 20, 70, 220}, 8);
        gfx.textCentered(s, RW() / 2, y + 5, 20, Color{225, 190, 255, 255}, true);
    }

    // Top left: what just happened.
    void feed(const World& w) {
        float y = 34;
        for (auto it = w.feed.rbegin(); it != w.feed.rend(); ++it) {
            float a = std::min(1.0f, it->ttl);
            float tw = gfx.textWidth(it->text, 21, true);
            slant(30, y, tw + 34, 32, fade(kPanel, a), 8);
            rect(30, y + 4, 4, 24, fade(kCopper, a));
            gfx.text(it->text, 48, y + 5, 21, fade(kText, a), true);
            y += 38;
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
                gfx.text(shownName(p->name) + (p->human ? std::string() : std::string("  ") + tr("(bot)")), x + 30, y, 28, c, p->id == myId);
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
        compass(yaw, goal ? std::atan2(goal->x - me.x, -(goal->y - me.y)) : NAN);
        std::string head = w.globe.mars() ? std::string(tr("Explore Mars")) : trf("Explore {0}", {w.globe.name});
        if (goal) head += "   |   " + trf("Signal  {0} m", {std::to_string(int(bd * 2))});
        else head += "   |   " + std::string(tr("Everything on this map found!"));
        float tw = gfx.textWidth(head, 22, true);
        slant(RW() / 2 - tw / 2 - 22, 84, tw + 44, 32, kPanel, 8);
        gfx.textCentered(head, RW() / 2, 89, 22, goal ? kText : kGold, true);
        chips({{trf("Discovered {0}/{1}", {std::to_string(w.foundCount()), std::to_string(w.landmarks.size())}), kGold},
               {(w.globe.mars() ? trf("Sol {0}", {day}) : trf("Day {0}", {day})) + "  " + clock +
                    (goldenHour(w) > 0.5f ? "  " + std::string(tr("Golden hour")) : std::string()),
                kCopper}});
        for (auto& l : w.landmarks)
            if (std::hypot(l.x - me.x, l.y - me.y) < 4.5f) gfx.textCentered(l.name, RW() / 2, 300, 44, kGold, true);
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
std::string qualityName() { return tr(gfx.ssaa >= 2 ? "Ultra" : gfx.ssaa >= 1.5f ? "High" : gfx.ssaa >= 1 ? "Standard" : "Low"); }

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
    enum { RESUME, SAY, CAMERA, GRAPHICS, MOUSE, INVERT, FULLSCREEN, FPS, VIVID, TOUCH, LANGUAGE, PLAYERS, CHAT, LEAVE, BLUR };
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
        add(VIVID, opt("Colour style", tr(gfx.vivid ? "Vivid" : "Classic")));
        add(BLUR, opt("Motion blur", onOff(gfx.motionBlur)));
        add(MOUSE, opt("Mouse speed", std::to_string(int(settings.sensitivity * 4000 + 0.5f))));
        add(INVERT, opt("Invert mouse", onOff(settings.invertY)));
        add(FULLSCREEN, opt("Fullscreen", onOff(winbar::fullscreen())));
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
                gfx.ssaa = gfx.ssaa >= Gfx::kMaxQuality - 0.01f ? 0.75f : Gfx::nextQuality(gfx.ssaa, 1);
                gfx.fancy = true;
                settings.autoQuality = false;
                break;
            case MOUSE: settings.sensitivity = settings.sensitivity >= 0.005f ? 0.00125f : settings.sensitivity + 0.00125f; break;
            case INVERT: settings.invertY = !settings.invertY; break;
            case FULLSCREEN: winbar::toggleFullscreen(); break;
            case FPS: settings.showFps = !settings.showFps; break;
            case VIVID: gfx.vivid = !gfx.vivid; break;
            case BLUR: gfx.motionBlur = !gfx.motionBlur; break;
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
                        : code == "cheat"   ? trf("{0} was removed by anti-cheat.", {name})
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
bool chatTyping() { return gSocial.typing; }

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
            opt("Gun sounds", std::to_string(int(settings.sfxVolume * 100 + 0.5f)) + "%"),
            tr("Back"),
        };
        int c = Menu::choose(tr("Sound, chat and voice"), items, sel,
                             {tr("Ctrl+T to type in a multiplayer game"), tr("hold Q to talk in a multiplayer game"), "", tr("unmute people you muted"),
                              tr("people banned from games you host"), tr("every shot you hear"), ""});
        if (c < 0 || c == 6) return;
        if (c == 5) {
            sel = c;
            settings.sfxVolume = settings.sfxVolume >= 1.99f ? 0.0f : settings.sfxVolume + 0.25f;
            sfx::setVolume(settings.sfxVolume);
            sfx::play(SND_BANG, 1, 1);
            continue;
        }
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
// Time paradoxes on screen: a tint for each, the rewind's tape, a label
// ---------------------------------------------------------------------------
// Every new shot makes its gun's sound (or its gun look's), quieter far away.
void shotSounds(const World& w, int viewId) {
    static float lastFlash[World::kMaxPlayers] = {};
    const Player& me = w.players[size_t(viewId)];
    for (const Player& p : w.players) {
        int id = std::clamp(p.id, 0, World::kMaxPlayers - 1);
        bool shot = p.alive && p.flash > lastFlash[id] + 0.01f;
        lastFlash[id] = p.flash;
        if (!shot) continue;
        float d = std::hypot(std::hypot(p.x - me.x, p.y - me.y), p.z - me.z);
        if (d > 70) continue;
        int kind = sfx::gunSound(p.gun);
        float pitch = 1;
        if (const GunLook* look = gunLookFor(p.gunLook)) {
            if (look->sound != SND_GAME) kind = look->sound;
            pitch = look->pitch;
        }
        sfx::play(kind, pitch, 1 / (1 + d / 9));
    }
}

void paradoxScreen(const World& w, int myId, const Camera3D& cam, float time) {
    const int SW = GetScreenWidth(), SH = GetScreenHeight();
    float sea = w.seaNow();
    if (sea > -1e8f && cam.position.y < sea) DrawRectangle(0, 0, SW, SH, Color{20, 70, 120, 120});  // under the old sea
    if (w.paradox == World::PARA_NONE) return;
    float t = w.paraT, edge = std::clamp(std::min(t, w.paraLen - t) / 0.8f, 0.0f, 1.0f);
    auto frame = [&](Color c, float a) {  // a soft glow round the edges of the screen
        int b = SH / 6;
        Color in = fade(c, 0.45f * a), out = fade(c, 0);
        DrawRectangleGradientV(0, 0, SW, b, in, out);
        DrawRectangleGradientV(0, SH - b, SW, b, out, in);
        DrawRectangleGradientH(0, 0, b, SH, in, out);
        DrawRectangleGradientH(SW - b, 0, b, SH, out, in);
    };
    switch (w.paradox) {
        case World::PARA_REWIND: {
            // the picture winds back like an old tape: torn bands, colours split, then a flash
            float wind = std::clamp(t / 0.6f, 0.0f, 1.0f), after = std::clamp(1 - (t - 0.6f) / 1.2f, 0.0f, 1.0f);
            float a = t < 0.6f ? wind : after;
            DrawRectangle(0, 0, SW, SH, fade(Color{120, 40, 140, 255}, 0.25f * a));
            for (int i = 0; i < 9; ++i) {
                float y = std::fmod(time * 900 + i * 137.0f, float(SH));
                int h = 4 + (i * 7) % 18;
                DrawRectangle(int(std::sin(time * 40 + i) * 30 * a), int(y), SW, h, fade(Color{255, 255, 255, 255}, 0.12f * a));
            }
            if (t >= 0.6f) DrawRectangle(0, 0, SW, SH, fade(Color{255, 220, 255, 255}, 0.7f * after * after));
            if (t < 0.6f) gfx.textCentered("<<", RW() / 2, 440, 150, fade(Color{255, 255, 255, 255}, 0.8f * wind), true);
            break;
        }
        case World::PARA_SLOW: frame({80, 150, 255, 255}, edge); DrawRectangle(0, 0, SW, SH, fade(Color{40, 80, 160, 255}, 0.12f * edge)); break;
        case World::PARA_FAST: frame({255, 150, 60, 255}, edge); break;
        case World::PARA_FREEZE: {
            bool hero = myId == w.paraHero;
            DrawRectangle(0, 0, SW, SH, fade(Color{150, 160, 175, 255}, (hero ? 0.12f : 0.28f) * edge));
            frame(hero ? Color{255, 210, 90, 255} : Color{200, 215, 235, 255}, edge);
            break;
        }
        case World::PARA_ECHO: frame({110, 220, 255, 255}, edge * 0.6f); break;
        case World::PARA_SEAS: frame({60, 140, 220, 255}, edge * 0.5f); break;
        default: break;
    }
}

// The corner tag of a modified copy, on every frame of a match.
void modifiedTag() {
    std::string s = tr("MODIFIED COPY - DEV MODE - BOTS ONLY");
    float w = gfx.textFaceWidth(Gfx::FACE_COND_BOLD, s, 18, 0.08f) + 24;
    rect(RW() / 2 - w / 2, 1080 - 34, w, 28, {10, 8, 10, 200});
    gfx.textFace(Gfx::FACE_COND_BOLD, s, RW() / 2 - w / 2 + 12, 1080 - 30, 18, {236, 92, 46, 255}, 0.08f);
}

// ---------------------------------------------------------------------------
// Drawing a frame of the surface game
// ---------------------------------------------------------------------------
void drawSurfaceFrame(SurfaceView& sv, Hud& hud, const World& w, int myId, const Look& look, float time, float dt,
                      const std::string& netInfo, bool nearLander) {
    int viewId = viewTarget(w, myId);
    const Player& vp = w.players[size_t(viewId)];
    float yaw = viewId == myId ? look.yaw : vp.a, pitch = viewId == myId ? look.pitch : vp.pitch;
    int cam = settings.camMode;
    if (vp.alive && vp.emoteT > 0 && vp.emote > 0 && vp.vehicle < 0) cam = CAM_EMOTE;  // turn round to see the face
    shotSounds(w, viewId);
    sv.render(w, viewId, cam, yaw, pitch, time, dt);
    gGameBack = [&sv, &w, viewId, cam, yaw, pitch, t = time](float d) mutable {
        t += d;
        sv.render(w, std::clamp(viewId, 0, int(w.players.size()) - 1), cam, yaw, pitch, t, d);
    };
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
    paradoxScreen(w, myId, sv.camera, time);
    const Player& me = w.players[size_t(myId)];
    static bool photo = std::getenv("MARTIAN_SEAS_NOHUD") != nullptr;  // photo mode: F2 hides the HUD
    if (!gSocial.typing && IsKeyPressed(KEY_F2)) photo = !photo;
    if (photo) {
        if (gOverlay) gOverlay();
        if (gModified) modifiedTag();
        EndDrawing();
        return;
    }
    hud.nameTags(w, sv.camera, viewId);
    hud.minimap(w, sv, viewId, yaw);
    if (w.mode == Mode::Explore) {
        hud.explore(w, me, yaw);
        hud.status(w, me);
        hud.paradoxBadge(w, me, 150);
    } else {
        if (me.alive && cam != CAM_EMOTE) hud.crosshair(me, settings.camMode);
        hud.top(w, me, netInfo, yaw);
        hud.feed(w);
        hud.status(w, me);
        hud.guns(me);
        hud.overlay(w, myId);
    }
    if (me.alive) hud.prompts(w, me, nearLander);
    if (w.mode == Mode::Explore) hud.feed(w);
    gSocial.draw(w);
    gWheel.draw(time);
    if (!gSocial.typing) touch::draw();
    hud.camToastDraw(dt);
    if (!gSocial.typing && IsKeyPressed(KEY_M)) hud.bigMap = !hud.bigMap;
    hud.fullMap(w, sv, viewId, yaw);
    if (gOverlay) gOverlay();
    fpsCorner();
    if (me.hurt > 0) rect(0, 0, RW(), 1080, {200, 0, 0, (unsigned char)(me.hurt * 200)});
    if (gModified) modifiedTag();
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
    if (IsKeyPressed(KEY_F11)) winbar::toggleFullscreen();
    hud.scores = IsKeyDown(KEY_TAB) || touch::held(touch::SCORES);
    static double autoPause = [] { const char* e = std::getenv("MARTIAN_SEAS_PAUSE"); return e ? std::atof(e) : -1.0; }();  // testing
    bool autoOpen = autoPause > 0 && GetTime() > autoPause;
    if (autoOpen) autoPause = -1;
    if (IsKeyPressed(KEY_ESCAPE) || touch::pressed(touch::MENU) || autoOpen) {
        struct GameBack {  // the match stays in view behind the menu
            explicit GameBack(bool on) { gGameBackOn = on && gGameBack != nullptr; gGameBackT0 = GetTime(); }
            ~GameBack() { gGameBackOn = false; }
        } back(!space);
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
    std::string version;        // the game version they said they have ("" before 1.1.0)
    // Anti-cheat: how many messages they may still send (refilled every second)
    // and how many were thrown away for coming too fast.
    double budget = 800, voxBudget = 50, budgetAt = 0, dropSince = 0;
    int modelsSent = 0;  // models sent to them (a few per game)
    int dropped = 0;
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
    uint32_t seed = 0;        // the galaxy: Sol and the other systems (0: make a new one)
    int system = 0;           // which star system you are in (0: Sol)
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
bool pickWhere(Where& out, const Profile& prof) {
    std::vector<std::string> items, notes;
    auto locked = [&](int i) { const ShopItem* m = mapItem(i); return m && !prof.owns(m->id); };
    for (int i = 0; i < kSiteCount; ++i) {
        const ShopItem* m = mapItem(i);
        items.push_back(locked(i) ? std::string(kSites[i].name) + "  [" + tr("Shop") + "]" : std::string(kSites[i].name));
        notes.push_back(locked(i) ? trf("Buy it in the Shop (Maps) for {0} MarsCoin", {std::to_string(m->price)})
                                  : std::string(tr(kSites[i].blurb)) + "  (" + siteLabel(kSites[i].lat, kSites[i].lon) + ")");
    }
    items.push_back(tr("Anywhere - a random spot"));
    notes.push_back(tr("any latitude and longitude on the planet"));
    items.push_back(tr("Another world..."));
    notes.push_back(tr("Phobos, or a planet from beyond Mars"));
    while (true) {
        int c = Menu::choose(tr("Where on Mars?"), items, 0, notes);
        if (c < 0) return false;
        if (c < kSiteCount && locked(c)) {
            Menu::show({trf("{0} is a map from the Shop.", {kSites[c].name}), trf("Buy it in the Shop (Maps) for {0} MarsCoin", {std::to_string(mapItem(c)->price)})});
            continue;
        }
        if (c < kSiteCount) { out = Where{}; out.site = c; }
        else if (c == kSiteCount) out = randomWhere();
        else if (!pickOtherWorld(out)) continue;
        return true;
    }
}

Rules gNextRules;  // the next battle's custom mode (the Mode maker), used once
// ---------------------------------------------------------------------------
// The tutorial: a practice match with just you (no bots), and a card that
// walks you through the controls one at a time. Each step ticks off when you
// do it (or after half a minute, for controls your device doesn't have).
// ---------------------------------------------------------------------------
bool gTutorialNext = false;   // the next runLocal is the tutorial
bool gAfterTutorial = false;  // it ended with "Play Free For All"
std::string tutorialFile() { return dataDir() + "/tutorial-seen.txt"; }
bool tutorialSeen() { return std::ifstream(tutorialFile()).good(); }
void markTutorialSeen() {
    makeDirs(dataDir());
    std::ofstream(tutorialFile()) << "seen\n";
}

struct Tutorial {
    enum Step { LOOK, WALK, JUMP, JETPACK, SHOOT, PISTOL, MELEE, GRENADE, CAMERA, MAP, DONE };
    int step = LOOK;
    float progress = 0;   // towards finishing this step
    float stepT = 0;      // seconds on this step
    float tick = -1;      // the tick after a step: counts up to 0.9 s, then the next step
    float doneT = -1;     // seconds since the last step
    float lastYaw = 0, lastPitch = 0, lastX = 0, lastY = 0, lastFlash = 0;
    int startCam = 0;
    bool started = false;
    float shownT = 0;  // the card slides in at the start
    static constexpr int kSteps = DONE;

    void begin(const Look& look, const Player& me) {
        lastYaw = look.yaw, lastPitch = look.pitch, lastX = me.x, lastY = me.y, lastFlash = me.flash;
        startCam = settings.camMode;
        started = true;
    }
    void next() {
        tick = 0;
    }
    void update(const World& w, const Input& in, const Look& look, bool bigMap, float dt) {
        const Player& me = w.players[0];
        if (!started) begin(look, me);
        shownT += dt;
        float dYaw = std::fabs(wrapAngle(look.yaw - lastYaw)) + std::fabs(look.pitch - lastPitch);
        float moved = std::hypot(me.x - lastX, me.y - lastY);
        bool shot = me.flash > lastFlash + 0.01f;
        lastYaw = look.yaw, lastPitch = look.pitch, lastX = me.x, lastY = me.y, lastFlash = me.flash;
        if (doneT >= 0) { doneT += dt; return; }
        if (tick >= 0) {
            tick += dt;
            if (tick > 0.9f) {
                tick = -1, progress = 0, stepT = 0;
                ++step;
                startCam = settings.camMode;
                if (step == DONE) doneT = 0;
            }
            return;
        }
        stepT += dt;
        if (!me.alive) return;
        switch (step) {
            case LOOK: progress += dYaw / 2.2f; break;
            case WALK: if (moved < 2) progress += moved / 6; break;
            case JUMP: if (in.up && me.z > w.groundAt(me.x, me.y) + 0.35f) progress = 1; break;
            case JETPACK: if (me.thrusting) progress += dt / 0.8f; break;
            case SHOOT: if (shot) progress += 0.34f; break;
            case PISTOL: if (in.swap) progress = 1; break;
            case MELEE: if (in.melee) progress = 1; break;
            case GRENADE: if (in.grenade) progress = 1; break;
            case CAMERA: if (settings.camMode != startCam) progress = 1; break;
            case MAP: if (bigMap) progress = 1; break;
        }
        if (progress >= 1 || stepT > 30) progress = 1, next();
    }
    bool finished() const { return doneT > 3.5f; }

    // The card, near the top of the screen.
    void draw() const {
        struct Text { const char* title; const char* what; std::string key; };
        static const Text kSteps_[] = {
            {"Look around", "Move the mouse to look around.", ""},
            {"Walk", "Walk with {0}.", "W A S D"},
            {"Jump", "Press {0} to jump.", "Space"},
            {"Jetpack", "Jump, then hold {0} in the air to fly.", "Space"},
            {"Shoot", "Click to shoot. Hold the button to keep firing.", ""},
            {"Pistol", "Press {0} to swap to your pistol and back.", "Q"},
            {"Melee", "Right-click or press {0} to hit up close.", "X"},
            {"Grenade", "Press {0} to throw a grenade.", "Z"},
            {"Camera", "Press {0} to change the camera.", "V"},
            {"Map", "Press {0} for the big map, and again to close it.", "M"},
            {"All done!", "Press {0} any time for the menu. Good luck out there.", "Esc"},
        };
        const Text& T = kSteps_[std::clamp(step, 0, int(DONE))];
        float a = doneT >= 0 ? 1 - std::clamp((doneT - 2.8f) / 0.7f, 0.0f, 1.0f) : 1.0f;
        float in = ui::ease(shownT / 0.4f);
        a *= in;
        if (a <= 0.01f) return;
        const float W = 860, H = 164, X = RW() / 2 - W / 2, Y = 150 - (1 - in) * 20;
        ui::panel(X, Y, W, H, a);
        std::string head = step < DONE ? trf("TUTORIAL  {0} / {1}", {std::to_string(step + 1), std::to_string(kSteps)}) : std::string(tr("TUTORIAL"));
        gfx.text(head, X + 34, Y + 22, 19, fade(kGold, a), true);
        bool ticked = tick >= 0 || step == DONE;
        Color titleC = ticked ? Color{120, 230, 140, 255} : kText;
        gfx.text(tr(T.title), X + 34, Y + 50, 40, fade(titleC, a), true);
        if (ticked) {  // a tick beside the title
            float tx = X + 44 + gfx.textWidth(tr(T.title), 40, true), ty = Y + 70;
            float s = ui::ease((tick >= 0 ? tick : 1.0f) / 0.25f);
            DrawLineEx({(tx) * K(), (ty) * K()}, {(tx + 10 * s) * K(), (ty + 10 * s) * K()}, 5 * K(), fade({120, 230, 140, 255}, a));
            if (s > 0.5f) DrawLineEx({(tx + 10) * K(), (ty + 10) * K()}, {(tx + 10 + 20 * (s - 0.5f) * 2) * K(), (ty + 10 - 22 * (s - 0.5f) * 2) * K()}, 5 * K(),
                                     fade({120, 230, 140, 255}, a));
        }
        // the instruction, with its key as a keycap
        std::string what = tr(T.what);
        size_t at = what.find("{0}");
        float x = X + 36, y = Y + 104;
        if (at == std::string::npos || T.key.empty()) {
            gfx.text(what, x, y + 3, 24, fade(kDim, a));
        } else {
            std::string before = what.substr(0, at), after = what.substr(at + 3);
            gfx.text(before, x, y + 3, 24, fade(kDim, a));
            x += gfx.textWidth(before, 24) + 4;
            x += ui::keycap(T.key, x, y + 2, a) + 4;
            gfx.text(after, x, y + 3, 24, fade(kDim, a));
        }
        // how far along this step, and the whole tutorial
        if (step < DONE) {
            float p = tick >= 0 ? 1.0f : std::clamp(progress, 0.0f, 1.0f);
            rect(X + 24, Y + H - 8, (W - 48), 3, fade({255, 255, 255, 30}, a));
            rect(X + 24, Y + H - 8, (W - 48) * (step + p) / kSteps, 3, fade(kGold, a));
        }
    }
};

Next runLocal(Mode mode, Profile& prof, int port, const std::string& greeting, Where where = randomWhere()) {
    if (gModified && (port >= 0 || mode == Mode::Explore)) return Next::Menu;  // a modified copy: bot matches only
    const bool tutorial = gTutorialNext && port < 0 && mode == Mode::FFA;
    gTutorialNext = false;
    Tutorial tut;
    if (const char* e = std::getenv("MARTIAN_SEAS_TUTSTEP")) tut.step = std::clamp(std::atoi(e), 0, int(Tutorial::DONE) - 1);  // testing
    struct ClearOverlay { ~ClearOverlay() { gOverlay = nullptr; } } clearOverlay;
    if (tutorial) gOverlay = [&tut] { tut.draw(); };
    gWheel.prof = &prof;
    loadingFrame(mode != Mode::Explore ? tr("Building the arena...") : where.globe.mars() ? tr("Landing on Mars...")
                                                                                  : trf("Landing on {0}...", {where.globe.name}));
    World w;
    uint32_t seed = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0x7fffffff);
    if (const char* e = std::getenv("MARTIAN_SEAS_SEED")) seed = uint32_t(std::atoll(e));  // for testing: the same map every time
    w.generate(seed, mode, where.site, where.lat, where.lon, where.globe);
    {
        std::string at = w.siteName;
        if (where.site >= 0) at += " (" + siteLabel(w.lat, w.lon) + ")";
        w.addFeed(trf(mode == Mode::Explore ? "Landed at {0} - {1}" : "Battle at {0} - {1}", {at, tr(w.style.blurb)}), 8);
    }
    w.doomRate = settings.doom;
    w.paradoxRate = settings.paradox;
    if (mode != Mode::Explore && mode != Mode::Survival && gNextRules.on()) {  // a custom mode
        w.rules = gNextRules;
        w.applyRules();
        w.addFeed(trf("Custom mode: {0}", {w.rules.name}), 8);
    }
    gNextRules = Rules{};
    w.setupPlayers(prof.name, (prof.isOwner() || prof.testMode()) && mode != Mode::Explore);
    if (tutorial) {  // just you: nobody to knock you out while you learn
        w.players.resize(1);
        w.feed.clear();
        w.addFeed(tr("Tutorial: just you on Mars. Take your time."), 8);
    }
    if (!prof.guest) {  // the suit you bought, and the gun you start with
        std::string err;
        if (!prof.walletReady()) prof.loadWallet(err);
        bool battle = mode != Mode::Explore;
        w.setCustom(0, prof.customGun(), prof.customSuit(), prof.customSkin());
        w.setKit(0, prof.kitSuit(), battle ? prof.kitGun() : -1, prof.hidden(), battle ? prof.kitSecondary() : -1, prof.kitSkin());
        w.setEmotes(0, prof.emotes());
        w.setBody(0, prof.body());
        w.setGunLooks(0, prof.gunLooks());
        prof.storeAnims();
    }
    if (const char* r = std::getenv("MARTIAN_SEAS_EMOTE_RECIPE")) w.setEmotes(0, {r});  // for screenshots: slot 1
    if (const char* r = std::getenv("MARTIAN_SEAS_BODY_RECIPE")) w.setBody(0, r);  // for screenshots
    if (const char* r = std::getenv("MARTIAN_SEAS_GUN_RECIPE")) w.setGunLooks(0, {r});  // for screenshots
    if (const char* b = std::getenv("MARTIAN_SEAS_BAG")) {  // for screenshots: parts in the bag, e.g. "66 34 113 50"
        std::istringstream is(b);
        for (int& x : w.players[0].bag) if (!(is >> x)) x = -1;
    }
    if (!greeting.empty()) w.addFeed(greeting, 6);

    int lfd = -1;
    std::vector<Remote> remotes;
    ModelInbox modelInbox;  // custom models sent to us
    double modelAskAt = 0;
    std::map<std::string, int> modelAsked;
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
    // Anti-cheat: remove someone (a flood of messages, an aimbot), tell everyone,
    // and file a report for the moderators.
    auto cheatKick = [&](Remote& r, const std::string& why) {
        if (r.closeAt > 0) return;
        const Player* p = findPlayer(w, r.conn.playerId);
        std::string name = p ? p->name : r.addr;
        r.conn.out += "CHEAT\n";
        r.closeAt = GetTime() + 0.5;
        if (r.conn.playerId >= 0) w.humanLeave(r.conn.playerId);
        r.conn.playerId = -1;
        notice("cheat", name);
        std::deque<std::string> context = gSocial.history;
        context.push_back("[anti-cheat] " + why);
        fileReport(nullptr, "anti-cheat", name, 0, context);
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
    startLook(look);
    bool captured = true;
    DisableCursor();
    Next result = Next::Menu;
    double lastSnap = 0;
    std::vector<Input> inputs;
    MatchTracker tracker;
    float time = 0;
    bool wasAlive = true;
    hud.say(opt("Camera", camName(settings.camMode)));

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
                if (GetTime() - modelAskAt > 4) {  // models we saw but don't have: ask whoever wears them
                    modelAskAt = GetTime();
                    touchClips(w);
                    auto miss = missingModels();
                    for (auto& h : missingClips()) miss.push_back(h);
                    for (auto& h : miss)
                        if (++modelAsked[h] <= 5)
                            for (auto& r : remotes) {
                                const Player* q = r.conn.playerId >= 0 ? findPlayer(w, r.conn.playerId) : nullptr;
                                if (q && q->uses(h)) { r.conn.out += "MGET " + h + "\n"; break; }
                            }
                }
                for (auto& r : remotes) {
                    netPump(r.conn);
                    if (r.closeAt > 0) {  // kicked: say nothing more, close soon
                        r.conn.in.clear();
                        if (GetTime() > r.closeAt) r.conn.closed = true;
                    }
                    // Anti-cheat: a normal copy sends one input a frame (at most 240 a
                    // second) and 25 voice packets a second. Anything far beyond that
                    // is thrown away, and someone who keeps it up is removed.
                    {
                        double now = GetTime(), gap = r.budgetAt > 0 ? now - r.budgetAt : 0;
                        r.budgetAt = now;
                        r.budget = std::min(800.0, r.budget + 400 * gap);
                        r.voxBudget = std::min(50.0, r.voxBudget + 30 * gap);
                        if (now - r.dropSince > 10) { r.dropSince = now; r.dropped = 0; }
                    }
                    std::string line;
                    while (netLine(r.conn, line)) {
                        if (r.closeAt > 0) break;
                        if (r.budget < 1) {
                            if (++r.dropped > 1500) cheatKick(r, "flooding the game with messages");
                            continue;
                        }
                        r.budget -= 1;
                        if (line.rfind("VER ", 0) == 0) {
                            r.version = line.substr(4, 20);
                        } else if (line.rfind("JOIN ", 0) == 0 && r.conn.playerId < 0) {
                            if (r.version != kGameVersion) {  // games of different versions don't understand each other
                                r.conn.out += std::string("OLD ") + kGameVersion + "\n";
                                r.closeAt = GetTime() + 0.5;
                                continue;
                            }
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
                            if (w.rules.on()) r.conn.out += "RULES " + encodeRules(w.rules) + "\n";  // a custom mode
                        } else if (line.rfind("IN ", 0) == 0) {
                            std::istringstream is(line.substr(3));
                            int f = 0, g = -1, up = 0, down = 0, glide = 0, use = 0, helper = 0, mel = 0, gren = 0, swp = 0, emo = 0, upg = 0;
                            float pitch = 0;
                            is >> r.input.move >> r.input.strafe >> r.input.angle >> f >> g >> pitch >> up >> down >> glide >> use >> helper;
                            int insp = 0, kit = -1;
                            is >> mel >> gren >> swp >> emo >> upg >> insp >> kit;  // older clients send none of these
                            if ((kit >= 0 && kit < kBagSize) || kit == kKitPlace) r.input.kit = kit;
                            if (upg == 1) r.input.upgrade = true;
                            if (insp == 1) r.input.inspect = true;
                            if (emo > 0 && emo <= kMaxEmotes) r.input.emote = emo;
                            if (swp == 1) r.input.swap = true;
                            if (mel == 1) r.input.melee = true;
                            if (gren == 1) r.input.grenade = true;
                            r.input.fire = f != 0;
                            r.input.pitch = pitch;
                            r.input.up = up;
                            r.input.down = down;
                            if (glide) r.input.glide = true;  // kept until the next step uses it
                            if (use) r.input.use = true;
                            if (helper) r.input.helper = true;
                            if (g >= 0) r.input.gun = g;
                            r.input.useAngle = true;
                        } else if (line.rfind("KIT ", 0) == 0 && r.conn.playerId >= 0) {  // shop suit and gun
                            std::istringstream is(line.substr(4));
                            int suit = 0, gun = -1, hidden = 0, sec = -1, skin = 0;
                            is >> suit >> gun >> hidden >> sec >> skin;
                            std::string rg, rs, rk;  // custom items' recipes (newer clients)
                            is >> rg >> rs >> rk;
                            for (auto* x : {&rg, &rs, &rk}) if (*x == "-") x->clear();
                            w.setCustom(r.conn.playerId, rg, rs, rk);
                            bool battle = w.mode != Mode::Explore;
                            w.setKit(r.conn.playerId, suit, battle ? gun : -1, hidden, battle ? sec : -1, skin);
                        } else if (line.rfind("EMOTES ", 0) == 0 && r.conn.playerId >= 0) {  // the emotes they made
                            std::istringstream is(line.substr(7));
                            std::vector<std::string> list;
                            for (std::string e; list.size() < size_t(kMaxEmotes) && is >> e;) list.push_back(e == "-" ? "" : e);
                            w.setEmotes(r.conn.playerId, list);
                            askAssets(r.conn.out, list);
                        } else if (line.rfind("BODY ", 0) == 0 && r.conn.playerId >= 0) {  // their custom body
                            w.setBody(r.conn.playerId, line.substr(5));
                            askAssets(r.conn.out, {line.substr(5)});
                        } else if (line.rfind("GUNS ", 0) == 0 && r.conn.playerId >= 0) {  // their gun looks
                            std::istringstream is(line.substr(5));
                            std::vector<std::string> list;
                            for (std::string g; list.size() < size_t(kMaxGunLooks) && is >> g;) list.push_back(g);
                            w.setGunLooks(r.conn.playerId, list);
                            askAssets(r.conn.out, list);
                        } else if (line.rfind("MFILE ", 0) == 0 && r.conn.playerId >= 0) {  // a model we asked for
                            std::string done;
                            if (modelInbox.add(line, done)) forgetImportedModel(done), forgetClip(done);
                        } else if (line.rfind("MGET ", 0) == 0 && r.conn.playerId >= 0) {  // someone wants a model we have
                            if (r.modelsSent < 24)
                                for (auto& c : modelChunks(line.substr(5))) r.conn.out += c + "\n";
                            ++r.modelsSent;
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
                            if (r.voxBudget < 1) { ++r.dropped; continue; }
                            r.voxBudget -= 1;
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
            if (me.alive && !wasAlive) { look.yaw = me.a; look.pitch = 0; startLook(look); }  // face where you spawned
            wasAlive = me.alive;
            inputs[0] = active ? readInput(look, captured) : Input();
            if (active) inputs[0].gun = gunInput(&me);
            static const int testEmote = std::getenv("MARTIAN_SEAS_EMOTE") ? std::atoi(std::getenv("MARTIAN_SEAS_EMOTE")) : 0;
            if (testEmote > 0 && me.alive && me.emoteT <= 0) inputs[0].emote = testEmote;  // for screenshots: keep playing one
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
                    r.input.glide = r.input.use = r.input.helper = r.input.melee = r.input.grenade = r.input.swap = false;
                    r.input.emote = 0;
                    r.input.inspect = false;
                    r.input.kit = -1;
                }
            w.step(dt, inputs);
            for (int id : w.cheaters)  // anti-cheat caught an aimbot (never the host: their game decides)
                if (Remote* r = remoteFor(id)) cheatKick(*r, "aimbot: snapped dead onto targets again and again");
            w.cheaters.clear();
            if (tutorial) {
                tut.update(w, inputs[0], look, hud.bigMap, dt);
                w.timeLeft = std::max(w.timeLeft, 120.0f);  // no clock running out on you
            }
            static const bool testKO = std::getenv("MARTIAN_SEAS_KO") != nullptr;  // for screenshots: go down every few seconds
            static float koT = 0;
            if (testKO && w.players[0].alive && (koT += dt) > 1.5f) { koT = 0; w.knockOut(0); }

            // --- account stats
            prof.played(dt);
            if (mode == Mode::Explore) {
                for (auto& l : w.landmarks) if (l.found) prof.pending.landmarks.insert(l.name), prof.discovered("l:" + l.name);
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
            ts.survival = mode == Mode::Survival;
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
        if (tutorial && tut.finished()) {
            markTutorialSeen();
            gOverlay = nullptr;
            EnableCursor();
            captured = false;
            gGameBackOn = gGameBack != nullptr;  // the practice ground stays in view, blurred
            gGameBackT0 = GetTime();
            int c = Menu::choose(tr("Tutorial complete"), {tr("Play Free For All"), tr("Back to the menu")});
            gGameBackOn = false;
            gAfterTutorial = c == 0;
            break;
        }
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
// Official servers (server/README.md): match servers on the machine set under
// Settings -> Online server, on ports from kOfficialPort up. Each answers "INFO"
// with its version, mode, people, places, map and name.
constexpr int kOfficialPort = 47100, kOfficialCount = 6;
struct OfficialServer {
    std::string host, name, version;
    int port = 0, mode = 0, people = 0, places = 0, site = 0;
};
std::vector<OfficialServer> findOfficialServers() {
    std::string host = loadOnlineServer().matchHost;
    if (const char* h = std::getenv("MARTIAN_SEAS_OFFICIAL")) host = h;  // for testing
    std::vector<OfficialServer> found;
#if defined(__EMSCRIPTEN__)
    host.clear();  // a browser can't open game connections
#endif
    if (host.empty()) return found;
    std::vector<std::string> replies(kOfficialCount);
    std::vector<std::thread> asks;
    for (int i = 0; i < kOfficialCount; ++i)  // all at once: a firewall that drops a port makes it wait
        asks.emplace_back([&, i] { replies[size_t(i)] = netAsk(host, kOfficialPort + i, "INFO", 3.0); });
    // keep the window alive while they answer
    std::atomic<bool> done{false};
    std::thread joiner([&] { for (auto& t : asks) t.join(); done = true; });
    while (!done) {
        if (closing()) break;
        gBack->draw();
        gfx.text(tr("Looking for official servers..."), 90, 330, 40, kText, true);
        EndDrawing();
    }
    joiner.join();
    for (int i = 0; i < kOfficialCount; ++i) {
        std::istringstream is(replies[size_t(i)]);
        std::string tag;
        OfficialServer o;
        if (!(is >> tag >> o.version >> o.mode >> o.people >> o.places >> o.site) || tag != "INFO") continue;
        std::getline(is, o.name);
        while (!o.name.empty() && o.name[0] == ' ') o.name.erase(0, 1);
        o.host = host;
        o.port = kOfficialPort + i;
        found.push_back(o);
    }
    return found;
}

Next runJoin(const std::string& host, int port, Profile& prof);

// "Join a game": the official servers, or any host by its address.
Next joinMenu(Profile& prof, std::string& host, std::string& portStr) {
    std::vector<OfficialServer> servers = findOfficialServers();
    std::vector<std::string> items, notes;
    for (auto& o : servers) {
        std::string where = o.site >= 0 && o.site < kSiteCount ? kSites[o.site].name : "";
        items.push_back(o.name.empty() ? std::string(modeName(Mode(o.mode))) : o.name);
        if (o.version != kGameVersion) notes.push_back(trf("needs Martian Seas {0}", {o.version}));
        else notes.push_back(trf("{0}   {1}/{2} people", {where, std::to_string(o.people), std::to_string(o.places)}));
    }
    items.push_back(tr("Enter an address"));
    notes.push_back(tr("a friend's game, or another server"));
    items.push_back(tr("Back"));
    notes.push_back("");
    int c = Menu::choose(servers.empty() ? tr("Join a game") : tr("Join a game - official servers"), items, 0, notes);
    if (c < 0 || c == int(items.size()) - 1) return Next::Menu;
    if (c < int(servers.size())) {
        if (servers[size_t(c)].version != kGameVersion) {
            Menu::tell(trf("That game runs Martian Seas {0} and you have {1}. You both need the same version.", {servers[size_t(c)].version, kGameVersion}));
            return Next::Menu;
        }
        return runJoin(servers[size_t(c)].host, servers[size_t(c)].port, prof);
    }
    if (!Menu::ask(tr("Host address"), host) || !Menu::ask(tr("Port"), portStr)) return Next::Menu;
    return runJoin(host, std::atoi(portStr.c_str()), prof);
}

Next runJoin(const std::string& host, int port, Profile& prof) {
    if (gModified) return Next::Menu;  // a modified copy: bot matches only
    gWheel.prof = &prof;
    loadingFrame(trf("Connecting to {0} ...", {host + ":" + std::to_string(port)}));
    std::string err;
    Conn conn;
    conn.fd = netConnect(host, port, err);
    if (conn.fd < 0) { Menu::tell(trf("Could not connect: {0}", {err})); return Next::Menu; }
    conn.out = std::string("VER ") + kGameVersion + "\nJOIN " + sanitizeName(prof.name) + "\n";
    if (!prof.guest) {  // what you bought in the shop (older hosts ignore it)
        std::string err;
        if (!prof.walletReady()) prof.loadWallet(err);
        conn.out += "KIT " + std::to_string(prof.kitSuit()) + " " + std::to_string(prof.kitGun()) + " " + std::to_string(prof.hidden()) +
                    " " + std::to_string(prof.kitSecondary()) + " " + std::to_string(prof.kitSkin());
        for (const std::string& rc : {prof.customGun(), prof.customSuit(), prof.customSkin()}) conn.out += " " + (rc.empty() ? std::string("-") : rc);
        conn.out += "\nEMOTES";
        for (const std::string& e : prof.emotes()) conn.out += " " + (e.empty() ? std::string("-") : e);
        conn.out += "\n";
        if (!prof.body().empty()) conn.out += "BODY " + prof.body() + "\n";
        prof.storeAnims();
        auto looks = prof.gunLooks();
        if (const char* r = std::getenv("MARTIAN_SEAS_GUN_RECIPE")) looks = {r};  // for tests
        if (!looks.empty()) {
            conn.out += "GUNS";
            for (auto& g : looks) conn.out += " " + g;
            conn.out += "\n";
        }
    }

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
            if (line.rfind("OLD ", 0) == 0) {
                netClose(conn);
                Menu::tell(trf("That game runs Martian Seas {0} and you have {1}. You both need the same version.", {line.substr(4, 20), kGameVersion}));
                return Next::Menu;
            }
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
    w.generate(seed, battleMode(mode) ? Mode(mode) : Mode::FFA, std::clamp(site, -1, kSiteCount - 1), lat, lon, globe);
    w.setupPlayers("x");
    SurfaceView sv;
    sv.build(w);
    Hud hud;
    Look look;
    bool captured = true, wasAlive = false;
    DisableCursor();
    std::vector<std::string> pending;
    std::string lost;
    ModelInbox modelInbox;  // custom models coming in
    double modelAskAt = 0;
    std::map<std::string, int> modelAsked;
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
            else if (line.rfind("RULES ", 0) == 0) {  // the host's custom mode
                Rules r;
                if (decodeRules(line.substr(6), r) && int(w.mode) == r.base) {
                    w.rules = r;
                    w.applyRules();
                    w.addFeed(trf("Custom mode: {0}", {r.name}), 8);
                }
            }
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
            else if (line == "CHEAT") { lost = tr("Anti-cheat removed you from the game."); return false; }
            else if (line == "BANNED") { lost = tr("The host banned you from their games."); return false; }
            else if (line.rfind("MGET ", 0) == 0) {  // the host wants a model (ours)
                for (auto& c : modelChunks(line.substr(5))) conn.out += c + "\n";
            } else if (line.rfind("MFILE ", 0) == 0) {  // someone's model, passed on by the host
                std::string done;
                if (modelInbox.add(line, done)) forgetImportedModel(done), forgetClip(done);
            }
            else pending.push_back(line);
        }
        if (GetTime() - modelAskAt > 4) {  // models we saw but don't have
            modelAskAt = GetTime();
            touchClips(w);
            auto miss = missingModels();
            for (auto& h : missingClips()) miss.push_back(h);
            for (auto& h : miss)
                if (++modelAsked[h] <= 5) conn.out += "MGET " + h + "\n";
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
        prof.played(dt);
        if (haveSnap) tracker.update(w, myId, prof);
        if (me && haveSnap) {
            if (!look.set || (me->alive && !wasAlive)) {
                look.yaw = me->a; look.pitch = 0;
                startLook(look);
                look.set = true;
            }
            wasAlive = me->alive;
        }
        char buf[192];
        std::snprintf(buf, sizeof buf, "IN %.2f %.2f %.4f %d %d %.4f %d %d %d %d %d %d %d %d %d %d %d %d\n", in.move, in.strafe, look.yaw, int(in.fire), wantGun,
                      look.pitch, int(in.up), int(in.down), int(in.glide), int(in.use), int(in.helper), int(in.melee), int(in.grenade), int(in.swap),
                      in.emote, int(in.upgrade), int(in.inspect), in.kit);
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
            ts.survival = w.mode == Mode::Survival;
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
    if (gModified) return Next::Menu;  // a modified copy: bot matches only
    loadingFrame(tr("Generating the solar system..."));
    if (fresh || gTrip.seed == 0) {
        gTrip = Trip{};
        gTrip.seed = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0x7fffffff) | 1;
        if (const char* e = std::getenv("MARTIAN_SEAS_SYSTEM")) gTrip.system = std::clamp(std::atoi(e), 0, 5);  // for testing
    }
    Space s(gTrip.seed, gTrip.system);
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
    if (s.system() != 0 && s.messageT <= 0) {
        s.message = trf("{0}: {1}", {s.info().name, tr(s.info().blurb())});
        s.messageT = 6;
    }
    SpaceView view;
    view.build(s);
    Hud hud;
    bool captured = true;
    DisableCursor();
    Next result = Next::Menu;
    float time = 0;
    hud.say(opt("Camera", spaceCamName(settings.spaceCam)));
    // The star map (J): pick another system and warp there.
    const std::vector<StarSystem> systems = starSystems(gTrip.seed);
    bool mapOpen = false;
    int mapSel = s.system();
    float warpT = -1;  // warping: 0 .. kWarp, the jump happens halfway
    int warpTo = 0;
    const float kWarp = 2.4f;
    auto keepFound = [&]() {  // what you found here stays found
        for (auto& n : s.foundNames())
            if (std::find(gTrip.found.begin(), gTrip.found.end(), n) == gTrip.found.end()) gTrip.found.push_back(n);
    };
    while (true) {
        float dt = std::min(0.05f, GetFrameTime());
        time += dt;
        {
            touch::Scene ts;
            ts.space = true;
            touch::gameFrame(ts);
        }
        if (!commonKeys(hud, captured, true)) break;
        if (warpT < 0 && (IsKeyPressed(KEY_J) || touch::pressed(touch::STARMAP))) {
            mapOpen = !mapOpen;
            mapSel = s.system();
            if (mapOpen) EnableCursor(); else if (captured) DisableCursor();
        }
        if (warpT >= 0) {
            float before = warpT;
            warpT += dt;
            if (before < kWarp / 2 && warpT >= kWarp / 2) {  // the jump itself, under the flash
                keepFound();
                gTrip.system = warpTo;
                gTrip.from = Globe{};
                s = Space(gTrip.seed, warpTo);
                s.marsGone = gTrip.marsGone;
                s.doomRate = settings.doom;
                s.markFound(gTrip.found);
                view.build(s);
                const StarSystem& sys = s.info();
                s.message = trf("{0}: {1}", {sys.name, tr(sys.blurb())});
                s.messageT = 6;
            }
            if (warpT >= kWarp) warpT = -1;
        }
        SpaceInput in;
        if (mapOpen) {
            int n = int(systems.size());
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) mapSel = (mapSel + 1) % n;
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) mapSel = (mapSel + n - 1) % n;
            bool go = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
            // cards: the same layout the drawing below uses
            Vector2 m = GetMousePosition();
            m = {m.x / K(), m.y / K()};
            bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);  // a tap is a click too
            for (int i = 0; i < n; ++i) {
                Rectangle r{RW() / 2 - 430, 250.0f + i * 112, 860, 100};
                if (m.x >= r.x && m.x <= r.x + r.width && m.y >= r.y && m.y <= r.y + r.height) {
                    if (GetMouseDelta().x != 0 || GetMouseDelta().y != 0 || clicked) mapSel = i;
                    if (clicked) go = true;
                }
            }
            if (go) {
                mapOpen = false;
                if (captured) DisableCursor();
                if (mapSel != s.system()) { warpT = 0; warpTo = mapSel; }
            }
        }
        if (mapOpen || warpT >= 0) {
            // no flying while the map is up or the warp drive runs
        } else if (captured) {
            Vector2 d = lookDelta();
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
        if (mapOpen || warpT >= 0) in = SpaceInput{};
        s.update(dt, in);
        if (s.marsGone) gTrip.marsGone = true;
        prof.played(dt);
        for (auto& n : s.foundNames()) prof.pending.planets.insert(n), prof.discovered("p:" + n);
        if (s.landed) {
            const Body& b = s.bodies()[size_t(std::max(0, s.landedOn))];
            Where wh;
            wh.lat = std::round(s.landLat * 10) / 10;
            wh.lon = std::round(s.landLon * 10) / 10;
            if (b.kind == BODY_MOON) wh.globe = Globe{GLOBE_MOON, b.seed, b.name};
            else if (b.kind == BODY_PLANET) wh.globe = Globe{b.style, b.seed, b.name};
            gTrip.landing = wh;
            keepFound();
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
        {  // top: where you are; bottom left: how fast you go
            std::string head = std::string(tr("Explore Space")) + " - " + s.info().name + "   |   " + trf("Nearest {0}", {s.nearestInfo()});
            float tw = gfx.textWidth(head, 24, true);
            Hud::slant(RW() / 2 - tw / 2 - 24, 20, tw + 48, 40, Hud::kPanel, 10);
            Hud::slantEdge(RW() / 2 - tw / 2 - 24, 20, tw + 48, 40, fade(Hud::kCopper, 0.85f), 10, 1.5f);
            gfx.textCentered(head, RW() / 2, 27, 24, kText, true);
            hud.chips({{trf("Discovered {0}/{1}", {std::to_string(s.found()), std::to_string(s.total())}), kGold}});
            float sp = s.speed();
            Hud::meter(40, 1080 - 84, 440, 44, std::sqrt(sp / 6000), sp > 3000 ? Color{255, 150, 60, 255} : kSky, tr("SPEED"), std::to_string(int(sp + 0.5f)));
        }
        if (s.messageT > 0) gfx.textCentered(s.message, RW() / 2, 300, 44, fade(kGold, s.messageT), true);
        if (settings.spaceCam == SCAM_COCKPIT) {
            float cx = RW() / 2;
            DrawCircleLinesV({cx * K(), 540 * K()}, 18 * K(), {255, 255, 255, 160});
        }
        if (!mapOpen && warpT < 0) {  // the way to other stars
            std::string t = tr("J  Star map");
            float tw = gfx.textWidth(t, 18, true);
            Hud::slant(RW() - 44 - tw - 30, 200, tw + 30, 30, Hud::kPanel, 7);
            gfx.text(t, RW() - 44 - tw - 15, 205, 18, kSky, true);
        }
        if (warpT >= 0) {  // the warp: stars stretch into lines, a flash, and a new sky
            float k = warpT / kWarp;
            float streak = k < 0.5f ? k * 2 : (1 - k) * 2;  // grows, then shrinks after the jump
            Rng wr(1234);
            float cx = RW() / 2, cy = 540;
            for (int i = 0; i < 260; ++i) {
                float a = wr.uni(0, 2 * PI), d0 = wr.uni(30, 900);
                float d1 = d0 + streak * streak * wr.uni(200, 900);
                Color c = i % 3 ? Color{200, 220, 255, 255} : Color{255, 220, 180, 255};
                c.a = (unsigned char)(255 * std::min(1.0f, streak * 1.5f));
                DrawLineEx({(cx + std::cos(a) * d0) * K(), (cy + std::sin(a) * d0) * K()}, {(cx + std::cos(a) * d1) * K(), (cy + std::sin(a) * d1) * K()},
                           (1 + streak * 2.5f) * K(), c);
            }
            DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), {40, 60, 140, (unsigned char)(90 * streak)});
            float flash = std::max(0.0f, 1 - std::fabs(k - 0.5f) * 7);
            DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), {255, 255, 255, (unsigned char)(255 * flash)});
            if (k < 0.5f) gfx.textCentered(trf("Warping to {0}...", {systems[size_t(warpTo)].name}), RW() / 2, 760, 34, fade(kText, streak), true);
        }
        if (mapOpen) {  // the star map
            DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), {4, 6, 16, 200});
            gfx.text(tr("STAR MAP"), RW() / 2 - 430, 150, 54, kGold, true);
            gfx.text(tr("Pick a star and warp there. Up/Down and Enter, or click. J closes the map."), RW() / 2 - 430, 212, 20, kDim, true);
            for (size_t i = 0; i < systems.size(); ++i) {
                const StarSystem& sys = systems[i];
                float x = RW() / 2 - 430, y = 250.0f + float(i) * 112;
                bool sel = int(i) == mapSel, here = int(i) == s.system();
                Hud::slant(x, y, 860, 100, sel ? Color{40, 44, 64, 235} : Hud::kPanel, 12);
                if (sel) Hud::slantEdge(x, y, 860, 100, kGold, 12, 2);
                // the star: a glowing disc in its colour (two for a binary)
                auto disc = [&](float px, float py, float rr, const float* c) {
                    Color cc{(unsigned char)std::min(255.0f, 220 * c[0] + 30), (unsigned char)std::min(255.0f, 220 * c[1] + 30),
                             (unsigned char)std::min(255.0f, 220 * c[2] + 30), 255};
                    for (int g = 4; g >= 1; --g) DrawCircleV({px * K(), py * K()}, rr * (1 + g * 0.3f) * K(), {cc.r, cc.g, cc.b, (unsigned char)(28 + 10 * (4 - g))});
                    DrawCircleV({px * K(), py * K()}, rr * K(), cc);
                    DrawCircleV({(px - rr * 0.25f) * K(), (py - rr * 0.25f) * K()}, rr * 0.45f * K(), {255, 255, 255, 120});
                };
                float sr = sys.kind == STAR_BLUE_GIANT ? 30 : sys.kind == STAR_RED_DWARF ? 16 : sys.kind == STAR_WHITE_DWARF ? 9
                           : sys.kind == STAR_NEUTRON ? 7 : 22;
                if (sys.kind == STAR_BINARY) {
                    float b2[3] = {1.0f, 0.55f, 0.3f};
                    disc(x + 52, y + 42, 18, sys.star);
                    disc(x + 82, y + 64, 12, b2);
                } else {
                    disc(x + 66, y + 50, sr, sys.star);
                }
                if (sys.kind == STAR_NEUTRON) {  // its beams
                    float a = float(GetTime()) * 2.5f;
                    for (int sg = -1; sg <= 1; sg += 2)
                        DrawLineEx({(x + 66) * K(), (y + 50) * K()}, {(x + 66 + sg * std::cos(a) * 44) * K(), (y + 50 + sg * std::sin(a) * 44 * 0.6f) * K()},
                                   3 * K(), {150, 170, 255, 200});
                }
                if (sys.kind == STAR_WHITE_DWARF) DrawRing({(x + 66) * K(), (y + 50) * K()}, 26 * K(), 34 * K(), 0, 360, 40, {90, 220, 200, 110});
                gfx.text(sys.name, x + 140, y + 16, 30, sel ? kGold : kText, true);
                gfx.text(tr(sys.blurb()), x + 140, y + 58, 20, kDim, true);
                if (here) {
                    std::string t = tr("YOU ARE HERE");
                    gfx.text(t, x + 860 - 30 - gfx.textWidth(t, 18, true), y + 40, 18, kGood, true);
                }
                // a strip of its sky colour along the right edge
                Color sk{(unsigned char)std::min(255.0f, 120 * sys.sky[0]), (unsigned char)std::min(255.0f, 120 * sys.sky[1]),
                         (unsigned char)std::min(255.0f, 120 * sys.sky[2]), 200};
                rect(x + 860 - 12, y + 10, 4, 80, sk);
            }
        }
        if (touch::active()) touch::draw();
        if (time < 12 && !mapOpen) gfx.textCentered(tr("Fly into a planet or moon to land"), RW() / 2, 1080 - 150, 24, fade(kGold, std::min(1.0f, 12 - time)), true);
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
                row("Worlds visited", std::to_string(s.planets.size())), row("Time played", playTime(s.playSeconds)),
                row("Coins", std::to_string(s.balance()) + "   (" + std::to_string(s.owned.size()) + " " + tr("items owned") + ")")});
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
// The shop: suits and a gun to start every life with, for coins earned by
// playing. Bought items are part of the account, so they are saved where the
// account is: on this computer, or on the online server.
// ---------------------------------------------------------------------------
// A little astronaut in a suit (nullptr: the plain one), for the shop's cards.
void suitIcon(float cx, float cy, float s, const ShopItem* it, int hidden = 0) {
    float k = K();
    auto circ = [&](float x, float y, float r, Color c) { DrawCircleV({(cx + x * s) * k, (cy + y * s) * k}, r * s * k, c); };
    auto box = [&](float x, float y, float w, float h, float r, Color c) {
        DrawRectangleRounded({(cx + x * s) * k, (cy + y * s) * k, w * s * k, h * s * k}, r, 8, c);
    };
    auto on = [&](int part) { return !(hidden & part); };
    Color suit = it ? Color{it->r, it->g, it->b, 255} : Color{236, 234, 228, 255};
    Color acc = it && it->aa ? Color{it->ar, it->ag, it->ab, 255} : suit;
    Color visor = !on(1) ? Color{26, 32, 44, 255} : it ? Color{it->vr, it->vg, it->vb, 255} : Color{214, 160, 60, 255};
    int style = it && on(256) ? it->style : STYLE_PLAIN;
    Color shade{(unsigned char)(suit.r * 0.72f), (unsigned char)(suit.g * 0.72f), (unsigned char)(suit.b * 0.72f), 255};
    Color team{230, 120, 50, 255};
    if (style == STYLE_COMMANDER) box(-0.58f, -0.05f, 1.16f, 1.2f, 0.25f, fade(acc, 0.95f));  // cape behind
    box(-0.62f, -0.05f, 0.26f, 0.62f, 0.5f, shade);  // backpack edges
    box(0.36f, -0.05f, 0.26f, 0.62f, 0.5f, shade);
    if (style == STYLE_HEAVY) box(-0.22f, -0.16f, 0.44f, 0.2f, 0.6f, acc);  // big tank top
    box(-0.44f, 0.05f, 0.88f, 0.78f, 0.35f, suit);   // body
    box(-0.40f, 0.74f, 0.34f, 0.5f, 0.4f, suit);     // legs
    box(0.06f, 0.74f, 0.34f, 0.5f, 0.4f, suit);
    box(-0.40f, 0.95f, 0.34f, 0.3f, 0.4f, acc);      // shins
    box(0.06f, 0.95f, 0.34f, 0.3f, 0.4f, acc);
    box(-0.42f, 1.12f, 0.38f, 0.16f, 0.5f, it && it->aa ? acc : shade);  // boots
    box(0.04f, 1.12f, 0.38f, 0.16f, 0.5f, it && it->aa ? acc : shade);
    if (on(8)) {  // shoulder pads
        Color pad = style == STYLE_COMMANDER ? visor : style == STYLE_ARMOR || style == STYLE_HEAVY ? acc : team;
        float r = style == STYLE_ARMOR || style == STYLE_HEAVY ? 0.2f : 0.14f;
        circ(-0.44f, 0.12f, r, pad);
        circ(0.44f, 0.12f, r, pad);
    }
    if (style == STYLE_ARMOR) box(-0.34f, 0.12f, 0.68f, 0.36f, 0.3f, acc);  // chest plate
    if (style == STYLE_SCOUT) { box(-0.2f, 0.06f, 0.08f, 0.7f, 0.5f, acc); box(0.12f, 0.06f, 0.08f, 0.7f, 0.5f, acc); }
    if (style == STYLE_COMMANDER) box(-0.42f, 0.2f, 0.84f, 0.08f, 0.5f, visor);  // sash
    if (style == STYLE_SCOUT) box(-0.06f, -0.98f, 0.12f, 0.3f, 0.6f, acc);       // fin
    if (style == STYLE_COMMANDER) box(-0.05f, -0.92f, 0.1f, 0.2f, 0.6f, visor);  // crest
    circ(0, -0.36f, 0.46f, suit);                    // helmet
    box(-0.30f, -0.56f, 0.60f, 0.34f, 0.6f, visor);  // visor
    box(-0.20f, -0.50f, 0.16f, 0.07f, 1.0f, {255, 255, 255, 120});
    if (on(16)) { box(0.22f, -1.02f, 0.04f, 0.3f, 0.5f, {120, 122, 128, 255}); circ(0.24f, -1.04f, 0.06f, team); }  // antenna
    if (on(4) && style != STYLE_ARMOR) box(-0.16f, 0.22f, 0.32f, 0.2f, 0.3f, {70, 200, 235, 255});  // chest display
}

// The daily reward: once a day, more MarsCoin the longer the streak, and a
// MarsGem every 7th day. A missed day takes a streak shield (up to 3, 50
// MarsCoin each in the shop) or starts the streak over.
long todayNumber() { return long(std::time(nullptr) / 86400); }

// After a crash: the game started again, and asks what happened.
void crashReportScreen(Profile& prof, const std::string& details) {
    std::string note;
    const bool boss = prof.isOwner();
    double t0 = GetTime();
    EnableCursor();
    freshFrame();
    auto wrap = [](const std::string& text, float size, float width) {
        std::vector<std::string> lines;
        std::string line, word;
        auto flush = [&] {
            std::string tryL = line.empty() ? word : line + " " + word;
            if (!line.empty() && gfx.textWidth(tryL, size) > width) lines.push_back(line), line = word;
            else line = tryL;
            word.clear();
        };
        for (char c : text) {
            if (c == ' ') flush();
            else if (c == '\n') { flush(); lines.push_back(line); line.clear(); }
            else word += c;
        }
        flush();
        if (!line.empty()) lines.push_back(line);
        return lines;
    };
    int choice = -1;  // 0 send, 1 don't
    while (!closing() && choice < 0) {
        for (int ch = GetCharPressed(); ch > 0; ch = GetCharPressed())
            if (ch >= 32 && ch < 127 && note.size() < 600) note += char(ch);
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !note.empty()) note.pop_back();
        int k = touch::keyboard(note, 600, false);
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || k > 0) choice = 0;
        if (IsKeyPressed(KEY_ESCAPE) || k < 0) choice = 1;
        float t = float(GetTime() - t0);
        gBack->draw();
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), {0, 0, 0, 140});
        float W = 1180, X = RW() / 2 - W / 2, Y = 150 + std::max(0.0f, 1 - t * 3) * 40;
        Hud::slant(X, Y, W, 760, {14, 12, 20, 240}, 18);
        Hud::slantEdge(X, Y, W, 760, fade(kBad, 0.8f), 18, 2);
        gfx.text(boss ? tr("Sorry Boss!") : tr("Sorry, the game crashed."), X + 50, Y + 34, 52, boss ? kGold : kText, true);
        gfx.text(tr("It started again. Tell us what you were doing, then send the report."), X + 52, Y + 104, 24, kText);
        // the box to write in
        float bx = X + 50, by = Y + 150, bw = W - 100, bh = 260;
        rect(bx, by, bw, bh, {0, 0, 0, 170});
        frame(bx, by, bw, bh, kGold, 2);
        std::string shown = note + (std::fmod(GetTime(), 1.0) < 0.5 ? "_" : " ");
        auto lines = wrap(note.empty() ? std::string() : shown, 24, bw - 40);
        if (note.empty()) gfx.text(std::string(tr("What were you doing when it crashed?")) + (std::fmod(GetTime(), 1.0) < 0.5 ? "_" : ""), bx + 20, by + 16, 24, kDim);
        size_t first = lines.size() > 7 ? lines.size() - 7 : 0;
        for (size_t i = first; i < lines.size(); ++i) gfx.text(lines[i], bx + 20, by + 16 + float(i - first) * 33, 24, kText);
        // what the game knows, small
        gfx.text(tr("Sent with it:"), bx, by + bh + 20, 18, kDim, true);
        auto det = wrap(details, 16, bw);
        for (size_t i = 0; i < det.size() && i < 6; ++i) gfx.text(det[i], bx, by + bh + 48 + float(i) * 22, 16, kDim);
        // the buttons
        auto btn = [&](const std::string& label, float x, float y, bool main) {
            float w = gfx.textWidth(label, 26, true) + 50;
            bool hot = mouseIn(x, y, w, 56);
            rect(x, y, w, 56, main ? (hot ? Color{90, 70, 30, 255} : Color{60, 48, 20, 255}) : (hot ? Color{50, 46, 60, 255} : Color{32, 30, 40, 255}));
            frame(x, y, w, 56, main ? kGold : Color{90, 86, 100, 255}, 2);
            gfx.text(label, x + 25, y + 13, 26, main ? kGold : kText, true);
            return hot && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        };
        float yb = Y + 760 - 86;
        if (btn(tr("Send the report"), X + 50, yb, true)) choice = 0;
        if (btn(tr("Don't send"), X + 50 + gfx.textWidth(tr("Send the report"), 26, true) + 50 + 20, yb, false)) choice = 1;
        gfx.text(tr("Enter sends    Esc doesn't"), X + W - 50 - gfx.textWidth(tr("Enter sends    Esc doesn't"), 20), yb + 18, 20, kDim);
        if (touch::active()) touch::drawKeyboard();
        EndDrawing();
    }
    if (choice != 0) return;
    std::string os =
#if defined(_WIN32)
        "Windows";
#elif defined(__APPLE__)
        "macOS";
#elif defined(__EMSCRIPTEN__)
        "browser";
#else
        "Linux";
#endif
    std::string json = "{\"version\":" + jsonQuote(MARTIAN_SEAS_VERSION) + ",\"os\":" + jsonQuote(os) + ",\"who\":" +
                       jsonQuote(prof.guest ? std::string("guest") : prof.name) + ",\"note\":" + jsonQuote(note) + ",\"crash\":" + jsonQuote(details) + "}";
    std::string err;
    if (prof.onlineAcct && prof.online.loggedIn()) {
        Menu::busy(tr("Sending..."));
        if (prof.online.sendCrashReport(json, err)) {
            Menu::show({boss ? tr("Sent. Thanks, Boss!") : tr("Sent. Thank you!"), tr("It goes to the people who make the game.")});
            return;
        }
    }
    queueCrashReport(json);
    Menu::show({tr("Saved. Thank you!"), tr("It will be sent the next time you sign in online.")});
}

// Crash reports saved earlier go when someone is signed in online.
void sendQueuedCrashReports(Profile& prof) {
    if (!prof.onlineAcct || !prof.online.loggedIn()) return;
    std::string all = takeQueuedCrashReports(), left;
    size_t at = 0;
    while (at < all.size()) {
        size_t nl = all.find('\n', at);
        std::string line = all.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
        at = nl == std::string::npos ? all.size() : nl + 1;
        std::string err;
        if (!line.empty() && !prof.online.sendCrashReport(line, err)) left += line + "\n";
    }
    requeueCrashReports(left);
}

void dailyReward(Profile& prof) {
    if (prof.guest || gModified) return;
    struct Refund {  // after the reward: the old emotes paid back
        Profile& p;
        ~Refund() {
            if (p.refunded <= 0) return;
            Menu::tell(trf("The shop's emotes are gone: now you make your own (Shop > Emotes). You got back the {0} MarsCoin you spent on them.",
                           {std::to_string(p.refunded)}));
            p.refunded = 0;
        }
    } refund{prof};
    if (!prof.walletReady()) {
        std::string err;
        if (!prof.loadWallet(err)) return;  // the server is down: try again later
    }
    long today = todayNumber(), last = prof.dailyDayNow();
    if (prof.testMode() && last >= today) last = today - 1;  // test mode: no waiting for tomorrow
    if (last >= today) return;
    long streak = prof.streakNow(), shields = prof.shieldsNow(), used = 0;
    bool lost = false;
    if (last < 0 || streak <= 0) streak = 1;
    else {
        long missed = today - last - 1;
        if (missed <= 0) streak++;
        else if (shields >= missed) { shields -= missed; used = missed; streak++; }
        else { streak = 1; lost = true; }
    }
    long coins = 25 + 5 * std::min(streak - 1, 10L);
    long gems = streak % 7 == 0 ? 1 : 0;
    prof.pending.dailyDay = today;
    prof.pending.dailyStreak = streak;
    prof.pending.shields = shields;
    prof.pending.coins += coins;
    prof.pending.gems += gems;
    prof.save();
    // The reward screen: this week's seven days, today's glowing, the MarsCoin counting up.
    const Color kCoinC{240, 196, 70, 255}, kGemC{110, 220, 255, 255};
    auto coinAt = [](float x, float y, float r, unsigned char a) {
        DrawCircleV({x * K(), y * K()}, r * K(), {240, 196, 70, a});
        DrawCircleV({x * K(), y * K()}, r * 0.62f * K(), {200, 150, 40, a});
        DrawCircleV({(x - r * 0.3f) * K(), (y - r * 0.3f) * K()}, r * 0.22f * K(), {255, 245, 200, (unsigned char)(a * 0.8f)});
    };
    auto gemAt = [](float x, float y, float r, unsigned char a) {
        Hud::poly({x * K(), y * K()}, 4, r * K(), 0, {110, 220, 255, a});
        Hud::poly({(x - r * 0.15f) * K(), (y - r * 0.2f) * K()}, 4, r * 0.4f * K(), 0, {220, 250, 255, a});
    };
    auto shieldAt = [](float x, float y, float r, bool full) {  // a little heater shield
        Color c = full ? Color{110, 200, 255, 255} : Color{90, 90, 100, 160};
        DrawRectangleRec({(x - r) * K(), (y - r) * K(), 2 * r * K(), r * K()}, c);
        DrawTriangle({(x - r) * K(), y * K()}, {x * K(), (y + r * 1.3f) * K()}, {(x + r) * K(), y * K()}, c);
        if (full) DrawRectangleRec({(x - r * 0.12f) * K(), (y - r * 0.8f) * K(), r * 0.24f * K(), r * 1.7f * K()}, {230, 245, 255, 200});
    };
    long week = (streak - 1) / 7;
    EnableCursor();
    freshFrame();
    double t0 = GetTime();
    while (!closing()) {
        float t = float(GetTime() - t0);
        if (t > 0.6f && (GetKeyPressed() != 0 || IsMouseButtonPressed(MOUSE_BUTTON_LEFT))) break;
        gBack->draw();
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), {0, 0, 0, 110});
        float in = std::min(1.0f, t * 3);  // slides in
        float W = 1180, X = RW() / 2 - W / 2, Y = 200 + (1 - in) * 40;
        Hud::slant(X, Y, W, 640, {12, 14, 24, (unsigned char)(235 * in)}, 18);
        Hud::slantEdge(X, Y, W, 640, fade(kCoinC, 0.7f * in), 18, 2);
        gfx.text(tr("DAILY REWARD"), X + 50, Y + 34, 52, kGold, true);
        if (prof.isOwner()) gfx.text(tr("Welcome back, Boss!"), X + 52, Y + 92, 24, kText, true);
        std::string day = trf("Day {0} of your streak", {std::to_string(streak)});
        gfx.text(day, X + W - 50 - gfx.textWidth(day, 28, true), Y + 50, 28, kText, true);
        // seven days
        for (int i = 0; i < 7; ++i) {
            long d = week * 7 + i + 1;
            float tx = X + 50 + i * 156, ty = Y + 130, tw = 140, th = 190;
            bool today = d == streak, past = d < streak;
            float pop = today ? 1 + 0.06f * std::sin(t * 5) : 1;
            Color bg = today ? Color{60, 48, 20, 255} : past ? Color{24, 26, 34, 255} : Color{32, 34, 46, 255};
            if (today) {
                for (int g = 3; g >= 1; --g)
                    rect(tx - g * 5, ty - g * 5, tw + g * 10, th + g * 10, {255, 200, 80, (unsigned char)(26 + 8 * std::sin(t * 4))});
            }
            rect(tx, ty, tw, th, bg);
            rect(tx, ty, tw, 4, today ? kCoinC : past ? Color{80, 170, 110, 255} : Color{70, 72, 90, 255});
            std::string dn = trf("Day {0}", {std::to_string(d)});
            gfx.textCentered(dn, tx + tw / 2, ty + 16, 20, today ? kGold : kDim, true);
            long dc = 25 + 5 * std::min(d - 1, 10L);
            unsigned char a = past ? 110 : 255;
            if (d % 7 == 0) {
                gemAt(tx + tw / 2, ty + 88, 26 * pop, a);
                coinAt(tx + tw / 2 + 36, ty + 112, 12, a);
            } else {
                coinAt(tx + tw / 2, ty + 88, 26 * pop, a);
            }
            gfx.textCentered("+" + std::to_string(dc), tx + tw / 2, ty + 138, 24, past ? kDim : today ? kGold : kText, true);
            if (past) {  // a tick
                float bx = tx + tw - 30, by = ty + th - 30;
                DrawLineEx({bx * K(), (by + 6) * K()}, {(bx + 7) * K(), (by + 13) * K()}, 4 * K(), {80, 200, 120, 255});
                DrawLineEx({(bx + 7) * K(), (by + 13) * K()}, {(bx + 20) * K(), (by - 4) * K()}, 4 * K(), {80, 200, 120, 255});
            }
        }
        // what you got today, counting up
        float k = std::clamp((t - 0.5f) / 1.2f, 0.0f, 1.0f);
        long shown = long(std::round(coins * (1 - (1 - k) * (1 - k))));
        float ry = Y + 360;
        coinAt(X + 80, ry + 28, 22, 255);
        gfx.text("+" + std::to_string(shown) + " MarsCoin", X + 118, ry + 8, 40, kGold, true);
        if (gems) {
            gemAt(X + 520, ry + 28, 22, 255);
            gfx.text("+" + std::to_string(gems) + " MarsGem", X + 556, ry + 8, 40, kGemC, true);
        } else {
            gfx.text(trf("A MarsGem in {0} more day(s)", {std::to_string(7 - streak % 7)}), X + 520, ry + 16, 24, kDim, true);
        }
        // shields
        float sy = Y + 450;
        gfx.text(tr("Streak shields"), X + 50, sy + 6, 24, kText, true);
        for (int i = 0; i < Profile::kMaxShields; ++i) shieldAt(X + 280 + i * 50, sy + 16, 15, i < shields);
        gfx.text(tr("they save your streak when you miss a day: 50 MarsCoin each"), X + 450, sy + 8, 20, kDim, true);
        std::string note = used ? trf("You missed {0} day(s): streak shields kept your streak going.", {std::to_string(used)})
                           : lost ? std::string(tr("You missed a day with no streak shield left: the streak starts over.")) : std::string();
        if (!note.empty()) gfx.text(note, X + 50, sy + 60, 22, used ? Color{110, 200, 255, 255} : kBad, true);
        gfx.textCentered(tr("Press any key"), X + W / 2, Y + 590, 22, fade(kDim, 0.6f + 0.4f * std::sin(t * 3)), true);
        EndDrawing();
    }
}

// Account settings: for now the owner's unlimited MarsCoin and MarsGems.
void accountSettings(Profile& prof) {
    if (!prof.walletReady()) {
        Menu::busy(tr("Loading..."));
        std::string err;
        if (!prof.loadWallet(err)) { Menu::tell(err); return; }
    }
    int sel = 0;
    for (;;) {
        std::vector<std::string> items, notes;
        bool owner = prof.isOwner();
        if (owner) {
            items.push_back(opt("Unlimited MarsCoin and MarsGems", tr(prof.unlimited() ? "on" : "off")));
            notes.push_back(tr("the owner's account: off to play with normal balances"));
        }
        items.push_back(trf("Daily streak: {0} day(s)   Streak shields: {1} of {2}",
                            {std::to_string(prof.streakNow()), std::to_string(prof.shieldsNow()), std::to_string(Profile::kMaxShields)}));
        notes.push_back(tr("buy shields in the shop: Extras"));
        items.push_back(tr("Back"));
        notes.push_back("");
        int c = Menu::choose(trf("Account settings: {0}", {prof.name}), items, sel, notes);
        if (c < 0 || c == int(items.size()) - 1) return;
        sel = c;
        if (owner && c == 0) {
            prof.pending.flags = prof.flagsNow() ^ 1;
            prof.save();
        }
    }
}


// Where add-on packs are looked for: next to the accounts (the Workshop saves
// there too), next to the game, in the folder the game was started from, and
// in the game's assets (the example packs).
std::vector<std::string> addonFolders() {
    std::vector<std::string> v{dataDir() + "/addons"};
    std::string app = GetApplicationDirectory();
    if (!app.empty()) v.push_back(app + "addons");
    v.push_back("addons");
    v.push_back(gfx.assetPath("addons"));  // the packs that come with the game
    return v;
}

// A gun drawn flat, for shop cards and the Workshop.
void gunPicture(float x, float y, float sc, Color body, Color gc, bool small) {
    float L = (small ? 64 : 96) * sc;
    rect(x, y, L, 26 * sc, body);
    rect(x, y + 4 * sc, L * 0.6f, 8 * sc, gc);
    rect(x, y + 22 * sc, 24 * sc, (small ? 34 : 40) * sc, fade(body, 0.85f));
    rect(x + L, y + 6 * sc, (small ? 12 : 20) * sc, 12 * sc, gc);
}

// The Workshop's maker: a gun, a suit or a weapon skin of your own.
// Returns the new item's id ("" if you left without making one).
constexpr int kWorkshopGunFee = 250, kWorkshopSuitFee = 400, kWorkshopSkinFee = 200;
std::string workshopMaker(Profile& prof, int kind) {
    CustomGun gun;
    CustomSuit suit;
    CustomSkin skin;
    std::vector<int> bases;
    for (int b : customBases()) {  // guns you own (or the Bob Gun)
        bool own = b == GUN_BOB;
        for (const auto& it : kShop) if ((it.kind == SHOP_WEAPON || it.kind == SHOP_SECONDARY) && it.gun == b && prof.owns(it.id)) own = true;
        if (own) bases.push_back(b);
    }
    int baseIdx = 0, gunCol = 7, suitCol = 0, secondCol = 2, visorCol = 7, skinCol = 2, skin2Col = 6;
    bool hasSecond = false;
    const int fee = kind == SHOP_SUIT ? kWorkshopSuitFee : kind == SHOP_GUNSKIN ? kWorkshopSkinFee : kWorkshopGunFee;
    int powerStep = 0, focusStep = 0, shineStep = 3, glowStep = 0, style = 0;
    std::string name = tr(kind == SHOP_SUIT ? "My suit" : kind == SHOP_GUNSKIN ? "My skin" : "My gun");
    const char* styles[] = {"Plain", "Armor", "Scout", "Heavy", "Commander"};
    std::vector<std::string> rows;
    if (kind == SHOP_SUIT) rows = {"Name", "Design", "Colour", "Second colour", "Visor", "Shine", "Make it"};
    else if (kind == SHOP_GUNSKIN) rows = {"Name", "Colour", "Second colour", "Glow", "Make it"};
    else rows = {"Name", "Made from", "Power", "Aim", "Colour", "Make it"};
    int sel = 0;
    std::string note;
    double noteAt = -10;
    EnableCursor();
    freshFrame();
    while (!closing()) {
        // build the item from the choices
        gun.name = suit.name = skin.name = name;
        gun.base = bases[size_t(baseIdx)];
        gun.power = powerStep / 5.0f;
        gun.focus = focusStep / 5.0f;
        gun.color = kPalette[gunCol].c;
        suit.style = style;
        suit.color = kPalette[suitCol].c;
        suit.second = kPalette[secondCol].c;
        suit.hasSecond = hasSecond;
        suit.visor = kPalette[visorCol].c;
        suit.shine = shineStep / 10.0f;
        skin.color = kPalette[skinCol].c;
        skin.second = kPalette[skin2Col].c;
        skin.glow = glowStep / 10.0f;
        std::string recipe = kind == SHOP_SUIT ? encode(suit) : kind == SHOP_GUNSKIN ? encode(skin) : encode(gun);
        const std::string row = rows[size_t(sel)];
        int dir = (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) - (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A));
        bool act = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) return "";
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = std::min(int(rows.size()) - 1, sel + 1);
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = std::max(0, sel - 1);
        auto cyc = [&](int& v, int n) { v = ((v + dir) % n + n) % n; };
        auto step = [&](int& v, int lo, int hi) { v = std::clamp(v + dir, lo, hi); };
        if (dir) {
            if (row == "Made from") cyc(baseIdx, int(bases.size()));
            else if (row == "Power") step(powerStep, -5, 5);
            else if (row == "Aim") step(focusStep, -5, 5);
            else if (row == "Design") cyc(style, 5);
            else if (row == "Shine") step(shineStep, 0, 10);
            else if (row == "Glow") step(glowStep, 0, 10);
            else if (row == "Colour") cyc(kind == SHOP_SUIT ? suitCol : kind == SHOP_GUNSKIN ? skinCol : gunCol, kPaletteSize);
            else if (row == "Second colour") {
                if (kind == SHOP_GUNSKIN) cyc(skin2Col, kPaletteSize);
                else {  // "none" comes before the first colour
                    int v = hasSecond ? secondCol + 1 : 0;
                    v = ((v + dir) % (kPaletteSize + 1) + kPaletteSize + 1) % (kPaletteSize + 1);
                    hasSecond = v > 0;
                    if (hasSecond) secondCol = v - 1;
                }
            } else if (row == "Visor") cyc(visorCol, kPaletteSize);
        }

        gBack->draw();
        rect(0, 0, RW(), 1080, {5, 3, 8, 170});
        gfx.text(tr("WORKSHOP"), 90, 90, 50, kGold, true);
        gfx.text(tr(kind == SHOP_SUIT ? "Make a suit" : kind == SHOP_GUNSKIN ? "Make a weapon skin" : "Make a gun"), 90, 152, 28, kText, true);
        // the choices
        const float lx = 90, ly = 230, lw = 820, lh = 66;
        for (size_t i = 0; i < rows.size(); ++i) {
            float y = ly + i * (lh + 10);
            bool on = int(i) == sel;
            bool hover = mouseIn(lx, y, lw, lh);
            if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) sel = int(i);
            if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { sel = int(i); act = true; }
            rect(lx, y, lw, lh, on ? Color{40, 30, 26, 235} : Color{14, 11, 16, 215});
            frame(lx, y, lw, lh, on ? kGold : Color{70, 60, 70, 255}, on ? 3 : 1.5f);
            const std::string& r = rows[i];
            if (r == "Make it") {
                std::string t = prof.unlimited() ? std::string(tr("Make it")) : trf("Make it for {0} MarsCoin", {std::to_string(fee)});
                gfx.textCentered(t, lx + lw / 2, y + 16, 30, on ? kGold : kText, true);
                continue;
            }
            gfx.text(tr(r.c_str()), lx + 24, y + 18, 26, kDim, true);
            std::string v;
            Color sw{0, 0, 0, 0};
            auto bar = [&](int val, int lo, int hi, const char* left, const char* right) {
                float bx = lx + 360, bw = 300, by = y + 30;
                rect(bx, by, bw, 6, {255, 255, 255, 40});
                float f = float(val - lo) / float(hi - lo);
                DrawCircleV({(bx + bw * f) * K(), (by + 3) * K()}, 11 * K(), on ? kGold : kText);
                gfx.text(tr(left), bx - 10 - gfx.textWidth(tr(left), 16), by - 8, 16, kDim);
                gfx.text(tr(right), bx + bw + 14, by - 8, 16, kDim);
            };
            if (r == "Name") v = name;
            else if (r == "Made from") v = tr(kGuns[gun.base].name);
            else if (r == "Power") { bar(powerStep, -5, 5, "fast", "heavy"); continue; }
            else if (r == "Aim") { bar(focusStep, -5, 5, "wide", "tight"); continue; }
            else if (r == "Shine") { bar(shineStep, 0, 10, "matt", "chrome"); continue; }
            else if (r == "Glow") { bar(glowStep, 0, 10, "none", "bright"); continue; }
            else if (r == "Design") v = tr(styles[style]);
            else if (r == "Colour") { const NamedColor& c = kPalette[kind == SHOP_SUIT ? suitCol : kind == SHOP_GUNSKIN ? skinCol : gunCol]; v = tr(c.name); sw = {c.c.r, c.c.g, c.c.b, 255}; }
            else if (r == "Second colour") {
                if (kind == SHOP_SUIT && !hasSecond) v = tr("none");
                else { const NamedColor& c = kPalette[kind == SHOP_SUIT ? secondCol : skin2Col]; v = tr(c.name); sw = {c.c.r, c.c.g, c.c.b, 255}; }
            } else if (r == "Visor") { const NamedColor& c = kPalette[visorCol]; v = tr(c.name); sw = {c.c.r, c.c.g, c.c.b, 255}; }
            float vx = lx + 360;
            if (sw.a) { rect(vx, y + 17, 32, 32, sw); frame(vx, y + 17, 32, 32, {255, 255, 255, 120}, 1.5f); vx += 46; }
            gfx.text(v, vx, y + 16, 28, kText, true);
            if (r != "Name") {
                gfx.text("<", lx + lw - 70, y + 14, 30, on ? kGold : kDim, true);
                gfx.text(">", lx + lw - 36, y + 14, 30, on ? kGold : kDim, true);
            }
        }
        // the preview
        const float px = 960, py = 230, pw = RW() - 90 - px, ph = 640;
        rect(px, py, pw, ph, {14, 11, 16, 215});
        frame(px, py, pw, ph, {70, 60, 70, 255}, 1.5f);
        gfx.text(name, px + 24, py + 18, 30, kText, true);
        if (kind == SHOP_SUIT) {
            ShopItem it{"preview", "", 0, SHOP_SUIT, suit.color.r, suit.color.g, suit.color.b, suit.shine, -1, suit.style,
                        suit.second.r, suit.second.g, suit.second.b, (unsigned char)(hasSecond ? 255 : 0), suit.visor.r, suit.visor.g, suit.visor.b};
            suitIcon(px + pw / 2, py + 350, 220, &it, prof.hidden());
        } else if (kind == SHOP_GUNSKIN) {
            gunPicture(px + pw / 2 - 150, py + 220, 2.6f, {skin.color.r, skin.color.g, skin.color.b, 255}, {skin.second.r, skin.second.g, skin.second.b, 255}, false);
            gfx.text(tr("Every gun you hold wears it"), px + 24, py + ph - 60, 22, kDim);
        } else {
            GunInfo g = buildGun(gun), b = kGuns[gun.base];
            gunPicture(px + pw / 2 - 150, py + 110, 2.6f, {105, 106, 112, 255}, {g.r, g.g, g.b, 255}, isSecondary(gun.base));
            char buf[64];
            auto line = [&](int k, const std::string& label, float now, float was, const char* fmt, bool higherBetter = true) {
                float y = py + 330 + k * 48;
                gfx.text(label, px + 30, y, 24, kDim);
                std::snprintf(buf, sizeof buf, fmt, now);
                Color c = std::fabs(now - was) < 1e-3f ? kText : ((now > was) == higherBetter ? Color{120, 220, 120, 255} : Color{230, 120, 100, 255});
                gfx.text(buf, px + 300, y, 26, c, true);
                std::snprintf(buf, sizeof buf, fmt, was);
                gfx.text(std::string("(") + buf + ")", px + 430, y + 2, 20, kDim);
            };
            line(0, tr("Damage a shot"), float(g.damage * g.pellets), float(b.damage * b.pellets), "%.0f");
            line(1, tr("Shots a second"), 1 / g.cooldown, 1 / b.cooldown, "%.1f");
            line(2, tr("Damage a second"), g.damage * g.pellets / g.cooldown, b.damage * b.pellets / b.cooldown, "%.0f");
            line(3, tr("Reach"), g.range, b.range, "%.0f");
            line(4, tr("Spread"), g.spread * 100, b.spread * 100, "%.1f", false);
            if (g.ammo > 0) line(5, tr("Ammo"), float(g.ammo), float(b.ammo), "%.0f");
            gfx.text(trf("In brackets: the {0} it is made from", {tr(kGuns[gun.base].name)}), px + 24, py + ph - 60, 20, kDim);
        }
        gfx.text(tr("Up and down to choose, left and right to change, Esc to leave"), 90, 1080 - 80, 22, kDim);
        if (GetTime() - noteAt < 3) {
            float w = gfx.textWidth(note, 28, true) + 60;
            rect(RW() / 2 - w / 2, 1080 - 150, w, 60, {0, 0, 0, 200});
            gfx.text(note, RW() / 2 - w / 2 + 30, 1080 - 136, 28, kGold, true);
        }
        EndDrawing();
        if (!act) continue;
        if (row == "Name") {
            std::string v = name;
            if (Menu::ask(tr("Name it"), v, false, 28)) {
                if (v.empty()) continue;
                if (!nameAllowed(v)) { note = tr("That name is not allowed."); noteAt = GetTime(); }
                else name = v;
            }
            EnableCursor();
            freshFrame();
        } else if (row == "Design" || row == "Made from" || row == "Colour" || row == "Second colour" || row == "Visor") {
            dir = 1;  // Enter steps on, too (a click does the same)
            if (row == "Made from") baseIdx = (baseIdx + 1) % int(bases.size());
            else if (row == "Design") style = (style + 1) % 5;
            else if (row == "Colour") { int& c = kind == SHOP_SUIT ? suitCol : kind == SHOP_GUNSKIN ? skinCol : gunCol; c = (c + 1) % kPaletteSize; }
            else if (row == "Visor") visorCol = (visorCol + 1) % kPaletteSize;
            else if (kind == SHOP_GUNSKIN) skin2Col = (skin2Col + 1) % kPaletteSize;
            else { if (!hasSecond) hasSecond = true, secondCol = 0; else if (++secondCol >= kPaletteSize) hasSecond = false; }
        } else if (row == "Make it") {
            if (!prof.unlimited() && prof.coins() < fee) {
                note = trf("You need {0} more MarsCoin. Earn them by playing.", {std::to_string(fee - prof.coins())});
                noteAt = GetTime();
                continue;
            }
            std::string err;
            int itemKind = kind == SHOP_WEAPON && isSecondary(gun.base) ? SHOP_SECONDARY : kind;
            std::string id = addWorkshopItem(itemKind, recipe, fee, err);
            if (id.empty()) { note = err.empty() ? std::string(tr("Could not save it.")) : err; noteAt = GetTime(); continue; }
            if (!prof.unlimited()) prof.pending.spent += fee;
            prof.pending.owned.insert(id);
            (itemKind == SHOP_SUIT ? prof.pending.skin : itemKind == SHOP_GUNSKIN ? prof.pending.gunskin
             : itemKind == SHOP_SECONDARY ? prof.pending.secondary : prof.pending.weapon) = id;
            prof.save();
            return id;
        }
    }
    return "";
}

// The Emote maker (Shop > Emotes): up to four poses the body moves through, a
// face drawn dot by dot on the visor, and what it says. Saved in a slot on your
// account. Free: making emotes is the point.
// A 3D astronaut doing the emote, drawn in `box` (1080p UI units).
// ---------------------------------------------------------------------------
// The Animator: a small Blender-style editor for clips (clip.hpp).
//   Viewport: click a joint, drag its coloured rings (turn) or arrows (move);
//             right-drag to orbit, the wheel to zoom.
//   Timeline: a dope sheet of keyframes, or the graph editor (Tab) with the
//             curves; click or drag a key, drag the top to scrub.
//   Keys: Space play, I key the joint, K key everything, X delete, Ctrl+C/V,
//         Ctrl+Z/Y undo, T easing, A select all, O onion skin, arrows step.
// The caller keeps the clip with Profile::addAnim when this returns true.
// ---------------------------------------------------------------------------
namespace {
struct AnimView {
    float yaw = -0.9f, pitch = 0.2f, dist = 4.0f, height = 0.85f;
};

std::vector<int> jointsFor(int kind) {
    std::vector<int> j;
    for (int i = 0; i < J_COUNT; ++i)
        if (kind == CLIP_GUN || (i != J_GUN && i != J_MAG)) j.push_back(i);
    return j;
}

Color channelColor(int k) {
    static const Color c[6] = {{235, 80, 80, 255}, {110, 210, 90, 255}, {90, 150, 255, 255},
                               {240, 200, 70, 255}, {80, 220, 220, 255}, {220, 110, 230, 255}};
    return c[std::clamp(k, 0, 5)];
}
}  // namespace

AnimClip clipFromPoses(const CustomEmote& em);

// Kitbashing in the Animator: every animation of this account, by where it is
// used, to borrow poses and keys from.
std::vector<std::pair<std::string, AnimClip>> clipsToBorrow(const Profile& prof) {
    std::vector<std::pair<std::string, AnimClip>> out;
    std::set<std::string> seen;
    auto add = [&](const std::string& label, const std::string& hash) {
        if (hash.empty() || !seen.insert(hash).second) return;
        if (const AnimClip* c = clipFor(hash)) out.push_back({label, *c});
    };
    auto em = prof.emotes();
    for (size_t i = 0; i < em.size(); ++i) {
        CustomEmote e;
        if (em[i].empty() || !decodeEmote(em[i], e)) continue;
        if (!e.clip.empty()) add(trf("Emote: {0}", {e.text}), e.clip);
        else out.push_back({trf("Emote: {0} (poses)", {e.text}), clipFromPoses(e)});
    }
    if (const CustomBody* b = bodyFor(prof.body())) add(tr("Your walk"), b->walkClip);
    for (auto& r : prof.gunLooks())
        if (const GunLook* g = gunLookFor(r))
            for (int a = 0; a < GA_COUNT; ++a) add(g->name + ": " + tr(kGunAnimNames[a]), g->anim[a]);
    int n = 0;
    for (auto& text : prof.anims()) {  // and any the account keeps that nothing uses now
        ++n;
        AnimClip c;
        std::string h = clipHash(text);
        if (seen.count(h) || !parseClip(text, c)) continue;
        seen.insert(h);
        out.push_back({trf("Animation {0}", {std::to_string(n)}), c});
    }
    return out;
}

bool animator(const Profile& prof, AnimClip& clip, const std::string& title, const CustomBody* body, const GunLook* look) {
    const int kind = clip.kind;
    const std::vector<int> joints = jointsFor(kind);
    AnimView view;
    if (kind == CLIP_GUN) view.yaw = -1.25f, view.dist = 2.4f, view.height = 0.85f;
    float t = 0;
    bool playing = false, graph = std::getenv("MARTIAN_SEAS_ANIM_GRAPH") != nullptr, onion = true;  // (for screenshots)
    int sel = kind == CLIP_GUN ? J_GUN : J_ARM_R;  // the selected joint
    std::set<std::pair<int, int>> keySel;            // selected keys: channel, frame
    std::vector<AnimClip> undo, redo;
    std::vector<std::tuple<int, int, Key>> copied;   // channel, frames after the first, key
    const AnimClip original = clip;
    CustomBody bodyCopy;  // without its own walk clip, which this one replaces
    if (body) {
        bodyCopy = *body;
        bodyCopy.walkClip.clear();
        body = &bodyCopy;
    }
    auto push = [&] {
        undo.push_back(clip);
        if (undo.size() > 120) undo.erase(undo.begin());
        redo.clear();
    };
    auto frames = [&] { return std::max(1, int(std::lround(clip.length * kClipFps))); };
    auto frameOf = [&](float s) { return int(std::lround(s * kClipFps)); };
    std::string note;
    double noteAt = -10;
    auto tell = [&](const std::string& s) { note = s, noteAt = GetTime(); };

    // the layout (1080p units)
    const float topH = 64, leftW = 320, tlY = 700;
    // what the astronaut is doing under the clip
    auto basePose = [&](float at) {
        AstroPose ps;
        ps.time = float(GetTime());
        ps.body = body ? body : bodyFor(prof.body());
        const ShopItem* suit = shopItem(prof.skin());
        if (!prof.guest && suit && suit->kind == SHOP_SUIT) {
            ps.suit = {suit->r, suit->g, suit->b, 255};
            ps.suitShine = suit->shine, ps.style = suit->style;
            ps.accent = {suit->ar, suit->ag, suit->ab, suit->aa};
            ps.visor = {suit->vr, suit->vg, suit->vb, 255};
        }
        ps.showGun = kind == CLIP_GUN;
        ps.gunLook = look;
        if (look) ps.gun = std::clamp(look->gun, 0, GUN_COUNT - 1);
        if (kind == CLIP_WALK) {
            ps.moving = 1;
            ps.gait = at / std::max(0.2f, clip.length) * 2 * PI;
        } else if (kind == CLIP_EMOTE) {
            ps.idle = 0;
        }
        ps.clip = &clip;
        ps.clipT = at;
        return ps;
    };
    const float modelYaw = PI / 2;  // the astronaut faces the camera's default side
    Matrix M[BONE_COUNT + 2];
    auto measure = [&](const AnimClip& c, float at, Matrix* out) {
        AstroPose ps = basePose(at);
        ps.clip = &c;
        ps.measure = true;
        ps.boneOut = out;
        drawAstronaut(ps, place(0, 0, 0, modelYaw));
    };
    // a joint's place, and the point that shows how its channels move it
    auto jointPos = [&](int j, const Matrix* m, Vector3& pos, Vector3& probe) {
        auto at = [&](int b, Vector3 v) { return Vector3Transform(v, m[b]); };
        switch (j) {
            case J_ROOT: pos = at(BONE_COUNT + 1, {0, 0, 0}); probe = at(BONE_BODY, {0.3f, 0.1f, 0}); break;
            case J_BODY: pos = at(BONE_BODY, {0, 0, 0}); probe = at(BONE_BODY, {0.05f, 0.45f, 0}); break;
            case J_HEAD: pos = at(BONE_HEAD, {0, 0.05f, 0}); probe = at(BONE_HEAD, {0.2f, 0.12f, 0.03f}); break;
            case J_ARM_L: case J_ARM_R: {
                int b = j == J_ARM_L ? BONE_ARM_L : BONE_ARM_R;
                pos = at(b, {0, 0, 0}), probe = at(b, {0, -0.21f, 0});
                break;
            }
            case J_FORE_L: case J_FORE_R: {
                int b = j == J_FORE_L ? BONE_FORE_L : BONE_FORE_R;
                pos = at(b, {0, 0, 0}), probe = at(b, {0, -0.2f, 0});
                break;
            }
            case J_HAND_L: case J_HAND_R: pos = probe = at(j == J_HAND_L ? BONE_FORE_L : BONE_FORE_R, {0, -0.19f, 0}); break;
            case J_THIGH_L: case J_THIGH_R: {
                int b = j == J_THIGH_L ? BONE_LEG_L : BONE_LEG_R;
                pos = at(b, {0, 0, 0}), probe = at(b, {0, -0.23f, 0});
                break;
            }
            case J_SHIN_L: case J_SHIN_R: {
                int b = j == J_SHIN_L ? BONE_SHIN_L : BONE_SHIN_R;
                pos = at(b, {0, 0, 0}), probe = at(b, {0, -0.17f, 0});
                break;
            }
            case J_FOOT_L: case J_FOOT_R: {
                int b = j == J_FOOT_L ? BONE_FOOT_L : BONE_FOOT_R;
                pos = at(b, {0, 0, 0}), probe = at(b, {0.13f, -0.07f, 0});
                break;
            }
            case J_GUN: pos = at(BONE_COUNT, {0, 0, 0}); probe = at(BONE_COUNT, {0.5f, 0.12f, 0.08f}); break;  // off every axis, so each turn moves it
            default: pos = probe = at(BONE_COUNT, {0.25f, -0.2f, 0}); break;  // the magazine
        }
    };
    struct Handle {
        int ch;
        bool move;
        Vector3 pos, axis;  // turn: the ring's axis; move: the arrow's way
        Color col;
        std::vector<Vector2> line;  // on screen
    };
    int dragCh = -1, dragKeys = 0, scrubbing = 0, orbiting = 0;
    int dragFrame0 = 0;
    float dragVal0 = 0;
    Vector2 dragM0{};
    float tlScroll = 0;
    bool changed = false;
    Camera3D cam{};
    auto toScreen = [&](Vector3 p) {
        Vector2 s = GetWorldToScreenEx(p, cam, GetScreenWidth(), GetScreenHeight());
        return Vector2{s.x / K(), s.y / K()};
    };
    auto distSeg = [](Vector2 p, Vector2 a, Vector2 b) {
        Vector2 ab = Vector2Subtract(b, a);
        float l2 = Vector2LengthSqr(ab);
        float u = l2 > 0 ? std::clamp(Vector2DotProduct(Vector2Subtract(p, a), ab) / l2, 0.0f, 1.0f) : 0;
        return Vector2Distance(p, Vector2Add(a, Vector2Scale(ab, u)));
    };
    auto channelsOf = [&](int j) {
        std::vector<int> v;
        for (int c : jointInfo(j).ch) if (c >= 0) v.push_back(c);
        return v;
    };
    auto keyJoint = [&](int j, int fr) {
        for (int c : channelsOf(j)) clip.setKey(c, fr / kClipFps, clip.value(c, fr / kClipFps));
    };    // kitbashing: borrow a pose, or keys, from another animation
    auto kitbash = [&] {
        auto src = clipsToBorrow(prof);
        std::vector<std::string> names;
        for (auto& x : src) names.push_back(x.first);
        if (names.empty()) { tell(tr("You have no other animations yet.")); return; }
        int pick = Menu::choose(tr("Kitbash: borrow from"), names);
        freshFrame();
        if (pick < 0) return;
        const AnimClip S = src[size_t(pick)].second;
        std::set<int> mine;  // the channels this kind of clip uses
        for (int jn : joints)
            for (int c : jointInfo(jn).ch) if (c >= 0) mine.insert(c);
        int h = Menu::choose(trf("From {0}", {names[size_t(pick)]}),
                             {tr("Its pose at a moment, here"), tr("All its keys, from here on"), trf("Only the {0}'s keys, from here on", {tr(jointInfo(sel).name)})});
        freshFrame();
        if (h < 0) return;
        const float at = frameOf(t) / float(kClipFps);
        int added = 0;
        if (h == 0) {
            std::set<int> frames{0};
            for (int c : mine) for (auto& k : S.keys[size_t(c)]) frames.insert(int(std::lround(k.t * kClipFps)));
            std::vector<float> times;
            std::vector<std::string> labels;
            for (int f : frames) {
                if (times.size() >= 9) break;
                times.push_back(f / float(kClipFps));
                char buf[32];
                std::snprintf(buf, sizeof buf, "%.2f s", times.back());
                labels.push_back(buf);
            }
            int m = Menu::choose(tr("Which moment?"), labels);
            freshFrame();
            if (m < 0) return;
            push();
            for (int c : mine)
                if (S.has(c)) clip.setKey(c, at, S.value(c, times[size_t(m)])), ++added;
        } else {
            std::set<int> only;
            if (h == 2) for (int c : jointInfo(sel).ch) if (c >= 0) only.insert(c);
            push();
            float end = clip.length;
            for (int c : mine) {
                if (h == 2 && !only.count(c)) continue;
                for (auto& k : S.keys[size_t(c)]) {
                    float nt = at + k.t;
                    if (nt > 10.0f + 1e-4f) continue;
                    clip.setKey(c, nt, k.v, k.ease);
                    end = std::max(end, nt);
                    ++added;
                }
            }
            clip.length = std::min(10.0f, std::max(clip.length, end));
        }
        if (added == 0) { if (!undo.empty()) undo.pop_back(); tell(tr("It has nothing for these joints.")); return; }
        changed = true;
        keySel.clear();
        tell(trf("Borrowed {0} keys.", {std::to_string(added)}));
    };

    auto deleteSelected = [&] {
        if (keySel.empty()) return;
        push();
        for (auto& [c, f] : keySel) clip.removeKey(c, f / kClipFps);
        keySel.clear();
        changed = true;
    };
    auto setEase = [&](int e) {
        if (keySel.empty()) return;
        push();
        for (auto& [c, f] : keySel) {
            int i = clip.keyAt(c, f / kClipFps);
            if (i >= 0) clip.keys[size_t(c)][size_t(i)].ease = e;
        }
        changed = true;
        tell(trf("Easing: {0}", {tr(kEaseNames[e])}));
    };
    int easeMenu = -1;  // a popup of easings, open at the mouse
    Vector2 easeAt{};

    EnableCursor();
    freshFrame();
    while (!closing()) {
        const float dt = GetFrameTime();
        Vector2 m = GetMousePosition();
        m = {m.x / K(), m.y / K()};
        const Vector2 md = {GetMouseDelta().x / K(), GetMouseDelta().y / K()};
        const bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) || IsKeyDown(KEY_LEFT_SUPER);
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        const bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT), down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        const bool rpressed = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
        const Rectangle vp{leftW, topH, RW() - leftW, tlY - topH};  // the viewport
        const Rectangle tl{leftW, tlY, RW() - leftW - 20, 1080 - tlY - 44};  // the timeline's keys
        const bool inVp = m.x >= vp.x && m.x < vp.x + vp.width && m.y >= vp.y && m.y < vp.y + vp.height, inTl = m.y >= tlY && m.y < 1080 - 44;
        int fr = frameOf(t);

        // ---- keys ----
        if (IsKeyPressed(KEY_ESCAPE)) {
            if (easeMenu >= 0) easeMenu = -1;
            else if (!changed || Menu::choose(tr("Leave the Animator without saving?"), {tr("Keep editing"), tr("Leave without saving")}) == 1) {
                clip = original;
                return false;
            }
            freshFrame();
        }
        if (IsKeyPressed(KEY_SPACE)) playing = !playing;
        if (IsKeyPressed(KEY_TAB)) graph = !graph;
        if (IsKeyPressed(KEY_O)) onion = !onion;
        if (IsKeyPressed(KEY_RIGHT)) playing = false, t = std::min(clip.length, (fr + 1) / kClipFps);
        if (IsKeyPressed(KEY_LEFT)) playing = false, t = std::max(0.0f, (fr - 1) / kClipFps);
        if (IsKeyPressed(KEY_HOME)) t = 0;
        if (IsKeyPressed(KEY_END)) t = clip.length;
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_DOWN)) {  // the next or previous key of anything
            float best = IsKeyPressed(KEY_UP) ? 1e9f : -1e9f;
            for (auto& ks : clip.keys)
                for (auto& k : ks) {
                    if (IsKeyPressed(KEY_UP) && k.t > t + 1e-3f) best = std::min(best, k.t);
                    if (IsKeyPressed(KEY_DOWN) && k.t < t - 1e-3f) best = std::max(best, k.t);
                }
            if (std::fabs(best) < 1e8f) t = best, playing = false;
        }
        if (IsKeyPressed(KEY_I) && !ctrl) { push(); keyJoint(sel, fr); changed = true; tell(trf("Keyed {0}", {tr(jointInfo(sel).name)})); }
        if (IsKeyPressed(KEY_K) && shift) kitbash();
        else if (IsKeyPressed(KEY_K)) {
            push();
            for (int j : joints) keyJoint(j, fr);
            changed = true;
            tell(tr("Keyed the whole pose"));
        }
        if (IsKeyPressed(KEY_X) || IsKeyPressed(KEY_DELETE)) deleteSelected();
        if (IsKeyPressed(KEY_A) && !ctrl) {
            if (!keySel.empty() && !shift) keySel.clear();
            else
                for (int c = 0; c < CH_COUNT; ++c)
                    for (auto& k : clip.keys[size_t(c)]) keySel.insert({c, frameOf(k.t)});
        }
        if (IsKeyPressed(KEY_T)) {
            int e = EASE_SMOOTH;
            if (!keySel.empty()) {
                auto [c, f] = *keySel.begin();
                int i = clip.keyAt(c, f / kClipFps);
                if (i >= 0) e = (clip.keys[size_t(c)][size_t(i)].ease + 1) % EASE_COUNT;
            }
            setEase(e);
        }
        if (ctrl && IsKeyPressed(KEY_C) && !keySel.empty()) {
            copied.clear();
            int first = 1 << 30;
            for (auto& [c, f] : keySel) first = std::min(first, f);
            for (auto& [c, f] : keySel) {
                int i = clip.keyAt(c, f / kClipFps);
                if (i >= 0) copied.push_back({c, f - first, clip.keys[size_t(c)][size_t(i)]});
            }
            tell(trf("Copied {0} keys", {std::to_string(copied.size())}));
        }
        if (ctrl && IsKeyPressed(KEY_V) && !copied.empty()) {
            push();
            keySel.clear();
            for (auto& [c, off, k] : copied) {
                int f = fr + off;
                if (f > frames()) continue;
                clip.setKey(c, f / kClipFps, k.v, k.ease);
                keySel.insert({c, f});
            }
            changed = true;
        }
        if (ctrl && IsKeyPressed(KEY_Z) && !shift && !undo.empty()) { redo.push_back(clip); clip = undo.back(); undo.pop_back(); keySel.clear(); }
        if (ctrl && (IsKeyPressed(KEY_Y) || (shift && IsKeyPressed(KEY_Z))) && !redo.empty()) {
            undo.push_back(clip); clip = redo.back(); redo.pop_back(); keySel.clear();
        }
        if (playing) {
            t += dt;
            if (t > clip.length) t = clip.loop ? std::fmod(t, clip.length) : (playing = false, clip.length);
        }
        fr = frameOf(t);

        // ---- the camera ----
        if (inVp && (rpressed || IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE))) orbiting = 1;
        if (!IsMouseButtonDown(MOUSE_BUTTON_RIGHT) && !IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) orbiting = 0;
        if (orbiting) {
            if (shift) view.height = std::clamp(view.height + md.y * 0.004f, 0.1f, 1.6f);
            else view.yaw -= md.x * 0.008f, view.pitch = std::clamp(view.pitch + md.y * 0.006f, -0.6f, 1.3f);
        }
        if (inVp && GetMouseWheelMove() != 0) view.dist = std::clamp(view.dist * (1 - GetMouseWheelMove() * 0.1f), 1.0f, 8.0f);
        if (inTl && GetMouseWheelMove() != 0 && !graph) tlScroll = std::max(0.0f, tlScroll - GetMouseWheelMove() * 22);
        {
            const float fovy = 34;
            float aspect = float(GetScreenWidth()) / float(std::max(1, GetScreenHeight()));
            float cx = (vp.x + vp.width / 2) / RW() * 2 - 1, cy = 1 - (vp.y + vp.height / 2) / 1080 * 2;
            float th = std::tan(fovy * DEG2RAD / 2);
            float a = PI / 2 + view.yaw;
            Vector3 at = to3(0, 0, view.height);
            Vector3 eye = Vector3Add(at, to3(std::cos(a) * std::cos(view.pitch) * view.dist, std::sin(a) * std::cos(view.pitch) * view.dist,
                                             std::sin(view.pitch) * view.dist));
            Vector3 fwd = Vector3Normalize(Vector3Subtract(at, eye));
            Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, {0, 1, 0}));
            Vector3 up = Vector3CrossProduct(right, fwd);
            Vector3 shiftV = Vector3Add(Vector3Scale(right, -cx * th * aspect * view.dist), Vector3Scale(up, -cy * th * view.dist));
            cam.position = Vector3Add(eye, shiftV);
            cam.target = Vector3Add(at, shiftV);
            cam.up = {0, 1, 0};
            cam.fovy = fovy;
            cam.projection = CAMERA_PERSPECTIVE;
        }

        // ---- where things are, and the handles of the selected joint ----
        measure(clip, t, M);
        std::vector<Handle> handles;
        {
            Vector3 pos, probe;
            jointPos(sel, M, pos, probe);
            float camD = Vector3Distance(cam.position, pos);
            int k = 0;
            for (int c : channelsOf(sel)) {
                const ChannelInfo& ci = channelInfo(c);
                if (ci.step) { ++k; continue; }
                AnimClip test = clip;
                float v = clip.value(c, t), eps = channelMoves(c) ? 0.02f : 0.05f;
                if (v + eps > ci.hi) eps = -eps;
                test.setKey(c, t, v + eps);
                Matrix M2[BONE_COUNT + 2];
                measure(test, t, M2);
                Vector3 pos2, probe2;
                jointPos(sel, M2, pos2, probe2);
                Handle h{c, channelMoves(c), pos, {}, channelColor(k), {}};
                if (h.move) {
                    Vector3 d = Vector3Subtract(probe2, probe);
                    if (eps < 0) d = Vector3Negate(d);
                    if (Vector3Length(d) < 1e-6f) { ++k; continue; }
                    h.axis = Vector3Normalize(d);
                    float len = 0.07f * camD;
                    Vector3 a = Vector3Add(pos, Vector3Scale(h.axis, len * 0.2f)), b = Vector3Add(pos, Vector3Scale(h.axis, len));
                    h.line = {toScreen(a), toScreen(b)};
                } else {
                    Vector3 r0 = Vector3Subtract(probe, pos), r1 = Vector3Subtract(probe2, pos);
                    Vector3 ax = Vector3CrossProduct(r0, r1);
                    if (eps < 0) ax = Vector3Negate(ax);
                    if (Vector3Length(ax) < 1e-8f) { ++k; continue; }
                    h.axis = Vector3Normalize(ax);
                    Vector3 u = Vector3Normalize(Vector3CrossProduct(h.axis, std::fabs(h.axis.y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0}));
                    Vector3 w2 = Vector3CrossProduct(h.axis, u);
                    float rad = (0.045f + 0.012f * k) * camD;
                    for (int i = 0; i <= 48; ++i) {
                        float a = i / 48.0f * 2 * PI;
                        h.line.push_back(toScreen(Vector3Add(pos, Vector3Add(Vector3Scale(u, std::cos(a) * rad), Vector3Scale(w2, std::sin(a) * rad)))));
                    }
                }
                handles.push_back(h);
                ++k;
            }
        }
        int hover = -1;
        if (inVp && dragCh < 0 && easeMenu < 0) {
            float best = 9;
            for (size_t i = 0; i < handles.size(); ++i)
                for (size_t s = 0; s + 1 < handles[i].line.size(); ++s) {
                    float d = distSeg(m, handles[i].line[s], handles[i].line[s + 1]);
                    if (d < best) best = d, hover = int(i);
                }
        }
        // drag a handle: the value follows the mouse (worked out from how the part moves on screen)
        if (pressed && hover >= 0) {
            push();
            dragCh = handles[size_t(hover)].ch;
            changed = true;
            playing = false;
        }
        if (dragCh >= 0 && down && (md.x != 0 || md.y != 0)) {
            float v = clip.value(dragCh, t), eps = channelMoves(dragCh) ? 0.01f : 0.03f;
            const ChannelInfo& ci = channelInfo(dragCh);
            if (v + eps > ci.hi) eps = -eps;
            AnimClip test = clip;
            test.setKey(dragCh, t, v + eps);
            Matrix M2[BONE_COUNT + 2];
            measure(test, t, M2);
            Vector3 pos, probe, pos2, probe2;
            jointPos(sel, M, pos, probe);
            jointPos(sel, M2, pos2, probe2);
            Vector2 J = Vector2Scale(Vector2Subtract(toScreen(probe2), toScreen(probe)), 1 / eps);
            float j2 = Vector2LengthSqr(J);
            if (j2 > 1) {
                float dv = Vector2DotProduct(md, J) / j2;
                dv = std::clamp(dv, -0.25f, 0.25f);
                clip.setKey(dragCh, t, v + dv);
            }
        }
        if (!down) dragCh = -1;
        // click a joint to select it
        if (pressed && inVp && hover < 0 && dragCh < 0) {
            float best = 18;
            int pick = -1;
            for (int j : joints) {
                Vector3 pos, probe;
                jointPos(j, M, pos, probe);
                float d = Vector2Distance(m, toScreen(pos));
                if (d < best) best = d, pick = j;
            }
            if (pick >= 0) {
                if (pick == sel && (pick == J_HAND_L || pick == J_HAND_R)) {  // a hand: open or close it here
                    push();
                    int c = pick == J_HAND_L ? CH_HAND_L : CH_HAND_R;
                    clip.setKey(c, t, clip.value(c, t) > 0.5f ? 0.0f : 1.0f, EASE_CONSTANT);
                    changed = true;
                }
                sel = pick;
            }
        }

        // ---- draw: the 3D view ----
        gfx.beginScene(BLACK);
        BeginMode3D(cam);
        SceneLight L;
        L.fogDensity = 0.004f;
        L.sunDir = Vector3Normalize(Vector3{-0.4f, -1, -0.3f});
        gfx.applyLight(L, cam.position);
        gfx.drawSky(cam.position, L);
        gfx.draw(gfx.cylinder, MatrixMultiply(MatrixScale(0.9f, 0.05f, 0.9f), MatrixTranslate(0, -0.05f, 0)), {150, 84, 58, 255}, 0, 0.1f);
        for (int i = -4; i <= 4; ++i) {  // a floor grid, to see moves
            gfx.draw(gfx.cube, MatrixMultiply(MatrixScale(1.8f, 0.004f, 0.006f), MatrixTranslate(0, 0.002f, i * 0.2f)), {110, 60, 40, 255}, 0, 0);
            gfx.draw(gfx.cube, MatrixMultiply(MatrixScale(0.006f, 0.004f, 1.8f), MatrixTranslate(i * 0.2f, 0.002f, 0)), {110, 60, 40, 255}, 0, 0);
        }
        drawAstronaut(basePose(t), place(0, 0, 0, modelYaw));
        EndMode3D();
        gfx.endScene();

        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        // onion skin: stick figures a few frames before (blue) and after (orange)
        if (onion) {
            auto stick = [&](float at, Color c) {
                Matrix G[BONE_COUNT + 2];
                measure(clip, at, G);
                auto P = [&](int b, Vector3 v) { return toScreen(Vector3Transform(v, G[b])); };
                std::vector<std::pair<Vector2, Vector2>> segs = {
                    {P(BONE_BODY, {0, 0, 0}), P(BONE_BODY, {0, 0.38f, 0})}, {P(BONE_BODY, {0, 0.38f, 0}), P(BONE_HEAD, {0, 0.1f, 0})},
                    {P(BONE_ARM_L, {0, 0, 0}), P(BONE_FORE_L, {0, 0, 0})}, {P(BONE_FORE_L, {0, 0, 0}), P(BONE_FORE_L, {0, -0.2f, 0})},
                    {P(BONE_ARM_R, {0, 0, 0}), P(BONE_FORE_R, {0, 0, 0})}, {P(BONE_FORE_R, {0, 0, 0}), P(BONE_FORE_R, {0, -0.2f, 0})},
                    {P(BONE_LEG_L, {0, 0, 0}), P(BONE_SHIN_L, {0, 0, 0})}, {P(BONE_SHIN_L, {0, 0, 0}), P(BONE_FOOT_L, {0, 0, 0})},
                    {P(BONE_LEG_R, {0, 0, 0}), P(BONE_SHIN_R, {0, 0, 0})}, {P(BONE_SHIN_R, {0, 0, 0}), P(BONE_FOOT_R, {0, 0, 0})},
                    {P(BONE_FOOT_L, {0, 0, 0}), P(BONE_FOOT_L, {0.13f, -0.07f, 0})}, {P(BONE_FOOT_R, {0, 0, 0}), P(BONE_FOOT_R, {0.13f, -0.07f, 0})},
                };
                if (kind == CLIP_GUN) segs.push_back({P(BONE_COUNT, {-0.1f, 0, 0}), P(BONE_COUNT, {0.6f, 0, 0})});
                for (auto& [a, b] : segs) DrawLineEx({a.x * K(), a.y * K()}, {b.x * K(), b.y * K()}, 3 * K(), c);
                Vector2 h = P(BONE_HEAD, {0.02f, 0.08f, 0});
                DrawCircleV({h.x * K(), h.y * K()}, 9 * K(), c);
            };
            const float step = 4 / kClipFps;
            for (int i = 2; i >= 1; --i) {
                float a = t - step * i, b = t + step * i;
                if (clip.loop) a = std::fmod(a + clip.length * 4, clip.length), b = std::fmod(b, clip.length);
                unsigned char al = (unsigned char)(i == 1 ? 150 : 80);
                if (clip.loop || a >= 0) stick(a, {90, 150, 255, al});
                if (clip.loop || b <= clip.length) stick(b, {255, 150, 70, al});
            }
        }
        // joints and handles
        for (int j : joints) {
            Vector3 pos, probe;
            jointPos(j, M, pos, probe);
            Vector2 s = toScreen(pos);
            bool keyed = false;
            for (int c : channelsOf(j)) keyed |= clip.keyAt(c, t) >= 0;
            DrawCircleV({s.x * K(), s.y * K()}, (j == sel ? 8 : 6) * K(), j == sel ? kGold : keyed ? Color{255, 220, 120, 230} : Color{255, 255, 255, 170});
            DrawCircleV({s.x * K(), s.y * K()}, (j == sel ? 4 : 3) * K(), {20, 16, 24, 255});
        }
        for (size_t i = 0; i < handles.size(); ++i) {
            const Handle& h = handles[i];
            bool hot = int(i) == hover || h.ch == dragCh;
            Color c = hot ? Color{255, 255, 255, 255} : h.col;
            for (size_t s = 0; s + 1 < h.line.size(); ++s)
                DrawLineEx({h.line[s].x * K(), h.line[s].y * K()}, {h.line[s + 1].x * K(), h.line[s + 1].y * K()}, (hot ? 4.0f : 2.5f) * K(), c);
            if (h.move && h.line.size() == 2) DrawCircleV({h.line[1].x * K(), h.line[1].y * K()}, 7 * K(), c);
        }

        // ---- panels ----
        rect(0, 0, RW(), topH, {12, 10, 16, 245});
        rect(0, topH, leftW, tlY - topH, {16, 13, 20, 240});
        rect(0, tlY, RW(), 1080 - tlY, {14, 11, 18, 248});
        frame(vp.x, vp.y, vp.width, vp.height, {70, 60, 70, 255}, 1.2f);
        gfx.text(title, 20, 16, 30, kGold, true);
        // top buttons
        float bx = 20 + gfx.textWidth(title, 30, true) + 30;
        auto button = [&](const std::string& label, bool on = false) {
            float w = gfx.textWidth(label, 19, true) + 26;
            bool hot = mouseIn(bx, 12, w, 40);
            rect(bx, 12, w, 40, on ? Color{60, 46, 30, 255} : hot ? Color{40, 34, 44, 255} : Color{26, 22, 30, 255});
            frame(bx, 12, w, 40, on || hot ? kGold : Color{70, 60, 70, 255}, 1.2f);
            gfx.textCentered(label, bx + w / 2, 22, 19, on ? kGold : kText, true);
            bx += w + 8;
            return hot && pressed && easeMenu < 0;
        };
        if (button(playing ? tr("Pause") : tr("Play"), playing)) playing = !playing;
        if (button(clip.loop ? tr("Loops") : tr("Plays once"), clip.loop)) { push(); clip.loop = !clip.loop; changed = true; }
        if (button("-")) {
            push();
            clip.length = std::max(0.2f, clip.length - 0.1f);
            for (auto& ks : clip.keys) ks.erase(std::remove_if(ks.begin(), ks.end(), [&](const Key& k) { return k.t > clip.length + 1e-4f; }), ks.end());
            t = std::min(t, clip.length);
            changed = true;
        }
        {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%.1f s", clip.length);
            gfx.textCentered(buf, bx + 34, 22, 19, kText, true);
            bx += 68;
        }
        if (button("+")) { push(); clip.length = std::min(10.0f, clip.length + 0.1f); changed = true; }
        if (button(tr("Onion skin"), onion)) onion = !onion;
        if (button(graph ? tr("Graph") : tr("Dope sheet"), graph)) graph = !graph;
        if (button(tr("Kit") + std::string(" (Shift+K)"))) kitbash();
        if (button(tr("Undo")) && !undo.empty()) { redo.push_back(clip); clip = undo.back(); undo.pop_back(); keySel.clear(); }
        if (button(tr("Redo")) && !redo.empty()) { undo.push_back(clip); clip = redo.back(); redo.pop_back(); keySel.clear(); }
        bx = RW() - 300;
        if (button(tr("Save"), true)) {
            if (clip.keyCount() == 0) tell(tr("Add some keys first: pick a joint, drag a ring, or press I."));
            else return true;
        }
        if (button(tr("Cancel"))) {
            if (!changed || Menu::choose(tr("Leave the Animator without saving?"), {tr("Keep editing"), tr("Leave without saving")}) == 1) {
                clip = original;
                return false;
            }
            freshFrame();
        }

        // left: the joints (outliner) and the selected joint's values
        gfx.text(tr("Joints"), 20, topH + 12, 20, kGold, true);
        float y = topH + 42;
        for (int j : joints) {
            bool on = j == sel, hot = mouseIn(10, y, leftW - 20, 19);
            if (on) rect(10, y, leftW - 20, 19, {60, 46, 30, 255});
            bool keyed = false;
            for (int c : channelsOf(j)) keyed |= clip.has(c);
            gfx.text(tr(jointInfo(j).name), 24, y + 1, 16, on ? kGold : keyed ? kText : kDim, on);
            if (keyed) DrawCircleV({(leftW - 30) * K(), (y + 10) * K()}, 4 * K(), {255, 200, 90, 255});
            if (hot && pressed) sel = j;
            y += 19;
        }
        y += 6;
        gfx.text(tr(jointInfo(sel).name), 20, y, 20, kGold, true);
        y += 26;
        for (int c : channelsOf(sel)) {
            const ChannelInfo& ci = channelInfo(c);
            float v = clip.value(c, t);
            bool here = clip.keyAt(c, t) >= 0;
            gfx.text(tr(ci.name), 20, y, 15, kDim);
            if (here) DrawCircleV({(leftW - 24) * K(), (y + 8) * K()}, 5 * K(), {255, 200, 90, 255});
            Rectangle bar{20, y + 19, leftW - 60, 6};
            rect(bar.x, bar.y, bar.width, bar.height, {255, 255, 255, 40});
            float u = (v - ci.lo) / (ci.hi - ci.lo);
            DrawCircleV({(bar.x + bar.width * u) * K(), (bar.y + 3) * K()}, 8 * K(), here ? kGold : kText);
            if (mouseIn(bar.x - 8, bar.y - 10, bar.width + 16, 24) && pressed) push(), dragKeys = -100 - c;
            if (dragKeys == -100 - c && down) {
                float nv = ci.lo + std::clamp((m.x - bar.x) / bar.width, 0.0f, 1.0f) * (ci.hi - ci.lo);
                clip.setKey(c, t, nv, ci.step ? EASE_CONSTANT : -1);
                changed = true;
            }
            y += 34;
        }
        if (!down && dragKeys <= -100) dragKeys = 0;

        // ---- the timeline ----
        const int nF = frames();
        auto xOf = [&](float f) { return tl.x + 10 + (tl.width - 20) * f / nF; };
        auto fOf = [&](float x) { return std::clamp(int(std::lround((x - tl.x - 10) / (tl.width - 20) * nF)), 0, nF); };
        // the ruler: click or drag to scrub
        rect(tl.x, tl.y, tl.width, 26, {24, 20, 28, 255});
        int every = nF > 150 ? 30 : nF > 60 ? 10 : 5;
        for (int f = 0; f <= nF; ++f) {
            if (f % every && f != nF) continue;
            float x = xOf(float(f));
            rect(x, tl.y + 16, 1, 10, kDim);
            gfx.text(std::to_string(f), x + 3, tl.y + 3, 13, kDim);
        }
        if (pressed && mouseIn(tl.x, tl.y, tl.width, 26)) scrubbing = 1, playing = false;
        if (scrubbing && down) t = fOf(m.x) / kClipFps;
        if (!down) scrubbing = 0;
        fr = frameOf(t);
        // rows
        struct Row { int joint, ch; std::string label; };
        std::vector<Row> rows;
        rows.push_back({-1, -1, tr("All keys")});
        for (int j : joints) {
            bool any = false;
            for (int c : channelsOf(j)) any |= clip.has(c);
            if (!any && j != sel) continue;
            rows.push_back({j, -1, tr(jointInfo(j).name)});
            if (j == sel)
                for (int c : channelsOf(j)) rows.push_back({j, c, "   " + std::string(tr(channelInfo(c).name))});
        }
        const float rowH = 22, rowsY = tl.y + 30, rowsH = 1080 - 48 - rowsY;
        BeginScissorMode(0, int(rowsY * K()), GetScreenWidth(), int(rowsH * K()));
        auto chansOfRow = [&](const Row& r) {
            std::vector<int> cs;
            if (r.ch >= 0) cs.push_back(r.ch);
            else if (r.joint >= 0) cs = channelsOf(r.joint);
            else for (int j : joints) for (int c : channelsOf(j)) cs.push_back(c);
            return cs;
        };
        if (!graph) {
            tlScroll = std::min(tlScroll, std::max(0.0f, rows.size() * rowH - rowsH));
            for (size_t i = 0; i < rows.size(); ++i) {
                float ry = rowsY + i * rowH - tlScroll;
                if (ry < rowsY - rowH || ry > rowsY + rowsH) continue;
                const Row& r = rows[i];
                if (i % 2) rect(0, ry, RW(), rowH, {255, 255, 255, 8});
                bool isSel = r.joint == sel && r.ch < 0;
                gfx.text(r.label, 16, ry + 3, 15, isSel ? kGold : r.ch >= 0 ? kDim : kText, isSel);
                // the keys on this row: one diamond per frame
                std::set<int> fs;
                for (int c : chansOfRow(r)) for (auto& k : clip.keys[size_t(c)]) fs.insert(frameOf(k.t));
                for (int f : fs) {
                    bool all = true, anySel = false;
                    for (int c : chansOfRow(r)) {
                        if (clip.keyAt(c, f / kClipFps) < 0) continue;
                        bool s = keySel.count({c, f});
                        all &= s, anySel |= s;
                    }
                    float x = xOf(float(f)), cy = ry + rowH / 2;
                    Color c = anySel && all ? kGold : anySel ? Color{255, 230, 160, 255} : Color{210, 205, 215, 255};
                    Vector2 dT{x * K(), (cy - 7) * K()}, dL{(x - 7) * K(), cy * K()}, dB{x * K(), (cy + 7) * K()}, dR{(x + 7) * K(), cy * K()};
                    DrawTriangle(dT, dL, dB, c);
                    DrawTriangle(dT, dB, dR, c);
                    for (auto [p0, p1] : {std::pair{dT, dL}, {dL, dB}, {dB, dR}, {dR, dT}}) DrawLineEx(p0, p1, 1.2f * K(), {20, 16, 24, 255});
                }
                // click a key (shift: add), drag to move; right-click: easing
                if ((pressed || rpressed) && mouseIn(tl.x, ry, tl.width, rowH) && m.y >= rowsY && easeMenu < 0) {
                    int f = fOf(m.x);
                    int hit = -1;
                    for (int ff : fs)
                        if (std::fabs(xOf(float(ff)) - m.x) < 8) hit = ff;
                    if (hit >= 0) {
                        bool already = true;
                        for (int c : chansOfRow(r)) if (clip.keyAt(c, hit / kClipFps) >= 0) already &= keySel.count({c, hit}) > 0;
                        if (!shift && !already) keySel.clear();
                        for (int c : chansOfRow(r)) if (clip.keyAt(c, hit / kClipFps) >= 0) keySel.insert({c, hit});
                        if (pressed) push(), dragKeys = 1, dragFrame0 = hit;
                        if (rpressed) easeMenu = 0, easeAt = m;
                    } else if (pressed) {
                        if (!shift) keySel.clear();
                        t = f / kClipFps;
                        playing = false;
                        if (r.joint >= 0) sel = r.joint;
                    }
                }
            }
            if (dragKeys == 1 && down && !keySel.empty()) {
                int to = fOf(m.x), shiftF = to - dragFrame0;
                int lo = 1 << 30, hi = -1;
                for (auto& [c, f] : keySel) lo = std::min(lo, f), hi = std::max(hi, f);
                shiftF = std::clamp(shiftF, -lo, nF - hi);
                if (shiftF != 0) {
                    std::vector<std::tuple<int, int, Key>> moving;
                    for (auto& [c, f] : keySel) {
                        int i = clip.keyAt(c, f / kClipFps);
                        if (i >= 0) moving.push_back({c, f, clip.keys[size_t(c)][size_t(i)]}), clip.removeKey(c, f / kClipFps);
                    }
                    keySel.clear();
                    for (auto& [c, f, k] : moving) {
                        clip.removeKey(c, (f + shiftF) / kClipFps);
                        clip.setKey(c, (f + shiftF) / kClipFps, k.v, k.ease);
                        keySel.insert({c, f + shiftF});
                    }
                    dragFrame0 += shiftF;
                    changed = true;
                }
            }
        } else {
            // the graph editor: the selected joint's curves (or every curve with keys)
            std::vector<int> cs = channelsOf(sel);
            bool anyKeys = false;
            for (int c : cs) anyKeys |= clip.has(c);
            if (!anyKeys)
                for (int c = 0; c < CH_COUNT; ++c) if (clip.has(c)) cs.push_back(c);
            const float gy = rowsY + 10, gh = rowsH - 20;
            // the view fits the curves (Blender's View All); dragging a key keeps it still
            static float gLo = -1, gHi = 1;
            if (dragKeys != 2) {
                float lo = 1e9f, hi = -1e9f;
                for (int c : cs)
                    for (int s = 0; s <= 60; ++s) {
                        float v = clip.value(c, clip.length * s / 60);
                        lo = std::min(lo, v), hi = std::max(hi, v);
                    }
                if (lo > hi) lo = -1, hi = 1;
                float mid = (lo + hi) / 2, half = std::max(0.1f, (hi - lo) / 2 * 1.2f);
                gLo = mid - half, gHi = mid + half;
            }
            for (int i = 0; i <= 4; ++i) {  // value lines
                float v = gLo + (gHi - gLo) * i / 4, ly = gy + gh * (1 - float(i) / 4);
                rect(tl.x, ly, tl.width, 1, {255, 255, 255, 18});
                char buf[16];
                std::snprintf(buf, sizeof buf, "%.2f", v);
                gfx.text(buf, tl.x + tl.width - 46, ly - 15, 13, fade(kDim, 0.7f));
            }
            auto yOf = [&](int, float v) { return gy + gh * (1 - (v - gLo) / (gHi - gLo)); };
            int k = 0;
            for (int c : cs) {
                Color col = channelColor(k++);
                Vector2 prev{};
                for (int px = 0; px <= int(tl.width - 20); px += 3) {
                    float s = px / (tl.width - 20) * clip.length;
                    Vector2 p{tl.x + 10 + px, yOf(c, clip.value(c, s))};
                    if (px) DrawLineEx({prev.x * K(), prev.y * K()}, {p.x * K(), p.y * K()}, 2 * K(), col);
                    prev = p;
                }
                gfx.text(tr(channelInfo(c).name), 16, gy + (k - 1) * 20, 15, col);
                for (auto& key : clip.keys[size_t(c)]) {
                    int f = frameOf(key.t);
                    Vector2 p{xOf(float(f)), yOf(c, key.v)};
                    bool s = keySel.count({c, f}) > 0;
                    DrawCircleV({p.x * K(), p.y * K()}, (s ? 7 : 5) * K(), s ? kGold : col);
                    if ((pressed || rpressed) && Vector2Distance(m, p) < 9 && easeMenu < 0) {
                        if (!shift && !s) keySel.clear();
                        keySel.insert({c, f});
                        if (pressed) push(), dragKeys = 2, dragFrame0 = f, dragVal0 = key.v, dragM0 = m;
                        if (rpressed) easeMenu = 0, easeAt = m;
                    }
                }
            }
            if (dragKeys == 2 && down && keySel.size() == 1) {
                auto [c, f] = *keySel.begin();
                const ChannelInfo& ci = channelInfo(c);
                int i = clip.keyAt(c, f / kClipFps);
                if (i >= 0) {
                    Key kk = clip.keys[size_t(c)][size_t(i)];
                    int to = shift ? f : fOf(m.x);
                    float nv = std::clamp(dragVal0 - (m.y - dragM0.y) / gh * (gHi - gLo), ci.lo, ci.hi);
                    clip.removeKey(c, f / kClipFps);
                    clip.removeKey(c, to / kClipFps);
                    clip.setKey(c, to / kClipFps, nv, kk.ease);
                    keySel.clear();
                    keySel.insert({c, to});
                    changed = true;
                }
            } else if (pressed && mouseIn(tl.x, gy, tl.width, gh) && dragKeys != 2 && easeMenu < 0) {
                bool onKey = false;
                for (int c : cs) for (auto& key : clip.keys[size_t(c)]) onKey |= Vector2Distance(m, {xOf(float(frameOf(key.t))), yOf(c, key.v)}) < 9;
                if (!onKey) { if (!shift) keySel.clear(); t = fOf(m.x) / kClipFps; playing = false; }
            }
        }
        if (!down && dragKeys > 0) dragKeys = 0;
        EndScissorMode();
        // the playhead
        {
            float x = xOf(float(frameOf(t)));
            rect(x - 1, tl.y, 2, 1080 - tl.y - 44, {255, 120, 90, 255});
            char buf[32];
            std::snprintf(buf, sizeof buf, "%d", frameOf(t));
            float w = gfx.textWidth(buf, 14, true) + 10;
            rect(x - w / 2, tl.y, w, 18, {255, 120, 90, 255});
            gfx.textCentered(buf, x, tl.y + 1, 14, {20, 10, 10, 255}, true);
        }
        // the selected key's easing
        if (!keySel.empty()) {
            auto [c, f] = *keySel.begin();
            int i = clip.keyAt(c, f / kClipFps);
            if (i >= 0) gfx.text(trf("Easing: {0}  (T to change, right-click for the list)", {tr(kEaseNames[clip.keys[size_t(c)][size_t(i)].ease])}),
                                 leftW + 10, 1080 - 36, 16, kText);
        }
        gfx.text(tr("I key  K key all  X delete  Ctrl+C/V copy  Ctrl+Z undo  Space play  Tab graph  right-drag orbit"), RW() - 920, 1080 - 36, 16, kDim);
        // the easing popup
        if (easeMenu >= 0) {
            float w = 190, h = EASE_COUNT * 30 + 10, x = std::min(easeAt.x, RW() - w - 10), yy = std::min(easeAt.y, 1080 - h - 10);
            rect(x, yy, w, h, {20, 16, 26, 250});
            frame(x, yy, w, h, kGold, 1.5f);
            for (int e = 0; e < EASE_COUNT; ++e) {
                bool hot = mouseIn(x, yy + 5 + e * 30, w, 30);
                if (hot) rect(x + 2, yy + 5 + e * 30, w - 4, 30, {60, 46, 30, 255});
                // a little picture of the curve
                for (int s = 0; s < 20; ++s) {
                    float u0 = s / 20.0f, u1 = (s + 1) / 20.0f;
                    float v0 = e == EASE_CONSTANT ? 0 : easeCurve(e, u0), v1 = e == EASE_CONSTANT ? (s == 19 ? 1.0f : 0.0f) : easeCurve(e, u1);
                    DrawLineEx({(x + 12 + u0 * 30) * K(), (yy + 30 + e * 30 - v0 * 18) * K()}, {(x + 12 + u1 * 30) * K(), (yy + 30 + e * 30 - v1 * 18) * K()},
                               1.5f * K(), kGold);
                }
                gfx.text(tr(kEaseNames[e]), x + 54, yy + 10 + e * 30, 17, hot ? kGold : kText);
                if (hot && pressed) { setEase(e); easeMenu = -1; }
            }
            if ((pressed || rpressed) && !mouseIn(x, yy, w, h)) easeMenu = -1;
        }
        if (GetTime() - noteAt < 3) {
            float w = gfx.textWidth(note, 22, true) + 40;
            rect(vp.x + vp.width / 2 - w / 2, vp.y + 14, w, 44, {0, 0, 0, 210});
            gfx.textCentered(note, vp.x + vp.width / 2, vp.y + 24, 22, kGold, true);
        }
        EndDrawing();
    }
    return false;
}

static void emotePreview(const CustomEmote* em, float age, float viewYaw, Rectangle box, const Profile& prof, const CustomBody* body = nullptr,
                         bool walking = false) {
    const float fovy = 32, d = 6.6f * std::clamp(440 / box.height, 0.5f, 1.0f) * (box.height > 600 ? 1.25f : 1.0f);
    float aspect = float(GetScreenWidth()) / float(std::max(1, GetScreenHeight()));
    // keep the astronaut in the middle of the box: the camera looks beside it
    float cx = (box.x + box.width / 2) / RW() * 2 - 1, cy = 1 - (box.y + box.height / 2) / 1080 * 2;
    float th = std::tan(fovy * DEG2RAD / 2);
    float a = PI / 2;  // the camera's side of the astronaut (grid angle)
    Vector3 at = to3(0, 0, 0.82f);
    Vector3 eye = Vector3Add(at, to3(std::cos(a) * d, std::sin(a) * d, 0.8f));
    Vector3 fwd = Vector3Normalize(Vector3Subtract(at, eye));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, {0, 1, 0}));
    Vector3 up = Vector3CrossProduct(right, fwd);
    Vector3 shift = Vector3Add(Vector3Scale(right, -cx * th * aspect * d), Vector3Scale(up, -cy * th * d));
    Camera3D cam{};
    cam.position = Vector3Add(eye, shift);
    cam.target = Vector3Add(at, shift);
    cam.up = {0, 1, 0};
    cam.fovy = fovy;
    cam.projection = CAMERA_PERSPECTIVE;
    SceneLight L;
    L.fogDensity = 0.004f;
    L.sunDir = Vector3Normalize(Vector3Subtract(Vector3Zero(), Vector3Add(eye, {2, 4, 0})));
    gfx.beginScene(BLACK);
    BeginMode3D(cam);
    gfx.applyLight(L, cam.position);
    gfx.drawSky(cam.position, L);
    gfx.draw(gfx.cylinder, MatrixMultiply(MatrixScale(0.7f, 0.05f, 0.7f), MatrixTranslate(0, -0.05f, 0)), {150, 84, 58, 255}, 0, 0.1f);
    AstroPose pose;
    pose.time = float(GetTime());
    pose.showGun = false;
    const ShopItem* suit = shopItem(prof.skin());
    if (!suit)
        if (const AddonItem* ad = addonItem(prof.skin())) suit = &ad->item;
    if (!prof.guest && suit && suit->kind == SHOP_SUIT) {
        pose.suit = {suit->r, suit->g, suit->b, 255};
        pose.suitShine = suit->shine;
        pose.style = suit->style;
        pose.accent = {suit->ar, suit->ag, suit->ab, suit->aa};
        pose.visor = {suit->vr, suit->vg, suit->vb, 255};
        pose.hidden = prof.hidden();
    }
    pose.body = body ? body : bodyFor(prof.body());
    if (em) {
        pose.emote = em;
        pose.emoteAge = age;
        pose.emoteK = 1;
        pose.face = &em->face[emoteFaceAt(*em, age)];
        pose.faceColor = {em->color[0], em->color[1], em->color[2], 255};
        pose.faceK = 1;
    } else if (walking) {  // walking on the spot
        pose.moving = 1;
        pose.gait = float(GetTime()) * 4.2f;
    } else {
        pose.idle = 1;
    }
    drawAstronaut(pose, place(0, 0, 0, a + viewYaw));  // facing the camera, turned by Q and E
    EndMode3D();
    gfx.endScene();
}

// An emote's poses as keyframes: a place to start animating from.
AnimClip clipFromPoses(const CustomEmote& em) {
    AnimClip c;
    c.kind = CLIP_EMOTE;
    c.length = std::clamp(em.length, 0.2f, 10.0f);
    c.loop = true;
    float at = 0;
    for (size_t i = 0; at <= c.length + 1e-3f && !em.poses.empty(); ++i, at += em.beat) {
        const EmotePose& p = em.poses[i % em.poses.size()];
        for (int s = 0; s < 2; ++s) {
            int o = s ? CH_RAISE_R - CH_RAISE_L : 0;
            c.setKey(CH_RAISE_L + o, at, p.raise[s]);
            c.setKey(CH_OUT_L + o, at, p.out[s]);
            c.setKey(CH_BEND_L + o, at, p.bend[s]);
            c.setKey(CH_HAND_L + o, at, p.open[s] ? 1.0f : 0.0f, EASE_CONSTANT);
        }
        c.setKey(CH_TURN, at, p.turn), c.setKey(CH_NOD, at, p.nod), c.setKey(CH_TILT, at, p.tilt);
        c.setKey(CH_LEAN, at, p.lean), c.setKey(CH_SWAY, at, p.sway), c.setKey(CH_TWIST, at, p.twist);
        c.setKey(CH_HOP, at, p.hop);
        if (em.poses.size() == 1) break;
    }
    return c;
}

void emoteMaker(Profile& prof, int slot) {
    CustomEmote em;
    if (!decodeEmote(prof.emotes()[size_t(slot)], em)) {
        em = CustomEmote();
        em.text = trf("Emote {0}", {std::to_string(slot + 1)});
        // a smile to start from
        for (int x : {4, 10}) for (int y : {2, 3}) em.face[0].set(size_t(y * kFaceW + x));
        for (int x = 4; x <= 10; ++x) em.face[0].set(size_t((x == 4 || x == 10 ? 5 : 6) * kFaceW + x));
        em.face[1] = em.face[0];
    }
    int pose = 0, frameNow = 0, colorIdx = -1, sel = 0, paint = -1;
    float viewYaw = 0;
    double t0 = GetTime();
    std::string note;
    double noteAt = -10;
    auto tell = [&](const std::string& t) { note = t; noteAt = GetTime(); };
    // the pose's rows: a slider (f, or an arm field 0..5) or an open hand (6, 7)
    struct Slider { const char* name; float lo, hi; float EmotePose::*f; int arm; const char* left; const char* right; };
    static const Slider kPoseRows[] = {
        {"Left arm up", 0, 3.1f, nullptr, 0, "down", "up"},
        {"Right arm up", 0, 3.1f, nullptr, 1, "down", "up"},
        {"Left arm out", 0, 1.6f, nullptr, 2, "in", "out"},
        {"Right arm out", 0, 1.6f, nullptr, 3, "in", "out"},
        {"Left elbow", 0, 2.4f, nullptr, 4, "straight", "bent"},
        {"Right elbow", 0, 2.4f, nullptr, 5, "straight", "bent"},
        {"Left hand open", 0, 1, nullptr, 6, "", ""},
        {"Right hand open", 0, 1, nullptr, 7, "", ""},
        {"Head turn", -1, 1, &EmotePose::turn, -1, "left", "right"},
        {"Head nod", -0.6f, 0.6f, &EmotePose::nod, -1, "down", "up"},
        {"Head tilt", -0.4f, 0.4f, &EmotePose::tilt, -1, "left", "right"},
        {"Lean", -0.5f, 0.6f, &EmotePose::lean, -1, "back", "forward"},
        {"Sway", -0.35f, 0.35f, &EmotePose::sway, -1, "left", "right"},
        {"Twist", -0.6f, 0.6f, &EmotePose::twist, -1, "left", "right"},
        {"Crouch", 0, 1, &EmotePose::crouch, -1, "stand", "low"},
        {"Hop", 0, 0.5f, &EmotePose::hop, -1, "ground", "high"},
    };
    const int kPoseN = int(sizeof kPoseRows / sizeof kPoseRows[0]);
    static const char* kMain[] = {"Says", "Length", "Beat", "Spin", "Dancing feet", "Face colour", "Second face", "Pose", "Add a pose",
                                  "Remove this pose", "Kitbash", "Animate", "Save", "Delete"};
    const int kMainN = int(sizeof kMain / sizeof kMain[0]), total = kMainN + kPoseN;
    auto poseValue = [&](EmotePose& p, int r) -> float* {
        const Slider& s = kPoseRows[r];
        if (s.f) return &(p.*(s.f));
        switch (s.arm) {
            case 0: return &p.raise[0];
            case 1: return &p.raise[1];
            case 2: return &p.out[0];
            case 3: return &p.out[1];
            case 4: return &p.bend[0];
            case 5: return &p.bend[1];
        }
        return nullptr;
    };
    auto setColor = [&](int step) {
        colorIdx = ((colorIdx + step) % kPaletteSize + kPaletteSize) % kPaletteSize;
        em.color[0] = kPalette[colorIdx].c.r, em.color[1] = kPalette[colorIdx].c.g, em.color[2] = kPalette[colorIdx].c.b;
    };
    const Color kGreen{120, 220, 120, 255};
    EnableCursor();
    freshFrame();
    while (!closing()) {
        pose = std::clamp(pose, 0, int(em.poses.size()) - 1);
        if (!em.twoFaces) frameNow = 0;
        EmotePose& P = em.poses[size_t(pose)];
        int dir = (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) - (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A));
        bool act = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) return;
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = std::min(total - 1, sel + 1);
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = std::max(0, sel - 1);
        if (IsKeyDown(KEY_Q)) viewYaw -= GetFrameTime() * 1.5f;
        if (IsKeyDown(KEY_E)) viewYaw += GetFrameTime() * 1.5f;
        if (dir) {
            if (sel < kMainN) {
                std::string r = kMain[sel];
                if (r == "Length") em.length = std::clamp(em.length + dir * 0.5f, 1.0f, 10.0f);
                else if (r == "Beat") em.beat = std::clamp(em.beat + dir * 0.05f, 0.1f, 2.0f);
                else if (r == "Spin") em.spin = std::clamp(std::round((em.spin + dir * 0.25f) * 4) / 4, -2.0f, 2.0f);
                else if (r == "Dancing feet") em.dance = !em.dance;
                else if (r == "Second face") em.twoFaces = !em.twoFaces;
                else if (r == "Face colour") setColor(dir);
                else if (r == "Pose") pose = std::clamp(pose + dir, 0, int(em.poses.size()) - 1);
            } else {
                int r = sel - kMainN;
                if (float* v = poseValue(P, r)) *v = std::clamp(*v + dir * (kPoseRows[r].hi - kPoseRows[r].lo) * 0.1f, kPoseRows[r].lo, kPoseRows[r].hi);
                else P.open[kPoseRows[r].arm - 6] = !P.open[kPoseRows[r].arm - 6];
            }
        }

        // --- draw ---
        const float colA = 60, colB = 610, wA = 520, wB = 560, top = 200, rhA = 48, rhB = 44;
        const float pxL = colB + wB + 30, pw = RW() - 50 - pxL;
        Rectangle prevBox{pxL, top - 30, pw, 440};
        float age = float(std::fmod(GetTime() - t0, double(em.length)));
        emotePreview(&em, age, viewYaw, prevBox, prof);
        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        rect(0, 0, pxL - 10, 1080, {5, 3, 8, 215});
        rect(pxL - 10, 0, RW(), prevBox.y - 10, {5, 3, 8, 215});
        rect(pxL - 10, prevBox.y + prevBox.height + 10, RW(), 1080, {5, 3, 8, 215});
        gfx.text(tr("EMOTE MAKER"), colA, 70, 50, kGold, true);
        gfx.text(trf("Slot {0}: in a game hold H and pick it, or press {0}", {std::to_string(slot + 1)}), colA, 132, 22, kDim);
        frame(prevBox.x, prevBox.y, prevBox.width, prevBox.height, {70, 60, 70, 255}, 1.5f);
        gfx.text(tr("Q and E: turn it"), prevBox.x + 16, prevBox.y + prevBox.height - 32, 18, kDim);
        {  // the bubble it shows over your head
            float bw = gfx.textWidth(em.text, 26, true) + 30;
            rect(prevBox.x + pw / 2 - bw / 2, prevBox.y + 16, bw, 42, {12, 14, 22, 230});
            frame(prevBox.x + pw / 2 - bw / 2, prevBox.y + 16, bw, 42, kGold, 2);
            gfx.textCentered(em.text, prevBox.x + pw / 2, prevBox.y + 24, 26, kText, true);
        }
        bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT), pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        Vector2 m = GetMousePosition();
        m = {m.x / K(), m.y / K()};
        for (int i = 0; i < total; ++i) {
            Rectangle b = i < kMainN ? Rectangle{colA, top + i * (rhA + 6), wA, rhA} : Rectangle{colB, top + (i - kMainN) * (rhB + 6), wB, rhB};
            bool on = i == sel, hover = mouseIn(b.x, b.y, b.width, b.height);
            if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) sel = i;
            if (hover && pressed) { sel = i; act = true; }
            rect(b.x, b.y, b.width, b.height, on ? Color{40, 30, 26, 235} : Color{14, 11, 16, 215});
            frame(b.x, b.y, b.width, b.height, on ? kGold : Color{70, 60, 70, 255}, on ? 2.5f : 1.2f);
            float fs = i < kMainN ? 22 : 19, ty = b.y + (b.height - fs) / 2 - 2;
            Rectangle br{b.x + b.width * 0.5f, b.y + b.height / 2 - 3, b.width * 0.44f, 6};
            auto bar = [&](float v, float lo, float hi, const char* l, const char* r) {
                if (hover && down && m.x >= br.x - 14) v = lo + std::clamp((m.x - br.x) / br.width, 0.0f, 1.0f) * (hi - lo);  // drag the knob
                rect(br.x, br.y, br.width, br.height, {255, 255, 255, 40});
                if (lo < 0) rect(br.x + br.width * (-lo / (hi - lo)) - 1, br.y - 6, 2, 18, {255, 255, 255, 70});
                DrawCircleV({(br.x + br.width * (v - lo) / (hi - lo)) * K(), (br.y + 3) * K()}, 9 * K(), on ? kGold : kText);
                if (l[0]) gfx.text(tr(l), br.x, br.y + 9, 13, kDim);
                if (r[0]) gfx.text(tr(r), br.x + br.width - gfx.textWidth(tr(r), 13), br.y + 9, 13, kDim);
                return v;
            };
            auto toggle = [&](bool v) {
                float sx = b.x + b.width - 80, sy = b.y + b.height / 2 - 14;
                DrawRectangleRounded({sx * K(), sy * K(), 60 * K(), 28 * K()}, 1, 12, v ? Color{70, 160, 80, 255} : Color{60, 56, 64, 255});
                DrawCircleV({(sx + (v ? 46 : 14)) * K(), (sy + 14) * K()}, 11 * K(), {240, 240, 240, 255});
            };
            if (i >= kMainN) {
                int r = i - kMainN;
                gfx.text(tr(kPoseRows[r].name), b.x + 16, ty, fs, kDim, true);
                if (float* v = poseValue(P, r)) *v = bar(*v, kPoseRows[r].lo, kPoseRows[r].hi, kPoseRows[r].left, kPoseRows[r].right);
                else toggle(P.open[kPoseRows[r].arm - 6]);
                continue;
            }
            std::string r = kMain[i];
            if (r == "Kitbash") {
                std::string label = tr("Kitbash: take from another emote");
                gfx.textCentered(label, b.x + b.width / 2, ty, fitSize(label, fs, b.width - 20, true), on ? kGold : Color{255, 170, 90, 255}, true);
                continue;
            }
            if (r == "Animate") {  // keyframe it in the Animator instead of poses
                std::string label = em.clip.empty() ? tr("Animate (keyframes)") : tr("Edit the animation");
                gfx.textCentered(label, b.x + b.width / 2, ty, fs, on ? kGold : Color{150, 200, 255, 255}, true);
                continue;
            }
            if (r == "Add a pose" || r == "Remove this pose" || r == "Save" || r == "Delete") {
                bool off = (r == "Add a pose" && int(em.poses.size()) >= kMaxPoses) || (r == "Remove this pose" && em.poses.size() <= 1);
                Color lc = r == "Delete" ? Color{230, 120, 100, 255} : r == "Save" ? kGreen : kText;
                gfx.textCentered(tr(r.c_str()), b.x + b.width / 2, ty, fs, off ? fade(kDim, 0.5f) : on ? kGold : lc, true);
                continue;
            }
            gfx.text(tr(r.c_str()), b.x + 18, ty, fs, kDim, true);
            char buf[32];
            float vx = b.x + b.width * 0.3f;
            if (r == "Says") gfx.text(em.text, vx, ty, fitSize(em.text, fs, b.width * 0.66f, true), kText, true);
            else if (r == "Length") {
                em.length = std::round(bar(em.length, 1, 10, "1 s", "10 s") * 2) / 2;
                std::snprintf(buf, sizeof buf, "%.1f s", em.length);
                gfx.text(buf, vx, ty, fs, kText, true);
            } else if (r == "Beat") {
                em.beat = std::round(bar(em.beat, 0.1f, 2, "fast", "slow") * 20) / 20;
                std::snprintf(buf, sizeof buf, "%.2f s", em.beat);
                gfx.text(buf, vx, ty, fs, kText, true);
            } else if (r == "Spin") {
                em.spin = std::round(bar(em.spin, -2, 2, "left", "right") * 4) / 4;
                std::snprintf(buf, sizeof buf, "%+.2f", em.spin);
                gfx.text(buf, vx, ty, fs, kText, true);
            } else if (r == "Dancing feet") toggle(em.dance);
            else if (r == "Second face") toggle(em.twoFaces);
            else if (r == "Face colour") {
                rect(br.x, b.y + 12, b.height - 24, b.height - 24, {em.color[0], em.color[1], em.color[2], 255});
                frame(br.x, b.y + 12, b.height - 24, b.height - 24, {255, 255, 255, 120}, 1.5f);
                gfx.text("<   >", b.x + b.width - 90, ty, fs, on ? kGold : kDim, true);
            } else if (r == "Pose") {
                for (int k = 0; k < int(em.poses.size()); ++k) {
                    float bx = br.x + k * 54;
                    bool cur = k == pose;
                    if (mouseIn(bx, b.y + 8, 46, b.height - 16) && pressed) { pose = k; act = false; }
                    rect(bx, b.y + 8, 46, b.height - 16, cur ? Color{255, 210, 90, 220} : Color{30, 26, 34, 230});
                    gfx.textCentered(std::to_string(k + 1), bx + 23, ty, fs, cur ? Color{20, 14, 10, 255} : kText, true);
                }
            }
        }
        gfx.text(trf("Pose {0} of {1}: the body moves through them in a loop", {std::to_string(pose + 1), std::to_string(em.poses.size())}),
                 colB, top - 34, 20, kGold, true);

        // the face: click dots to light them, drag to draw (the right button rubs out)
        const float cell = std::min(32.0f, (pw - 40) / kFaceW), gx = pxL + (pw - cell * kFaceW) / 2, gy = prevBox.y + prevBox.height + 76;
        gfx.text(tr("Draw the face"), pxL, gy - 54, 26, kText, true);
        if (em.twoFaces)
            for (int k = 0; k < 2; ++k) {
                float bx = pxL + pw - 300 + k * 150;
                bool cur = k == frameNow;
                if (mouseIn(bx, gy - 58, 140, 38) && pressed) frameNow = k;
                rect(bx, gy - 58, 140, 38, cur ? Color{255, 210, 90, 220} : Color{30, 26, 34, 230});
                gfx.textCentered(trf("Face {0}", {std::to_string(k + 1)}), bx + 70, gy - 52, 20, cur ? Color{20, 14, 10, 255} : kText, true);
            }
        FaceDots& F = em.face[frameNow];
        Color fc{em.color[0], em.color[1], em.color[2], 255};
        rect(gx - 10, gy - 10, cell * kFaceW + 20, cell * kFaceH + 20, {8, 10, 18, 240});
        int mx = int(std::floor((m.x - gx) / cell)), my = int(std::floor((m.y - gy) / cell));
        bool inGrid = mx >= 0 && mx < kFaceW && my >= 0 && my < kFaceH;
        bool rightPressed = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
        if (inGrid && (pressed || rightPressed)) paint = rightPressed ? 0 : !F.test(size_t(my * kFaceW + mx));
        if (!down && !IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) paint = -1;
        if (inGrid && paint >= 0) F.set(size_t(my * kFaceW + mx), paint == 1);
        for (int y = 0; y < kFaceH; ++y)
            for (int x = 0; x < kFaceW; ++x) {
                Vector2 c{(gx + (x + 0.5f) * cell) * K(), (gy + (y + 0.5f) * cell) * K()};
                bool lit = F.test(size_t(y * kFaceW + x));
                DrawCircleV(c, cell * (lit ? 0.4f : 0.16f) * K(), lit ? fc : Color{50, 54, 70, 255});
                if (inGrid && x == mx && y == my) DrawCircleLinesV(c, cell * 0.46f * K(), kGold);
            }
        float bx = gx, by = gy + cell * kFaceH + 24;
        auto small = [&](const std::string& label, float w) {
            bool h = mouseIn(bx, by, w, 40);
            rect(bx, by, w, 40, h ? Color{40, 30, 26, 235} : Color{20, 16, 24, 220});
            frame(bx, by, w, 40, h ? kGold : Color{70, 60, 70, 255}, 1.2f);
            gfx.textCentered(label, bx + w / 2, by + 9, 20, kText, true);
            bx += w + 12;
            return h && pressed;
        };
        if (small(tr("Clear"), 110)) F.reset();
        if (small(tr("Mirror"), 110))  // the left half copied onto the right
            for (int y = 0; y < kFaceH; ++y)
                for (int x = 0; x < kFaceW / 2; ++x) F.set(size_t(y * kFaceW + kFaceW - 1 - x), F.test(size_t(y * kFaceW + x)));
        if (em.twoFaces && small(tr("Copy the other face"), 240)) F = em.face[1 - frameNow];

        gfx.text(tr("Up and down to choose, left and right to change, Esc to leave"), colA, 1080 - 54, 20, kDim);
        if (GetTime() - noteAt < 3) {
            float w = gfx.textWidth(note, 28, true) + 60;
            rect(RW() / 2 - w / 2, 1080 - 150, w, 60, {0, 0, 0, 220});
            gfx.textCentered(note, RW() / 2, 1080 - 136, 28, kGold, true);
        }
        EndDrawing();
        if (!act || sel >= kMainN) continue;
        std::string r = kMain[sel];
        if (r == "Says") {
            std::string v = em.text;
            if (Menu::ask(tr("What it says over your head"), v, false, 40)) em.text = censorText(v);
            EnableCursor();
            freshFrame();
        } else if (r == "Dancing feet") em.dance = !em.dance;
        else if (r == "Second face") em.twoFaces = !em.twoFaces;
        else if (r == "Face colour") setColor(1);
        else if (r == "Pose") {
            if (dir == 0 && !pressed) pose = (pose + 1) % int(em.poses.size());
        } else if (r == "Add a pose") {
            if (int(em.poses.size()) >= kMaxPoses) tell(trf("Up to {0} poses", {std::to_string(kMaxPoses)}));
            else {
                em.poses.insert(em.poses.begin() + pose + 1, em.poses[size_t(pose)]);
                ++pose;
            }
        } else if (r == "Remove this pose") {
            if (em.poses.size() > 1) em.poses.erase(em.poses.begin() + pose);
        } else if (r == "Kitbash") {
            std::vector<CustomEmote> others;
            std::vector<std::string> names;
            auto all = prof.emotes();
            for (size_t i = 0; i < all.size(); ++i) {
                CustomEmote e;
                if (int(i) == slot || all[i].empty() || !decodeEmote(all[i], e)) continue;
                others.push_back(e);
                names.push_back(trf("Slot {0}: {1}", {std::to_string(i + 1), e.text}));
            }
            if (others.empty()) { tell(tr("You have no other emotes yet.")); continue; }
            int k = Menu::choose(tr("Kitbash: take from"), names);
            if (k >= 0) {
                const CustomEmote o = others[size_t(k)];
                std::vector<std::string> what;
                std::vector<std::function<void()>> acts;
                for (size_t q = 0; q < o.poses.size(); ++q) {
                    what.push_back(trf("Its pose {0}, after this one", {std::to_string(q + 1)}));
                    acts.push_back([&, q, o] {
                        if (int(em.poses.size()) >= kMaxPoses) { em.poses[size_t(pose)] = o.poses[q]; tell(tr("No room for more poses: it took this pose's place.")); return; }
                        em.poses.insert(em.poses.begin() + pose + 1, o.poses[q]);
                        ++pose;
                    });
                }
                what.push_back(tr("All its poses (in place of these)"));
                acts.push_back([&, o] { em.poses = o.poses, pose = 0; });
                what.push_back(tr("Its face"));
                acts.push_back([&, o] { em.face[0] = o.face[0], em.face[1] = o.face[1], em.twoFaces = o.twoFaces; });
                what.push_back(tr("Its face colour"));
                acts.push_back([&, o] { for (int c = 0; c < 3; ++c) em.color[c] = o.color[c]; });
                what.push_back(tr("Its beat, spin, length and dancing feet"));
                acts.push_back([&, o] { em.beat = o.beat, em.spin = o.spin, em.length = o.length, em.dance = o.dance; });
                if (!o.clip.empty()) {
                    what.push_back(tr("Its animation"));
                    acts.push_back([&, o] { em.clip = o.clip, em.length = o.length; });
                }
                int w = Menu::choose(trf("From {0}", {o.text}), what);
                if (w >= 0) {
                    acts[size_t(w)]();
                    if (GetTime() - noteAt > 0.1) tell(tr("Taken. Save the emote to keep it."));
                }
            }
            EnableCursor();
            freshFrame();
        } else if (r == "Animate") {
            int what = 0;
            if (!em.clip.empty()) what = Menu::choose(tr("The animation"), {tr("Edit it in the Animator"), tr("Stop using it (back to the poses)"), tr("Back")});
            if (what == 1) em.clip.clear();
            if (what == 0) {
                AnimClip c;
                if (const AnimClip* now = em.clip.empty() ? nullptr : clipFor(em.clip)) c = *now;
                else c = clipFromPoses(em);
                if (animator(prof, c, tr("ANIMATOR: emote"), nullptr, nullptr)) {
                    std::string h = prof.addAnim(clipText(c));
                    if (h.empty()) tell(tr("Could not keep the animation."));
                    else em.clip = h, em.length = std::max(1.0f, c.length), tell(tr("Animation added. Save the emote to keep it."));
                }
            }
            EnableCursor();
            freshFrame();
        } else if (r == "Save") {
            if (prof.guest) { tell(tr("Log in to keep emotes.")); continue; }
            std::string recipe = encodeEmote(em);
            CustomEmote back;
            if (!decodeEmote(recipe, back)) { tell(tr("Could not save it.")); continue; }
            prof.setEmote(slot, recipe);
            return;
        } else if (r == "Delete") {
            prof.setEmote(slot, "");
            return;
        }
    }
}

// The Body maker (Shop > Body): the astronaut's shape, parts to add, and a
// model of your own from Blender or 3ds Max. Free; it changes only how you look.
// ---------------------------------------------------------------------------
// The Model editor: a small Blender in the game (mesh.hpp).
//   Object mode: add shapes (Shift+A), pick them, move (G), turn (R) and size
//                (S) them or drag the gizmo; name each piece for the part of
//                the body it moves with, and colour it.
//   Edit mode (Tab): vertices, edges or faces (1, 2, 3); extrude (E), inset
//                (I), bevel (Ctrl+B), loop cut (Ctrl+R), knife (K), subdivide,
//                merge (M), fill (F), delete (X), separate (P)...
//   Right-drag (or middle-drag) orbits, Shift+right-drag pans, the wheel zooms.
// It saves a .glb in the models folder (and can export it for Blender).
// ---------------------------------------------------------------------------
namespace {
const char* const kBodyPieces[] = {"body", "head", "arm_l", "arm_r", "forearm_l", "forearm_r", "leg_l", "leg_r",
                                   "shin_l", "shin_r", "foot_l", "foot_r"};
const char* const kGunPieces[] = {"body", "mag"};

std::string pieceLabel(const std::string& n, int kind) {
    int b = boneForName(n);
    if (kind == EDIT_GUN) return b == BONE_MAG ? tr("the magazine (moves in a reload)") : tr("the gun");
    static const char* kL[BONE_COUNT] = {"the body", "the head", "the left upper arm", "the right upper arm", "the left forearm",
                                         "the right forearm", "the left thigh", "the right thigh", "the left shin", "the right shin",
                                         "the left foot", "the right foot", "the body"};
    return b < 0 ? std::string(tr("the body (not a part name)")) : std::string(tr(kL[b]));
}

struct EditSnap {
    EditModel m;
    int active;
    std::vector<char> objSel;
    bool editMode;
};
}  // namespace

bool modelEditor(const Profile& prof, EditModel& model, std::string& name, std::string& hashOut, const std::string& oldHash) {
    const EditModel original = model;
    const bool gun = model.kind == EDIT_GUN;
    int active = model.objs.empty() ? -1 : 0;
    std::vector<char> objSel(model.objs.size(), 0);
    if (active >= 0) objSel[0] = 1;
    bool editMode = false, xray = false, showRef = !gun, changed = false;
    int selMode = 0, tool = 1;  // selMode: vertex, edge, face; tool: select, move, rotate, scale
    float yaw = 0.55f, pitch = 0.3f, dist = gun ? 1.3f : 3.0f;
    Vector3 target{0, gun ? 0.0f : 0.6f, 0};
    std::vector<EditSnap> undo, redo;
    std::string note;
    double noteAt = -10;
    auto tell = [&](const std::string& s) { note = s, noteAt = GetTime(); };
    auto snap = [&] { return EditSnap{model, active, objSel, editMode}; };
    auto restore = [&](const EditSnap& s) { model = s.m, active = s.active, objSel = s.objSel, editMode = s.editMode; };
    bool dirty = true;
    auto push = [&] {
        undo.push_back(snap());
        if (undo.size() > 80) undo.erase(undo.begin());
        redo.clear();
        changed = true;
        dirty = true;
    };
    auto O = [&]() -> EditObject& { return model.objs[size_t(active)]; };
    auto haveActive = [&] { return active >= 0 && size_t(active) < model.objs.size(); };
    // the GPU copies of the objects
    std::vector<Mesh> gpu;
    std::vector<char> gpuHas;
    auto freeGpu = [&] {
        for (size_t i = 0; i < gpu.size(); ++i) if (gpuHas[i]) UnloadMesh(gpu[i]);
        gpu.clear(), gpuHas.clear();
    };
    size_t fileBytes = 0;
    bool bytesStale = true;
    // the camera
    Camera3D cam{};
    Vector3 camFwd{0, 0, -1}, camRight{1, 0, 0}, camUp{0, 1, 0};
    const float fovy = 34;
    auto toScreen = [&](Vector3 p) {
        Vector2 s = GetWorldToScreenEx(p, cam, GetScreenWidth(), GetScreenHeight());
        return Vector2{s.x / K(), s.y / K()};
    };
    auto depth = [&](Vector3 p) { return Vector3DotProduct(Vector3Subtract(p, cam.position), camFwd); };
    auto perUnit = [&](Vector3 p) { return 2 * std::max(0.01f, depth(p)) * std::tan(fovy * DEG2RAD / 2) / 1080; };  // world size of one UI unit there
    auto distSeg = [](Vector2 p, Vector2 a, Vector2 b, float* u = nullptr) {
        Vector2 ab = Vector2Subtract(b, a);
        float l2 = Vector2LengthSqr(ab);
        float t = l2 > 0 ? std::clamp(Vector2DotProduct(Vector2Subtract(p, a), ab) / l2, 0.0f, 1.0f) : 0;
        if (u) *u = t;
        return Vector2Distance(p, Vector2Add(a, Vector2Scale(ab, t)));
    };
    auto inTri = [](Vector2 p, Vector2 a, Vector2 b, Vector2 c) {
        auto s = [](Vector2 p1, Vector2 p2, Vector2 p3) { return (p1.x - p3.x) * (p2.y - p3.y) - (p2.x - p3.x) * (p1.y - p3.y); };
        float d1 = s(p, a, b), d2 = s(p, b, c), d3 = s(p, c, a);
        return !(((d1 < 0) || (d2 < 0) || (d3 < 0)) && ((d1 > 0) || (d2 > 0) || (d3 > 0)));
    };
    auto frontFacing = [&](const EditObject& o, size_t fi) {
        return xray || Vector3DotProduct(o.faceNormal(fi), Vector3Subtract(cam.position, o.faceCenter(fi))) > 0;
    };
    auto frameAll = [&](bool selOnly) {
        Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        bool any = false;
        for (size_t i = 0; i < model.objs.size(); ++i) {
            const EditObject& o = model.objs[i];
            for (size_t k = 0; k < o.v.size(); ++k) {
                bool use = !selOnly || (editMode ? int(i) == active && k < o.sel.size() && o.sel[k] : objSel[i] != 0);
                if (!use) continue;
                lo = Vector3Min(lo, o.v[k]), hi = Vector3Max(hi, o.v[k]), any = true;
                if (o.mirror) lo.x = std::min(lo.x, -o.v[k].x), hi.x = std::max(hi.x, -o.v[k].x);
            }
        }
        if (!any) return;
        target = Vector3Scale(Vector3Add(lo, hi), 0.5f);
        dist = std::clamp(Vector3Distance(lo, hi) * 1.6f + 0.15f, 0.2f, 12.0f);
    };

    // ---- a modal edit: G, R, S, a gizmo drag, inset, bevel ----
    enum { M_NONE, M_GRAB, M_ROTATE, M_SCALE, M_INSET, M_BEVEL };
    struct Modal {
        int type = M_NONE, axis = -1;  // -1 free, 0..2 an axis, 3 `normal`
        bool pushed = true;  // it made an undo step of its own (dropped if cancelled)
        bool gizmo = false, individual = false, vertexBevel = false;
        Vector2 m0{};
        Vector3 pivot{}, normal{0, 1, 0};
        EditModel before;
        std::vector<std::pair<int, int>> targets;  // object, vertex
        float value = 0;
    } md;
    auto collectTargets = [&](Modal& x) {
        x.targets.clear();
        Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        Vector3 sum{0, 0, 0};
        int n = 0;
        for (size_t i = 0; i < model.objs.size(); ++i) {
            const EditObject& o = model.objs[i];
            for (size_t k = 0; k < o.v.size(); ++k) {
                bool use = editMode ? int(i) == active && k < o.sel.size() && o.sel[k] : objSel[i] != 0;
                if (!use) continue;
                x.targets.push_back({int(i), int(k)});
                lo = Vector3Min(lo, o.v[k]), hi = Vector3Max(hi, o.v[k]);
                sum = Vector3Add(sum, o.v[k]), ++n;
            }
        }
        x.pivot = editMode ? (n ? Vector3Scale(sum, 1.0f / float(n)) : Vector3{}) : Vector3Scale(Vector3Add(lo, hi), 0.5f);
        return n > 0;
    };
    auto pivotNow = [&](Vector3& p) {
        Modal tmp;
        bool ok = collectTargets(tmp);
        p = tmp.pivot;
        return ok;
    };
    Vector2 mouse{};
    auto beginModal = [&](int type, int axis, bool gizmo) {
        Modal x;
        if (type == M_INSET || type == M_BEVEL) {
            if (!editMode || !haveActive()) return false;
            collectTargets(x);
            if (x.targets.empty()) { tell(tr("Pick something first.")); return false; }
        } else if (!collectTargets(x)) {
            tell(tr("Pick something first."));
            return false;
        }
        x.type = type, x.axis = axis, x.gizmo = gizmo, x.m0 = mouse;
        push();
        x.before = model;
        if (type == M_BEVEL) {  // edges if any are picked, otherwise corners
            bool edges = false;
            for (auto e : edgesOf(O())) edges |= O().sel[size_t(e.first)] && O().sel[size_t(e.second)];
            x.vertexBevel = !edges || selMode == 0;
        }
        md = x;
        return true;
    };
    auto endModal = [&](bool keep) {
        if (!keep) {
            model = md.before;
            if (md.pushed && !undo.empty()) undo.pop_back();
        }
        md.type = M_NONE;
        dirty = true;
    };
    auto applyModal = [&](bool snapOn) {
        Vector2 ps = toScreen(md.pivot);
        Vector2 d = Vector2Subtract(mouse, md.m0);
        const Vector3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        Vector3 ax = md.axis == 3 ? md.normal : md.axis >= 0 ? axes[md.axis] : Vector3{0, 0, 0};
        if (md.type == M_INSET || md.type == M_BEVEL) {
            // from nothing, growing as the mouse moves away from the middle
            float amt = std::max(0.0f, (Vector2Distance(mouse, ps) - Vector2Distance(md.m0, ps)) * perUnit(md.pivot) * 0.5f);
            if (snapOn) amt = std::round(amt / 0.01f) * 0.01f;
            md.value = amt;
            model = md.before;
            EditObject& o = O();
            if (md.type == M_INSET) insetFaces(o, amt, md.individual);
            else if (md.vertexBevel) bevelVertices(o, amt);
            else bevelEdges(o, amt);
            dirty = true;
            return;
        }
        auto put = [&](auto f) {
            for (auto [oi, vi] : md.targets) {
                Vector3 p0 = md.before.objs[size_t(oi)].v[size_t(vi)];
                Vector3 p = f(p0);
                if (model.objs[size_t(oi)].mirror && std::fabs(p0.x) < 1e-4f && editMode) p.x = 0;  // stays on the mirror
                model.objs[size_t(oi)].v[size_t(vi)] = p;
            }
        };
        if (md.type == M_GRAB) {
            Vector3 mv;
            if (md.axis >= 0) {
                Vector2 sd = Vector2Subtract(toScreen(Vector3Add(md.pivot, ax)), ps);
                float l2 = Vector2LengthSqr(sd);
                float k = l2 > 1e-3f ? Vector2DotProduct(d, sd) / l2 : 0;
                if (snapOn) k = std::round(k / 0.05f) * 0.05f;
                mv = Vector3Scale(ax, k);
                md.value = k;
            } else {
                float u = perUnit(md.pivot);
                mv = Vector3Add(Vector3Scale(camRight, d.x * u), Vector3Scale(camUp, -d.y * u));
                if (snapOn) mv = {std::round(mv.x / 0.05f) * 0.05f, std::round(mv.y / 0.05f) * 0.05f, std::round(mv.z / 0.05f) * 0.05f};
                md.value = Vector3Length(mv);
            }
            put([&](Vector3 p) { return Vector3Add(p, mv); });
        } else if (md.type == M_ROTATE) {
            Vector2 a0 = Vector2Subtract(md.m0, ps), a1 = Vector2Subtract(mouse, ps);
            float ang = std::atan2(a1.y, a1.x) - std::atan2(a0.y, a0.x);
            if (snapOn) ang = std::round(ang / (15 * DEG2RAD)) * (15 * DEG2RAD);
            md.value = ang * RAD2DEG;
            Vector3 axis = md.axis >= 0 ? ax : camFwd;
            if (md.axis >= 0 && Vector3DotProduct(axis, camFwd) < 0) ang = -ang;
            put([&](Vector3 p) { return Vector3Add(md.pivot, Vector3RotateByAxisAngle(Vector3Subtract(p, md.pivot), axis, ang)); });
        } else if (md.type == M_SCALE) {
            float d0 = std::max(4.0f, Vector2Distance(md.m0, ps));
            float k = Vector2Distance(mouse, ps) / d0;
            if (md.gizmo && md.axis < 0) k = std::max(0.02f, 1 + (d.x - d.y) / 150);
            if (snapOn) k = std::round(k / 0.1f) * 0.1f;
            md.value = k;
            Vector3 s = md.axis >= 0 ? Vector3Add(Vector3Scale(ax, k - 1), Vector3{1, 1, 1}) : Vector3{k, k, k};
            put([&](Vector3 p) { return Vector3Add(md.pivot, Vector3Multiply(Vector3Subtract(p, md.pivot), s)); });
        }
        dirty = true;
    };

    // ---- picking ----
    auto pickObject = [&](Vector2 m) {
        int best = -1;
        float bestD = 1e30f;
        for (size_t i = 0; i < model.objs.size(); ++i) {
            const EditObject& o = model.objs[i];
            for (int side = 0; side < (o.mirror ? 2 : 1); ++side)
                for (size_t fi = 0; fi < o.f.size(); ++fi) {
                    const auto& f = o.f[fi];
                    std::vector<Vector2> s;
                    bool behind = false;
                    for (int k : f) {
                        Vector3 p = o.v[size_t(k)];
                        if (side) p.x = -p.x;
                        if (depth(p) < 0.01f) behind = true;
                        s.push_back(toScreen(p));
                    }
                    if (behind) continue;
                    bool hit = false;
                    for (size_t k = 1; k + 1 < s.size() && !hit; ++k) hit = inTri(m, s[0], s[k], s[k + 1]);
                    if (!hit) continue;
                    Vector3 c = o.faceCenter(fi);
                    if (side) c.x = -c.x;
                    float d = depth(c);
                    if (d < bestD) bestD = d, best = int(i);
                }
        }
        return best;
    };
    auto visibleVerts = [&](const EditObject& o) {
        std::vector<char> vis(o.v.size(), xray ? 1 : 0);
        if (!xray)
            for (size_t fi = 0; fi < o.f.size(); ++fi)
                if (frontFacing(o, fi))
                    for (int k : o.f[fi]) vis[size_t(k)] = 1;
        return vis;
    };
    auto pickVert = [&](Vector2 m, float within) {
        const EditObject& o = O();
        auto vis = visibleVerts(o);
        int best = -1;
        float bd = within;
        for (size_t k = 0; k < o.v.size(); ++k) {
            if (!vis[k] || depth(o.v[k]) < 0.01f) continue;
            float d = Vector2Distance(m, toScreen(o.v[k]));
            if (d < bd) bd = d, best = int(k);
        }
        return best;
    };
    auto pickEdge = [&](Vector2 m, float within, float* t) {
        const EditObject& o = O();
        auto vis = visibleVerts(o);
        std::pair<int, int> best{-1, -1};
        float bd = within;
        for (auto e : edgesOf(o)) {
            if (!vis[size_t(e.first)] || !vis[size_t(e.second)]) continue;
            if (depth(o.v[size_t(e.first)]) < 0.01f || depth(o.v[size_t(e.second)]) < 0.01f) continue;
            float u;
            float d = distSeg(m, toScreen(o.v[size_t(e.first)]), toScreen(o.v[size_t(e.second)]), &u);
            if (d < bd) bd = d, best = e, *t = u;
        }
        return best;
    };
    auto pickFace = [&](Vector2 m) {
        const EditObject& o = O();
        int best = -1;
        float bd = 1e30f;
        for (size_t fi = 0; fi < o.f.size(); ++fi) {
            if (!frontFacing(o, fi)) continue;
            std::vector<Vector2> s;
            bool behind = false;
            for (int k : o.f[fi]) {
                if (depth(o.v[size_t(k)]) < 0.01f) behind = true;
                s.push_back(toScreen(o.v[size_t(k)]));
            }
            if (behind) continue;
            bool hit = false;
            for (size_t k = 1; k + 1 < s.size() && !hit; ++k) hit = inTri(m, s[0], s[k], s[k + 1]);
            float d = depth(o.faceCenter(fi));
            if (hit && d < bd) bd = d, best = int(fi);
        }
        return best;
    };

    // ---- edits that the buttons and keys share ----
    auto needEdit = [&] {
        if (!editMode || !haveActive()) { tell(tr("Press Tab for Edit mode first.")); return false; }
        return true;
    };
    auto selectAll = [&](int v) {  // 1 all, 0 none, 2 flip
        if (editMode && haveActive()) {
            O().fixSel();
            for (auto& s : O().sel) s = char(v == 2 ? !s : v);
        } else {
            for (auto& s : objSel) s = char(v == 2 ? !s : v);
        }
        dirty = true;
    };
    auto addShape = [&](int prim) {
        push();
        Vector3 at = target;
        if (!gun) at.y = std::max(at.y, 0.2f);
        EditObject o = makePrimitive(prim, at, gun ? 0.1f : 0.25f);
        o.name = "body";
        if (editMode && haveActive()) {  // into the object being edited, picked
            for (auto& s : O().sel) s = 0;
            joinObjects(O(), o);
            std::fill(O().sel.end() - long(o.v.size()), O().sel.end(), 1);
        } else {
            model.objs.push_back(o);
            objSel.assign(model.objs.size(), 0);
            active = int(model.objs.size()) - 1;
            objSel[size_t(active)] = 1;
        }
        tell(trf("Added a {0}. G moves it, S sizes it.", {tr(kPrimitiveNames[prim])}));
    };
    auto doDelete = [&](bool facesOnly) {
        if (editMode && haveActive()) {
            push();
            if (!deleteSelected(O(), facesOnly)) { undo.pop_back(); tell(tr("Pick something first.")); }
        } else {
            bool any = false;
            for (char s : objSel) any |= s != 0;
            if (!any) { tell(tr("Pick something first.")); return; }
            push();
            std::vector<EditObject> keep;
            for (size_t i = 0; i < model.objs.size(); ++i) if (!objSel[i]) keep.push_back(model.objs[i]);
            model.objs.swap(keep);
            objSel.assign(model.objs.size(), 0);
            active = model.objs.empty() ? -1 : 0;
        }
    };
    auto runOp = [&](bool (*op)(EditObject&), const char* fail) {
        if (!needEdit()) return;
        push();
        if (!op(O())) { undo.pop_back(); tell(tr(fail)); }
    };
    auto extrude = [&] {
        if (!needEdit()) return;
        bool faces = false;
        Vector3 n{0, 0, 0};
        for (size_t i = 0; i < O().f.size(); ++i)
            if (O().faceSelected(i)) faces = true, n = Vector3Add(n, O().faceNormal(i));
        push();
        bool ok = faces ? extrudeFaces(O()) : extrudeEdges(O());
        if (!ok) { undo.pop_back(); tell(tr("Extrude: pick faces, or edges along an open side.")); return; }
        Modal x;
        collectTargets(x);
        x.type = M_GRAB, x.m0 = mouse, x.before = model, x.pushed = false;
        if (faces && Vector3Length(n) > 1e-5f) x.axis = 3, x.normal = Vector3Normalize(n);
        md = x;
    };
    auto duplicate = [&] {
        if (editMode && haveActive()) {
            push();
            if (!duplicateSelected(O())) { undo.pop_back(); tell(tr("Pick some faces first.")); return; }
        } else {
            bool any = false;
            for (char s : objSel) any |= s != 0;
            if (!any) { tell(tr("Pick something first.")); return; }
            push();
            size_t n = model.objs.size();
            for (size_t i = 0; i < n; ++i)
                if (objSel[i]) model.objs.push_back(model.objs[i]), objSel[i] = 0;
            objSel.resize(model.objs.size(), 1);
            active = int(model.objs.size()) - 1;
        }
        Modal x;
        collectTargets(x);
        x.type = M_GRAB, x.m0 = mouse, x.before = model, x.pushed = false;
        md = x;
    };
    auto separate = [&] {
        if (!needEdit()) return;
        push();
        EditObject out;
        if (!separateSelected(O(), out)) { undo.pop_back(); tell(tr("Pick some faces first.")); return; }
        model.objs.push_back(out);
        objSel.assign(model.objs.size(), 0);
        tell(tr("Made a new piece from them."));
    };
    auto join = [&] {
        if (editMode || !haveActive()) return;
        int n = 0;
        for (size_t i = 0; i < objSel.size(); ++i) n += objSel[i] && int(i) != active;
        if (!n) { tell(tr("Pick two or more pieces (Shift-click), then Join.")); return; }
        push();
        EditObject into = O();
        std::vector<EditObject> keep;
        for (size_t i = 0; i < model.objs.size(); ++i) {
            if (int(i) == active) continue;
            if (objSel[i]) joinObjects(into, model.objs[i]);
            else keep.push_back(model.objs[i]);
        }
        keep.push_back(into);
        model.objs.swap(keep);
        active = int(model.objs.size()) - 1;
        objSel.assign(model.objs.size(), 0);
        objSel[size_t(active)] = 1;
    };
    // the loop cut and the knife
    bool loopTool = false, knifeTool = false;
    std::vector<std::pair<std::pair<int, int>, float>> knifePts;
    auto setEditMode = [&](bool on) {
        if (on && !haveActive()) { tell(tr("Pick a piece first.")); return; }
        editMode = on;
        loopTool = knifeTool = false;
        knifePts.clear();
        if (on) { O().fixSel(); for (auto& s : O().sel) s = 0; }
        dirty = true;
    };
    auto saveIt = [&]() -> bool {
        if (name.empty()) {
            std::string s = gun ? tr("My gun model") : tr("My model");
            if (!Menu::ask(tr("Name your model"), s, false, 28) || s.empty()) { EnableCursor(); freshFrame(); return false; }
            name = censorText(s);
            EnableCursor();
            freshFrame();
        }
        std::string err;
        std::string h = saveEditModel(model, err);
        if (h.empty()) { tell(trf("Could not save it: {0}", {err})); return false; }
        forgetImportedModel(h);
        rememberMadeModel({h, name, model.kind}, oldHash);
        hashOut = h;
        return true;
    };
    auto exportIt = [&] {
#if defined(__EMSCRIPTEN__)
        tell(tr("Exporting is in the desktop game."));
#else
        const char* home = std::getenv("USERPROFILE");
        if (!home) home = std::getenv("HOME");
        std::string file;
        for (char c : name.empty() ? std::string("model") : name) file += std::isalnum((unsigned char)c) ? c : '_';
        std::string path = std::string(home ? home : ".") + "/" + file + ".glb";
        if (Menu::ask(tr("Save the .glb file as"), path, false, 400) && !path.empty()) {
            std::string bytes = writeGlb(model);
            std::ofstream f(path, std::ios::binary | std::ios::trunc);
            f.write(bytes.data(), std::streamsize(bytes.size()));
            tell(f ? trf("Saved {0}: open it in Blender with File > Import > glTF.", {path}) : std::string(tr("Could not write that file.")));
        }
        EnableCursor();
        freshFrame();
#endif
    };
    auto leave = [&] {
        if (!changed) return true;
        bool go = Menu::choose(tr("Leave the Model editor without saving?"), {tr("Keep editing"), tr("Leave without saving")}) == 1;
        EnableCursor();
        freshFrame();
        return go;
    };

    // popups (Shift+A, X)
    struct Popup {
        std::vector<std::string> items;
        std::vector<std::function<void()>> acts;
        Vector2 at{};
        bool open = false;
    } pop;
    auto openPopup = [&](std::vector<std::string> items, std::vector<std::function<void()>> acts) {
        pop.items = std::move(items), pop.acts = std::move(acts), pop.at = mouse, pop.open = true;
    };
    auto addMenu = [&] {
        std::vector<std::string> items;
        std::vector<std::function<void()>> acts;
        for (int p = 0; p < PRIM_COUNT; ++p) items.push_back(tr(kPrimitiveNames[p])), acts.push_back([&, p] { addShape(p); });
        openPopup(items, acts);
    };
    // kitbashing: drop in ready-made parts or pieces of your other models
    auto addPieces = [&](std::vector<EditObject> objs, const std::string& what) {
        if (objs.empty()) return;
        push();
        if (editMode) setEditMode(false);
        std::fill(objSel.begin(), objSel.end(), 0);
        for (auto& o : objs) {
            o.fixSel();
            model.objs.push_back(o);
            objSel.push_back(1);
        }
        objSel.resize(model.objs.size(), 0);
        active = int(model.objs.size()) - 1;
        tell(trf("Added {0}. G moves it, S sizes it, Ctrl+J joins it.", {what}));
    };
    auto kitMenu = [&] {
        std::vector<std::string> items;
        std::vector<std::function<void()>> acts;
        for (auto& kp : kitParts(model.kind)) {
            items.push_back(tr(kp.label.c_str()));
            acts.push_back([&, kp] { addPieces(kp.objs, tr(kp.label.c_str())); });
        }
        items.push_back(std::string(tr("A piece of the template")) + " >");
        acts.push_back([&] {
            EditModel t = templateModel(model.kind);
            std::vector<std::string> it;
            std::vector<std::function<void()>> ac;
            for (auto& o : t.objs) it.push_back(o.name), ac.push_back([&, o] { addPieces({o}, o.name); });
            openPopup(it, ac);
        });
        items.push_back(std::string(tr("A piece of another model")) + " >");
        acts.push_back([&] {
            std::vector<std::string> it;
            std::vector<std::function<void()>> ac;
            for (auto& mm : madeModels()) {
                if (mm.hash == oldHash) continue;
                it.push_back(mm.name + (mm.kind == EDIT_GUN ? "  (" + std::string(tr("gun")) + ")" : "  (" + std::string(tr("body")) + ")"));
                ac.push_back([&, mm] {
                    EditModel other;
                    std::string e;
                    if (!loadEditModel(mm.hash, mm.kind, other, e)) { tell(e); return; }
                    std::vector<std::string> it2{tr("All of it")};
                    std::vector<std::function<void()>> ac2{[&, other, mm] { addPieces(other.objs, mm.name); }};
                    for (auto& o : other.objs) it2.push_back(o.name), ac2.push_back([&, o] { addPieces({o}, o.name); });
                    openPopup(it2, ac2);
                });
            }
            if (it.empty()) { tell(tr("You have no other models yet.")); return; }
            openPopup(it, ac);
        });
        openPopup(items, acts);
    };
    auto deleteMenu = [&] {
        if (!editMode) { doDelete(false); return; }
        openPopup({tr("Vertices"), tr("Faces")}, {[&] { doDelete(false); }, [&] { doDelete(true); }});
    };

    // the layout (1080p units)
    const float leftW = 310, topH = 104, statusH = 38;
    int dragging = 0;  // 1 orbit, 2 pan, 3 box select / click, 4 colour or list
    Vector2 press{};
    int gizmoHover = -1;  // 0..2 axes, 3 the middle
    float listScroll = 0;
    std::pair<int, int> loopEdge{-1, -1};
    float loopT = 0.5f;
    EditObject loopPreview;
    std::pair<std::pair<int, int>, float> loopKey{{-2, -2}, 0};

    EnableCursor();
    freshFrame();
    while (!closing()) {
        Vector2 m = GetMousePosition();
        m = {m.x / K(), m.y / K()};
        mouse = m;
        const Vector2 mdl = {GetMouseDelta().x / K(), GetMouseDelta().y / K()};
        const bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) || IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        const bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
        const bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        const bool released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
        const bool rpressed = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
        const Rectangle vp{leftW, topH, RW() - leftW, 1080 - topH - statusH};
        const Rectangle toolbar{vp.x + 10, vp.y + 10, 96, 4 * 46.0f};
        const bool inVp = m.x >= vp.x && m.x < vp.x + vp.width && m.y >= vp.y && m.y < vp.y + vp.height &&
                          !(m.x >= toolbar.x && m.x < toolbar.x + toolbar.width && m.y >= toolbar.y && m.y < toolbar.y + toolbar.height) && !pop.open;
        if (active >= int(model.objs.size())) active = model.objs.empty() ? -1 : 0;
        if (objSel.size() != model.objs.size()) objSel.resize(model.objs.size(), 0);
        if (editMode && !haveActive()) editMode = false;

        // ---- the camera ----
        {
            float aspect = float(GetScreenWidth()) / float(std::max(1, GetScreenHeight()));
            float cx = (vp.x + vp.width / 2) / RW() * 2 - 1, cy = 1 - (vp.y + vp.height / 2) / 1080 * 2;
            float th = std::tan(fovy * DEG2RAD / 2);
            Vector3 eye = Vector3Add(target, {std::sin(yaw) * std::cos(pitch) * dist, std::sin(pitch) * dist, std::cos(yaw) * std::cos(pitch) * dist});
            camFwd = Vector3Normalize(Vector3Subtract(target, eye));
            camRight = Vector3Normalize(Vector3CrossProduct(camFwd, {0, 1, 0}));
            camUp = Vector3CrossProduct(camRight, camFwd);
            Vector3 shiftV = Vector3Add(Vector3Scale(camRight, -cx * th * aspect * dist), Vector3Scale(camUp, -cy * th * dist));
            cam.position = Vector3Add(eye, shiftV);
            cam.target = Vector3Add(target, shiftV);
            cam.up = {0, 1, 0};
            cam.fovy = fovy;
            cam.projection = CAMERA_PERSPECTIVE;
        }

        // ---- a modal edit runs until a click (or Enter) keeps it, or Esc / right-click drops it ----
        if (md.type != M_NONE) {
            if (IsKeyPressed(KEY_X)) md.axis = md.axis == 0 ? -1 : 0;
            if (IsKeyPressed(KEY_Y)) md.axis = md.axis == 1 ? -1 : 1;
            if (IsKeyPressed(KEY_Z)) md.axis = md.axis == 2 ? -1 : 2;
            if (md.type == M_INSET && IsKeyPressed(KEY_I)) md.individual = !md.individual;
            if (md.type == M_BEVEL && IsKeyPressed(KEY_V)) md.vertexBevel = !md.vertexBevel;
            applyModal(ctrl);
            bool keep = md.gizmo ? released : (pressed || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE));
            bool drop = IsKeyPressed(KEY_ESCAPE) || (rpressed && !md.gizmo);
            if (drop) endModal(false);
            else if (keep) endModal(true);
            if (keep || drop) dragging = 0;
        } else if (!pop.open) {
            // ---- keys ----
            if (IsKeyPressed(KEY_ESCAPE)) {
                if (knifeTool || loopTool) { knifeTool = loopTool = false; knifePts.clear(); }
                else if (leave()) { model = original; freeGpu(); return false; }
            }
            if (IsKeyPressed(KEY_TAB)) setEditMode(!editMode);
            if (editMode && !ctrl) {
                if (IsKeyPressed(KEY_ONE)) selMode = 0;
                if (IsKeyPressed(KEY_TWO)) selMode = 1;
                if (IsKeyPressed(KEY_THREE)) selMode = 2;
            }
            if (IsKeyPressed(KEY_A) && !ctrl && !shift) {
                if (alt) selectAll(0);
                else {
                    bool all = true;
                    if (editMode) { for (char s : O().sel) all &= s != 0; }
                    else for (char s : objSel) all &= s != 0;
                    selectAll(all ? 0 : 1);
                }
            }
            if (ctrl && IsKeyPressed(KEY_I)) selectAll(2);
            if (!ctrl && !alt) {
                if (IsKeyPressed(KEY_G)) beginModal(M_GRAB, -1, false);
                if (IsKeyPressed(KEY_R)) beginModal(M_ROTATE, -1, false);
                if (IsKeyPressed(KEY_S) && !shift) beginModal(M_SCALE, -1, false);
                if (IsKeyPressed(KEY_E)) extrude();
                if (IsKeyPressed(KEY_I) && needEdit()) {
                    bool faces = false;
                    for (size_t i = 0; i < O().f.size(); ++i) faces |= O().faceSelected(i);
                    if (faces) beginModal(M_INSET, -1, false);
                    else tell(tr("Inset: pick faces first."));
                }
                if (IsKeyPressed(KEY_K) && !shift && needEdit()) { knifeTool = !knifeTool, loopTool = false, knifePts.clear(); }
                if (IsKeyPressed(KEY_M) && editMode) runOp(mergeSelected, "Merge: pick two or more vertices.");
                if (IsKeyPressed(KEY_F) && editMode) runOp(fillSelected, "Fill: pick three or more vertices.");
                if (IsKeyPressed(KEY_P) && editMode) separate();
                if ((IsKeyPressed(KEY_X) || IsKeyPressed(KEY_DELETE))) deleteMenu();
                if (IsKeyPressed(KEY_L) && editMode) {
                    int v = pickVert(m, 20);
                    if (v < 0) { int f = pickFace(m); if (f >= 0) v = O().f[size_t(f)][0]; }
                    if (v >= 0) { O().sel[size_t(v)] = 1; selectLinked(O()); dirty = true; }
                }
                if (IsKeyPressed(KEY_HOME)) frameAll(false);
                if (IsKeyPressed(KEY_KP_DECIMAL) || IsKeyPressed(KEY_PERIOD)) frameAll(true);
                if (IsKeyPressed(KEY_KP_1)) yaw = 0, pitch = 0;
                if (IsKeyPressed(KEY_KP_3)) yaw = PI / 2, pitch = 0;
                if (IsKeyPressed(KEY_KP_7)) pitch = 1.56f;
            }
            if (shift && IsKeyPressed(KEY_A)) addMenu();
            if (shift && IsKeyPressed(KEY_K)) kitMenu();
            if (shift && IsKeyPressed(KEY_D)) duplicate();
            if (shift && IsKeyPressed(KEY_N) && haveActive()) { push(); recalcNormals(O()); }
            if (alt && IsKeyPressed(KEY_Z)) xray = !xray;
            if (ctrl && IsKeyPressed(KEY_B) && needEdit()) beginModal(M_BEVEL, -1, false);
            if (ctrl && IsKeyPressed(KEY_R) && needEdit()) { loopTool = !loopTool, knifeTool = false; }
            if (ctrl && IsKeyPressed(KEY_J)) join();
            if (ctrl && IsKeyPressed(KEY_L) && editMode) { selectLinked(O()); dirty = true; }
            if (ctrl && IsKeyPressed(KEY_Z) && !shift && !undo.empty()) { redo.push_back(snap()); restore(undo.back()); undo.pop_back(); dirty = true; }
            if (ctrl && (IsKeyPressed(KEY_Y) || (shift && IsKeyPressed(KEY_Z))) && !redo.empty()) {
                undo.push_back(snap()); restore(redo.back()); redo.pop_back(); dirty = true;
            }
            if (ctrl && IsKeyPressed(KEY_S) && saveIt()) { freeGpu(); return true; }
            if (knifeTool && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE))) {
                push();
                if (!knifeCut(O(), knifePts)) { undo.pop_back(); tell(tr("Knife: click points on edges of one face, then Enter.")); }
                knifePts.clear();
                knifeTool = false;
            }

            // ---- the mouse in the viewport ----
            if (inVp && (rpressed || IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE))) dragging = shift ? 2 : 1;
            if ((dragging == 1 || dragging == 2) && !IsMouseButtonDown(MOUSE_BUTTON_RIGHT) && !IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) dragging = 0;
            if (dragging == 1) yaw -= mdl.x * 0.008f, pitch = std::clamp(pitch + mdl.y * 0.006f, -1.56f, 1.56f);
            if (dragging == 2) {
                float u = perUnit(target);
                target = Vector3Add(target, Vector3Add(Vector3Scale(camRight, -mdl.x * u), Vector3Scale(camUp, mdl.y * u)));
            }
            if (inVp && GetMouseWheelMove() != 0) dist = std::clamp(dist * (1 - GetMouseWheelMove() * 0.1f), 0.15f, 20.0f);
            // the gizmo
            gizmoHover = -1;
            Vector3 piv;
            bool havePiv = tool > 0 && pivotNow(piv) && depth(piv) > 0.05f;
            float gl = havePiv ? 95 * perUnit(piv) : 0;  // its arms, in world size
            if (havePiv && inVp && dragging == 0 && !loopTool && !knifeTool) {
                Vector2 c = toScreen(piv);
                float best = 10;
                const Vector3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
                for (int a = 0; a < 3; ++a) {
                    if (tool == 2) {  // rings
                        Vector3 u = axes[(a + 1) % 3], w = axes[(a + 2) % 3];
                        Vector2 prev = toScreen(Vector3Add(piv, Vector3Scale(u, gl)));
                        for (int i = 1; i <= 48; ++i) {
                            float t = float(i) / 48 * 2 * PI;
                            Vector2 p = toScreen(Vector3Add(piv, Vector3Add(Vector3Scale(u, std::cos(t) * gl), Vector3Scale(w, std::sin(t) * gl))));
                            float d = distSeg(m, prev, p);
                            if (d < best) best = d, gizmoHover = a;
                            prev = p;
                        }
                    } else {
                        float d = distSeg(m, toScreen(Vector3Add(piv, Vector3Scale(axes[a], gl * 0.25f))), toScreen(Vector3Add(piv, Vector3Scale(axes[a], gl))));
                        if (d < best) best = d, gizmoHover = a;
                    }
                }
                if (tool != 2 && Vector2Distance(m, c) < 12) gizmoHover = 3;
            }
            // the loop cut: where it would go
            if (loopTool && editMode && inVp) {
                float t = 0.5f;
                auto e = pickEdge(m, 14, &t);
                if (e.first >= 0) {
                    loopEdge = e, loopT = std::clamp(t, 0.05f, 0.95f);
                    if (ctrl) loopT = 0.5f;
                    std::pair<std::pair<int, int>, float> key{e, std::round(loopT * 40) / 40};
                    if (key != loopKey || dirty) {
                        loopKey = key;
                        loopPreview = O();
                        if (!loopCut(loopPreview, e.first, e.second, key.second)) loopPreview = EditObject();
                    }
                } else loopEdge = {-1, -1};
            }
            if (pressed && inVp) {
                if (loopTool && editMode) {
                    if (loopEdge.first >= 0) {
                        push();
                        loopCut(O(), loopEdge.first, loopEdge.second, std::round(loopT * 40) / 40);
                        tell(tr("Cut. G moves the new loop; Ctrl+R cuts again."));
                    }
                    loopTool = false;
                } else if (knifeTool && editMode) {
                    float t = 0;
                    int v = pickVert(m, 10);
                    if (v >= 0) knifePts.push_back({{v, v}, 0});
                    else {
                        auto e = pickEdge(m, 12, &t);
                        if (e.first >= 0) knifePts.push_back({e, t});
                    }
                } else if (gizmoHover >= 0) {
                    beginModal(tool == 1 ? M_GRAB : tool == 2 ? M_ROTATE : M_SCALE, gizmoHover == 3 ? -1 : gizmoHover, true);
                } else {
                    dragging = 3;
                    press = m;
                }
            }
            if (dragging == 3 && released) {
                dragging = 0;
                bool box = Vector2Distance(m, press) > 5;
                if (!editMode) {
                    if (box) {
                        if (!shift && !ctrl) selectAll(0);
                        Rectangle r{std::min(m.x, press.x), std::min(m.y, press.y), std::fabs(m.x - press.x), std::fabs(m.y - press.y)};
                        for (size_t i = 0; i < model.objs.size(); ++i) {
                            Vector2 c = toScreen(model.objs[i].center());
                            if (c.x >= r.x && c.x <= r.x + r.width && c.y >= r.y && c.y <= r.y + r.height) objSel[i] = !ctrl, active = int(i);
                        }
                    } else {
                        int p = pickObject(m);
                        if (!shift) selectAll(0);
                        if (p >= 0) {
                            objSel[size_t(p)] = shift && objSel[size_t(p)] && active == p ? 0 : 1;
                            active = p;
                        }
                    }
                } else {
                    EditObject& o = O();
                    o.fixSel();
                    if (box) {
                        if (!shift && !ctrl) std::fill(o.sel.begin(), o.sel.end(), 0);
                        Rectangle r{std::min(m.x, press.x), std::min(m.y, press.y), std::fabs(m.x - press.x), std::fabs(m.y - press.y)};
                        auto vis = visibleVerts(o);
                        for (size_t k = 0; k < o.v.size(); ++k) {
                            if (!vis[k] || depth(o.v[k]) < 0.01f) continue;
                            Vector2 s = toScreen(o.v[k]);
                            if (s.x >= r.x && s.x <= r.x + r.width && s.y >= r.y && s.y <= r.y + r.height) o.sel[k] = !ctrl;
                        }
                    } else {
                        std::vector<int> hit;
                        if (selMode == 0) { int v = pickVert(m, 14); if (v >= 0) hit = {v}; }
                        else if (selMode == 1) { float t; auto e = pickEdge(m, 12, &t); if (e.first >= 0) hit = {e.first, e.second}; }
                        else { int f = pickFace(m); if (f >= 0) hit = o.f[size_t(f)]; }
                        int other = hit.empty() && !shift ? pickObject(m) : -1;
                        if (other >= 0 && other != active) {  // another piece: edit that one instead
                            setEditMode(false);
                            active = other;
                            std::fill(objSel.begin(), objSel.end(), 0);
                            objSel[size_t(other)] = 1;
                            setEditMode(true);
                        } else {
                            bool allOn = !hit.empty();
                            for (int k : hit) allOn &= o.sel[size_t(k)] != 0;
                            if (!shift) std::fill(o.sel.begin(), o.sel.end(), 0);
                            for (int k : hit) o.sel[size_t(k)] = shift && allOn ? 0 : 1;
                        }
                    }
                }
                dirty = true;
            }
        }
        if (bytesStale && md.type == M_NONE && dragging != 3) {
            fileBytes = writeGlb(model).size();
            bytesStale = false;
        }

        // ---- the GPU copies ----
        if (dirty) {
            freeGpu();
            for (size_t i = 0; i < model.objs.size(); ++i) {
                const EditObject& o = model.objs[i];
                TriSoup t;
                std::vector<char> tint;
                if (editMode && int(i) == active) {
                    tint.resize(o.f.size());
                    for (size_t fi = 0; fi < o.f.size(); ++fi) tint[fi] = o.faceSelected(fi);
                }
                Color tc{(unsigned char)((o.col[0] + 255) / 2), (unsigned char)((o.col[1] + 150) / 2), (unsigned char)((o.col[2] + 40) / 2), 255};
                triangulate(o, t, tint.empty() ? nullptr : &tint, tc);
                size_t n = t.pos.size() / 3;
                Mesh mesh{};
                bool ok = n >= 3;
                if (ok) {
                    mesh.vertexCount = int(n);
                    mesh.triangleCount = int(n / 3);
                    mesh.vertices = (float*)MemAlloc(unsigned(n * 3 * sizeof(float)));
                    mesh.normals = (float*)MemAlloc(unsigned(n * 3 * sizeof(float)));
                    mesh.texcoords = (float*)MemAlloc(unsigned(n * 2 * sizeof(float)));
                    mesh.colors = (unsigned char*)MemAlloc(unsigned(n * 4));
                    std::memcpy(mesh.vertices, t.pos.data(), n * 12);
                    std::memcpy(mesh.normals, t.nrm.data(), n * 12);
                    std::memcpy(mesh.colors, t.col.data(), n * 4);
                    UploadMesh(&mesh, false);
                }
                gpu.push_back(mesh);
                gpuHas.push_back(ok);
            }
            dirty = false;
            bytesStale = true;
        }

        // ---- draw: the 3D view ----
        gfx.beginScene(BLACK);
        BeginMode3D(cam);
        SceneLight L;
        L.fogDensity = 0.002f;
        L.sunDir = Vector3Normalize(Vector3Subtract(Vector3Scale(camFwd, 0.6f), Vector3{0.3f, 1, 0.2f}));
        gfx.applyLight(L, cam.position);
        gfx.drawSky(cam.position, L);
        const float gs = gun ? 0.05f : 0.1f, fy = gun ? -0.3f : 0.0f;  // a gun floats above its floor
        for (int i = -10; i <= 10; ++i) {  // the floor grid; X red, Z blue
            Color c = i == 0 ? Color{150, 60, 60, 255} : Color{70, 64, 72, 255};
            gfx.draw(gfx.cube, MatrixMultiply(MatrixScale(20 * gs, 0.002f, 0.004f * gs * 10), MatrixTranslate(0, fy, i * gs)), i == 0 ? c : Color{70, 64, 72, 255}, i == 0 ? 0.6f : 0, 0);
            gfx.draw(gfx.cube, MatrixMultiply(MatrixScale(0.004f * gs * 10, 0.002f, 20 * gs), MatrixTranslate(i * gs, fy, 0)), i == 0 ? Color{60, 90, 170, 255} : c, i == 0 ? 0.6f : 0, 0);
        }
        if (showRef && !gun) {  // the astronaut beside it, for size
            AstroPose ps;
            ps.time = float(GetTime());
            ps.idle = 1;
            ps.showGun = false;
            const ShopItem* suit = shopItem(prof.skin());
            if (!prof.guest && suit && suit->kind == SHOP_SUIT) ps.suit = {suit->r, suit->g, suit->b, 255};
            drawAstronaut(ps, place(-0.75f, 0, 0, PI / 2));
        }
        rlDisableBackfaceCulling();
        for (size_t i = 0; i < gpu.size(); ++i)
            if (gpuHas[i]) gfx.draw(gpu[i], MatrixIdentity(), WHITE, 0, 0.25f);
        rlEnableBackfaceCulling();
        EndMode3D();
        gfx.endScene();

        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        BeginScissorMode(int(vp.x * K()), int(vp.y * K()), int(vp.width * K()), int(vp.height * K()));
        auto line = [&](Vector2 a, Vector2 b, float w, Color c) { DrawLineEx({a.x * K(), a.y * K()}, {b.x * K(), b.y * K()}, w * K(), c); };
        auto dot = [&](Vector2 a, float r, Color c) { DrawCircleV({a.x * K(), a.y * K()}, r * K(), c); };
        const Color kSel{255, 160, 40, 255};
        if (!gun) {  // how tall a body comes out in the game
            Vector2 a = toScreen({-1.1f, 1.15f, 0}), b = toScreen({0.6f, 1.15f, 0});
            if (depth({-1.1f, 1.15f, 0}) > 0 && depth({0.6f, 1.15f, 0}) > 0) {
                for (int i = 0; i < 24; i += 2) line(Vector2Lerp(a, b, i / 24.0f), Vector2Lerp(a, b, (i + 1) / 24.0f), 1.5f, {120, 200, 255, 150});
                gfx.text(tr("top of the head in the game"), b.x + 6, b.y - 10, 14, {120, 200, 255, 200});
            }
        }
        // wires: the selected pieces (object mode), or the one being edited
        for (size_t i = 0; i < model.objs.size(); ++i) {
            const EditObject& o = model.objs[i];
            bool editing = editMode && int(i) == active;
            if (!editing && (editMode || !objSel[i])) continue;
            std::vector<char> front(o.v.size(), xray ? 1 : 0);
            if (editing && !xray)
                for (size_t fi = 0; fi < o.f.size(); ++fi)
                    if (frontFacing(o, fi)) for (int k : o.f[fi]) front[size_t(k)] = 1;
            std::vector<Vector2> s(o.v.size());
            std::vector<char> ok(o.v.size());
            for (size_t k = 0; k < o.v.size(); ++k) s[k] = toScreen(o.v[k]), ok[k] = depth(o.v[k]) > 0.01f;
            for (auto e : edgesOf(o)) {
                size_t a = size_t(e.first), b = size_t(e.second);
                if (!ok[a] || !ok[b]) continue;
                if (!editing) { line(s[a], s[b], 1.2f, int(i) == active ? Color{255, 200, 90, 200} : Color{240, 140, 40, 170}); continue; }
                bool vis = front[a] && front[b];
                bool on = o.sel[a] && o.sel[b];
                line(s[a], s[b], on ? 2.2f : 1.2f, on ? kSel : vis ? Color{20, 18, 24, 230} : Color{20, 18, 24, 60});
            }
            if (editing && selMode == 0)
                for (size_t k = 0; k < o.v.size(); ++k)
                    if (ok[k] && front[k]) dot(s[k], o.sel[k] ? 3.6f : 2.6f, o.sel[k] ? kSel : Color{15, 12, 18, 255});
            if (editing && selMode == 2)
                for (size_t fi = 0; fi < o.f.size(); ++fi)
                    if (frontFacing(o, fi) && depth(o.faceCenter(fi)) > 0.01f) dot(toScreen(o.faceCenter(fi)), 2.6f, o.faceSelected(fi) ? kSel : Color{15, 12, 18, 200});
        }
        // the loop cut, the knife
        if (loopTool && editMode && loopEdge.first >= 0 && !loopPreview.v.empty()) {
            size_t base = O().v.size();
            for (auto e : edgesOf(loopPreview))
                if (size_t(e.first) >= base && size_t(e.second) >= base) line(toScreen(loopPreview.v[size_t(e.first)]), toScreen(loopPreview.v[size_t(e.second)]), 2.2f, {255, 230, 80, 255});
        }
        if (knifeTool && editMode) {
            std::vector<Vector2> pts;
            for (auto& [e, t] : knifePts) pts.push_back(toScreen(Vector3Lerp(O().v[size_t(e.first)], O().v[size_t(e.second)], t)));
            if (!pts.empty()) pts.push_back(m);
            for (size_t i = 0; i + 1 < pts.size(); ++i) line(pts[i], pts[i + 1], 2, {120, 255, 140, 255});
            for (auto& p : pts) dot(p, 4, {120, 255, 140, 255});
        }
        // the gizmo
        {
            Vector3 piv;
            if (tool > 0 && md.type == M_NONE && pivotNow(piv) && depth(piv) > 0.05f) {
                float gl = 95 * perUnit(piv);
                const Vector3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
                const Color ac[3] = {{235, 70, 70, 255}, {110, 210, 80, 255}, {80, 140, 255, 255}};
                Vector2 c = toScreen(piv);
                for (int a = 0; a < 3; ++a) {
                    Color col = gizmoHover == a ? Color{255, 255, 255, 255} : ac[a];
                    if (tool == 2) {
                        Vector3 u = axes[(a + 1) % 3], w = axes[(a + 2) % 3];
                        Vector2 prev = toScreen(Vector3Add(piv, Vector3Scale(u, gl)));
                        for (int i = 1; i <= 48; ++i) {
                            float t = float(i) / 48 * 2 * PI;
                            Vector2 p = toScreen(Vector3Add(piv, Vector3Add(Vector3Scale(u, std::cos(t) * gl), Vector3Scale(w, std::sin(t) * gl))));
                            line(prev, p, gizmoHover == a ? 3.5f : 2.2f, col);
                            prev = p;
                        }
                    } else {
                        Vector2 a0 = toScreen(Vector3Add(piv, Vector3Scale(axes[a], gl * 0.25f))), a1 = toScreen(Vector3Add(piv, Vector3Scale(axes[a], gl)));
                        line(a0, a1, gizmoHover == a ? 3.5f : 2.5f, col);
                        if (tool == 1) {  // an arrow head
                            Vector2 d = Vector2Normalize(Vector2Subtract(a1, a0)), n{-d.y, d.x};
                            Vector2 t0 = Vector2Add(a1, Vector2Scale(d, 12)), t1 = Vector2Add(a1, Vector2Scale(n, 6)), t2 = Vector2Subtract(a1, Vector2Scale(n, 6));
                            DrawTriangle({t0.x * K(), t0.y * K()}, {t2.x * K(), t2.y * K()}, {t1.x * K(), t1.y * K()}, col);
                            DrawTriangle({t0.x * K(), t0.y * K()}, {t1.x * K(), t1.y * K()}, {t2.x * K(), t2.y * K()}, col);
                        } else {
                            rect(a1.x - 5, a1.y - 5, 10, 10, col);
                        }
                    }
                }
                if (tool != 2) DrawRing({c.x * K(), c.y * K()}, 8 * K(), 10.5f * K(), 0, 360, 24, gizmoHover == 3 ? WHITE : Color{230, 230, 230, 200});
            }
        }
        if (dragging == 3 && Vector2Distance(m, press) > 5) {
            float x = std::min(m.x, press.x), y = std::min(m.y, press.y);
            rect(x, y, std::fabs(m.x - press.x), std::fabs(m.y - press.y), {255, 255, 255, 25});
            frame(x, y, std::fabs(m.x - press.x), std::fabs(m.y - press.y), {255, 255, 255, 160}, 1);
        }
        if (md.type != M_NONE && md.axis >= 0) {  // the axis it is held to
            const Vector3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
            Vector3 ax = md.axis == 3 ? md.normal : axes[md.axis];
            Color c = md.axis == 0 ? Color{235, 70, 70, 220} : md.axis == 1 ? Color{110, 210, 80, 220} : md.axis == 2 ? Color{80, 140, 255, 220} : Color{255, 230, 80, 220};
            line(toScreen(Vector3Subtract(md.pivot, Vector3Scale(ax, 50))), toScreen(Vector3Add(md.pivot, Vector3Scale(ax, 50))), 1.5f, c);
        }
        EndScissorMode();

        // ---- panels ----
        rect(0, 0, RW(), topH, {12, 10, 16, 245});
        rect(0, topH, leftW, 1080 - topH, {16, 13, 20, 242});
        rect(leftW, 1080 - statusH, RW() - leftW, statusH, {12, 10, 16, 245});
        frame(vp.x, vp.y, vp.width, vp.height, {70, 60, 70, 255}, 1.2f);
        const bool canClick = md.type == M_NONE && !pop.open;
        float bx = 20, by = 10;
        auto button = [&](const std::string& label, bool on = false, float fs = 18, bool enabled = true) {
            float w = gfx.textWidth(label, fs, true) + 22;
            bool hot = enabled && mouseIn(bx, by, w, 38);
            rect(bx, by, w, 38, on ? Color{60, 46, 30, 255} : hot ? Color{40, 34, 44, 255} : Color{26, 22, 30, 255});
            frame(bx, by, w, 38, on || hot ? kGold : Color{70, 60, 70, 255}, 1.2f);
            gfx.textCentered(label, bx + w / 2, by + (38 - fs) / 2 - 1, fs, !enabled ? fade(kDim, 0.5f) : on ? kGold : kText, true);
            bx += w + 6;
            return hot && pressed && canClick;
        };
        gfx.text(gun ? tr("GUN MODEL") : tr("MODEL EDITOR"), bx, by + 6, 26, kGold, true);
        bx += gfx.textWidth(gun ? tr("GUN MODEL") : tr("MODEL EDITOR"), 26, true) + 24;
        if (button(tr("Object mode"), !editMode)) setEditMode(false);
        if (button(tr("Edit mode"), editMode)) setEditMode(true);
        bx += 12;
        if (editMode) {
            if (button(tr("Vertex"), selMode == 0)) selMode = 0;
            if (button(tr("Edge"), selMode == 1)) selMode = 1;
            if (button(tr("Face"), selMode == 2)) selMode = 2;
            bx += 12;
        }
        if (button(tr("X-ray"), xray)) xray = !xray;
        if (!gun && button(tr("Astronaut"), showRef)) showRef = !showRef;
        if (button(tr("Front"))) yaw = 0, pitch = 0;
        if (button(tr("Side"))) yaw = PI / 2, pitch = 0;
        if (button(tr("Top"))) pitch = 1.56f;
        if (button(tr("See all"))) frameAll(false);
        if (button(tr("Undo"), false, 18, !undo.empty()) && !undo.empty()) { redo.push_back(snap()); restore(undo.back()); undo.pop_back(); dirty = true; }
        if (button(tr("Redo"), false, 18, !redo.empty()) && !redo.empty()) { undo.push_back(snap()); restore(redo.back()); redo.pop_back(); dirty = true; }
        {
            float wE = gfx.textWidth(tr("Export .glb"), 18, true) + 22, wS = gfx.textWidth(tr("Save"), 18, true) + 22, wC = gfx.textWidth(tr("Cancel"), 18, true) + 22;
            bx = std::max(bx + 10, RW() - 20 - wE - wS - wC - 12);
            if (button(tr("Export .glb"))) exportIt();
            if (button(tr("Save"), true) && saveIt()) { freeGpu(); return true; }
            if (button(tr("Cancel")) && leave()) { model = original; freeGpu(); return false; }
        }
        // the second row: what you can do now
        bx = 20, by = 58;
        if (!editMode) {
            if (button(std::string(tr("Add a shape")) + " (Shift+A)", false, 17)) addMenu();
            if (button(std::string(tr("Kit")) + " (Shift+K)", false, 17)) kitMenu();
            if (button(tr("Duplicate"), false, 17)) duplicate();
            if (button(tr("Delete"), false, 17)) doDelete(false);
            if (button(tr("Join"), false, 17)) join();
            if (button(tr("Mirror it"), false, 17) && haveActive()) {
                push();
                for (size_t i = 0; i < model.objs.size(); ++i) if (objSel[i]) mirrorSelected(model.objs[i], 0);
            }
            if (button(tr("Flip normals"), false, 17) && haveActive()) { push(); for (size_t i = 0; i < model.objs.size(); ++i) if (objSel[i]) flipSelected(model.objs[i]); }
            if (button(tr("Fix normals"), false, 17) && haveActive()) { push(); for (size_t i = 0; i < model.objs.size(); ++i) if (objSel[i]) recalcNormals(model.objs[i]); }
            if (button(tr("Start again"), false, 17)) {
                int c = Menu::choose(tr("Throw this model away and start again?"), {tr("Keep it"), tr("Start from the template"), tr("Start empty")});
                if (c > 0) {
                    push();
                    model = c == 1 ? templateModel(model.kind) : EditModel{model.kind, {}};
                    objSel.assign(model.objs.size(), 0);
                    active = model.objs.empty() ? -1 : 0;
                }
                EnableCursor();
                freshFrame();
            }
        } else {
            if (button(std::string(tr("Extrude")) + " E", false, 17)) extrude();
            if (button(std::string(tr("Inset")) + " I", false, 17)) {
                bool faces = false;
                for (size_t i = 0; i < O().f.size(); ++i) faces |= O().faceSelected(i);
                if (faces) beginModal(M_INSET, -1, false); else tell(tr("Inset: pick faces first."));
            }
            if (button(std::string(tr("Bevel")) + " Ctrl+B", false, 17)) beginModal(M_BEVEL, -1, false);
            if (button(std::string(tr("Loop cut")) + " Ctrl+R", loopTool, 17)) loopTool = !loopTool, knifeTool = false;
            if (button(std::string(tr("Knife")) + " K", knifeTool, 17)) knifeTool = !knifeTool, loopTool = false, knifePts.clear();
            if (button(tr("Subdivide"), false, 17)) runOp(subdivideFaces, "Nothing to subdivide.");
            if (button(tr("Smooth"), false, 17)) {
                if (model.triangles() * 4 > 60000) tell(tr("That would be too detailed."));
                else { push(); smoothSubdivide(O()); O().smooth = true; }
            }
            if (button(std::string(tr("Merge")) + " M", false, 17)) runOp(mergeSelected, "Merge: pick two or more vertices.");
            if (button(std::string(tr("Fill")) + " F", false, 17)) runOp(fillSelected, "Fill: pick three or more vertices.");
            if (button(std::string(tr("Delete")) + " X", false, 17)) deleteMenu();
            if (button(std::string(tr("Separate")) + " P", false, 17)) separate();
            if (button(tr("Flip normals"), false, 17)) { push(); flipSelected(O()); }
        }
        // the toolbar
        {
            static const char* kTools[4] = {"Select", "Move", "Rotate", "Scale"};
            for (int i = 0; i < 4; ++i) {
                float y = toolbar.y + i * 46.0f;
                bool on = tool == i, hot = mouseIn(toolbar.x, y, toolbar.width, 40);
                rect(toolbar.x, y, toolbar.width, 40, on ? Color{60, 46, 30, 235} : hot ? Color{40, 34, 44, 235} : Color{20, 17, 24, 220});
                frame(toolbar.x, y, toolbar.width, 40, on || hot ? kGold : Color{70, 60, 70, 255}, 1.2f);
                gfx.textCentered(tr(kTools[i]), toolbar.x + toolbar.width / 2, y + 10, 17, on ? kGold : kText, true);
                if (hot && pressed && canClick) tool = i;
            }
        }
        // left: the pieces, then the picked one
        {
            gfx.text(tr("Pieces"), 18, topH + 10, 20, kGold, true);
            const float rowH = 26, listY = topH + 40, listH = 330;
            if (mouseIn(0, listY, leftW, listH) && GetMouseWheelMove() != 0) listScroll = std::max(0.0f, listScroll - GetMouseWheelMove() * rowH);
            listScroll = std::min(listScroll, std::max(0.0f, model.objs.size() * rowH - listH));
            BeginScissorMode(0, int(listY * K()), int(leftW * K()), int(listH * K()));
            for (size_t i = 0; i < model.objs.size(); ++i) {
                float y = listY + i * rowH - listScroll;
                if (y < listY - rowH || y > listY + listH) continue;
                const EditObject& o = model.objs[i];
                bool on = objSel[i] != 0, act = int(i) == active, hot = mouseIn(8, y, leftW - 16, rowH - 2) && m.y >= listY && m.y < listY + listH;
                if (on || hot) rect(8, y, leftW - 16, rowH - 2, act ? Color{70, 52, 30, 255} : on ? Color{50, 40, 30, 255} : Color{34, 30, 38, 255});
                rect(16, y + 6, 13, 13, {o.col[0], o.col[1], o.col[2], 255});
                gfx.text(o.name, 38, y + 4, 16, act ? kGold : kText, act);
                char buf[32];
                std::snprintf(buf, sizeof buf, "%zu", o.f.size());
                gfx.text(buf, leftW - 24 - gfx.textWidth(buf, 13), y + 6, 13, kDim);
                if (hot && pressed && canClick && !editMode) {
                    if (!shift) std::fill(objSel.begin(), objSel.end(), 0);
                    objSel[i] = shift && on && act ? 0 : 1;
                    active = int(i);
                }
                if (hot && pressed && canClick && editMode && int(i) != active) { setEditMode(false); active = int(i); std::fill(objSel.begin(), objSel.end(), 0); objSel[i] = 1; setEditMode(true); }
            }
            EndScissorMode();
            if (model.objs.empty()) gfx.text(tr("Nothing yet: Shift+A adds a shape."), 18, listY + 6, 16, kDim);
            float y = listY + listH + 14;
            rect(10, y - 6, leftW - 20, 1, {70, 60, 70, 255});
            if (haveActive()) {
                EditObject& o = O();
                gfx.text(tr("Name"), 18, y + 4, 16, kDim);
                bool hotN = mouseIn(114, y, leftW - 124, 28);
                rect(114, y, leftW - 124, 28, hotN ? Color{40, 34, 44, 255} : Color{26, 22, 30, 255});
                frame(114, y, leftW - 124, 28, hotN ? kGold : Color{70, 60, 70, 255}, 1);
                gfx.text(o.name, 122, y + 5, 17, kText, true);
                if (hotN && pressed && canClick) {
                    std::string s = o.name;
                    if (Menu::ask(tr("Name this piece (head, arm_l, mag...)"), s, false, 24) && !s.empty()) {
                        push();
                        std::string c;
                        for (char ch : s) if (std::isalnum((unsigned char)ch) || ch == '_' || ch == '.' || ch == '-') c += char(std::tolower((unsigned char)ch));
                        if (!c.empty()) O().name = c;
                    }
                    EnableCursor();
                    freshFrame();
                }
                y += 36;
                gfx.text(tr("Moves with"), 18, y + 4, fitSize(tr("Moves with"), 16, 96), kDim);
                std::string lab = pieceLabel(o.name, model.kind);
                gfx.text(lab, 118, y + 4, fitSize(lab, 16, leftW - 178), kText);
                {
                    bool hl = mouseIn(leftW - 56, y, 22, 26), hr = mouseIn(leftW - 32, y, 22, 26);
                    gfx.text("<", leftW - 52, y + 2, 20, hl ? kGold : kDim, true);
                    gfx.text(">", leftW - 28, y + 2, 20, hr ? kGold : kDim, true);
                    if ((hl || hr) && pressed && canClick) {
                        const char* const* list = gun ? kGunPieces : kBodyPieces;
                        int n = gun ? 2 : 12, at = 0;
                        for (int i = 0; i < n; ++i) if (o.name == list[i]) at = i;
                        push();
                        O().name = list[((at + (hr ? 1 : -1)) % n + n) % n];
                    }
                }
                y += 36;
                gfx.text(tr("Colour"), 18, y, 16, kDim);
                y += 22;
                for (int c = 0; c < kPaletteSize; ++c) {
                    float sx = 18 + (c % 8) * 34, sy = y + (c / 8) * 34;
                    Color col{kPalette[c].c.r, kPalette[c].c.g, kPalette[c].c.b, 255};
                    rect(sx, sy, 28, 28, col);
                    frame(sx, sy, 28, 28, {255, 255, 255, 50}, 1);
                    bool same = o.col[0] == col.r && o.col[1] == col.g && o.col[2] == col.b;
                    bool hot = mouseIn(sx, sy, 28, 28);
                    if (same || hot) frame(sx - 2, sy - 2, 32, 32, same ? kGold : WHITE, 2);
                    if (hot && pressed && canClick) {
                        push();
                        for (size_t i = 0; i < model.objs.size(); ++i)
                            if (int(i) == active || (!editMode && objSel[i])) model.objs[i].col[0] = col.r, model.objs[i].col[1] = col.g, model.objs[i].col[2] = col.b;
                    }
                }
                y += ((kPaletteSize + 7) / 8) * 34 + 8;
                auto toggle = [&](const std::string& label, bool v) {
                    bool hot = mouseIn(14, y, leftW - 28, 30);
                    rect(14, y, leftW - 28, 30, hot ? Color{40, 34, 44, 255} : Color{24, 20, 28, 255});
                    rect(22, y + 7, 16, 16, v ? kGold : Color{60, 54, 64, 255});
                    gfx.text(label, 48, y + 6, fitSize(label, 16, leftW - 76), kText);
                    y += 36;
                    return hot && pressed && canClick;
                };
                if (toggle(tr("Smooth shading"), o.smooth)) { push(); O().smooth = !O().smooth; }
                if (toggle(tr("Mirror: make the other side for me"), o.mirror)) { push(); O().mirror = !O().mirror; }
                if (o.mirror && toggle(tr("Apply the mirror"), false)) { push(); applyMirror(O()); }
            }
            // the keys
            float hy = 1080 - 200;
            const char* hints[] = {"Right-drag: orbit   Shift: pan   Wheel: zoom", "Click: pick   Shift-click: add   Drag: box",
                                   "G move   R rotate   S scale   X Y Z: axis", "Ctrl: snap   Tab: Edit mode   A: all", "Ctrl+Z undo   Ctrl+S save   Home: see all"};
            for (const char* h : hints) { gfx.text(tr(h), 14, hy, fitSize(tr(h), 14, leftW - 24), kDim); hy += 22; }
        }
        // the status bar
        {
            std::string s;
            char buf[160];
            if (md.type == M_GRAB) std::snprintf(buf, sizeof buf, "%s  %.3f m", tr("Move"), double(md.value)), s = buf;
            else if (md.type == M_ROTATE) std::snprintf(buf, sizeof buf, "%s  %.0f\xC2\xB0", tr("Rotate"), double(md.value)), s = buf;
            else if (md.type == M_SCALE) std::snprintf(buf, sizeof buf, "%s  %.2f", tr("Scale"), double(md.value)), s = buf;
            else if (md.type == M_INSET) std::snprintf(buf, sizeof buf, "%s  %.3f m   (I: %s)", tr("Inset"), double(md.value), md.individual ? tr("each face") : tr("as one")), s = buf;
            else if (md.type == M_BEVEL) std::snprintf(buf, sizeof buf, "%s  %.3f m   (V: %s)", tr("Bevel"), double(md.value), md.vertexBevel ? tr("corners") : tr("edges")), s = buf;
            if (md.type != M_NONE) s += "    " + std::string(tr("Click or Enter: keep   Esc or right-click: cancel   X, Y, Z: hold to an axis   Ctrl: snap"));
            else if (loopTool) s = tr("Loop cut: point at an edge, click to cut across it (Ctrl: in the middle). Esc stops.");
            else if (knifeTool) s = tr("Knife: click points on the edges of a face, Enter to cut. Esc stops.");
            else if (editMode) s = tr("1 vertices  2 edges  3 faces   E extrude  I inset  Ctrl+B bevel  Ctrl+R loop cut  K knife  M merge  F fill  L linked");
            else s = tr("Shift+A add   Shift+D duplicate   X delete   Ctrl+J join   Tab: edit the picked piece");
            gfx.text(s, leftW + 14, 1080 - statusH + 10, fitSize(s, 16, RW() - leftW - 460), md.type != M_NONE ? kGold : kDim);
            size_t tris = model.triangles();
            std::snprintf(buf, sizeof buf, "%zu %s   %zu / 60000 %s   %zu / 512 KB", model.objs.size(), tr("pieces"), tris, tr("triangles"), fileBytes / 1024);
            bool over = tris > 60000 || fileBytes > kMaxModelBytes;
            gfx.text(buf, RW() - 20 - gfx.textWidth(buf, 15), 1080 - statusH + 11, 15, over ? Color{240, 110, 90, 255} : kDim);
        }
        // a popup
        if (pop.open) {
            float w = 0;
            for (auto& s : pop.items) w = std::max(w, gfx.textWidth(s, 18, true));
            w += 40;
            float x = std::min(pop.at.x, RW() - w - 10), y = std::min(pop.at.y, 1080 - 34 * float(pop.items.size()) - 20);
            rect(x, y, w, 34 * pop.items.size() + 8, {22, 18, 26, 250});
            frame(x, y, w, 34 * pop.items.size() + 8, kGold, 1.5f);
            int hit = -1;
            for (size_t i = 0; i < pop.items.size(); ++i) {
                float ry = y + 4 + i * 34;
                bool hot = mouseIn(x, ry, w, 34);
                if (hot) { rect(x + 2, ry, w - 4, 34, {60, 46, 30, 255}); hit = int(i); }
                gfx.text(pop.items[i], x + 18, ry + 7, 18, hot ? kGold : kText, true);
            }
            for (int i = 0; i < int(pop.items.size()) && i < 9; ++i) if (IsKeyPressed(KEY_ONE + i)) hit = i, pop.open = false;
            if (pressed || !pop.open) {
                pop.open = false;
                if (hit >= 0) {
                    auto act = pop.acts[size_t(hit)];  // it may open another popup
                    act();
                }
            }
            if (IsKeyPressed(KEY_ESCAPE) || rpressed) pop.open = false;
        }
        if (GetTime() - noteAt < 3.5) {
            float w = gfx.textWidth(note, 24, true) + 50;
            rect(vp.x + vp.width / 2 - w / 2, vp.y + vp.height - 70, w, 50, {0, 0, 0, 215});
            gfx.textCentered(note, vp.x + vp.width / 2, vp.y + vp.height - 57, 24, kGold, true);
        }
        EndDrawing();
    }
    freeGpu();
    model = original;
    return false;
}

// Opens the Model editor on a model (or the template to start from). Gives the
// saved model's hash, or "" if it was not saved; err says why it could not open.
std::string editModelFor(const Profile& prof, int kind, const std::string& hash, std::string& err) {
    EditModel m;
    std::string name;
    if (hash.empty()) m = templateModel(kind);
    else {
        if (!loadEditModel(hash, kind, m, err)) return "";
        for (auto& mm : madeModels()) if (mm.hash == hash) name = mm.name;
    }
    std::string out;
    if (!modelEditor(prof, m, name, out, hash)) return "";
    return out;
}

// Kitbashing in the Body and Gun makers: adds a kit part, or a piece of another
// model, to this model (the template's, if there is none yet). The new model's
// hash, "" if nothing was added (err says why, if something went wrong).
std::string kitbashModel(int kind, const std::string& hash, std::string& err, std::string& what) {
    std::vector<std::string> items;
    auto kit = kitParts(kind);
    for (auto& kp : kit) items.push_back(tr(kp.label.c_str()));
    items.push_back(std::string(tr("A piece of another model")) + " >");
    int k = Menu::choose(tr("Kitbash: add to the model"), items);
    std::vector<EditObject> add;
    if (k < 0) return "";
    if (k < int(kit.size())) add = kit[size_t(k)].objs, what = tr(kit[size_t(k)].label.c_str());
    else {
        std::vector<MadeModel> ms;
        std::vector<std::string> names;
        for (auto& mm : madeModels())
            if (mm.hash != hash) ms.push_back(mm), names.push_back(mm.name + "  (" + std::string(mm.kind == EDIT_GUN ? tr("gun") : tr("body")) + ")");
        if (ms.empty()) { err = tr("You have no other models yet."); return ""; }
        int i = Menu::choose(tr("A piece of another model"), names);
        if (i < 0) return "";
        EditModel other;
        if (!loadEditModel(ms[size_t(i)].hash, ms[size_t(i)].kind, other, err)) return "";
        std::vector<std::string> pieces{tr("All of it")};
        for (auto& o : other.objs) pieces.push_back(o.name);
        int p = Menu::choose(ms[size_t(i)].name, pieces);
        if (p < 0) return "";
        if (p == 0) add = other.objs, what = ms[size_t(i)].name;
        else add = {other.objs[size_t(p - 1)]}, what = other.objs[size_t(p - 1)].name;
    }
    EditModel m;
    std::string name;
    if (hash.empty()) m = templateModel(kind);
    else {
        if (!loadEditModel(hash, kind, m, err)) return "";
        for (auto& mm : madeModels()) if (mm.hash == hash) name = mm.name;
    }
    for (auto& o : add) {
        o.fixSel();
        m.objs.push_back(o);
    }
    std::string h = saveEditModel(m, err);
    if (h.empty()) return "";
    if (name.empty()) name = kind == EDIT_GUN ? tr("My gun model") : tr("My model");
    rememberMadeModel({h, name, kind}, hash);
    return h;
}

void bodyMaker(Profile& prof) {
    CustomBody b;
    if (const CustomBody* now = bodyFor(prof.body())) b = *now;
    int sel = 0, page = 0;  // page 0: how you look, 1: how you walk
    if (std::getenv("MARTIAN_SEAS_WALK_MAKER")) page = 1;  // for screenshots
    int lastPage = 0;
    float viewYaw = -0.5f;
    std::string note;
    double noteAt = -10;
    auto tell = [&](const std::string& t) { note = t; noteAt = GetTime(); };
    struct WalkRow { const char* name; float lo, hi; float WalkStyle::*f; const char* left; const char* right; };
    static const WalkRow kWalk[] = {
        {"Stride", 0.4f, 1.6f, &WalkStyle::stride, "small steps", "long steps"},
        {"Step speed", 0.6f, 1.6f, &WalkStyle::tempo, "slow", "quick"},
        {"Bounce", 0, 3, &WalkStyle::bounce, "smooth", "bouncy"},
        {"Arm swing", 0, 2.5f, &WalkStyle::swing, "still", "big"},
        {"Hip sway", 0, 3, &WalkStyle::sway, "straight", "swaying"},
        {"Lean", -0.3f, 0.5f, &WalkStyle::lean, "back", "forward"},
        {"Knee lift", 0, 2.5f, &WalkStyle::knees, "shuffle", "high"},
        {"Crouch", 0, 0.5f, &WalkStyle::crouch, "upright", "low"},
        {"Feet apart", 0, 2, &WalkStyle::wide, "close", "wide"},
    };
    const int kWalkN = 9;
    static const char* kWalkMain[] = {"Walk style", "Arms", "Robot steps", "Keyframe your walk", "Save", "Back to the normal walk"};
    const int kWalkTotal = 1 + kWalkN + 5;  // style, sliders, arms, robot, keyframes, save, normal
    struct Row { const char* name; float lo, hi; float CustomBody::*f; const char* left; const char* right; };
    static const Row kShape[] = {
        {"Height", 0.8f, 1.2f, &CustomBody::height, "short", "tall"},
        {"Build", 0.8f, 1.35f, &CustomBody::build, "slim", "broad"},
        {"Head size", 0.8f, 1.5f, &CustomBody::head, "small", "big"},
        {"Arm length", 0.85f, 1.2f, &CustomBody::arms, "short", "long"},
        {"Leg length", 0.85f, 1.2f, &CustomBody::legs, "short", "long"},
    };
    const int kShapeN = 5;
    static const char* kMain[] = {"Helmet", "Import a model", "Make a model", "Model faces", "Remove the model", "Kitbash", "Save", "Back to the astronaut"};
    const int kMainN = 8, kA = kShapeN + kMainN, total = kA + PART_COUNT;
    int colorIdx[PART_COUNT];
    for (int& c : colorIdx) c = -1;
    auto importFrom = [&](const std::string& path) {
        std::string hash, err;
        if (importModel(path, hash, err)) {
            forgetImportedModel(hash);
            b.model = hash;
            b.modelTurn = 0;
            ModelGeo g;
            std::string ext, bytes;
            readModel(hash, ext, bytes);
            parseModel(bytes, ext, 0, 1, g, err);
            tell(g.named ? tr("Imported! Its named pieces move with the body.") : tr("Imported! It had no named pieces, so it was cut up by height."));
        } else {
            tell(trf("Could not import it: {0}", {err}));
        }
    };
    const Color kGreen{120, 220, 120, 255};
    EnableCursor();
    freshFrame();
    while (!closing()) {
        int dir = (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) - (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A));
        bool act = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) return;
        if (IsKeyPressed(KEY_TAB)) page = 1 - page, sel = 0;
        if (page != lastPage) viewYaw = page == 1 ? -1.2f : -0.5f, lastPage = page;  // a walk shows best from the side
        if (page == 1) {  // ---- the Walk page ----
            WalkStyle& W = b.walk;
            auto rowName = [&](int i) -> std::string {
                if (i == 0) return kWalkMain[0];
                if (i <= kWalkN) return kWalk[i - 1].name;
                return kWalkMain[i - kWalkN];
            };
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = std::min(kWalkTotal - 1, sel + 1);
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = std::max(0, sel - 1);
            if (IsKeyDown(KEY_Q)) viewYaw -= GetFrameTime() * 1.5f;
            if (IsKeyDown(KEY_E)) viewYaw += GetFrameTime() * 1.5f;
            const auto& presets = walkPresets();
            auto cyclePreset = [&](int step) {
                int n = int(presets.size()), cur = walkPresetOf(W);
                W = presets[size_t(((cur < 0 ? 0 : cur + step) % n + n) % n)].w;
            };
            if (dir) {
                std::string r = rowName(sel);
                if (sel >= 1 && sel <= kWalkN) {
                    const WalkRow& wr = kWalk[sel - 1];
                    W.*(wr.f) = std::clamp(W.*(wr.f) + dir * (wr.hi - wr.lo) * 0.1f, wr.lo, wr.hi);
                } else if (r == "Walk style") cyclePreset(dir);
                else if (r == "Arms") W.arms = ((W.arms + dir) % ARMS_COUNT + ARMS_COUNT) % ARMS_COUNT;
                else if (r == "Robot steps") W.robot = !W.robot;
            }
            const float colA = 60, wA = 760, top = 190, rh = 46;
            const float pxL = colA + wA + 40, pw = RW() - 50 - pxL;
            Rectangle prevBox{pxL, top - 30, pw, 820};
            emotePreview(nullptr, 0, viewYaw, prevBox, prof, &b, true);
            BeginDrawing();
            ClearBackground(BLACK);
            gfx.present();
            rect(0, 0, pxL - 10, 1080, {5, 3, 8, 215});
            rect(pxL - 10, 0, RW(), prevBox.y - 10, {5, 3, 8, 215});
            rect(pxL - 10, prevBox.y + prevBox.height + 10, RW(), 1080, {5, 3, 8, 215});
            gfx.text(tr("BODY MAKER"), colA, 70, 50, kGold, true);
            gfx.text(tr("Make your own walk. Everyone in your games sees it."), colA, 132, 22, kDim);
            frame(prevBox.x, prevBox.y, prevBox.width, prevBox.height, {70, 60, 70, 255}, 1.5f);
            gfx.text(tr("Q and E: turn it"), prevBox.x + 16, prevBox.y + prevBox.height - 32, 18, kDim);
            bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT), pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
            Vector2 m = GetMousePosition();
            m = {m.x / K(), m.y / K()};
            for (int pg = 0; pg < 2; ++pg) {  // the page tabs
                float tx = pxL + pg * 190, ty = 86;
                bool cur = pg == page;
                rect(tx, ty, 176, 50, cur ? Color{40, 30, 26, 235} : Color{14, 11, 16, 215});
                frame(tx, ty, 176, 50, cur ? kGold : Color{70, 60, 70, 255}, cur ? 2.5f : 1.2f);
                gfx.textCentered(tr(pg == 0 ? "Look" : "Walk"), tx + 88, ty + 12, 22, cur ? kGold : kText, true);
                if (pressed && mouseIn(tx, ty, 176, 50)) page = pg, sel = 0;
            }
            for (int i = 0; i < kWalkTotal; ++i) {
                Rectangle bx{colA, top + i * (rh + 6), wA, rh};
                bool on = i == sel, hover = mouseIn(bx.x, bx.y, bx.width, bx.height);
                if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) sel = i;
                if (hover && pressed) { sel = i; act = true; }
                rect(bx.x, bx.y, bx.width, bx.height, on ? Color{40, 30, 26, 235} : Color{14, 11, 16, 215});
                frame(bx.x, bx.y, bx.width, bx.height, on ? kGold : Color{70, 60, 70, 255}, on ? 2.5f : 1.2f);
                float fs = 21, ty = bx.y + (bx.height - fs) / 2 - 2;
                std::string r = rowName(i);
                Rectangle br{bx.x + bx.width * 0.45f, bx.y + bx.height / 2 - 3, bx.width * 0.5f, 6};
                if (i >= 1 && i <= kWalkN) {
                    const WalkRow& wr = kWalk[i - 1];
                    float v = W.*(wr.f);
                    if (hover && down && m.x >= br.x - 14) v = wr.lo + std::clamp((m.x - br.x) / br.width, 0.0f, 1.0f) * (wr.hi - wr.lo);
                    W.*(wr.f) = v;
                    gfx.text(tr(wr.name), bx.x + 18, ty, fs, kDim, true);
                    rect(br.x, br.y, br.width, br.height, {255, 255, 255, 40});
                    DrawCircleV({(br.x + br.width * (v - wr.lo) / (wr.hi - wr.lo)) * K(), (br.y + 3) * K()}, 9 * K(), on ? kGold : kText);
                    gfx.text(tr(wr.left), br.x, br.y + 9, 13, kDim);
                    gfx.text(tr(wr.right), br.x + br.width - gfx.textWidth(tr(wr.right), 13), br.y + 9, 13, kDim);
                } else if (r == "Walk style" || r == "Arms" || r == "Robot steps") {
                    gfx.text(tr(r.c_str()), bx.x + 18, ty, fs, kDim, true);
                    int pi = walkPresetOf(W);
                    std::string v = r == "Walk style" ? (pi < 0 ? tr("Your own") : tr(presets[size_t(pi)].name))
                                    : r == "Arms"     ? tr(kWalkArmNames[W.arms])
                                                      : tr(W.robot ? "On" : "Off");
                    gfx.text(v, br.x, ty, fs, kText, true);
                    gfx.text("<   >", bx.x + bx.width - 90, ty, fs, on ? kGold : kDim, true);
                } else if (r == "Keyframe your walk") {
                    std::string label = b.walkClip.empty() ? tr("Keyframe your walk (Animator)") : tr("Edit your keyframed walk");
                    gfx.textCentered(label, bx.x + bx.width / 2, ty, fs, on ? kGold : Color{150, 200, 255, 255}, true);
                } else {
                    Color lc = r == "Save" ? kGreen : Color{230, 120, 100, 255};
                    gfx.textCentered(tr(r.c_str()), bx.x + bx.width / 2, ty, fs, on ? kGold : lc, true);
                }
            }
            {
                std::string h = tr("Arm styles show while your hands are free: guns are held the same way by everyone.");
                gfx.text(h, colA, top + kWalkTotal * (rh + 6) + 12, fitSize(h, 18, wA), kDim);
            }
            gfx.text(tr("Tab: Look and Walk. Up and down to choose, left and right to change, Esc to leave"), colA, 1080 - 54, 20, kDim);
            if (GetTime() - noteAt < 4) {
                float w = gfx.textWidth(note, 26, true) + 60;
                rect(RW() / 2 - w / 2, 1080 - 150, w, 58, {0, 0, 0, 220});
                gfx.textCentered(note, RW() / 2, 1080 - 136, 26, kGold, true);
            }
            EndDrawing();
            if (!act || page != 1) continue;
            std::string r = rowName(sel);
            if (r == "Walk style") cyclePreset(1);
            else if (r == "Arms") W.arms = (W.arms + 1) % ARMS_COUNT;
            else if (r == "Robot steps") W.robot = !W.robot;
            else if (r == "Back to the normal walk") { W = WalkStyle(); b.walkClip.clear(); tell(tr("Back to the normal walk. Save to keep it.")); }
            else if (r == "Keyframe your walk") {
                int what = 0;
                if (!b.walkClip.empty())
                    what = Menu::choose(tr("Your keyframed walk"), {tr("Edit it in the Animator"), tr("Stop using it (only the sliders)"), tr("Back")});
                if (what == 1) b.walkClip.clear();
                if (what == 0) {
                    AnimClip c;
                    c.kind = CLIP_WALK;
                    c.length = 1.0f;  // one stride: two steps
                    if (const AnimClip* now = b.walkClip.empty() ? nullptr : clipFor(b.walkClip)) c = *now;
                    if (animator(prof, c, tr("ANIMATOR: walk (one stride, two steps)"), &b, nullptr)) {
                        std::string h = prof.addAnim(clipText(c));
                        if (h.empty()) tell(tr("Could not keep the animation."));
                        else b.walkClip = h, tell(tr("Walk added. Save to keep it."));
                    }
                }
                EnableCursor();
                freshFrame();
            }
            else if (r == "Save") {
                if (prof.guest) { tell(tr("Log in to keep your body.")); continue; }
                prof.setBody(encodeBody(b));
                return;
            }
            continue;
        }
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = std::min(total - 1, sel + 1);
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = std::max(0, sel - 1);
        if (IsKeyDown(KEY_Q)) viewYaw -= GetFrameTime() * 1.5f;
        if (IsKeyDown(KEY_E)) viewYaw += GetFrameTime() * 1.5f;
        if (IsFileDropped()) {  // a file dragged onto the window
            FilePathList l = LoadDroppedFiles();
            if (l.count > 0) importFrom(l.paths[0]);
            UnloadDroppedFiles(l);
        }
        auto partColor = [&](int i, int step) {
            colorIdx[i] = ((colorIdx[i] + step) % kPaletteSize + kPaletteSize) % kPaletteSize;
            b.parts[i].color[0] = kPalette[colorIdx[i]].c.r, b.parts[i].color[1] = kPalette[colorIdx[i]].c.g, b.parts[i].color[2] = kPalette[colorIdx[i]].c.b;
        };
        if (dir) {
            if (sel < kShapeN) {
                const Row& r = kShape[sel];
                b.*(r.f) = std::clamp(b.*(r.f) + dir * (r.hi - r.lo) * 0.1f, r.lo, r.hi);
            } else if (sel < kA) {
                std::string r = kMain[sel - kShapeN];
                if (r == "Helmet") b.helmet = ((b.helmet + dir) % HELMET_COUNT + HELMET_COUNT) % HELMET_COUNT;
                else if (r == "Model faces") b.modelTurn = ((b.modelTurn + dir) % 4 + 4) % 4;
            } else {
                BodyPart& pt = b.parts[sel - kA];
                if (!pt.on) pt.on = true;
                else pt.size = std::clamp(pt.size + dir * 0.1f, 0.5f, 1.6f);
            }
        }

        const float colA = 60, colB = 620, wA = 520, wB = 560, top = 200, rh = 56;
        const float pxL = colB + wB + 30, pw = RW() - 50 - pxL;
        Rectangle prevBox{pxL, top - 30, pw, 820};
        emotePreview(nullptr, 0, viewYaw, prevBox, prof, &b);
        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        rect(0, 0, pxL - 10, 1080, {5, 3, 8, 215});
        rect(pxL - 10, 0, RW(), prevBox.y - 10, {5, 3, 8, 215});
        rect(pxL - 10, prevBox.y + prevBox.height + 10, RW(), 1080, {5, 3, 8, 215});
        gfx.text(tr("BODY MAKER"), colA, 70, 50, kGold, true);
        gfx.text(tr("Only how you look changes: everyone keeps the same hitbox."), colA, 132, 22, kDim);
        frame(prevBox.x, prevBox.y, prevBox.width, prevBox.height, {70, 60, 70, 255}, 1.5f);
        for (int pg = 0; pg < 2; ++pg) {  // the page tabs
            float tx = pxL + pg * 190, ty = 86;
            bool cur = pg == page;
            rect(tx, ty, 176, 50, cur ? Color{40, 30, 26, 235} : Color{14, 11, 16, 215});
            frame(tx, ty, 176, 50, cur ? kGold : Color{70, 60, 70, 255}, cur ? 2.5f : 1.2f);
            gfx.textCentered(tr(pg == 0 ? "Look" : "Walk"), tx + 88, ty + 12, 22, cur ? kGold : kText, true);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && mouseIn(tx, ty, 176, 50)) page = pg, sel = 0;
        }
        gfx.text(tr("Q and E: turn it"), prevBox.x + 16, prevBox.y + prevBox.height - 32, 18, kDim);
        if (!b.model.empty() && !modelPath(b.model).empty())
            gfx.text(tr("Your model"), prevBox.x + 16, prevBox.y + 14, 22, kGold, true);
        bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT), pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        Vector2 m = GetMousePosition();
        m = {m.x / K(), m.y / K()};
        gfx.text(tr("Parts"), colB, top - 34, 22, kGold, true);
        for (int i = 0; i < total; ++i) {
            Rectangle bx = i < kA ? Rectangle{colA, top + i * (rh + 6), wA, rh} : Rectangle{colB, top + (i - kA) * (rh + 6), wB, rh};
            bool on = i == sel, hover = mouseIn(bx.x, bx.y, bx.width, bx.height);
            if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) sel = i;
            if (hover && pressed) { sel = i; act = true; }
            rect(bx.x, bx.y, bx.width, bx.height, on ? Color{40, 30, 26, 235} : Color{14, 11, 16, 215});
            frame(bx.x, bx.y, bx.width, bx.height, on ? kGold : Color{70, 60, 70, 255}, on ? 2.5f : 1.2f);
            float fs = 21, ty = bx.y + (bx.height - fs) / 2 - 2;
            Rectangle br{bx.x + bx.width * 0.5f, bx.y + bx.height / 2 - 3, bx.width * 0.44f, 6};
            auto bar = [&](float v, float lo, float hi, const char* l, const char* r) {
                if (hover && down && m.x >= br.x - 14) v = lo + std::clamp((m.x - br.x) / br.width, 0.0f, 1.0f) * (hi - lo);
                rect(br.x, br.y, br.width, br.height, {255, 255, 255, 40});
                DrawCircleV({(br.x + br.width * (v - lo) / (hi - lo)) * K(), (br.y + 3) * K()}, 9 * K(), on ? kGold : kText);
                if (l[0]) gfx.text(tr(l), br.x, br.y + 9, 13, kDim);
                if (r[0]) gfx.text(tr(r), br.x + br.width - gfx.textWidth(tr(r), 13), br.y + 9, 13, kDim);
                return v;
            };
            if (i < kShapeN) {
                const Row& r = kShape[i];
                gfx.text(tr(r.name), bx.x + 18, ty, fs, kDim, true);
                b.*(r.f) = bar(b.*(r.f), r.lo, r.hi, r.left, r.right);
                char buf[16];
                std::snprintf(buf, sizeof buf, "%d%%", int(std::lround(b.*(r.f) * 100)));
                gfx.text(buf, bx.x + bx.width * 0.33f, ty, fs, kText, true);
                continue;
            }
            if (i < kA) {
                std::string r = kMain[i - kShapeN];
                bool haveModel = !b.model.empty();
                bool off = (r == "Model faces" || r == "Remove the model") && !haveModel;
#if defined(__EMSCRIPTEN__)
                if (r == "Import a model") off = true;
#endif
                if (r == "Make a model") {
                    std::string label = haveModel ? tr("Edit the model (Model editor)") : tr("Make a model (Model editor)");
                    gfx.textCentered(label, bx.x + bx.width / 2, ty, fs, on ? kGold : Color{150, 200, 255, 255}, true);
                } else if (r == "Kitbash") {
                    std::string label = tr("Kitbash: add horns, wings, pieces...");
                    gfx.textCentered(label, bx.x + bx.width / 2, ty, fitSize(label, fs, bx.width - 20, true), on ? kGold : Color{255, 170, 90, 255}, true);
                } else if (r == "Helmet") {
                    gfx.text(tr("Helmet"), bx.x + 18, ty, fs, kDim, true);
                    gfx.text(tr(kHelmetNames[b.helmet]), br.x, ty, fs, kText, true);
                    gfx.text("<   >", bx.x + bx.width - 90, ty, fs, on ? kGold : kDim, true);
                } else if (r == "Model faces") {
                    gfx.text(tr("Model faces"), bx.x + 18, ty, fs, off ? fade(kDim, 0.5f) : kDim, true);
                    if (!off) {
                        static const char* kTurn[] = {"forward", "left", "back", "right"};
                        gfx.text(tr(kTurn[b.modelTurn]), br.x, ty, fs, kText, true);
                        gfx.text("<   >", bx.x + bx.width - 90, ty, fs, on ? kGold : kDim, true);
                    }
                } else {
                    Color lc = r == "Save" ? kGreen : r == "Back to the astronaut" ? Color{230, 120, 100, 255} : kText;
                    gfx.textCentered(tr(r.c_str()), bx.x + bx.width / 2, ty, fs, off ? fade(kDim, 0.5f) : on ? kGold : lc, true);
                }
                continue;
            }
            int pi = i - kA;
            BodyPart& pt = b.parts[pi];
            gfx.text(tr(kBodyPartNames[pi]), bx.x + 16, ty, fs, kDim, true);
            float sx = bx.x + 150, sy = bx.y + bx.height / 2 - 14;
            if (mouseIn(sx, sy, 60, 28) && pressed) { pt.on = !pt.on; act = false; }
            DrawRectangleRounded({sx * K(), sy * K(), 60 * K(), 28 * K()}, 1, 12, pt.on ? Color{70, 160, 80, 255} : Color{60, 56, 64, 255});
            DrawCircleV({(sx + (pt.on ? 46 : 14)) * K(), (sy + 14) * K()}, 11 * K(), {240, 240, 240, 255});
            if (!pt.on) continue;
            float cx = bx.x + 226;
            if (mouseIn(cx, bx.y + 12, bx.height - 24, bx.height - 24) && pressed) { partColor(pi, 1); act = false; }
            rect(cx, bx.y + 12, bx.height - 24, bx.height - 24, {pt.color[0], pt.color[1], pt.color[2], 255});
            frame(cx, bx.y + 12, bx.height - 24, bx.height - 24, {255, 255, 255, 120}, 1.5f);
            Rectangle sb{bx.x + 290, bx.y + bx.height / 2 - 3, bx.width - 320, 6};
            if (hover && down && m.x >= sb.x - 10) { pt.size = std::clamp(0.5f + (m.x - sb.x) / sb.width * 1.1f, 0.5f, 1.6f); act = false; }
            rect(sb.x, sb.y, sb.width, sb.height, {255, 255, 255, 40});
            DrawCircleV({(sb.x + sb.width * (pt.size - 0.5f) / 1.1f) * K(), (sb.y + 3) * K()}, 9 * K(), on ? kGold : kText);
            gfx.text(tr("size"), sb.x, sb.y + 9, 13, kDim);
        }
        gfx.text(tr("Parts: click the switch, then the colour; drag the bar to size it"), colB, top + PART_COUNT * (rh + 6) + 8, 17, kDim);
        {  // how to import
            float y = top + kA * (rh + 6) + 14;
#if defined(__EMSCRIPTEN__)
            gfx.text(tr("Importing models is in the desktop game."), colA, y, 18, kDim);
#else
            gfx.text(tr("Import: drag a .glb or .obj file onto this window,"), colA, y, 18, kDim);
            gfx.text(tr("or press Enter on Import and type where it is (under 512 KB)."), colA, y + 24, 18, kDim);
            gfx.text(tr("In Blender, name the pieces head, body, arm_l, leg_r..."), colA, y + 48, 18, kDim);
            gfx.text(tr("so they move; see the README for the full list."), colA, y + 72, 18, kDim);
#endif
        }
        gfx.text(tr("Tab: Look and Walk. Up and down to choose, left and right to change, Esc to leave"), colA, 1080 - 54, 20, kDim);
        if (GetTime() - noteAt < 4) {
            float w = gfx.textWidth(note, 26, true) + 60;
            rect(RW() / 2 - w / 2, 1080 - 150, w, 58, {0, 0, 0, 220});
            gfx.textCentered(note, RW() / 2, 1080 - 136, 26, kGold, true);
        }
        EndDrawing();
        if (!act || page != 0) continue;
        if (sel >= kA) {
            BodyPart& pt = b.parts[sel - kA];
            if (!pt.on) pt.on = true;
            else partColor(sel - kA, 1);
            continue;
        }
        if (sel < kShapeN) continue;
        std::string r = kMain[sel - kShapeN];
        if (r == "Helmet") b.helmet = (b.helmet + 1) % HELMET_COUNT;
        else if (r == "Model faces" && !b.model.empty()) b.modelTurn = (b.modelTurn + 1) % 4;
        else if (r == "Remove the model") b.model.clear();
        else if (r == "Kitbash") {
            std::string err, what, h = kitbashModel(EDIT_BODY, b.model, err, what);
            if (!h.empty()) b.modelTurn = b.model.empty() ? 0 : b.modelTurn, b.model = h, tell(trf("Added {0}. Save to keep it.", {what}));
            else if (!err.empty()) tell(err);
            EnableCursor();
            freshFrame();
        }
        else if (r == "Make a model") {
            std::string err, h = editModelFor(prof, EDIT_BODY, b.model, err);
            if (!h.empty()) b.model = h, b.modelTurn = 0, tell(tr("Your model is on. Save to keep it."));
            else if (!err.empty()) tell(trf("Could not open it: {0}", {err}));
            EnableCursor();
            freshFrame();
        }
        else if (r == "Import a model") {
#if !defined(__EMSCRIPTEN__)
            std::string path;
            if (Menu::ask(tr("Where is the .glb or .obj file?"), path, false, 400) && !path.empty()) importFrom(path);
            EnableCursor();
            freshFrame();
#endif
        } else if (r == "Save") {
            if (prof.guest) { tell(tr("Log in to keep your body.")); continue; }
            prof.setBody(encodeBody(b));
            return;
        } else if (r == "Back to the astronaut") {
            b = CustomBody();
            tell(tr("Back to the plain astronaut. Save to keep it."));
        }
    }
}

// ---------------------------------------------------------------------------
// The Gun maker (Shop > Gun looks): how a gun looks and sounds. It shoots like
// the gun it dresses. A kit of parts in your colours, or a model of your own,
// a shot sound, and Fire, Equip, Reload and Inspect animations from the Animator.
// ---------------------------------------------------------------------------
static void gunPreview(const GunLook& g, const AnimClip* clip, float t, float viewYaw, Rectangle box, float flash) {
    const float fovy = 30, d = 2.2f;
    float aspect = float(GetScreenWidth()) / float(std::max(1, GetScreenHeight()));
    float cx = (box.x + box.width / 2) / RW() * 2 - 1, cy = 1 - (box.y + box.height / 2) / 1080 * 2;
    float th = std::tan(fovy * DEG2RAD / 2);
    Vector3 at{0.1f, 1.0f, 0}, eye{0.1f, 1.35f, d};
    Vector3 fwd = Vector3Normalize(Vector3Subtract(at, eye));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, {0, 1, 0}));
    Vector3 up = Vector3CrossProduct(right, fwd);
    Vector3 shift = Vector3Add(Vector3Scale(right, -cx * th * aspect * d), Vector3Scale(up, -cy * th * d));
    Camera3D cam{};
    cam.position = Vector3Add(eye, shift);
    cam.target = Vector3Add(at, shift);
    cam.up = {0, 1, 0};
    cam.fovy = fovy;
    cam.projection = CAMERA_PERSPECTIVE;
    SceneLight L;
    L.fogDensity = 0.004f;
    L.sunDir = Vector3Normalize(Vector3{-0.5f, -1, -0.6f});
    gfx.beginScene(BLACK);
    BeginMode3D(cam);
    gfx.applyLight(L, cam.position);
    gfx.drawSky(cam.position, L);
    Matrix m = MatrixMultiply(MatrixRotateY(viewYaw), MatrixTranslate(0.1f, 0.95f, 0));
    m = MatrixMultiply(MatrixMultiply(MatrixTranslate(-0.42f, 0, 0), MatrixScale(0.8f, 0.8f, 0.8f)), m);
    if (clip) m = MatrixMultiply(gunClipMatrix(clip, t), m);
    setGunMag(clip ? clip->value(CH_MAG, t) : 0.0f);
    drawGunModel(g.gun >= 0 ? g.gun : GUN_REGOLITH, m, float(GetTime()), flash, 0, &g);
    setGunMag(0);
    EndMode3D();
    gfx.endScene();
}

// ---------------------------------------------------------------------------
// The Particle maker (Gun maker > Particles): what a gun look's shots give off
// at the muzzle, along the trail, where they hit, and while it is held.
// ---------------------------------------------------------------------------
bool particleMaker(GunLook& look) {
    GunFx fx = look.fx;
    const GunFx original = fx;
    int tab = FXE_MUZZLE, preset = -1;
    std::vector<Particle> parts;
    float heldAcc = 0, autoT = 0, flash = 0;
    bool autoFire = true;
    std::string note;
    double noteAt = -10;
    auto tell = [&](const std::string& t) { note = t; noteAt = GetTime(); };
    // the range: the gun on the left, a target on the right
    const Vector3 gunAt{-2.2f, 1.0f, 0}, target{3.6f, 1.0f, 0};
    const Vector3 muzzle{gunAt.x + 1.25f * look.size * (0.6f + 0.4f * look.barrelLen), gunAt.y + 0.1f, 0};
    float aimWobble = 0;
    struct Slider { const char* name; float FxEmitter::*f; float lo, hi; const char* l; const char* r; };
    static const Slider kSliders[] = {
        {"Speed", &FxEmitter::speed, 0, 25, "still", "fast"},       {"Spread", &FxEmitter::spread, 0, 180, "narrow", "wide"},
        {"Size", &FxEmitter::size, 0.02f, 1.5f, "tiny", "big"},      {"Life", &FxEmitter::life, 0.05f, 4, "short", "long"},
        {"Gravity", &FxEmitter::gravity, -10, 10, "rises", "falls"}, {"Drag", &FxEmitter::drag, 0, 6, "flies on", "slows"},
    };
    int dragging = -1;
    EnableCursor();
    freshFrame();
    while (!closing()) {
        const float dt = std::min(GetFrameTime(), 0.05f);
        Vector2 m = GetMousePosition();
        m = {m.x / K(), m.y / K()};
        const bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT), down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        if (!down) dragging = -1;
        if (IsKeyPressed(KEY_ESCAPE)) {
            if (memcmp(&fx, &original, sizeof fx) == 0) return false;
            int c = Menu::choose(tr("Keep these particles?"), {tr("Keep them"), tr("Throw them away"), tr("Keep editing")});
            EnableCursor();
            freshFrame();
            if (c == 0) { look.fx = fx; return true; }
            if (c == 1) return false;
            continue;
        }
        if (IsKeyPressed(KEY_TAB)) tab = (tab + 1) % FXE_COUNT;
        FxEmitter& e = fx.e[tab];
        // shooting: Space, or by itself every so often
        bool fire = IsKeyPressed(KEY_SPACE);
        autoT += dt;
        if (autoFire && autoT > 0.7f) fire = true;
        if (fire) {
            autoT = 0;
            aimWobble = float(GetRandomValue(-100, 100)) / 100.0f;
            Vector3 end{target.x - 0.16f, target.y + aimWobble * 0.4f, aimWobble * 0.3f};
            emitGunShot(fx, muzzle, end, true, parts);
            flash = 1;
        }
        flash = std::max(0.0f, flash - dt * 8);
        emitGunHeld(fx, muzzle, {1, 0, 0}, dt, heldAcc, parts);
        stepParticles(parts, dt);

        // ---- the preview ----
        const float panelW = 700;
        Rectangle box{panelW + 30, 150, RW() - panelW - 60, 700};
        {
            const float fovy = 30, d = 12.5f;
            float aspect = float(GetScreenWidth()) / float(std::max(1, GetScreenHeight()));
            float cx = (box.x + box.width / 2) / RW() * 2 - 1, cy = 1 - (box.y + box.height / 2) / 1080 * 2;
            float th = std::tan(fovy * DEG2RAD / 2);
            Vector3 at{0.7f, 1.0f, 0}, eye{0.4f, 2.4f, d};
            Vector3 fwd = Vector3Normalize(Vector3Subtract(at, eye));
            Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, {0, 1, 0}));
            Vector3 up = Vector3CrossProduct(right, fwd);
            Vector3 shift = Vector3Add(Vector3Scale(right, -cx * th * aspect * d), Vector3Scale(up, -cy * th * d));
            Camera3D cam{};
            cam.position = Vector3Add(eye, shift);
            cam.target = Vector3Add(at, shift);
            cam.up = {0, 1, 0};
            cam.fovy = fovy;
            cam.projection = CAMERA_PERSPECTIVE;
            SceneLight L;
            L.fogDensity = 0.01f;
            L.sunDir = Vector3Normalize(Vector3{-0.4f, -1, -0.5f});
            gfx.beginScene(BLACK);
            BeginMode3D(cam);
            gfx.applyLight(L, cam.position);
            gfx.drawSky(cam.position, L);
            gfx.draw(gfx.cube, TRS({0.7f, -0.05f, 0}, {0, 0, 0}, {14, 0.1f, 6}), {150, 82, 52, 255});  // the ground
            gfx.draw(gfx.cube, TRS(target, {0, 0, 0}, {0.3f, 1.8f, 1.6f}), {90, 92, 100, 255});        // the target
            gfx.draw(gfx.cube, TRS({0.7f, 2.5f, -3.5f}, {0, 0, 0}, {16, 6, 0.2f}), {26, 22, 30, 255});  // a dark wall: the glow shows up
            gfx.draw(gfx.cube, TRS({target.x - 0.16f, target.y, 0}, {0, 0, 0}, {0.02f, 0.5f, 0.5f}), {230, 70, 50, 255}, 0.4f);
            Matrix gm = MatrixMultiply(MatrixScale(1.5f, 1.5f, 1.5f), MatrixTranslate(gunAt.x, gunAt.y, gunAt.z));
            drawGunModel(look.gun >= 0 ? look.gun : GUN_REGOLITH, gm, float(GetTime()), flash, 0, &look);
            drawParticleList(parts, cam);
            EndMode3D();
            gfx.endScene();
        }
        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        rect(0, 0, panelW + 20, 1080, {8, 6, 12, 235});
        rect(panelW + 20, 0, RW(), box.y - 6, {8, 6, 12, 235});
        rect(panelW + 20, box.y + box.height + 6, RW(), 1080, {8, 6, 12, 235});
        frame(box.x, box.y, box.width, box.height, {70, 60, 70, 255}, 1.5f);
        gfx.text(tr("PARTICLE MAKER"), 40, 40, 46, kGold, true);
        gfx.text(look.name, 44, 96, fitSize(look.name, 22, panelW - 60), kDim, true);
        auto button = [&](const std::string& label, float x, float y, float w, bool on, float h = 46) {
            bool hot = mouseIn(x, y, w, h);
            rect(x, y, w, h, on ? Color{60, 46, 22, 255} : hot ? Color{40, 34, 46, 255} : Color{22, 18, 28, 255});
            frame(x, y, w, h, on ? kGold : hot ? Color{140, 120, 90, 255} : Color{70, 60, 70, 255}, on ? 2 : 1.2f);
            gfx.textCentered(label, x + w / 2, y + h / 2 - 11, fitSize(label, 20, w - 12, true), on ? kGold : kText, true);
            return hot && pressed;
        };
        // the four emitters
        float x = 40, y = 140;
        for (int k = 0; k < FXE_COUNT; ++k) {
            std::string label = tr(kFxEmitterNames[k]);
            if (fx.e[k].shape != FXS_OFF) label += " *";
            if (button(label, x + k * 160, y, 150, tab == k)) tab = k;
        }
        y += 64;
        // what it looks like
        gfx.text(tr("Shape"), 40, y + 10, 20, kDim, true);
        for (int sIdx = 0; sIdx < FXS_COUNT; ++sIdx) {
            float bx = 160 + (sIdx % 5) * 104, by = y + (sIdx / 5) * 52;
            if (button(tr(kFxShapeNames[sIdx]), bx, by, 98, e.shape == sIdx)) e.shape = sIdx;
        }
        y += 116;
        bool off = e.shape == FXS_OFF;
        // count
        {
            std::string lab = tab == FXE_HELD ? tr("A second") : tab == FXE_TRAIL ? tr("Thickness") : tr("How many");
            gfx.text(lab, 40, y + 4, 20, off ? fade(kDim, 0.5f) : kDim, true);
            float bx = 240, bw = panelW - 300;
            rect(bx, y + 12, bw, 6, {255, 255, 255, 40});
            if (mouseIn(bx - 10, y, bw + 20, 32) && pressed) dragging = 100;
            if (dragging == 100) e.count = std::clamp(int(std::lround(1 + (m.x - bx) / bw * 119)), 1, 120);
            DrawCircleV({(bx + bw * (e.count - 1) / 119.0f) * K(), (y + 15) * K()}, 9 * K(), dragging == 100 ? kGold : kText);
            gfx.text(std::to_string(e.count), bx + bw + 16, y + 4, 20, kText, true);
        }
        y += 44;
        for (int i = 0; i < 6; ++i) {
            const Slider& sl = kSliders[i];
            gfx.text(tr(sl.name), 40, y + 4, 20, off ? fade(kDim, 0.5f) : kDim, true);
            float bx = 240, bw = panelW - 300;
            rect(bx, y + 12, bw, 6, {255, 255, 255, 40});
            if (mouseIn(bx - 10, y, bw + 20, 32) && pressed) dragging = i;
            float& v = e.*(sl.f);
            if (dragging == i) v = sl.lo + std::clamp((m.x - bx) / bw, 0.0f, 1.0f) * (sl.hi - sl.lo);
            DrawCircleV({(bx + bw * (v - sl.lo) / (sl.hi - sl.lo)) * K(), (y + 15) * K()}, 9 * K(), dragging == i ? kGold : kText);
            gfx.text(tr(sl.l), bx, y + 22, 13, kDim);
            gfx.text(tr(sl.r), bx + bw - gfx.textWidth(tr(sl.r), 13), y + 22, 13, kDim);
            char buf[32];
            std::snprintf(buf, sizeof buf, "%.2g", v);
            gfx.text(buf, bx + bw + 16, y + 4, 20, kText, true);
            y += 48;
        }
        // colours: from, to
        for (int which = 0; which < 2; ++which) {
            unsigned char* c = which == 0 ? e.a : e.b;
            gfx.text(which == 0 ? tr("Colour from") : tr("Colour to"), 40, y + 6, 20, kDim, true);
            rect(200, y, 34, 34, {c[0], c[1], c[2], 255});
            frame(200, y, 34, 34, {255, 255, 255, 120}, 1.5f);
            for (int i = 0; i < kPaletteSize && i < 16; ++i) {
                float sx = 250 + i * 27, sy = y + 4;
                Color pc{kPalette[i].c.r, kPalette[i].c.g, kPalette[i].c.b, 255};
                rect(sx, sy, 24, 26, pc);
                frame(sx, sy, 24, 26, {255, 255, 255, 50}, 1);
                if (mouseIn(sx, sy, 24, 26) && pressed) c[0] = pc.r, c[1] = pc.g, c[2] = pc.b;
            }
            y += 44;
        }
        if (button(e.glow ? tr("Glows: on") : tr("Glows: off (soft, like smoke)"), 40, y, 330, e.glow)) e.glow = !e.glow;
        if (button(tr("Turn this one off"), 390, y, 270, false)) e.shape = FXS_OFF;
        y += 64;
        // presets
        gfx.text(tr("Start from"), 40, y + 10, 20, kDim, true);
        for (int p = 0; p < kFxPresetCount; ++p) {
            float bx = 160 + (p % 5) * 104, by = y + (p / 5) * 52;
            if (button(tr(kFxPresetNames[p]), bx, by, 98, preset == p)) { preset = p, fx = fxPreset(p), parts.clear(); tell(trf("{0}: change anything you like.", {tr(kFxPresetNames[p])})); }
        }
        y += 116;
        if (button(tr("Done"), 40, 1080 - 80, 200, true)) { look.fx = fx; return true; }
        if (button(tr("Cancel"), 260, 1080 - 80, 200, false)) return false;
        // under the preview
        if (button(autoFire ? tr("Firing by itself") : tr("Fires with Space"), box.x, box.y + box.height + 20, 280, autoFire)) autoFire = !autoFire;
        gfx.text(tr("Space fires. Tab: the next emitter. Everyone in your games sees these."), box.x + 300, box.y + box.height + 32, 19, kDim);
        if (GetTime() - noteAt < 3) {
            float w = gfx.textWidth(note, 24, true) + 50;
            rect(box.x + box.width / 2 - w / 2, box.y + 20, w, 50, {0, 0, 0, 215});
            gfx.textCentered(note, box.x + box.width / 2, box.y + 32, 24, kGold, true);
        }
        EndDrawing();
    }
    return false;
}

// ---------------------------------------------------------------------------
// Gun maker > Its own gun: a real gun with its own numbers, made from no
// built-in gun. What it really does is shown live: anything past the fair
// budget is softened, the same way every machine in a game will soften it.
// True when the gun was made (a Workshop gun, owned and in your hands).
// ---------------------------------------------------------------------------
bool ownGunMaker(Profile& prof, GunLook& look) {
    CustomGun c;
    c.own = true;
    c.name = look.name;
    c.color = {look.light[0], look.light[1], look.light[2]};
    {   // start from the gun you already made with this name, if any
        CustomGun was;
        for (const std::string& id : {prof.weapon(), prof.secondary()})
            if (const AddonItem* a = prof.addon(id))
                if (decode(a->recipe, was) && was.own && was.name == look.name) c = was;
    }
    std::string note;
    double noteAt = -10;
    auto tell = [&](const std::string& t) { note = t; noteAt = GetTime(); };
    struct Slider { const char* name; float lo, hi; const char* l; const char* r; };
    static const Slider kS[] = {
        {"Damage a shot", 1, 100, "light", "heavy"},       {"Shots a second", 0.5f, 14, "slow", "fast"},
        {"Pellets", 1, 12, "one", "a spray"},             {"Spread", 0, 15, "dead on", "wide"},
        {"Range", 8, 160, "short", "far"},                {"Blast radius", 0, 4, "none", "big"},
        {"Blast damage", 0, 80, "none", "heavy"},         {"Ammo in a crate", 3, 300, "few", "lots"},
    };
    auto valueOf = [&](int i) -> float {
        switch (i) {
            case 0: return float(c.damage); case 1: return c.rate; case 2: return float(c.pellets); case 3: return c.spread;
            case 4: return c.range; case 5: return c.blast; case 6: return float(c.blastDamage); default: return float(c.ammo);
        }
    };
    auto setValue = [&](int i, float v) {
        switch (i) {
            case 0: c.damage = int(std::lround(v)); break; case 1: c.rate = std::round(v * 10) / 10; break;
            case 2: c.pellets = int(std::lround(v)); break; case 3: c.spread = std::round(v * 10) / 10; break;
            case 4: c.range = std::round(v); break; case 5: c.blast = std::round(v * 10) / 10; break;
            case 6: c.blastDamage = int(std::lround(v)); break; default: c.ammo = int(std::lround(v)); break;
        }
    };
    int dragging = -1;
    float viewYaw = -0.5f, flash = 0;
    double lastShot = 0;
    EnableCursor();
    freshFrame();
    while (!closing()) {
        const float dt = GetFrameTime();
        if (IsKeyPressed(KEY_ESCAPE)) return false;
        const bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT), down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        if (!down) dragging = -1;
        Vector2 m = GetMousePosition();
        m = {m.x / K(), m.y / K()};
        const GunInfo g = buildGun(c);
        // the preview fires at the gun's own rate
        if (GetTime() - lastShot > std::max(0.08, double(g.cooldown))) flash = 1, lastShot = GetTime();
        flash = std::max(0.0f, flash - dt * 8);
        viewYaw += dt * 0.25f;
        GunLook shown = look;
        shown.gun = ownGunShape(c);
        const float panelW = 760;
        Rectangle box{panelW + 40, 150, RW() - panelW - 80, 430};
        gunPreview(shown, nullptr, 0, viewYaw, box, flash);
        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        rect(0, 0, panelW + 30, 1080, {8, 6, 12, 238});
        rect(panelW + 30, 0, RW(), box.y - 6, {8, 6, 12, 238});
        rect(panelW + 30, box.y + box.height + 6, RW(), 1080, {8, 6, 12, 238});
        frame(box.x, box.y, box.width, box.height, {70, 60, 70, 255}, 1.5f);
        gfx.text(tr("ITS OWN GUN"), 40, 40, 46, kGold, true);
        gfx.text(tr("Set every number yourself. It is made from no other gun."), 44, 98, 21, kDim);
        auto button = [&](const std::string& label, float x, float y, float w, bool on, float h = 44) {
            bool hot = mouseIn(x, y, w, h);
            rect(x, y, w, h, on ? Color{60, 46, 22, 255} : hot ? Color{40, 34, 46, 255} : Color{22, 18, 28, 255});
            frame(x, y, w, h, on ? kGold : hot ? Color{140, 120, 90, 255} : Color{70, 60, 70, 255}, on ? 2 : 1.2f);
            gfx.textCentered(label, x + w / 2, y + h / 2 - 11, fitSize(label, 20, w - 12, true), on ? kGold : kText, true);
            return hot && pressed;
        };
        float y = 150;
        if (button(tr("Main gun"), 40, y, 170, !c.pistol)) c.pistol = false;
        if (button(tr("Pistol (secondary)"), 220, y, 250, c.pistol)) c.pistol = true;
        if (button(c.laser ? tr("Beam: on") : tr("Beam: off"), 490, y, 120, c.laser)) c.laser = !c.laser;
        if (button(c.pierce ? tr("Pierces: on") : tr("Pierces: off"), 620, y, 130, c.pierce)) c.pierce = !c.pierce;
        y += 70;
        for (int i = 0; i < 8; ++i) {
            const Slider& sl = kS[i];
            bool off = i == 6 && c.blast <= 0;
            gfx.text(tr(sl.name), 40, y + 4, 21, off ? fade(kDim, 0.5f) : kDim, true);
            float bx = 270, bw = panelW - 380;
            rect(bx, y + 12, bw, 6, {255, 255, 255, 40});
            if (mouseIn(bx - 10, y, bw + 20, 34) && pressed) dragging = i;
            if (dragging == i) setValue(i, sl.lo + std::clamp((m.x - bx) / bw, 0.0f, 1.0f) * (sl.hi - sl.lo));
            float v = valueOf(i);
            DrawCircleV({(bx + bw * (v - sl.lo) / (sl.hi - sl.lo)) * K(), (y + 15) * K()}, 10 * K(), dragging == i ? kGold : kText);
            gfx.text(tr(sl.l), bx, y + 24, 13, kDim);
            gfx.text(tr(sl.r), bx + bw - gfx.textWidth(tr(sl.r), 13), y + 24, 13, kDim);
            char buf[32];
            if (i == 1 || i == 3 || i == 5) std::snprintf(buf, sizeof buf, "%.1f", v);
            else std::snprintf(buf, sizeof buf, "%d", int(std::lround(v)));
            std::string unit = i == 3 ? "\xC2\xB0" : i == 4 || i == 5 ? " m" : "";
            gfx.text(buf + unit, bx + bw + 16, y + 4, 21, kText, true);
            y += 56;
        }
        // what it really does
        float shot = float(g.damage * g.pellets);
        float perSec = (shot + g.blastDamage) / g.cooldown;
        float strength = gunStrength(g) / gunBudget();
        float ry = box.y + box.height + 24, rx = box.x;
        gfx.text(tr("What it does in a game"), rx, ry, 24, kGold, true);
        ry += 40;
        auto line = [&](const std::string& a, const std::string& b, Color bc = kText) {
            gfx.text(a, rx, ry, 21, kDim);
            gfx.text(b, rx + 400, ry, 21, bc, true);
            ry += 32;
        };
        char b1[64];
        std::snprintf(b1, sizeof b1, "%d x %d", g.damage, g.pellets);
        line(tr("Damage a shot"), g.pellets > 1 ? std::string(b1) : std::to_string(g.damage));
        std::snprintf(b1, sizeof b1, "%.1f", 1.0f / g.cooldown);
        line(tr("Shots a second"), b1);
        line(tr("Damage a second"), std::to_string(int(std::lround(perSec))));
        int shots = int(std::ceil(100.0f / std::max(1.0f, shot + g.blastDamage)));
        std::snprintf(b1, sizeof b1, "%.2f s", (shots - 1) * g.cooldown);
        line(tr("Takes down a full health bar"), trf("{0} shots, {1}", {std::to_string(shots), std::string(b1)}));
        line(tr("Ammo in a crate"), std::to_string(g.ammo));
        bool softened = g.damage < std::min(c.damage, 110 / std::max(1, c.pellets)) || g.ammo < c.ammo;
        // the strength bar: the budget is the strongest gun in the shop
        gfx.text(tr("Strength"), rx, ry + 4, 21, kDim);
        float bw = 360;
        rect(rx + 400, ry + 10, bw, 14, {255, 255, 255, 30});
        rect(rx + 400, ry + 10, bw * std::min(1.0f, strength), 14, strength > 0.99f ? Color{255, 170, 60, 255} : Color{120, 220, 120, 255});
        ry += 40;
        if (softened)
            gfx.text(tr("Past the fair limit: it was softened to fit (as strong as the strongest shop gun, no more)."), rx, ry,
                     fitSize(tr("Past the fair limit: it was softened to fit (as strong as the strongest shop gun, no more)."), 19, box.width), Color{255, 170, 60, 255});
        // make it
        const int fee = 250;
        std::string make = prof.unlimited() ? std::string(tr("Make it")) : trf("Make it ({0} MarsCoin)", {std::to_string(fee)});
        if (button(make, 40, 1080 - 90, 330, true, 52)) {
            if (prof.guest) { tell(tr("Log in to keep guns.")); }
            else if (!prof.unlimited() && prof.coins() < fee) tell(trf("You need {0} more MarsCoin. Earn them by playing.", {std::to_string(fee - prof.coins())}));
            else {
                c.name = look.name;
                c.base = ownGunShape(c);
                std::string err, id = addWorkshopItem(c.pistol ? SHOP_SECONDARY : SHOP_WEAPON, encode(c), fee, err);
                if (id.empty()) tell(err.empty() ? std::string(tr("Could not save it.")) : err);
                else {
                    if (!prof.unlimited()) prof.pending.spent += fee;
                    prof.pending.owned.insert(id);
                    (c.pistol ? prof.pending.secondary : prof.pending.weapon) = id;
                    prof.save();
                    look.gun = c.base;
                    return true;
                }
            }
        }
        if (button(tr("Cancel"), 390, 1080 - 90, 200, false, 52)) return false;
        if (GetTime() - noteAt < 3) {
            float w = gfx.textWidth(note, 24, true) + 50;
            rect(RW() / 2 - w / 2, 1080 - 170, w, 50, {0, 0, 0, 225});
            gfx.textCentered(note, RW() / 2, 1080 - 158, 24, kGold, true);
        }
        EndDrawing();
    }
    return false;
}

void controllerScreen();
void gunMaker(Profile& prof, int slot) {
    GunLook g;
    auto looks = prof.gunLooks();
    if (slot < int(looks.size())) {
        if (const GunLook* now = gunLookFor(looks[size_t(slot)])) g = *now;
    } else {
        g.name = trf("Gun look {0}", {std::to_string(slot + 1)});
        if (const char* r = std::getenv("MARTIAN_SEAS_GUN_RECIPE")) decodeGunLook(r, g);  // for screenshots
        g.gun = prof.kitGun() >= 0 && prof.kitGun() < GUN_COUNT ? prof.kitGun() : GUN_REGOLITH;
    }
    std::string note;
    double noteAt = -10;
    auto tell = [&](const std::string& t) { note = t; noteAt = GetTime(); };
    static const char* kA[] = {"Name", "For", "Import a model", "Make a model", "Model faces", "Remove the model", "Kitbash", "Sound", "Pitch",
                               "Its own gun", "Particles", "Fire", "Equip", "Reload", "Inspect", "Save", "Delete"};
    static const char* kB[] = {"Body", "Barrel", "Stock", "Grip", "Sight", "Magazine", "Muzzle", "Extra",
                               "Body length", "Barrel length", "Size", "Glow", "Main colour", "Dark colour", "Light colour"};
    const int nA = 17, nB = 15, total = nA + nB;
    int sel = 0, colorIdx[3] = {-1, -1, -1};
    float viewYaw = -0.5f, playT = 0, flash = 0;
    int playing = -1;  // the animation shown in the preview
    double lastShot = 0;
    auto gunOk = [](int gun) { return gun >= 0 && gun < GUN_COUNT; };
    auto cycleGun = [&](int step) {  // -1 (every gun), then the built-in guns
        int n = GUN_COUNT + 1, v = g.gun + 1;
        v = ((v + step) % n + n) % n;
        g.gun = v - 1;
    };
    auto partRef = [&](const std::string& r, int*& v, int& n, const char* const*& names) {
        v = nullptr;
        if (r == "Body") v = &g.body, n = GB_COUNT, names = kGunBodyNames;
        else if (r == "Barrel") v = &g.barrel, n = GBR_COUNT, names = kGunBarrelNames;
        else if (r == "Stock") v = &g.stock, n = GS_COUNT, names = kGunStockNames;
        else if (r == "Grip") v = &g.grip, n = GG_COUNT, names = kGunGripNames;
        else if (r == "Sight") v = &g.sight, n = GSI_COUNT, names = kGunSightNames;
        else if (r == "Magazine") v = &g.mag, n = GM_COUNT, names = kGunMagNames;
        else if (r == "Muzzle") v = &g.muzzle, n = GMZ_COUNT, names = kGunMuzzleNames;
        else if (r == "Extra") v = &g.extra, n = GX_COUNT, names = kGunExtraNames;
        else if (r == "Sound") v = &g.sound, n = SND_COUNT, names = kShotSoundNames;
    };
    struct Range { const char* name; float GunLook::*f; float lo, hi; const char* l; const char* r; };
    static const Range kRanges[] = {
        {"Body length", &GunLook::bodyLen, 0.6f, 1.6f, "short", "long"},
        {"Barrel length", &GunLook::barrelLen, 0.5f, 2, "stubby", "long"},
        {"Size", &GunLook::size, 0.7f, 1.4f, "small", "big"},
        {"Glow", &GunLook::glow, 0, 1, "none", "bright"},
        {"Pitch", &GunLook::pitch, 0.5f, 2, "low", "high"},
    };
    auto rangeOf = [&](const std::string& r) -> const Range* {
        for (const Range& x : kRanges) if (r == x.name) return &x;
        return nullptr;
    };
    auto colorOf = [&](const std::string& r) -> unsigned char* {
        return r == "Main colour" ? g.main : r == "Dark colour" ? g.dark : r == "Light colour" ? g.light : nullptr;
    };
    auto animOf = [&](const std::string& r) {
        for (int a = 0; a < GA_COUNT; ++a) if (r == kGunAnimNames[a]) return a;
        return -1;
    };
    auto shoot = [&] {
        int kind = g.sound == SND_GAME ? sfx::gunSound(gunOk(g.gun) ? g.gun : GUN_REGOLITH) : g.sound;
        sfx::play(kind, g.pitch, 1);
        flash = 1;
        lastShot = GetTime();
    };
    auto importFrom = [&](const std::string& path) {
        std::string hash, err;
        if (importModel(path, hash, err)) {
            forgetImportedModel(hash);
            g.model = hash;
            g.modelTurn = 0;
            tell(tr("Imported! A piece named \"mag\" moves as the magazine."));
        } else {
            tell(trf("Could not import it: {0}", {err}));
        }
    };
    auto editAnim = [&](int a) {
        int what = 0;
        if (!g.anim[a].empty())
            what = Menu::choose(trf("The {0} animation", {tr(kGunAnimNames[a])}), {tr("Edit it in the Animator"), tr("Remove it"), tr("Back")});
        if (what == 1) g.anim[a].clear();
        if (what != 0) return;
        AnimClip c;
        c.kind = CLIP_GUN;
        c.loop = false;
        static const float kLen[GA_COUNT] = {0.3f, 0.6f, 1.6f, 2.5f};
        c.length = kLen[a];
        if (const AnimClip* now = g.anim[a].empty() ? nullptr : clipFor(g.anim[a])) c = *now;
        if (animator(prof, c, trf("ANIMATOR: {0}", {tr(kGunAnimNames[a])}), nullptr, &g)) {
            std::string h = prof.addAnim(clipText(c));
            if (h.empty()) tell(tr("Could not keep the animation."));
            else g.anim[a] = h, playing = a, playT = 0, tell(tr("Animation added. Save the look to keep it."));
        }
    };
    const Color kGreen{120, 220, 120, 255};
    EnableCursor();
    freshFrame();
    while (!closing()) {
        const float dt = GetFrameTime();
        int dir = (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) - (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A));
        bool act = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) return;
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = std::min(total - 1, sel + 1);
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = std::max(0, sel - 1);
        if (IsKeyDown(KEY_Q)) viewYaw -= dt * 1.5f;
        if (IsKeyDown(KEY_E)) viewYaw += dt * 1.5f;
        if (IsKeyPressed(KEY_SPACE)) shoot();
        if (IsFileDropped()) {
            FilePathList l = LoadDroppedFiles();
            if (l.count > 0) importFrom(l.paths[0]);
            UnloadDroppedFiles(l);
        }
        std::string selName = sel < nA ? kA[sel] : kB[sel - nA];
        if (animOf(selName) >= 0 && playing != animOf(selName)) playing = animOf(selName), playT = 0;
        if (dir) {
            int* v; int n; const char* const* names;
            partRef(selName, v, n, names);
            if (v) {
                *v = ((*v + dir) % n + n) % n;
                if (selName == "Sound") shoot();
            } else if (selName == "For") cycleGun(dir);
            else if (selName == "Model faces" && !g.model.empty()) g.modelTurn = ((g.modelTurn + dir) % 4 + 4) % 4;
            else if (const Range* rg = rangeOf(selName)) {
                g.*(rg->f) = std::clamp(g.*(rg->f) + dir * (rg->hi - rg->lo) * 0.1f, rg->lo, rg->hi);
                if (selName == "Pitch") shoot();
            } else if (unsigned char* c = colorOf(selName)) {
                int& ci = colorIdx[selName == "Main colour" ? 0 : selName == "Dark colour" ? 1 : 2];
                ci = ((ci + dir) % kPaletteSize + kPaletteSize) % kPaletteSize;
                c[0] = kPalette[ci].c.r, c[1] = kPalette[ci].c.g, c[2] = kPalette[ci].c.b;
            }
        }
        // the preview plays the chosen animation, again and again
        const AnimClip* clip = playing >= 0 && !g.anim[playing].empty() ? clipFor(g.anim[playing]) : nullptr;
        if (clip) {
            playT += dt;
            if (playT > clip->length + 0.6f) playT = 0;
            if (playing == GA_FIRE && playT < dt) flash = 1;
        }
        flash = std::max(0.0f, flash - dt * 8);

        const float colA = 60, wA = 440, colB = colA + wA + 20, wB = 480, top = 190, rhA = 42, rhB = 44;
        const float pxL = colB + wB + 30, pw = RW() - 50 - pxL;
        Rectangle prevBox{pxL, top - 30, pw, 560};
        gunPreview(g, clip, std::min(playT, clip ? clip->length : 0.0f), viewYaw, prevBox, flash);
        BeginDrawing();
        ClearBackground(BLACK);
        gfx.present();
        rect(0, 0, pxL - 10, 1080, {5, 3, 8, 215});
        rect(pxL - 10, 0, RW(), prevBox.y - 10, {5, 3, 8, 215});
        rect(pxL - 10, prevBox.y + prevBox.height + 10, RW(), 1080, {5, 3, 8, 215});
        gfx.text(tr("GUN MAKER"), colA, 70, 50, kGold, true);
        gfx.text(tr("Only how it looks and sounds: it shoots like the gun it is for."), colA, 132, 22, kDim);
        frame(prevBox.x, prevBox.y, prevBox.width, prevBox.height, {70, 60, 70, 255}, 1.5f);
        gfx.text(tr("Q and E: turn it. Space: fire"), prevBox.x + 16, prevBox.y + prevBox.height - 32, 18, kDim);
        gfx.textCentered(g.name, prevBox.x + pw / 2, prevBox.y + 18, fitSize(g.name, 30, pw - 40, true), kText, true);
        if (clip) gfx.textCentered(trf("Playing: {0}", {tr(kGunAnimNames[playing])}), prevBox.x + pw / 2, prevBox.y + 58, 20, Color{150, 200, 255, 255}, true);
        bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT), pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        Vector2 m = GetMousePosition();
        m = {m.x / K(), m.y / K()};
        for (int i = 0; i < total; ++i) {
            Rectangle b = i < nA ? Rectangle{colA, top + i * (rhA + 4), wA, rhA} : Rectangle{colB, top + (i - nA) * (rhB + 6), wB, rhB};
            std::string r = i < nA ? kA[i] : kB[i - nA];
            bool on = i == sel, hover = mouseIn(b.x, b.y, b.width, b.height);
            if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) sel = i;
            if (hover && pressed) { sel = i; act = true; }
            rect(b.x, b.y, b.width, b.height, on ? Color{40, 30, 26, 235} : Color{14, 11, 16, 215});
            frame(b.x, b.y, b.width, b.height, on ? kGold : Color{70, 60, 70, 255}, on ? 2.5f : 1.2f);
            float fs = i < nA ? 21 : 19, ty = b.y + (b.height - fs) / 2 - 2;
            Rectangle br{b.x + b.width * 0.42f, b.y + b.height / 2 - 3, b.width * 0.52f, 6};
            bool haveModel = !g.model.empty();
            bool off = (r == "Model faces" || r == "Remove the model") && !haveModel;
#if defined(__EMSCRIPTEN__)
            if (r == "Import a model") off = true;
#endif
            int a = animOf(r);
            if (r == "Its own gun") {
                std::string label = tr("Make it a real gun (its own stats)");
                gfx.textCentered(label, b.x + b.width / 2, ty, fitSize(label, fs, b.width - 20, true), on ? kGold : Color{255, 120, 110, 255}, true);
                continue;
            }
            if (r == "Kitbash") {
                std::string label = tr("Kitbash: parts, pieces, other looks");
                gfx.textCentered(label, b.x + b.width / 2, ty, fitSize(label, fs, b.width - 20, true), on ? kGold : Color{255, 170, 90, 255}, true);
                continue;
            }
            if (r == "Particles") {
                std::string label = g.fx.any() ? tr("Edit the particles (Particle maker)") : tr("Add particles (Particle maker)");
                gfx.textCentered(label, b.x + b.width / 2, ty, fitSize(label, fs, b.width - 20, true), on ? kGold : Color{255, 170, 90, 255}, true);
                continue;
            }
            if (r == "Make a model") {
                std::string label = haveModel ? tr("Edit the model (Model editor)") : tr("Make a model (Model editor)");
                gfx.textCentered(label, b.x + b.width / 2, ty, fitSize(label, fs, b.width - 20, true), on ? kGold : Color{150, 200, 255, 255}, true);
                continue;
            }
            if (r == "Save" || r == "Delete" || r == "Import a model" || r == "Remove the model") {
                Color lc = r == "Delete" ? Color{230, 120, 100, 255} : r == "Save" ? kGreen : kText;
                gfx.textCentered(tr(r.c_str()), b.x + b.width / 2, ty, fs, off ? fade(kDim, 0.5f) : on ? kGold : lc, true);
                continue;
            }
            {
                std::string label = a >= 0 ? trf("{0} animation", {tr(r.c_str())}) : std::string(tr(r.c_str()));
                gfx.text(label, b.x + 16, ty, fitSize(label, fs, br.x - b.x - 26, true), off ? fade(kDim, 0.5f) : kDim, true);
            }
            int* v; int n; const char* const* names;
            partRef(r, v, n, names);
            if (a >= 0) {
                bool has = !g.anim[a].empty();
                gfx.text(has ? tr("keyframed") : tr("make one"), br.x + 10, ty, fs, has ? kGreen : Color{150, 200, 255, 255}, true);
            } else if (v) {
                gfx.text(tr(names[*v]), br.x, ty, fs, kText, true);
                gfx.text("<   >", b.x + b.width - 80, ty, fs, on ? kGold : kDim, true);
                if (haveModel && r != "Sound") gfx.text(tr("(model)"), b.x + b.width - 170, ty + 2, 14, kDim);
            } else if (r == "For") {
                std::string gn = g.gun < 0 ? tr("Every gun") : tr(kGuns[g.gun].name);
                gfx.text(gn, br.x, ty, fitSize(gn, fs, br.width - 90, true), kText, true);
                gfx.text("<   >", b.x + b.width - 80, ty, fs, on ? kGold : kDim, true);
            } else if (r == "Name") {
                gfx.text(g.name, br.x, ty, fitSize(g.name, fs, br.width, true), kText, true);
            } else if (r == "Model faces") {
                if (haveModel) gfx.text(std::to_string(g.modelTurn * 90) + "\xC2\xB0", br.x, ty, fs, kText, true);
            } else if (const Range* rg = rangeOf(r)) {
                float val = g.*(rg->f);
                if (hover && down && m.x >= br.x - 14) val = rg->lo + std::clamp((m.x - br.x) / br.width, 0.0f, 1.0f) * (rg->hi - rg->lo);
                if (r == "Pitch" && IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && hover) shoot();
                g.*(rg->f) = val;
                rect(br.x, br.y, br.width, br.height, {255, 255, 255, 40});
                DrawCircleV({(br.x + br.width * (val - rg->lo) / (rg->hi - rg->lo)) * K(), (br.y + 3) * K()}, 9 * K(), on ? kGold : kText);
                gfx.text(tr(rg->l), br.x, br.y + 9, 13, kDim);
                gfx.text(tr(rg->r), br.x + br.width - gfx.textWidth(tr(rg->r), 13), br.y + 9, 13, kDim);
            } else if (unsigned char* c = colorOf(r)) {
                rect(br.x, b.y + 10, b.height - 20, b.height - 20, {c[0], c[1], c[2], 255});
                frame(br.x, b.y + 10, b.height - 20, b.height - 20, {255, 255, 255, 120}, 1.5f);
                gfx.text("<   >", b.x + b.width - 80, ty, fs, on ? kGold : kDim, true);
            }
        }
        // under the preview: what the selected row does
        {
            std::string h = selName == "Its own gun" ? tr("Enter: set its damage, fire rate, pellets, spread, range, blast and ammo yourself.")
                          : selName == "Kitbash" ? tr("Enter: add kit parts or pieces of your models, or take parts from your other looks.")
                          : selName == "Particles" ? tr("Enter: muzzle, trail, hit and held particles, with a live firing range.")
                          : selName == "Import a model" ? tr("Drag a .glb or .obj file onto the window, or choose this to type where it is.")
                          : animOf(selName) >= 0 ? tr("Enter: keyframe it in the Animator. Move the gun, and the magazine out and in.")
                          : selName == "For" ? tr("Pick a gun, or \"Every gun\" for any gun without a look of its own.")
                          : selName == "Sound" || selName == "Pitch" ? tr("Left and right to hear it. Space fires.")
                                                                      : tr("Up and down to choose, left and right to change.");
            gfx.text(h, pxL, prevBox.y + prevBox.height + 24, fitSize(h, 20, pw), kText);
        }
        gfx.text(tr("Esc to leave without saving"), colA, 1080 - 54, 20, kDim);
        if (GetTime() - noteAt < 3) {
            float w = gfx.textWidth(note, 28, true) + 60;
            rect(RW() / 2 - w / 2, 1080 - 150, w, 60, {0, 0, 0, 220});
            gfx.textCentered(note, RW() / 2, 1080 - 136, 28, kGold, true);
        }
        EndDrawing();
        if (!act) continue;
        std::string r = selName;
        int* v; int n; const char* const* names;
        partRef(r, v, n, names);
        if (v) { *v = (*v + 1) % n; if (r == "Sound") shoot(); }
        else if (r == "For") cycleGun(1);
        else if (r == "Name") {
            std::string s = g.name;
            if (Menu::ask(tr("Its name"), s, false, 24) && !s.empty()) g.name = censorText(s);
            EnableCursor();
            freshFrame();
        } else if (r == "Model faces" && !g.model.empty()) g.modelTurn = (g.modelTurn + 1) % 4;
        else if (r == "Remove the model") g.model.clear();
        else if (r == "Its own gun") {
            if (ownGunMaker(prof, g)) {
                // keep the look too, so the new gun wears it
                std::string recipe = encodeGunLook(g);
                auto list = prof.gunLooks();
                if (slot < int(list.size())) list[size_t(slot)] = recipe;
                else if (int(list.size()) < kMaxGunLooks) list.push_back(recipe);
                prof.setGunLooks(list);
                tell(tr("Your gun is made and in your hands. It wears this look."));
            }
            EnableCursor();
            freshFrame();
        }
        else if (r == "Kitbash") {
            int src = Menu::choose(tr("Kitbash"), {tr("Add a kit part to the model"), tr("Take from another gun look")});
            if (src == 0) {
                std::string err, what, h = kitbashModel(EDIT_GUN, g.model, err, what);
                if (!h.empty()) g.modelTurn = g.model.empty() ? 0 : g.modelTurn, g.model = h, tell(trf("Added {0}. Save the look to keep it.", {what}));
                else if (!err.empty()) tell(err);
            } else if (src == 1) {
                std::vector<GunLook> others;
                std::vector<std::string> names;
                auto list = prof.gunLooks();
                for (size_t i = 0; i < list.size(); ++i)
                    if (int(i) != slot)
                        if (const GunLook* o = gunLookFor(list[i])) others.push_back(*o), names.push_back(o->name);
                if (others.empty()) tell(tr("You have no other gun looks yet."));
                else if (int k = Menu::choose(tr("Kitbash: take from"), names); k >= 0) {
                    const GunLook o = others[size_t(k)];
                    std::vector<std::string> what;
                    std::vector<std::function<void()>> acts;
                    auto part = [&](const char* label, int GunLook::*f) {
                        what.push_back(trf("Its {0}", {tr(label)}));
                        acts.push_back([&g, o, f] { g.*f = o.*f; });
                    };
                    part("Body", &GunLook::body), part("Barrel", &GunLook::barrel), part("Stock", &GunLook::stock), part("Grip", &GunLook::grip);
                    part("Sight", &GunLook::sight), part("Magazine", &GunLook::mag), part("Muzzle", &GunLook::muzzle), part("Extra", &GunLook::extra);
                    what.push_back(tr("Its colours"));
                    acts.push_back([&g, o] { for (int c = 0; c < 3; ++c) g.main[c] = o.main[c], g.dark[c] = o.dark[c], g.light[c] = o.light[c]; });
                    what.push_back(tr("Its sizes and glow"));
                    acts.push_back([&g, o] { g.bodyLen = o.bodyLen, g.barrelLen = o.barrelLen, g.size = o.size, g.glow = o.glow; });
                    what.push_back(tr("Its model"));
                    acts.push_back([&g, o] { g.model = o.model, g.modelTurn = o.modelTurn; });
                    what.push_back(tr("Its sound"));
                    acts.push_back([&g, o] { g.sound = o.sound, g.pitch = o.pitch; });
                    what.push_back(tr("Its animations"));
                    acts.push_back([&g, o] { for (int a = 0; a < GA_COUNT; ++a) g.anim[a] = o.anim[a]; });
                    what.push_back(tr("Its particles"));
                    acts.push_back([&g, o] { g.fx = o.fx; });
                    what.push_back(tr("Everything but the name and gun"));
                    acts.push_back([&g, o] { std::string n = g.name; int gun = g.gun; g = o; g.name = n, g.gun = gun; });
                    if (int w = Menu::choose(trf("From {0}", {o.name}), what); w >= 0) {
                        acts[size_t(w)]();
                        tell(tr("Taken. Save the look to keep it."));
                    }
                }
            }
            EnableCursor();
            freshFrame();
        }
        else if (r == "Particles") {
            if (particleMaker(g)) tell(tr("Particles on. Save the look to keep them."));
            EnableCursor();
            freshFrame();
        }
        else if (r == "Make a model") {
            std::string err, h = editModelFor(prof, EDIT_GUN, g.model, err);
            if (!h.empty()) g.model = h, g.modelTurn = 0, tell(tr("Your model is on. Save the look to keep it."));
            else if (!err.empty()) tell(trf("Could not open it: {0}", {err}));
            EnableCursor();
            freshFrame();
        }
        else if (r == "Import a model") {
#if !defined(__EMSCRIPTEN__)
            std::string path;
            if (Menu::ask(tr("Where is the .glb or .obj file?"), path, false, 400) && !path.empty()) importFrom(path);
            EnableCursor();
            freshFrame();
#endif
        } else if (unsigned char* c = colorOf(r)) {
            int& ci = colorIdx[r == "Main colour" ? 0 : r == "Dark colour" ? 1 : 2];
            ci = (ci + 1) % kPaletteSize;
            c[0] = kPalette[ci].c.r, c[1] = kPalette[ci].c.g, c[2] = kPalette[ci].c.b;
        } else if (animOf(r) >= 0) {
            editAnim(animOf(r));
            EnableCursor();
            freshFrame();
        } else if (r == "Save") {
            if (prof.guest) { tell(tr("Log in to keep gun looks.")); continue; }
            std::string recipe = encodeGunLook(g);
            GunLook back;
            if (!decodeGunLook(recipe, back)) { tell(tr("Could not save it.")); continue; }
            auto list = prof.gunLooks();
            if (slot < int(list.size())) list[size_t(slot)] = recipe;
            else if (int(list.size()) < kMaxGunLooks) list.push_back(recipe);
            prof.setGunLooks(list);
            return;
        } else if (r == "Delete") {
            auto list = prof.gunLooks();
            if (slot < int(list.size())) list.erase(list.begin() + slot);
            prof.setGunLooks(list);
            return;
        }
    }
}

void shopMenu(Profile& prof) {
    if (prof.guest) { Menu::tell(tr("Log in to use the shop: guests keep nothing.")); return; }
    if (!prof.walletReady()) {
        Menu::busy(tr("Loading your MarsCoin..."));
        std::string err;
        if (!prof.loadWallet(err)) { Menu::tell(err.empty() ? std::string(tr("Could not read your account.")) : err); return; }
    }
    enum { TAB_SUITS, TAB_WEAPONS, TAB_PISTOLS, TAB_SKINS, TAB_EMOTES, TAB_BODY, TAB_GUNLOOKS, TAB_MODELS, TAB_MAPS, TAB_PARTS, TAB_EXTRAS, TAB_WORKSHOP, TABS };
    const int kindOf[TABS] = {SHOP_SUIT, SHOP_WEAPON, SHOP_SECONDARY, SHOP_GUNSKIN, SHOP_EMOTE, -1, -1, -1, SHOP_MAP, -1, -1, -1};
    // A card's item: kShop[i], or add-on item i - kAddonBase.
    const int kAddonBase = 100000;
    auto itemAt = [&](int i) -> const ShopItem* {
        if (i < 0) return nullptr;
        if (i >= kAddonBase) return size_t(i - kAddonBase) < addonItems().size() ? &addonItems()[size_t(i - kAddonBase)]->item : nullptr;
        return &kShop[i];
    };
    auto addonAt = [&](int i) -> const AddonItem* { return i >= kAddonBase && size_t(i - kAddonBase) < addonItems().size() ? addonItems()[size_t(i - kAddonBase)] : nullptr; };
    int tab = TAB_SUITS, sel = 0;
    if (const char* t = std::getenv("MARTIAN_SEAS_SHOP_TAB")) tab = std::clamp(std::atoi(t), 0, TABS - 1);  // for screenshots

    int scrollRow = 0;  // the first row of cards shown
    std::string note;
    double noteAt = -10;
    EnableCursor();
    freshFrame();
    gBack->start = true;  // no big logo behind the shop
    struct Restore { ~Restore() { gBack->start = false; } } restore;
    if (std::getenv("MARTIAN_SEAS_BODY_MAKER")) bodyMaker(prof);  // for screenshots
    if (const char* k = std::getenv("MARTIAN_SEAS_ANIMATOR")) {  // for screenshots: 0 emote, 1 walk, 2 gun; MARTIAN_SEAS_CLIP: a clip file
        AnimClip c;
        c.kind = std::clamp(std::atoi(k), 0, CLIP_KINDS - 1);
        if (const char* f = std::getenv("MARTIAN_SEAS_CLIP")) {
            std::ifstream in(f);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            while (!text.empty() && std::isspace((unsigned char)text.back())) text.pop_back();
            parseClip(text, c);
        }
        GunLook gl;
        if (const char* r = std::getenv("MARTIAN_SEAS_GUN_RECIPE")) decodeGunLook(r, gl);
        animator(prof, c, tr("ANIMATOR"), nullptr, c.kind == CLIP_GUN ? &gl : nullptr);
    }
    if (const char* k = std::getenv("MARTIAN_SEAS_MODEL_EDITOR")) {  // for screenshots: 0 body, 1 gun; MARTIAN_SEAS_MODEL_STEPS: things to do first
        EditModel em = templateModel(std::atoi(k) == 1 ? EDIT_GUN : EDIT_BODY);
        std::string name = "Screenshot", out;
        modelEditor(prof, em, name, out, "");
    }
    if (std::getenv("MARTIAN_SEAS_CONTROLLER")) controllerScreen();  // for screenshots
    if (const char* m = std::getenv("MARTIAN_SEAS_PARTICLE_MAKER")) {  // for screenshots: a preset to start from
        GunLook g;
        g.name = "Screenshot";
        g.fx = fxPreset(std::clamp(std::atoi(m), 0, kFxPresetCount - 1));
        particleMaker(g);
    }
    if (const char* m = std::getenv("MARTIAN_SEAS_GUN_MAKER")) gunMaker(prof, std::clamp(std::atoi(m) - 1, 0, kMaxGunLooks - 1));  // for screenshots
    if (std::getenv("MARTIAN_SEAS_OWN_GUN")) { GunLook l; l.name = "Sun Breaker"; ownGunMaker(prof, l); }  // for screenshots
    if (const char* m = std::getenv("MARTIAN_SEAS_EMOTE_MAKER")) emoteMaker(prof, std::clamp(std::atoi(m) - 1, 0, kMaxEmotes - 1));  // for screenshots
    if (const char* m = std::getenv("MARTIAN_SEAS_WORKSHOP")) {  // for screenshots: open a maker (0 gun, 1 suit, 2 skin)
        int k = std::atoi(m);
        workshopMaker(prof, k == 1 ? SHOP_SUIT : k == 2 ? SHOP_GUNSKIN : SHOP_WEAPON);
    }
    const Color kGreen{120, 220, 120, 255}, kCoin{240, 196, 70, 255}, kGem{110, 220, 255, 255}, kLimit{255, 120, 200, 255};
    auto coinIcon = [&](float x, float y, float r) {
        DrawCircleV({x * K(), y * K()}, r * K(), kCoin);
        DrawCircleV({x * K(), y * K()}, r * 0.6f * K(), {200, 150, 40, 255});
    };
    auto gemIcon = [&](float x, float y, float r) { Hud::poly({x * K(), y * K()}, 4, r * K(), 0, kGem); };
    auto tell = [&](const std::string& t) { note = t; noteAt = GetTime(); };
    while (!closing()) {
        if (IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_Q)) { tab = (tab + 1) % TABS; sel = 0; scrollRow = 0; }
        std::vector<int> items;  // shop items (-1: the default), or parts
        if (tab == TAB_PARTS) {
            for (int i = 0; i < kSuitPartCount; ++i) items.push_back(i);
        } else if (tab == TAB_EXTRAS) {
            items.push_back(0);  // the streak shield
        } else if (tab == TAB_EMOTES) {
            for (int i = 0; i < kMaxEmotes; ++i) items.push_back(i);  // your emote slots
        } else if (tab == TAB_BODY) {
            items.push_back(0);  // the Body maker
        } else if (tab == TAB_MODELS) {  // a new body model, a new gun model, then the ones you made
            int made = int(madeModels().size());
            for (int i = 0; i < 2 + made; ++i) items.push_back(i);
        } else if (tab == TAB_GUNLOOKS) {  // your looks, and an empty card to make one
            int have = int(prof.gunLooks().size());
            for (int i = 0; i < std::min(kMaxGunLooks, have + 1); ++i) items.push_back(i);
        } else if (tab == TAB_WORKSHOP) {
            for (int i = 0; i < 4; ++i) items.push_back(i);  // make a gun, a suit, a skin; the add-on packs
            for (size_t i = 0; i < addonItems().size(); ++i)
                if (addonItems()[i]->workshop) items.push_back(kAddonBase + int(i));  // what you made
        } else {
            if (tab != TAB_MAPS) items.push_back(-1);  // maps have no default card
            for (int i = 0; i < kShopCount; ++i) if (kShop[i].kind == kindOf[tab]) items.push_back(i);
            for (size_t i = 0; i < addonItems().size(); ++i)
                if (addonItems()[i]->item.kind == kindOf[tab]) items.push_back(kAddonBase + int(i));
        }
        int n = int(items.size());
        const int cols = tab == TAB_PARTS || tab == TAB_EXTRAS || tab == TAB_WORKSHOP || tab == TAB_BODY || tab == TAB_GUNLOOKS || tab == TAB_MODELS ? 3 : 6;
        sel = std::clamp(sel, 0, n - 1);
        bool act = false;
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) break;
        if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) sel = std::min(n - 1, sel + 1);
        if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) sel = std::max(0, sel - 1);
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = std::min(n - 1, sel + cols);
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = std::max(0, sel - cols);
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE)) act = true;

        gBack->draw();
        rect(0, 0, RW(), 1080, {5, 3, 8, 150});
        gfx.text(tr("SHOP"), 90, 110, 56, kGold, true);
        // balances: MarsCoin and MarsGems
        {
            bool inf = prof.unlimited();
            std::string c = inf ? "\xE2\x88\x9E" : std::to_string(prof.coins()), g = inf ? "\xE2\x88\x9E" : std::to_string(prof.gems());
            float gx = RW() - 110 - gfx.textWidth(g, 36, true);
            gemIcon(gx - 28, 136, 16);
            gfx.text(g, gx, 116, 36, kGem, true);
            float cx = gx - 90 - gfx.textWidth(c, 36, true);
            coinIcon(cx - 28, 136, 16);
            gfx.text(c, cx, 116, 36, kGold, true);
            gfx.text(tr("MarsCoin"), cx - 52 - gfx.textWidth(tr("MarsCoin"), 20), 128, 20, kDim);
            gfx.text(tr("MarsGems"), gx + gfx.textWidth(g, 36, true) - gfx.textWidth(tr("MarsGems"), 18), 160, 18, kDim);
        }
        // tabs
        const char* tabs[TABS] = {"Suits", "Weapons", "Pistols", "Weapon skins", "Emotes", "Body", "Gun looks", "Models", "Maps", "Parts", "Extras", "Workshop"};
        const int tabWas = tab;
        float tx = 90, tfs = 26;
        {  // smaller when they would not fit
            float all = 0;
            for (int t = 0; t < TABS; ++t) all += gfx.textWidth(tr(tabs[t]), 26, true) + 58;
            if (all > RW() - 150) tfs = std::max(16.0f, 26 * (RW() - 150 - TABS * 58) / (all - TABS * 58));
        }
        for (int t = 0; t < TABS; ++t) {
            std::string label = tr(tabs[t]);
            float w = gfx.textWidth(label, tfs, true) + 46;
            bool on = t == tab;
            if (mouseIn(tx, 200, w, 50) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !on) { tab = t; sel = 0; }
            Hud::slant(tx, 200, w, 50, on ? Color{255, 210, 90, 220} : Color{20, 16, 24, 200}, 12);
            gfx.text(label, tx + 23, 225 - tfs / 2, tfs, on ? Color{20, 14, 10, 255} : kText, true);
            tx += w + 12;
        }
        if (tab != tabWas) {  // clicked another tab: this frame's cards are the old tab's, so start over
            scrollRow = 0;
            EndDrawing();
            continue;
        }

        const float x0 = 90, y0 = 290, gap = 18;
        const float cwd = cols == 3 ? 400 : 282, ch = cols == 3 ? 150 : 200;
        // Only the rows that fit above the footer show; the grid scrolls to keep
        // the chosen card in view, and the mouse wheel scrolls it too.
        const int rows = (n + cols - 1) / cols, shownRows = std::max(1, int((950 - y0 + gap) / (ch + gap)));
        const int maxScroll = std::max(0, rows - shownRows);
        static int lastSel = -1;
        if (sel != lastSel) {
            if (sel / cols < scrollRow) scrollRow = sel / cols;
            if (sel / cols >= scrollRow + shownRows) scrollRow = sel / cols - shownRows + 1;
            lastSel = sel;
        }
        float wheel = GetMouseWheelMove();
        if (wheel != 0) scrollRow -= wheel > 0 ? 1 : -1;
        scrollRow = std::clamp(scrollRow, 0, maxScroll);
        std::string wearing = tab == TAB_SUITS ? prof.skin() : tab == TAB_WEAPONS ? prof.weapon() : tab == TAB_PISTOLS ? prof.secondary() : prof.gunskin();
        wearing = prof.ifOwned(wearing);
        auto wornNow = [&](const std::string& id) {  // the Workshop tab shows every kind
            return tab != TAB_WORKSHOP ? id == wearing : !id.empty() && (id == prof.skin() || id == prof.weapon() || id == prof.secondary() || id == prof.gunskin());
        };
        std::string hint;
        std::vector<std::string> mine = tab == TAB_EMOTES ? prof.emotes() : std::vector<std::string>();  // the emote slots
        for (int i = 0; i < n; ++i) {
            int row = i / cols - scrollRow;
            if (row < 0 || row >= shownRows) continue;
            float x = x0 + (i % cols) * (cwd + gap), y = y0 + row * (ch + gap);
            bool hover = mouseIn(x, y, cwd, ch);
            if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) sel = i;
            if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { sel = i; act = true; }
            bool onSel = i == sel;
            rect(x, y, cwd, ch, onSel ? Color{40, 30, 26, 235} : Color{14, 11, 16, 215});
            if (tab == TAB_PARTS) {
                const SuitPart& part = kSuitParts[items[size_t(i)]];
                bool shown = !(prof.hidden() & part.bit);
                frame(x, y, cwd, ch, onSel ? kGold : Color{70, 60, 70, 255}, onSel ? 3 : 1.5f);
                gfx.text(tr(part.name), x + 22, y + 20, fitSize(tr(part.name), 30, cwd - 150, true), kText, true);
                if (part.note[0]) gfx.text(tr(part.note), x + 22, y + 66, fitSize(tr(part.note), 22, cwd - 44), kDim);
                float sx = x + cwd - 112, sy = y + 22;
                DrawRectangleRounded({sx * K(), sy * K(), 86 * K(), 40 * K()}, 1, 12, shown ? Color{70, 160, 80, 255} : Color{60, 56, 64, 255});
                DrawCircleV({(sx + (shown ? 66 : 20)) * K(), (sy + 20) * K()}, 16 * K(), {240, 240, 240, 255});
                gfx.text(tr(shown ? "ON" : "OFF"), x + 22, y + ch - 44, 24, shown ? kGreen : kDim, true);
                if (onSel) hint = tr(shown ? "Enter: switch it off" : "Enter: switch it on");
                if (onSel && act) {
                    prof.pending.hidden = prof.hidden() ^ part.bit;
                    prof.save();
                }
                continue;
            }
            if (tab == TAB_WORKSHOP && items[size_t(i)] < kAddonBase) {  // the makers, and the add-on packs
                int k = items[size_t(i)];
                frame(x, y, cwd, ch, onSel ? kGold : Color{70, 60, 70, 255}, onSel ? 3 : 1.5f);
                if (k < 3) {
                    const char* title[] = {"Make a gun", "Make a suit", "Make a weapon skin"};
                    const char* sub[] = {"trade power for speed, aim for ammo", "any design, your colours, your visor", "colours and glow for every gun you hold"};
                    int fee = k == 0 ? kWorkshopGunFee : k == 1 ? kWorkshopSuitFee : kWorkshopSkinFee;
                    gfx.text(tr(title[k]), x + 22, y + 18, 28, kText, true);
                    gfx.text(tr(sub[k]), x + 22, y + 56, fitSize(tr(sub[k]), 18, cwd - 44), kDim);
                    if (k == 1) {
                        ShopItem demo{"demo", "", 0, SHOP_SUIT, 150, 90, 220, 0.6f, -1, STYLE_ARMOR, 240, 190, 80, 255, 90, 255, 240};
                        suitIcon(x + cwd - 46, y + 116, 30, &demo);
                    } else {
                        gunPicture(x + cwd - 150, y + 96, 1.0f, k == 2 ? Color{40, 190, 190, 255} : Color{105, 106, 112, 255}, k == 2 ? Color{240, 110, 190, 255} : Color{240, 140, 40, 255}, false);
                    }
                    coinIcon(x + 32, y + 116, 11);
                    gfx.text(std::to_string(fee), x + 50, y + 102, 24, prof.coins() >= fee || prof.unlimited() ? kGold : Color{200, 90, 80, 255}, true);
                    if (onSel) hint = tr("Enter: open the maker");
                    if (onSel && act) {
                        std::string id = workshopMaker(prof, k == 0 ? SHOP_WEAPON : k == 1 ? SHOP_SUIT : SHOP_GUNSKIN);
                        if (!id.empty()) tell(trf("Made {0}! You have it on now.", {addonItem(id) ? addonItem(id)->name : std::string("")}));
                        EnableCursor();
                        freshFrame();
                    }
                } else {
                    gfx.text(tr("Add-on packs"), x + 22, y + 18, 28, kText, true);
                    int packs = addonPackCount();
                    gfx.text(trf("{0} loaded, {1} items", {std::to_string(packs), std::to_string(addonItems().size())}), x + 22, y + 58, 20, kDim);
                    const auto& probs = addonProblems();
                    if (!probs.empty()) gfx.text(trf("{0} problems (see the log)", {std::to_string(probs.size())}), x + 22, y + 86, 18, Color{230, 140, 90, 255});
                    gfx.text(tr("Enter: look for new packs"), x + 22, y + ch - 36, 18, kDim);
                    if (onSel) hint = trf("Put packs in {0}", {addonFolders()[0]});
                    if (onSel && act) {
                        loadAddons(addonFolders());
                        for (const auto& pr : addonProblems()) TraceLog(LOG_WARNING, "add-on: %s", pr.c_str());
                        tell(trf("{0} add-on packs, {1} items", {std::to_string(addonPackCount()), std::to_string(addonItems().size())}));
                    }
                }
                continue;
            }
            if (tab == TAB_EXTRAS) {  // streak shields
                long have = prof.shieldsNow();
                frame(x, y, cwd, ch, onSel ? kGold : Color{70, 60, 70, 255}, onSel ? 3 : 1.5f);
                gfx.text(tr("Streak shield"), x + 22, y + 18, 28, kText, true);
                gfx.text(tr("saves your daily streak when you miss a day"), x + 22, y + 58, 18, kDim);
                for (int k = 0; k < Profile::kMaxShields; ++k) {
                    Vector2 c{(x + 36 + k * 34) * K(), (y + 112) * K()};
                    if (k < have) Hud::poly(c, 6, 13 * K(), 30, {110, 200, 255, 255});
                    else DrawCircleLinesV(c, 12 * K(), fade(kDim, 0.6f));
                }
                if (have < Profile::kMaxShields) {
                    coinIcon(x + 190, y + 112, 11);
                    gfx.text(std::to_string(Profile::kShieldPrice), x + 208, y + 98, 26, prof.coins() >= Profile::kShieldPrice ? kGold : Color{200, 90, 80, 255}, true);
                } else {
                    gfx.text(tr("FULL"), x + 190, y + 100, 22, kGreen, true);
                }
                if (onSel) {
                    hint = have < Profile::kMaxShields ? trf("Enter: buy for {0} MarsCoin", {std::to_string(Profile::kShieldPrice)}) : "";
                    if (act && have < Profile::kMaxShields) {
                        if (prof.coins() < Profile::kShieldPrice) tell(trf("You need {0} more MarsCoin. Earn them by playing.", {std::to_string(Profile::kShieldPrice - prof.coins())}));
                        else {
                            if (!prof.unlimited()) prof.pending.spent += Profile::kShieldPrice;
                            prof.pending.shields = have + 1;
                            prof.save();
                            tell(tr("Bought a streak shield!"));
                        }
                    }
                }
                continue;
            }
            if (tab == TAB_BODY) {  // the Body maker
                frame(x, y, cwd, ch, onSel ? kGold : Color{70, 60, 70, 255}, onSel ? 3 : 1.5f);
                gfx.text(tr("Make your body"), x + 22, y + 18, 28, kText, true);
                gfx.text(tr("shape, helmet, parts, your walk, or your own 3D model"), x + 22, y + 58,
                         fitSize(tr("shape, helmet, parts, your walk, or your own 3D model"), 18, cwd - 44), kDim);
                const CustomBody* now = bodyFor(prof.body());
                gfx.text(now ? (now->model.empty() ? tr("You have a custom body") : tr("You wear your own model")) : tr("The plain astronaut"), x + 22, y + 100,
                         20, now ? kGreen : kDim, true);
                if (onSel) {
                    hint = tr("Enter: open the Body maker");
                    if (act) {
                        bodyMaker(prof);
                        EnableCursor();
                        freshFrame();
                        gBack->start = true;
                    }
                }
                continue;
            }
            if (tab == TAB_MODELS) {  // the Model editor: new ones, and the models you made
                int k = items[size_t(i)];
                auto made = madeModels();
                const MadeModel* mm = k >= 2 && size_t(k - 2) < made.size() ? &made[size_t(k - 2)] : nullptr;
                frame(x, y, cwd, ch, onSel ? kGold : mm ? kGreen : Color{70, 60, 70, 255}, onSel ? 3 : 1.5f);
                if (!mm) {
                    gfx.textCentered("+", x + 50, y + 34, 64, fade(kDim, 0.7f), true);
                    std::string t = k == 0 ? tr("New body model") : tr("New gun model");
                    gfx.text(t, x + 100, y + 30, fitSize(t, 26, cwd - 120, true), kText, true);
                    std::string d = k == 0 ? tr("pieces named head, arm_l... move with you") : tr("a piece named mag moves in a reload");
                    gfx.text(d, x + 22, y + ch - 46, fitSize(d, 18, cwd - 44), kDim);
                } else {
                    gfx.text(mm->name, x + 22, y + 16, fitSize(mm->name, 26, cwd - 44, true), kText, true);
                    gfx.text(mm->kind == EDIT_GUN ? tr("a gun model") : tr("a body model"), x + 22, y + 54, 18, kDim);
                    bool worn = false;
                    if (const CustomBody* bd = bodyFor(prof.body())) worn |= bd->model == mm->hash;
                    for (auto& l : prof.gunLooks()) if (const GunLook* gl = gunLookFor(l)) worn |= gl->model == mm->hash;
                    if (worn) gfx.text(tr("in use"), x + 22, y + ch - 36, 18, kGreen, true);
                }
                if (onSel) {
                    hint = mm ? tr("Enter: edit, wear, export or remove it") : tr("Enter: open the Model editor (free)");
                    if (act) {
                        std::string err;
                        if (!mm) {
                            int kind = k == 0 ? EDIT_BODY : EDIT_GUN;
                            std::string h = editModelFor(prof, kind, "", err);
                            if (!h.empty()) tell(kind == EDIT_BODY ? tr("Saved. Wear it from here, or in the Body maker.") : tr("Saved. Put it on a gun look from here."));
                        } else {
                            MadeModel cur = *mm;
                            std::vector<std::string> opts = {tr("Edit it"), cur.kind == EDIT_GUN ? tr("Put it on a gun look") : tr("Wear it"),
                                                             tr("Export it as .glb (for Blender)"), tr("Remove it from this list"), tr("Back")};
                            int c = Menu::choose(cur.name, opts);
                            if (c == 0) {
                                std::string h = editModelFor(prof, cur.kind, cur.hash, err);
                                if (!err.empty()) tell(trf("Could not open it: {0}", {err}));
                                else if (!h.empty()) {  // whatever wore the old one wears the new one
                                    CustomBody bd;
                                    if (const CustomBody* now = bodyFor(prof.body())) bd = *now;
                                    if (bd.model == cur.hash) bd.model = h, prof.setBody(encodeBody(bd));
                                    auto looks = prof.gunLooks();
                                    bool any = false;
                                    for (auto& l : looks) {
                                        GunLook g;
                                        if (decodeGunLook(l, g) && g.model == cur.hash) g.model = h, l = encodeGunLook(g), any = true;
                                    }
                                    if (any) prof.setGunLooks(looks);
                                    tell(tr("Saved."));
                                }
                            } else if (c == 1 && cur.kind == EDIT_BODY) {
                                CustomBody bd;
                                if (const CustomBody* now = bodyFor(prof.body())) bd = *now;
                                bd.model = cur.hash, bd.modelTurn = 0;
                                prof.setBody(encodeBody(bd));
                                tell(tr("You wear it now. Everyone in your games sees it."));
                            } else if (c == 1) {
                                auto looks = prof.gunLooks();
                                std::vector<std::string> names;
                                for (auto& l : looks) { const GunLook* g = gunLookFor(l); names.push_back(g ? g->name : l); }
                                if (int(looks.size()) < kMaxGunLooks) names.push_back(tr("A new gun look"));
                                int s = Menu::choose(tr("Which gun look?"), names);
                                if (s >= 0) {
                                    GunLook g;
                                    if (s < int(looks.size())) decodeGunLook(looks[size_t(s)], g);
                                    else g.name = cur.name, g.gun = -1;
                                    g.model = cur.hash, g.modelTurn = 0;
                                    if (s < int(looks.size())) looks[size_t(s)] = encodeGunLook(g);
                                    else looks.push_back(encodeGunLook(g));
                                    prof.setGunLooks(looks);
                                    tell(trf("{0} wears it now.", {g.name}));
                                }
                            } else if (c == 2) {
#if defined(__EMSCRIPTEN__)
                                tell(tr("Exporting is in the desktop game."));
#else
                                std::string ext, bytes;
                                readModel(cur.hash, ext, bytes);
                                const char* home = std::getenv("USERPROFILE");
                                if (!home) home = std::getenv("HOME");
                                std::string file;
                                for (char ch2 : cur.name) file += std::isalnum((unsigned char)ch2) ? ch2 : '_';
                                std::string path = std::string(home ? home : ".") + "/" + (file.empty() ? "model" : file) + "." + ext;
                                if (Menu::ask(tr("Save the .glb file as"), path, false, 400) && !path.empty()) {
                                    std::ofstream f(path, std::ios::binary | std::ios::trunc);
                                    f.write(bytes.data(), std::streamsize(bytes.size()));
                                    tell(f ? trf("Saved {0}: open it in Blender with File > Import > glTF.", {path}) : std::string(tr("Could not write that file.")));
                                }
#endif
                            } else if (c == 3) {
                                forgetMadeModel(cur.hash);
                                tell(tr("Removed from the list. Anything wearing it still has it."));
                            }
                        }
                        EnableCursor();
                        freshFrame();
                        gBack->start = true;
                    }
                }
                continue;
            }
            if (tab == TAB_GUNLOOKS) {  // a gun look: how a gun looks and sounds
                int slot = items[size_t(i)];
                auto looks = prof.gunLooks();
                const GunLook* gl = slot < int(looks.size()) ? gunLookFor(looks[size_t(slot)]) : nullptr;
                frame(x, y, cwd, ch, onSel ? kGold : gl ? kGreen : Color{70, 60, 70, 255}, onSel ? 3 : 1.5f);
                if (gl) {
                    gfx.text(gl->name, x + 22, y + 16, fitSize(gl->name, 26, cwd - 44, true), kText, true);
                    std::string forGun = gl->gun < 0 ? tr("for every gun") : trf("for the {0}", {tr(kGuns[gl->gun].name)});
                    gfx.text(forGun, x + 22, y + 54, fitSize(forGun, 18, cwd - 44), kDim);
                    Color c1{gl->main[0], gl->main[1], gl->main[2], 255}, c2{gl->light[0], gl->light[1], gl->light[2], 255};
                    gunPicture(x + cwd - 150, y + 96, 1.0f, c1, c2, false);
                    int anims = 0;
                    for (auto& a : gl->anim) anims += !a.empty();
                    std::string what = gl->model.empty() ? tr("parts kit") : tr("own model");
                    if (anims) what += ", " + trf("{0} animations", {std::to_string(anims)});
                    gfx.text(what, x + 22, y + ch - 36, 17, Color{150, 200, 255, 255});
                } else {
                    gfx.textCentered("+", x + cwd / 2, y + 30, 64, fade(kDim, 0.7f), true);
                    gfx.textCentered(tr("Make a gun look"), x + cwd / 2, y + ch - 46, 20, kDim, true);
                }
                if (onSel) {
                    hint = gl ? tr("Enter: change it") : tr("Enter: make a gun look (free)");
                    if (act) {
                        gunMaker(prof, slot);
                        EnableCursor();
                        freshFrame();
                        gBack->start = true;
                    }
                }
                continue;
            }
            if (tab == TAB_EMOTES) {  // an emote slot: make your own (hold H in a game to use them)
                int slot = items[size_t(i)];
                const CustomEmote* em = emoteFor(mine[size_t(slot)]);
                frame(x, y, cwd, ch, onSel ? kGold : em ? kGreen : Color{70, 60, 70, 255}, onSel ? 3 : 1.5f);
                gfx.text(std::to_string(slot + 1), x + 14, y + 10, 20, kDim, true);
                if (em) {
                    gfx.textCentered(em->text, x + cwd / 2, y + 14, fitSize(em->text, 22, cwd - 60, true), kText, true);
                    float fx = x + cwd / 2, fy = y + 108, sc = 600;
                    DrawCircleV({fx * K(), fy * K()}, 58 * K(), {16, 20, 30, 255});
                    faceDots(em->face[emoteFaceAt(*em, float(GetTime()))], {em->color[0], em->color[1], em->color[2], 255},
                             [&](float u, float v, float d, Color col) {
                                 DrawCircleV({(fx - u * sc) * K(), (fy - v * sc) * K()}, std::max(1.0f, d * sc * 0.5f * K()), col);
                             });
                } else {
                    gfx.textCentered("+", x + cwd / 2, y + 56, 64, fade(kDim, 0.7f), true);
                    gfx.textCentered(tr("Empty"), x + cwd / 2, y + ch - 46, 20, kDim, true);
                }
                if (onSel) {
                    hint = em ? tr("Enter: change it") : tr("Enter: make an emote");
                    if (act) {
                        emoteMaker(prof, slot);
                        mine = prof.emotes();
                        EnableCursor();
                        freshFrame();
                        gBack->start = true;
                    }
                }
                continue;
            }
            if (tab == TAB_MAPS) {  // a place on Mars: buy it once, then pick it under "Where on Mars?"
                const ShopItem* mp = itemAt(items[size_t(i)]);
                if (!mp || mp->kind != SHOP_MAP) continue;
                const ShopItem& m = *mp;
                const SiteStyle& site = kSites[std::clamp(m.gun, 0, kSiteCount - 1)];
                bool have = prof.owns(m.id);
                frame(x, y, cwd, ch, onSel ? kGold : have ? kGreen : Color{70, 60, 70, 255}, onSel ? 3 : 1.5f);
                std::string name = tr(m.name);
                gfx.text(name, x + 18, y + 14, fitSize(name, 24, cwd - 36, true), kText, true);
                float px = x + 70, py = y + 108, pr = 44;  // a little globe of the place
                DrawCircleV({px * K(), py * K()}, pr * K(), {m.r, m.g, m.b, 255});
                DrawCircleV({(px - pr * 0.3f) * K(), (py - pr * 0.3f) * K()}, pr * 0.45f * K(), fade(WHITE, 0.12f));
                for (int c = 0; c < 4; ++c)  // craters
                    DrawCircleLinesV({(px + std::cos(c * 2.1f + m.gun) * pr * 0.5f) * K(), (py + std::sin(c * 2.7f + m.gun) * pr * 0.45f) * K()},
                                     pr * (0.12f + 0.05f * (c % 2)) * K(), fade(BLACK, 0.35f));
                if (site.ice) DrawCircleV({px * K(), (py - pr * 0.6f) * K()}, pr * 0.38f * K(), {240, 245, 255, 230});  // ice cap
                if (site.city)  // a city: a skyline in front of the globe, with lit windows
                    for (int b = 0; b < 7; ++b) {
                        float bw = pr * 0.2f, bh = pr * (0.35f + 0.5f * float((b * 37 + m.gun * 11) % 7) / 6), bx = px - pr * 0.75f + b * bw * 1.08f;
                        DrawRectangleRec({bx * K(), (py + pr * 0.55f - bh) * K(), bw * K(), bh * K()}, {40, 44, 58, 255});
                        for (float wy = py + pr * 0.55f - bh + 4; wy < py + pr * 0.5f; wy += 6)
                            if ((int(wy) + b) % 3) DrawRectangleRec({(bx + 2) * K(), wy * K(), (bw - 4) * K(), 2 * K()}, {255, 210, 140, 230});
                    }
                float tx2 = x + 132;
                if (have) {
                    gfx.text(tr("OWNED"), tx2, y + 70, 20, kGreen, true);
                } else {
                    coinIcon(tx2 + 10, y + 84, 11);
                    gfx.text(std::to_string(m.price), tx2 + 26, y + 70, 26, prof.coins() >= m.price ? kGold : Color{200, 90, 80, 255}, true);
                }
                std::string blurb = tr(site.blurb);
                gfx.text(blurb, x + 128, y + 116, fitSize(blurb, 15, cwd - 140), kDim);
                if (onSel) {
                    hint = have ? tr("Yours: pick it under \"Where on Mars?\"") : trf("Enter: buy for {0} MarsCoin", {std::to_string(m.price)});
                    if (act && !have) {
                        if (prof.guest) tell(tr("Log in to buy maps."));
                        else if (prof.coins() < m.price) tell(trf("You need {0} more MarsCoin. Earn them by playing.", {std::to_string(m.price - prof.coins())}));
                        else {
                            if (!prof.unlimited()) prof.pending.spent += m.price;
                            prof.pending.owned.insert(m.id);
                            prof.save();
                            tell(trf("Bought {0}!", {name}));
                        }
                    }
                }
                continue;
            }
            const ShopItem* it = itemAt(items[size_t(i)]);
            const AddonItem* ad = addonAt(items[size_t(i)]);
            std::string id = it ? it->id : "";
            bool owned = !it || prof.owns(id), worn = wornNow(id);
            bool limited = it && it->limited != LIMIT_NONE;
            frame(x, y, cwd, ch, worn ? kGreen : onSel ? kGold : limited ? fade(kLimit, 0.7f) : Color{70, 60, 70, 255}, onSel || worn ? 3 : 1.5f);
            std::string name = it ? std::string(tr(it->name))
                                  : std::string(tr(tab == TAB_SUITS ? "Plain suit" : tab == TAB_WEAPONS ? "Bob Gun" : tab == TAB_PISTOLS ? "No pistol" : "No skin"));
            gfx.text(name, x + 18, y + 14, fitSize(name, 24, cwd - 36, true), kText, true);
            float tx2 = x + 150;
            if (tab == TAB_SUITS || (it && it->kind == SHOP_SUIT)) {
                suitIcon(x + 74, y + 104, 58, it, prof.hidden());
                if (it && it->style != STYLE_PLAIN && !limited) gfx.text(tr("DESIGN"), tx2, y + 150, 18, Color{150, 190, 255, 255}, true);
            } else {
                int g = it && it->gun >= 0 ? it->gun : tab == TAB_PISTOLS ? GUN_SIDEARM : GUN_REGOLITH;
                if (!it && tab == TAB_WEAPONS) g = GUN_BOB;
                GunInfo gi = kGuns[g];
                if (ad && (tab == TAB_WEAPONS || tab == TAB_PISTOLS || tab == TAB_WORKSHOP) && it->kind != SHOP_SUIT && it->kind != SHOP_GUNSKIN) {
                    CustomGun cg;  // an add-on gun: shaped like what it was made from
                    if (decode(ad->recipe, cg)) gi = buildGun(cg), g = cg.base;
                }
                Color gc{gi.r, gi.g, gi.b, 255}, body{105, 106, 112, 255};
                if (tab == TAB_SKINS || (it && it->kind == SHOP_GUNSKIN)) {
                    gc = it ? Color{it->ar, it->ag, it->ab, 255} : gc;
                    body = it ? Color{it->r, it->g, it->b, 255} : body;
                }
                bool small = isSecondary(g);
                float L = small ? 64 : 96;
                rect(x + 20, y + 66, L, 26, body);
                rect(x + 20, y + 70, L * 0.6f, 8, gc);
                rect(x + 20, y + 88, 24, small ? 34 : 40, fade(body, 0.85f));
                rect(x + 20 + L, y + 72, small ? 12 : 20, 12, gc);
                if (it && tab != TAB_SKINS && it->kind != SHOP_GUNSKIN) {
                    std::string dmg = std::to_string(gi.damage) + " " + tr("damage");
                    gfx.text(dmg, x + 20, y + 150, 20, kDim);
                } else if (!it && tab == TAB_PISTOLS) {
                    gfx.text(tr("Q swaps to a pistol"), x + 20, y + 150, 18, kDim);
                }
            }
            if (ad) {  // where it comes from
                std::string from = ad->workshop ? std::string(tr("WORKSHOP")) : tr("ADD-ON") + std::string(": ") + ad->pack;
                gfx.text(from, x + 18, y + ch - 28, fitSize(from, 16, cwd - 36, true), Color{255, 170, 90, 255}, true);
            }
            if (limited)
                gfx.text(tr(it->limited == LIMIT_OWNER ? "OWNER ONLY" : it->limited == LIMIT_EARLY ? "EARLY ACCESS" : "UNRELEASED"), x + 18, y + ch - 28, 16,
                         it->limited == LIMIT_EARLY ? Color{120, 220, 255, 255} : kLimit, true);
            long left = it ? prof.rentLeft(id) : 0;
            if (worn) gfx.text(tr("EQUIPPED"), tx2, y + 70, 20, kGreen, true);
            else if (owned) gfx.text(tr("OWNED"), tx2, y + 70, 20, kDim, true);
            else if (limited) {
                gemIcon(tx2 + 10, y + 84, 11);
                gfx.text(trf("{0} / day", {std::to_string(1)}), tx2 + 26, y + 72, 22, prof.gems() >= 1 ? kGem : Color{200, 90, 80, 255}, true);
            } else {
                coinIcon(tx2 + 10, y + 84, 11);
                gfx.text(std::to_string(it->price), tx2 + 26, y + 70, 26, prof.coins() >= it->price ? kGold : Color{200, 90, 80, 255}, true);
            }
            if (left > 0 && !prof.unlimited())
                gfx.text(trf("{0}h left", {std::to_string((left + 3599) / 3600)}), tx2, y + 100, 18, kGem, true);
            if (!onSel) continue;
            if (ad && ad->workshop && IsKeyPressed(KEY_DELETE)) {  // throw away something you made
                if (removeWorkshopItem(ad->id)) tell(trf("{0} is gone", {name}));
                break;  // the list changed
            }
            hint = worn ? (ad && ad->workshop ? std::string(tr("Delete: throw it away")) : std::string())
                 : owned ? tr(it && it->kind == SHOP_SUIT ? "Enter: wear it" : it && it->kind == SHOP_GUNSKIN ? "Enter: use it" : tab == TAB_SUITS ? "Enter: wear it" : tab == TAB_SKINS ? "Enter: use it" : "Enter: start with it")
                         : limited ? tr("Enter: own it for a day for 1 MarsGem")
                                   : trf("Enter: buy for {0} MarsCoin", {std::to_string(it->price)});
            if (ad && ad->workshop && !worn) hint += std::string("  -  ") + tr("Delete: throw it away");
            if (!act) continue;
            const int kindNow = it ? it->kind : kindOf[tab];
            std::string& choice = kindNow == SHOP_SUIT ? prof.pending.skin : kindNow == SHOP_WEAPON ? prof.pending.weapon
                                : kindNow == SHOP_SECONDARY ? prof.pending.secondary : prof.pending.gunskin;
            if (!owned && limited) {
                if (prof.gems() < 1) tell(tr("You need a MarsGem: daily rewards, a 10 knockout streak, or 5 in a row with the Bob Gun."));
                else {
                    prof.pending.gemsSpent += 1;
                    prof.pending.rentals.insert(id + "@" + std::to_string(long(std::time(nullptr)) + 24 * 3600));
                    choice = id;
                    prof.save();
                    tell(trf("{0} is yours for a day!", {name}));
                }
            } else if (!owned) {
                if (prof.coins() < it->price) {
                    tell(trf("You need {0} more MarsCoin. Earn them by playing.", {std::to_string(it->price - prof.coins())}));
                } else {
                    if (!prof.unlimited()) prof.pending.spent += it->price;
                    prof.pending.owned.insert(id);
                    choice = id;
                    prof.save();
                    tell(trf("Bought {0}!", {name}));
                }
            } else if (!worn) {
                choice = id.empty() ? "-" : id;
                prof.save();
            }
        }
        if (tab == TAB_PARTS) {  // the suit you wear, as it looks now
            const ShopItem* worn = shopItem(prof.ifOwned(prof.skin()));
            float px = x0 + 3 * (cwd + gap) + 40, pw = RW() - 90 - px;
            rect(px, y0, pw, 660, {14, 11, 16, 215});
            frame(px, y0, pw, 660, {70, 60, 70, 255}, 1.5f);
            suitIcon(px + pw / 2, y0 + 330, 210, worn, prof.hidden());
            std::string wn = worn ? std::string(tr(worn->name)) : std::string(tr("Plain suit"));
            gfx.text(wn, px + 24, y0 + 18, 28, kText, true);
        }
        if (!hint.empty()) {  // under the tabs, right-aligned, shrunk to fit
            float hs = std::clamp(24 * (RW() - 200) / std::max(1.0f, gfx.textWidth(hint, 24)), 14.0f, 22.0f);
            gfx.text(hint, RW() - 110 - gfx.textWidth(hint, hs), 260, hs, kText);
        }
        if (GetTime() - noteAt < 3) {
            float w = gfx.textWidth(note, 28, true) + 60;
            rect(RW() / 2 - w / 2, 1080 - 150, w, 60, {0, 0, 0, 200});
            gfx.text(note, RW() / 2 - w / 2 + 30, 1080 - 136, 28, kGold, true);
        }
        if (maxScroll > 0) {  // more cards above or below: arrows and a scroll bar
            float gx = x0 + cols * (cwd + gap) - gap + 14, gh = shownRows * (ch + gap) - gap;
            rect(gx, y0, 6, gh, {255, 255, 255, 30});
            float bh = gh * shownRows / rows, by = y0 + (gh - bh) * scrollRow / maxScroll;
            rect(gx, by, 6, bh, kGold);
            if (scrollRow < maxScroll) gfx.textCentered(tr("more below"), x0 + (cols * (cwd + gap) - gap) / 2, y0 + gh + 4, 18, kGold, true);
        }
        gfx.text(tab == TAB_PARTS ? tr("Switch parts of your suit off and on: free, and everyone sees it")
                 : tab == TAB_EXTRAS ? tr("Daily reward: log in every day. A missed day uses a streak shield.")
                 : tab == TAB_BODY ? tr("Change your shape, add parts, or wear a model you made in Blender. Everyone in your games sees it.")
                 : tab == TAB_GUNLOOKS ? tr("Free: dress your guns in parts or your own model, with their own sound and animations.")
                 : tab == TAB_MODELS ? tr("Free: build bodies and guns in the Model editor, like in Blender. Export them as .glb.")
                 : tab == TAB_EMOTES ? tr("Make your own emotes: poses, a face you draw, and what it says. Everyone in your games sees them.")
                 : tab == TAB_WORKSHOP ? tr("Make your own, or put add-on packs in the addons folder. Friends in your games see them too.")
                                     : tr("MarsCoin: daily rewards, knockouts (more with the Bob Gun), streaks of 5+, matches, wins, discoveries"),
                 90, 1080 - 80, 22, kDim);
        {  // a Back button, for the mouse and touch screens
            std::string b = tr("Back");
            float bw = gfx.textWidth(b, 28, true) + 60, bx = RW() - 90 - bw, by = 1080 - 100;
            bool hover = mouseIn(bx, by, bw, 56);
            rect(bx, by, bw, 56, hover ? Color{60, 44, 30, 230} : Color{14, 11, 16, 215});
            frame(bx, by, bw, 56, hover ? kGold : Color{70, 60, 70, 255});
            gfx.text(b, bx + 30, by + 12, 28, hover ? kGold : kText, true);
            if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { EndDrawing(); break; }
        }
        EndDrawing();
    }
    prof.save();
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

// Linked alts: an alt shares its main's MarsCoin, MarsGems and items.
void linkedAccountsMenu(Profile& prof) {
    for (;;) {
        prof.save();
        std::string main, err;
        std::vector<std::string> alts;
        if (prof.onlineAcct) {
            Menu::busy(tr("Loading..."));
            if (!prof.online.links(main, alts, err)) { Menu::tell(err); return; }
        } else {
            if (const Account* a = prof.store.get(prof.name)) main = a->main;
            if (!main.empty() && !prof.store.get(main)) main.clear();
            alts = prof.store.altsOf(prof.name);
        }
        std::vector<std::string> items, notes;
        std::string title;
        if (!main.empty()) {
            title = trf("{0} is an alt of {1}", {prof.name, main});
            items = {trf("Unlink from {0}", {main}), tr("Back")};
            notes = {tr("the MarsCoin, MarsGems and items stay with the main"), ""};
        } else {
            title = alts.empty() ? trf("Linked accounts: {0}", {prof.name}) : trf("{0} is a main account", {prof.name});
            if (alts.empty()) items.push_back(tr("Make this an alt of my main account")), notes.push_back(tr("they share MarsCoin, MarsGems and items"));
            for (auto& a : alts) items.push_back(trf("Unlink the alt {0}", {a})), notes.push_back(tr("it stops sharing; what it bought stays here"));
            items.push_back(tr("Back")), notes.push_back("");
        }
        int c = Menu::choose(title, items, 0, notes);
        if (c < 0 || c == int(items.size()) - 1) return;
        if (!main.empty()) {  // unlink this alt
            bool ok = prof.onlineAcct ? prof.online.unlink("", err) : prof.store.unlink(prof.name, err);
            if (ok) prof.loadWallet(err);
            Menu::tell(ok ? trf("Unlinked from {0}.", {main}) : err);
            continue;
        }
        if (alts.empty() && c == 0) {
            std::string m, pw;
            if (!Menu::ask(tr("Your main account's name"), m) || m.empty()) continue;
            if (!Menu::ask(trf("{0}'s password", {m}), pw, true)) continue;
            if (Menu::choose(trf("Link {0} to {1}?", {prof.name, m}), {tr("Link them"), tr("Back")}, 0,
                             {trf("{0}'s MarsCoin, MarsGems and items move to {1}, and both use them from now on", {prof.name, m}), ""}) != 0)
                continue;
            bool ok;
            if (prof.onlineAcct) {
                Menu::busy(tr("Linking..."));
                ok = prof.online.linkMain(m, pw, err);
            } else {
                ok = prof.store.link(prof.name, m, pw, err);
            }
            if (ok) prof.loadWallet(err);
            Menu::tell(ok ? trf("Linked: {0} now shares {1}'s MarsCoin, MarsGems and items.", {prof.name, m}) : err);
            continue;
        }
        size_t k = size_t(c) - (alts.empty() ? 1 : 0);
        if (k < alts.size()) {
            bool ok = prof.onlineAcct ? prof.online.unlink(alts[k], err) : prof.store.unlink(alts[k], err);
            Menu::tell(ok ? trf("{0} is not linked any more.", {alts[k]}) : err);
        }
    }
}

bool onlineAccountMenu(Profile& prof) {
    for (;;) {
        bool stay = loginRemembered(prof);
        int c = Menu::choose(trf("Account: {0} (online, {1})", {prof.name, prof.online.serverLabel()}),
                             {tr("My stats"), tr("Change password"), tr("Add stats from this computer"), tr("Log out"), tr("Delete account"),
                              opt("Stay logged in", tr(stay ? "on" : "off")), tr("Export to a file"), tr("Add stats from a file"),
                              tr("Account settings"), tr("Linked accounts"), tr("Back")});
        if (c < 0 || c == 10) return true;
        if (c == 9) { linkedAccountsMenu(prof); continue; }
        if (c == 8) { accountSettings(prof); continue; }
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

// Moves the account on this computer to the online server: makes (or logs in
// to) an online account, adds everything the local one has (stats, coins, what
// was bought in the shop), then switches to it. Returns true once switched.
bool moveToCloud(Profile& prof) {
    OnlineServer server = loadOnlineServer();
    if (!server.on()) {
        Menu::show({tr("No online server is set"), tr("Settings -> Online server: enter your Supabase project's URL first.")});
        return false;
    }
    std::string localName = prof.name, err;
    if (prof.testMode()) {
        Menu::show({tr("Test accounts stay on this computer"), tr("Accounts named test or demo are in test mode: they have everything, so they can't go online.")});
        return false;
    }
    int how = Menu::choose(trf("Move {0} to {1}", {localName, server.label()}),
                           {trf("Make an online account called {0}", {localName}), tr("Add it to an online account I already have"), tr("Back")}, 0,
                           {tr("everything moves: stats, coins, suits and guns"), tr("its stats and coins are added to that account"), ""});
    if (how < 0 || how == 2) return false;
    std::string pw;
    if (!Menu::ask(trf("Password of {0} on this computer", {localName}), pw, true)) return false;
    if (!prof.store.login(localName, pw, err)) { Menu::tell(err); return false; }
    prof.save();
    const Account* a = prof.store.get(localName);
    if (!a) { Menu::tell(tr("Could not read your account.")); return false; }
    Stats carry = a->stats;

    std::string onName = localName, onPw;
    if (how == 0) {
        std::string again;
        if (Menu::choose(tr("Use the same password online?"), {tr("Yes"), tr("No, pick a new one")}) == 0) onPw = pw;
        else {
            if (!Menu::ask(tr("Password (at least 8 characters)"), onPw, true) || !Menu::ask(tr("Type the password again"), again, true)) return false;
            if (onPw != again) { Menu::tell(tr("The passwords did not match.")); return false; }
        }
    } else {
        if (!Menu::ask(tr("Online account name"), onName) || !Menu::ask(tr("Password"), onPw, true)) return false;
    }
    Menu::busy(trf("Connecting to {0}...", {server.label()}));
    Online::Result r = how == 0 ? prof.online.create(server, onName, onPw, err) : prof.online.login(server, onName, onPw, err);
    if (r != Online::OK) {
        if (how == 0 && onPw.size() < 8 && r == Online::REFUSED)
            err += "  " + std::string(tr("Online passwords need at least 8 characters: pick a new one."));
        Menu::tell(err);
        prof.online.logout();
        return false;
    }
    // add the local account to it, once
    std::string lname = a->name;
    for (auto& ch : lname) ch = char(std::tolower((unsigned char)ch));
    std::string mark = prof.online.serverLabel() + "\t" + prof.online.username() + "\t" + lname;
    bool already = false;
    {
        std::ifstream in(importedPath());
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line == mark) already = true;
        }
    }
    if (!already) {
        prof.online.queueStats(carry);
        makeDirs(dataDir());
        std::ofstream(importedPath(), std::ios::app) << mark << "\n";
    }
    bool stay = loginRemembered(prof);
    prof.name = prof.online.displayName();
    prof.guest = false;
    prof.onlineAcct = true;
    prof.pending = Stats();
    prof.walletFor.clear();
    if (stay) rememberLogin(prof);
    Menu::busy(tr("Saving..."));
    std::string werr;
    prof.loadWallet(werr);  // waits for the stats just sent to be counted
    int keep = Menu::choose(trf("{0} is now online. Keep the copy on this computer?", {prof.name}),
                            {tr("Delete it from this computer"), tr("Keep it")}, 0,
                            {tr("it lives on the server now"), tr("as a backup; it won't be added twice")});
    if (keep == 0) {
        if (prof.store.remove(localName, pw, err)) Menu::tell(trf("Moved {0} to {1}.", {localName, prof.online.serverLabel()}));
        else Menu::tell(err);
    } else {
        Menu::tell(trf("Moved {0} to {1}.", {localName, prof.online.serverLabel()}));
    }
    return true;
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
                                                               opt("Stay logged in", tr(stay ? "on" : "off")), tr("Export to a file"),
                                                               tr("Move to the cloud"), tr("Account settings"), tr("Linked accounts"), tr("Back")},
                             0, {"", "", "", "", "", "", tr("keep it on the online server, for every computer"), "",
                                 tr("link alts to a main: they share MarsCoin, MarsGems and items"), ""});
        if (c < 0 || c == 9) return true;
        if (c == 8) { linkedAccountsMenu(prof); continue; }
        if (c == 7) { accountSettings(prof); continue; }
        if (c == 4) { if (stay) forgetLogin(); else rememberLogin(prof); continue; }
        if (c == 5) { exportLocalAccount(prof); continue; }
        if (c == 6) {
            if (moveToCloud(prof)) return true;
            continue;
        }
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
    if (!Menu::ask(tr("Online server: your Supabase project's URL, like https://abcd.supabase.co (empty: off, official: the official one)"), addr, false, 200)) return;
    OnlineServer n = s;
    for (auto& c : addr) c = char(std::tolower((unsigned char)c));
    if (addr == "official") {
        n = officialOnlineServer();
        n.matchHost = s.matchHost;
        addr = n.label();
    }
    std::string err;
    if (!parseServerAddress(addr, n, err)) { Menu::tell(err); return; }
    if (n.on()) {
        std::string key = n.key;
        if (!Menu::ask(tr("The project's publishable key (Supabase: Project Settings -> API Keys)"), key, false, 400)) return;
        n.key.clear();
        for (char c : key) if (!std::isspace((unsigned char)c)) n.key += c;
        if (n.key.empty()) { Menu::tell(tr("The project's key is wrong: use its publishable (anon) key.")); return; }
    }
    std::string match = n.matchHost;
    if (!Menu::ask(tr("Official match servers: the machine running them, like play.example.com (empty: none)"), match, false, 200)) return;
    n.matchHost.clear();
    for (char c : match) if (std::isalnum((unsigned char)c) || c == '.' || c == '-' || c == ':') n.matchHost += c;
    if (n.on()) {
        Menu::busy(trf("Connecting to {0}...", {n.label()}));
        if (!checkOnlineServer(n, err) &&
            Menu::choose(err, {tr("Use it anyway"), tr("Back")}, 1, {tr("for a server that is not running yet"), ""}) != 0)
            return;
    }
    if (!saveOnlineServer(n, err)) { Menu::tell(err); return; }
    Menu::tell(n.on() ? trf("Online accounts now use {0}. Log in to use them.", {n.label()}) : std::string(tr("Online accounts are off.")));
}

// Settings > Controller: the buttons, named for the controller you have.
void controllerScreen() {
    using namespace pad;
    struct Row { int b; const char* play; const char* menus; };
    static const Row kRows[] = {
        {-1, "Left stick: move", "Left stick or D-pad: choose"},
        {-2, "Right stick: look", ""},
        {GAMEPAD_BUTTON_RIGHT_TRIGGER_2, "Fire", ""},
        {GAMEPAD_BUTTON_LEFT_TRIGGER_2, "Wingsuit", ""},
        {GAMEPAD_BUTTON_RIGHT_FACE_DOWN, "Jump and jetpack", "Pick"},
        {GAMEPAD_BUTTON_RIGHT_FACE_RIGHT, "Down and brake", "Back"},
        {GAMEPAD_BUTTON_RIGHT_FACE_LEFT, "Get in and out", ""},
        {GAMEPAD_BUTTON_RIGHT_FACE_UP, "Pistol", "Next tab"},
        {GAMEPAD_BUTTON_LEFT_TRIGGER_1, "Grenade", "Tab left"},
        {GAMEPAD_BUTTON_RIGHT_TRIGGER_1, "Rover bot", "Tab right"},
        {GAMEPAD_BUTTON_RIGHT_THUMB, "Melee", ""},
        {GAMEPAD_BUTTON_LEFT_THUMB, "Camera", ""},
        {GAMEPAD_BUTTON_LEFT_FACE_LEFT, "Previous gun", ""},
        {GAMEPAD_BUTTON_LEFT_FACE_RIGHT, "Next gun", ""},
        {GAMEPAD_BUTTON_LEFT_FACE_UP, "Inspect, or upgrade (Survival)", ""},
        {GAMEPAD_BUTTON_LEFT_FACE_DOWN, "Emotes (hold, aim with the right stick)", ""},
        {GAMEPAD_BUTTON_MIDDLE_LEFT, "Scores (hold)", ""},
        {GAMEPAD_BUTTON_MIDDLE_RIGHT, "Pause", "Back"},
    };
    freshFrame();
    while (!closing()) {
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_ENTER) || (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))) return;
        gBack->draw();
        gfx.text(tr("CONTROLLER"), 90, 70, 50, kGold, true);
        std::string what = connected() ? trf("Connected: {0}", {std::string(GetGamepadName(0) ? GetGamepadName(0) : "")})
                                       : std::string(tr("Plug in an Xbox or PlayStation controller (or pair it by Bluetooth)."));
        gfx.text(what, 90, 132, 22, connected() ? Color{120, 220, 120, 255} : kDim);
        float y = 190;
        gfx.text(tr("Button"), 90, y, 20, kGold, true);
        gfx.text(tr("Playing"), 420, y, 20, kGold, true);
        gfx.text(tr("Menus"), 1100, y, 20, kGold, true);
        y += 40;
        rect(70, y - 12, 1520, 18 * 42 + 16, {8, 6, 12, 225});
        for (const Row& r : kRows) {
            std::string b = r.b == -1 ? std::string(brand() == PLAYSTATION ? "L stick" : "Left stick")
                          : r.b == -2 ? std::string(brand() == PLAYSTATION ? "R stick" : "Right stick")
                                      : std::string(name(r.b));
            rect(80, y - 4, 1500, 38, {20, 16, 24, 255});
            gfx.text(tr(b.c_str()), 90, y, 22, kText, true);
            std::string pl = r.play, mn = r.menus;
            if (r.b < 0) pl = pl.substr(pl.find(':') + 2);
            gfx.text(tr(pl.c_str()), 420, y, 22, kDim);
            if (!mn.empty()) gfx.text(r.b == -1 ? tr("Choose") : tr(mn.c_str()), 1100, y, 22, kDim);
            y += 42;
        }
        gfx.text(tr("Press any button to go back"), 90, 1080 - 60, 20, kDim);
        EndDrawing();
    }
}

void settingsMenu() {
    enum { LANG, GRAPHICS, AUTOQ, CAMFOOT, CAMSPACE, MOUSE, INVERT, FULL, WINBAR, FPS, TOUCH, DOOM, PARADOX, SOUND, SERVER, PAD, COLOUR, MBLUR, BACK };
    int selId = LANG;
    for (;;) {
        std::vector<std::pair<int, std::string>> rows = {
            {LANG, opt("Language", langName(gLang))},
            {GRAPHICS, opt("Graphics", qualityName())},
            {AUTOQ, opt("Auto quality", onOff(settings.autoQuality))},
            {CAMFOOT, opt("Camera on foot", camName(settings.camMode))},
            {CAMSPACE, opt("Camera in space", spaceCamName(settings.spaceCam))},
            {MOUSE, opt("Mouse speed", std::to_string(int(settings.sensitivity * 4000 + 0.5f)))},
            {INVERT, opt("Invert mouse", onOff(settings.invertY))},
            {FULL, opt("Fullscreen", onOff(winbar::fullscreen()))},
            {WINBAR, opt("Window bar", winbar::own ? std::string("Martian Seas") : std::string(tr("System")))},
            {FPS, opt("Show FPS", onOff(settings.showFps))},
            {TOUCH, opt("Touch controls", touch::modeName(touch::mode))},
            {DOOM, opt("Doomsday rocket", tr(settings.doom == 0 ? "never" : settings.doom == 1 ? "sometimes" : "often"))},
            {PARADOX, opt("Time paradoxes", tr(settings.paradox == 0 ? "never" : settings.paradox == 1 ? "sometimes" : "often"))},
            {SOUND, tr("Sound, chat and voice")},
            {SERVER, opt("Online server", [] {
                 OnlineServer o = loadOnlineServer();
                 return o.on() ? o.label() : std::string(tr("off"));
             }())},
            {PAD, tr("Controller")},
            {COLOUR, opt("Colour style", tr(gfx.vivid ? "Vivid" : "Classic"))},
            {MBLUR, opt("Motion blur", onOff(gfx.motionBlur))},
            {BACK, tr("Back")},
        };
        // No multiplayer in the browser demo, and there the page is the window.
        if (kWebDemo || !winbar::kDesktop)
            rows.erase(std::remove_if(rows.begin(), rows.end(), [](const auto& r) {
                           return (kWebDemo && (r.first == SOUND || r.first == SERVER)) || (!winbar::kDesktop && r.first == WINBAR);
                       }), rows.end());
        std::vector<std::string> items;
        int sel = 0;
        for (size_t i = 0; i < rows.size(); ++i) {
            items.push_back(rows[i].second);
            if (rows[i].first == selId) sel = int(i);
        }
        int pick = Menu::choose(tr("Settings"), items, sel);
        if (pick < 0 || pick >= int(rows.size())) return;
        int c = selId = rows[pick].first;
        switch (c) {
            case BACK: return;
            case LANG: languageMenu(); break;
            case GRAPHICS: gfx.ssaa = gfx.ssaa >= Gfx::kMaxQuality - 0.01f ? 0.75f : Gfx::nextQuality(gfx.ssaa, 1); gfx.fancy = true; settings.autoQuality = false; break;
            case AUTOQ: settings.autoQuality = !settings.autoQuality; break;
            case CAMFOOT: settings.camMode = (settings.camMode + 1) % CAM_COUNT; break;
            case CAMSPACE: settings.spaceCam = (settings.spaceCam + 1) % SCAM_COUNT; break;
            case MOUSE: settings.sensitivity = settings.sensitivity >= 0.005f ? 0.00125f : settings.sensitivity + 0.00125f; break;
            case INVERT: settings.invertY = !settings.invertY; break;
            case FULL: winbar::toggleFullscreen(); break;
            case WINBAR: winbar::setOwn(!winbar::own); break;
            case FPS: settings.showFps = !settings.showFps; break;
            case TOUCH: touch::mode = (touch::mode + 1) % touch::MODE_COUNT; break;
            case DOOM: settings.doom = (settings.doom + 1) % 3; break;
            case PARADOX: settings.paradox = (settings.paradox + 1) % 3; break;
            case SOUND: chatAndVoiceMenu(); break;
            case SERVER: onlineServerMenu(); break;
            case PAD: controllerScreen(); break;
            case COLOUR: gfx.vivid = !gfx.vivid; break;
            case MBLUR: gfx.motionBlur = !gfx.motionBlur; break;
        }
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Start screen: the logo and every option on one screen
// ---------------------------------------------------------------------------
enum class Start { FFA, TDM, LMS, GunGame, Hill, Survival, Custom, Host, Join, Mars, Space, Shop, Account, Settings, Language, Quit, Tutorial };

struct StartTile {
    std::string title, sub;
    Start act;
    Color accent;
};

// ---------------------------------------------------------------------------
// Custom modes: the Mode maker. A mode is a built-in battle mode with its
// rules changed, named and kept on this computer (modes.txt in the data folder).
// ---------------------------------------------------------------------------
std::string modesFile() { return dataDir() + "/modes.txt"; }
std::vector<Rules> loadModes() {
    std::vector<Rules> v;
    std::ifstream f(modesFile());
    std::string line;
    while (std::getline(f, line) && v.size() < 40) {
        Rules r;
        if (decodeRules(line, r)) v.push_back(r);
    }
    return v;
}
void saveModes(const std::vector<Rules>& v) {
    std::ofstream f(modesFile(), std::ios::trunc);
    for (const Rules& r : v) f << encodeRules(r) << "\n";
}

// Edits r; true when saved.
bool modeMaker(Rules& r) {
    Rules e = r;
    if (e.name.empty()) e.name = tr("My mode");
    const Mode bases[] = {Mode::FFA, Mode::TDM, Mode::LMS, Mode::GunGame, Mode::Hill};
    static const int targets[] = {0, 5, 10, 15, 20, 30, 50, 75, 100};
    static const int hillSecs[] = {0, 20, 30, 45, 60, 90, 120, 180};
    static const int livesV[] = {0, 1, 2, 3, 5, 10};
    static const int minutesV[] = {0, 2, 3, 5, 8, 10, 15, 20, 30};
    static const int pcts[] = {25, 50, 75, 100, 150, 200};
    static const int grav[] = {20, 40, 60, 80, 100, 130, 160, 200};
    auto nextIn = [](int v, const int* list, int n) {
        for (int i = 0; i < n; ++i) if (list[i] > v) return list[i];
        return list[0];
    };
    std::vector<int> guns;
    for (int g = 0; g < GUN_COUNT; ++g) if (rulesGunAllowed(g)) guns.push_back(g);
    const char* weaponNames[] = {"crates as usual", "everyone has one gun", "Bob Gun only", "fists and grenades"};
    const char* rate[] = {"never", "sometimes", "often"};
    int sel = 0;
    while (!closing()) {
        Mode m = Mode(e.base);
        bool hill = m == Mode::Hill, lms = m == Mode::LMS, gg = m == Mode::GunGame;
        std::string tgt = e.target == 0 ? std::string(tr("the mode's own")) : hill ? std::to_string(e.target) + " s" : std::to_string(e.target);
        std::vector<std::string> items = {
            opt("Name", e.name),
            opt("Based on", modeName(m)),
            opt(hill ? "Seconds on the hill to win" : m == Mode::TDM ? "Team knockouts to win" : "Knockouts to win", gg ? std::string(tr("every gun")) : tgt),
            opt("Lives", !lms ? std::string(tr("only in Last Man Standing")) : e.lives == 0 ? std::string("3") : std::to_string(e.lives)),
            opt("Time limit", e.minutes == 0 ? std::string(tr("the mode's own")) : trf("{0} min", {std::to_string(e.minutes)})),
            opt("Gravity", std::to_string(e.gravity) + "%"),
            opt("Damage", std::to_string(e.damage) + "%"),
            opt("Weapons", gg ? std::string(tr("the gun ladder")) : std::string(tr(weaponNames[e.weapons]))),
            opt("The gun", e.weapons == WEAPONS_ONE ? std::string(tr(kGuns[e.gun].name)) : std::string("-")),
            opt("Grenades", onOff(e.grenades)),
            opt("Health comes back", onOff(e.regen)),
            opt("Time paradoxes", e.paradox < 0 ? std::string(tr("as in Settings")) : std::string(tr(rate[e.paradox]))),
            opt("Doomsday rocket", e.doom < 0 ? std::string(tr("as in Settings")) : std::string(tr(rate[e.doom]))),
            tr("Save"),
            tr("Cancel"),
        };
        int c = Menu::choose(tr("Mode maker"), items, sel);
        if (c < 0 || c == 14) return false;
        sel = c;
        switch (c) {
            case 0: { std::string n = e.name; if (Menu::ask(tr("Name"), n, false, 32)) { n = sanitizeName(n); if (!n.empty() && nameAllowed(n)) e.name = n; } break; }
            case 1: { int i = 0; while (i < 5 && int(bases[i]) != e.base) ++i; e.base = int(bases[(i + 1) % 5]); e.target = 0; break; }
            case 2: e.target = hill ? nextIn(e.target, hillSecs, 8) : nextIn(e.target, targets, 9); break;
            case 3: e.lives = nextIn(e.lives, livesV, 6); break;
            case 4: e.minutes = nextIn(e.minutes, minutesV, 9); break;
            case 5: e.gravity = nextIn(e.gravity, grav, 8); break;
            case 6: e.damage = nextIn(e.damage, pcts, 6); break;
            case 7: e.weapons = (e.weapons + 1) % WEAPONS_COUNT; break;
            case 8: {
                if (e.weapons != WEAPONS_ONE) e.weapons = WEAPONS_ONE;
                std::vector<std::string> names;
                int cur = 0;
                for (size_t i = 0; i < guns.size(); ++i) { names.push_back(tr(kGuns[guns[i]].name)); if (guns[i] == e.gun) cur = int(i); }
                int g = Menu::choose(tr("The gun everyone has"), names, cur);
                if (g >= 0) e.gun = guns[size_t(g)];
                break;
            }
            case 9: e.grenades = !e.grenades; break;
            case 10: e.regen = !e.regen; break;
            case 11: e.paradox = e.paradox >= 2 ? -1 : e.paradox + 1; break;
            case 12: e.doom = e.doom >= 2 ? -1 : e.doom + 1; break;
            case 13: r = e; return true;
        }
    }
    return false;
}

// What the Custom modes tile does: pick a mode, then play it against bots or
// host it. Returns the mode to start (rules in gNextRules) and whether to host.
bool customModesMenu(Rules& out, bool& host) {
    int sel = 0;
    while (!closing()) {
        std::vector<Rules> modes = loadModes();
        std::vector<std::string> items, notes;
        for (const Rules& r : modes) {
            items.push_back(r.name);
            notes.push_back(trf("based on {0}", {modeName(Mode(r.base))}));
        }
        items.push_back(tr("+ Make a new mode"));
        notes.push_back(tr("teams, lives, score, time, weapons, gravity, paradoxes"));
        items.push_back(tr("Back"));
        notes.push_back("");
        int c = Menu::choose(tr("Custom modes"), items, std::min(sel, int(items.size()) - 1), notes);
        if (c < 0 || c == int(items.size()) - 1) return false;
        sel = c;
        if (c == int(modes.size())) {
            Rules r;
            if (modeMaker(r)) {
                if (modes.size() >= 40) { Menu::tell(tr("You have 40 modes. Delete one first.")); continue; }
                modes.push_back(r);
                saveModes(modes);
                sel = int(modes.size()) - 1;
            }
            continue;
        }
        Rules& r = modes[size_t(c)];
        int a = Menu::choose(r.name, {tr("Play against bots"), tr("Host it (friends join)"), tr("Change it"), tr("Delete it"), tr("Back")});
        if (a == 0 || a == 1) { out = r; host = a == 1; return true; }
        if (a == 2 && modeMaker(r)) saveModes(modes);
        if (a == 3) { modes.erase(modes.begin() + c); saveModes(modes); sel = 0; }
    }
    return false;
}

// PROTECTED: shown when the code doesn't match any version the owner signed.
// Returns true once dev mode is on, false to quit.
bool modifiedScreen(Profile& prof) {
    EnableCursor();
    freshFrame();
    gBack->start = true;  // the backdrop without its logo
    struct Restore { ~Restore() { gBack->start = false; } } restore;
    const double t0 = GetTime();
    std::string note;
    double noteAt = -10;
    auto role = [&] { return prof.onlineAcct && !prof.guest ? integrity::devRole(prof.online.username(), prof.ownerAccount) : std::string(); };
    while (!closing()) {
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_Q) || pad::pressed(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT)) return false;
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || pad::pressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN) ||
            (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && mouseIn(112, 836, 560, 60))) {
            if (role().empty()) {  // log in (again) with an account that may
                if (!prof.guest) prof.becomeGuest();
                welcome(prof);
                freshFrame();
            }
            if (!role().empty()) {
                gDevMode = true;
                return true;
            }
            note = prof.guest ? tr("Dev mode needs an online account.")
                              : prof.onlineAcct ? trf("{0} can't turn on dev mode.", {prof.online.username()})
                                                : tr("Dev mode needs an online account: a local account can be made by anyone.");
            noteAt = GetTime();
        }
        float t = float(GetTime() - t0), a = ui::ease(t / 0.5f);
        gBack->draw();
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), {6, 4, 6, 228});
        float W = RW();
        const Color bone{241, 236, 226, 255}, rust{236, 92, 46, 255}, ash{146, 140, 146, 255};
        // hazard stripes along the top
        for (float x = -60 + std::fmod(t * 30, 60.0f); x < W + 60; x += 60) {  // slanted bars, two triangles each
            Vector2 p0{x * K(), 0}, p1{(x + 26) * K(), 0}, p2{(x - 26) * K(), 26 * K()}, p3{x * K(), 26 * K()};
            DrawTriangle(p0, p2, p3, fade(rust, a));
            DrawTriangle(p0, p3, p1, fade(rust, a));
        }
        const float L = 112;
        gfx.textFace(Gfx::FACE_COND_BOLD, tr("TAMPER CHECK FAILED"), L + 4, 150, 26, fade(rust, a), 0.16f);
        gfx.textFace(Gfx::FACE_DISPLAY, tr("HACKED COPY"), L, 190 - (1 - a) * 20, 190, fade(bone, a), 0.01f);
        float y = 450;
        for (const char* line : {"This copy of Martian Seas has been changed. Its code doesn't match any version",
                                 "the owner signed, so it won't run.",
                                 "",
                                 "The owner, developers, testers and admins can turn on dev mode to test it.",
                                 "Even then a changed copy plays bot matches only, and nothing is saved."}) {
            if (*line) gfx.textFace(Gfx::FACE_COND, tr(line), L, y, 34, fade(bone, a * 0.92f));
            y += 46;
        }
        gfx.text(trf("Fingerprint {0}", {integrity::shortFingerprint()}), L, y + 16, 20, fade(ash, a));
        // the two choices
        bool hover = mouseIn(L, 836, 560, 60);
        rect(L, 836, 560, 60, fade(hover ? Color{255, 255, 255, 255} : bone, a));
        rect(L, 836, 6, 60, fade(rust, a));
        gfx.textFace(Gfx::FACE_COND_BOLD, pad::active() ? pad::name(GAMEPAD_BUTTON_RIGHT_FACE_DOWN) : std::string("ENTER"), L + 26, 850, 28,
                     fade(rust, a), 0.06f);
        gfx.textFace(Gfx::FACE_COND_BOLD, tr("Turn on dev mode"), L + 130, 848, 32, fade(Color{14, 12, 16, 255}, a));
        gfx.textFace(Gfx::FACE_COND_BOLD, pad::active() ? pad::name(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT) : std::string("ESC"), L + 600, 850, 28,
                     fade(bone, a), 0.06f);
        gfx.textFace(Gfx::FACE_COND, tr("Quit"), L + 680, 848, 32, fade(ash, a));
        if (GetTime() - noteAt < 5) gfx.textFace(Gfx::FACE_COND, note, L, 920, 28, rust);
        EndDrawing();
    }
    return false;
}

Start startScreen(const Profile& prof, int& sel) {
    std::vector<std::pair<std::string, std::vector<StartTile>>> rows = {
        {tr("BATTLE THE BOTS"),
         {{tr("Free For All"), tr("first to 15 kills"), Start::FFA, {240, 150, 60, 255}},
          {tr("Team Deathmatch"), tr("Ares vs. Olympus, first to 30"), Start::TDM, {230, 90, 70, 255}},
          {tr("Last Man Standing"), tr("3 lives, last one wins"), Start::LMS, {200, 110, 230, 255}},
          {tr("Gun Game"), tr("a new gun every knockout"), Start::GunGame, {120, 210, 140, 255}},
          {tr("King of the Hill"), tr("hold the hill for 45 s"), Start::Hill, {250, 200, 80, 255}}}},
        {tr("MULTIPLAYER"),
         {{tr("Survival"), tr("everyone vs. worlds crashing into Mars"), Start::Survival, {255, 170, 40, 255}},
          {tr("Custom modes"), tr("make your own rules, play or host them"), Start::Custom, {255, 120, 180, 255}},
          {tr("Host a game"), tr("friends join, bots fill the rest"), Start::Host, {120, 190, 235, 255}},
          {tr("Join a game"), tr("connect to a host"), Start::Join, {90, 160, 230, 255}}}},
        {tr("EXPLORE"),
         {{tr("Explore Mars"), tr("landmarks, day and night"), Start::Mars, {230, 120, 60, 255}},
          {tr("Explore Space"), tr("other stars, planets, a black hole"), Start::Space, {150, 120, 240, 255}},
          {tr("Shop"), prof.guest ? std::string(tr("suits and guns: log in first")) : std::string(tr("suits, guns and skins for MarsCoin")), Start::Shop,
           {240, 196, 70, 255}}}},
        {"",
         {{tr(prof.guest ? "Log in" : "Account"), prof.guest ? std::string(tr("guest now: log in to save stats")) : trf(prof.onlineAcct ? "signed in online as {0}" : "signed in as {0}", {prof.isOwner() ? std::string(tr("Boss")) : prof.name}),
           Start::Account, {100, 225, 120, 255}},
          {tr("Tutorial"), tr("learn the controls in two minutes"), Start::Tutorial, {120, 230, 140, 255}},
          {tr("Settings"), tr("graphics, cameras, mouse"), Start::Settings, {170, 165, 175, 255}},
          {tr("Language"), langName(gLang), Start::Language, {240, 200, 90, 255}},
          {tr("Quit"), tr("back to Earth"), Start::Quit, {255, 95, 75, 255}}}},
    };
    if (kWebDemo) {  // the browser demo: no multiplayer, and the tab is closed instead of quitting
        rows.erase(rows.begin() + 1);
        rows.back().second.pop_back();
    }
    if (gModified) {  // a modified copy in dev mode: bot matches, and nothing online
        for (auto& row : rows)
            row.second.erase(std::remove_if(row.second.begin(), row.second.end(), [](const StartTile& t) {
                return t.act == Start::Host || t.act == Start::Join || t.act == Start::Mars || t.act == Start::Space || t.act == Start::Shop;
            }), row.second.end());
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](const auto& row) { return row.second.empty(); }), rows.end());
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
    const double shownAt = GetTime();  // the words come in, one column after another
    float barX = -1, barY = 0, barW = 0;    // the bar under the pick slides to it
    while (!closing()) {
        int r = idx[size_t(sel)].first, c = idx[size_t(sel)].second;
        auto pick = [&](int rr, int cc) {
            int n = int(rows[size_t(rr)].second.size());
            cc = std::clamp(cc, 0, n - 1);
            for (size_t i = 0; i < idx.size(); ++i)
                if (idx[i].first == rr && idx[i].second == cc) sel = int(i);
        };
        // the sections are columns: up and down go through the list, left and right change column
        int nr = int(rows.size());
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = (sel + int(idx.size()) - 1) % int(idx.size());
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = (sel + 1) % int(idx.size());
        if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) pick((r + nr - 1) % nr, c);
        if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) pick((r + 1) % nr, c);
        r = idx[size_t(sel)].first; c = idx[size_t(sel)].second;
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_KP_ENTER)) return rows[size_t(r)].second[size_t(c)].act;

        gBack->draw();
        float t = gBack->time, dt = std::min(GetFrameTime(), 0.1f);
        float W = RW();
        const Color bone{241, 236, 226, 255}, rust{236, 92, 46, 255}, ash{146, 140, 146, 255}, ink{14, 12, 16, 255};
        // shade the left and the bottom, where the words are; Mars stays bright on the right
        DrawRectangleGradientH(0, 0, int(W * 0.66f * K()), int(1080 * K()), {5, 4, 7, 225}, {5, 4, 7, 0});
        DrawRectangleGradientV(0, int(430 * K()), int(W * K()), int(650 * K()), {5, 4, 7, 0}, {5, 4, 7, 240});
        const float L = 112;
        auto in = [&](float delay) { return ui::ease(float(GetTime() - shownAt - delay) / 0.5f); };

        // the title: a poster, not a logo
        float a0 = in(0);
        gfx.textFace(Gfx::FACE_COND_BOLD, tr("a shooter on the red planet"), L + 6, 104, 26, fade(rust, a0), 0.12f);
        gfx.textFace(Gfx::FACE_DISPLAY, "MARTIAN", L, 110 - (1 - a0) * 24, 220, fade(bone, a0), 0.012f);
        gfx.textFace(Gfx::FACE_DISPLAY, "SEAS", L, 262 - (1 - a0) * 12, 220, fade(rust, a0), 0.012f);
        float sw = gfx.textFaceWidth(Gfx::FACE_DISPLAY, "SEAS", 220, 0.012f);
        {   // a slow wave after SEAS, drawn as a line
            float wx = L + sw + 30, wy = 262 + 150, ww = 170;
            Vector2 prev{};
            for (int i = 0; i <= 40; ++i) {
                float u = i / 40.0f;
                Vector2 pt{(wx + u * ww) * K(), (wy + std::sin(u * 12.566f + t * 1.6f) * 7) * K()};
                if (i) DrawLineEx(prev, pt, 4 * K(), fade(bone, a0 * (1 - u * 0.7f)));
                prev = pt;
            }
        }

        // the menu: one column for each part
        float right = std::min(W - L, L + 1720.0f);
        float colGap = 52, colW = (right - L - colGap * (nr - 1)) / nr;
        const float top = 610, lineH = 54, itemSize = 38;
        bool clicked = false;
        Start clickedAct = Start::Quit;
        float targetX = 0, targetY = 0, targetW = 0;
        for (int rr = 0; rr < nr; ++rr) {
            const auto& row = rows[size_t(rr)];
            float cx = L + rr * (colW + colGap);
            float a = in(0.12f + 0.08f * rr), drop = (1 - a) * 22;
            bool here = rr == r;
            std::string num = (rr < 9 ? "0" : "") + std::to_string(rr + 1);
            gfx.textFace(Gfx::FACE_COND_BOLD, num, cx, top + drop, 20, fade(here ? rust : ash, a), 0.1f);
            gfx.textFace(Gfx::FACE_COND_BOLD, row.first.empty() ? tr("MORE") : row.first, cx + 34, top + drop, 20, fade(here ? bone : ash, a), 0.14f);
            rect(cx, top + 34 + drop, colW, here ? 2 : 1, fade(here ? bone : ash, a * (here ? 0.9f : 0.35f)));
            for (int cc = 0; cc < int(row.second.size()); ++cc) {
                const StartTile& tile = row.second[size_t(cc)];
                float iy = top + 52 + cc * lineH + drop;
                float wTitle = gfx.textFaceWidth(Gfx::FACE_COND, tile.title, itemSize);
                float size = wTitle > colW - 30 ? itemSize * (colW - 30) / wTitle : itemSize;
                bool hover = mouseIn(cx - 12, iy, colW, lineH - 4);
                if (hover && (GetMouseDelta().x != 0 || GetMouseDelta().y != 0)) pick(rr, cc);
                if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { clicked = true; clickedAct = tile.act; }
                bool on = here && cc == c;
                if (on) targetX = cx, targetY = iy, targetW = gfx.textFaceWidth(Gfx::FACE_COND, tile.title, size);
                // the words under the bar are drawn after it
                if (!on) gfx.textFace(Gfx::FACE_COND, tile.title, cx, iy + (itemSize - size) * 0.5f, size, fade(here ? bone : Color{205, 199, 196, 255}, a * (here ? 1 : 0.78f)));
            }
        }
        // the bar: hard edges, bone white, slides from one pick to the next
        float follow = 1 - std::exp(-dt * 20);
        if (barX < 0) barX = targetX, barY = targetY, barW = targetW;
        barX += (targetX - barX) * follow, barY += (targetY - barY) * follow, barW += (targetW - barW) * follow;
        {
            const StartTile& tile = rows[size_t(r)].second[size_t(c)];
            float a = in(0.3f);
            rect(barX - 14, barY - 3, barW + 28, lineH - 6, fade(bone, a));
            rect(barX - 14, barY - 3, 5, lineH - 6, fade(tile.accent, a));
            float wTitle = gfx.textFaceWidth(Gfx::FACE_COND, tile.title, itemSize);
            float size = wTitle > colW - 30 ? itemSize * (colW - 30) / wTitle : itemSize;
            gfx.textFace(Gfx::FACE_COND, tile.title, barX, barY + (itemSize - size) * 0.5f, size, fade(ink, a));
            // what it is, under the columns
            float dy = top + 52 + 5 * lineH + 26;
            rect(L, dy + 15, 36, 3, fade(rust, a));
            gfx.textFace(Gfx::FACE_COND, tile.sub, L + 52, dy, 28, fade(bone, a * 0.9f));
        }
        // footer
        std::string who = prof.guest ? std::string(tr("Playing as a guest")) : trf(prof.onlineAcct ? "Signed in online as {0}" : "Signed in as {0}", {prof.isOwner() ? std::string(tr("Boss")) : prof.name});
        gfx.textFace(Gfx::FACE_COND, who, 112, 1080 - 62, 24, prof.guest ? kDim : kGood);
        if (prof.testMode()) {  // everything free: say so, so nobody wonders where the coins came from
            float tx = 112 + gfx.textFaceWidth(Gfx::FACE_COND, who, 24) + 16;
            std::string tm = tr("TEST MODE");
            float tw = gfx.textWidth(tm, 18, true) + 20;
            rect(tx, 1080 - 60, tw, 32, {255, 120, 200, 230});
            gfx.text(tm, tx + 10, 1080 - 54, 18, {30, 10, 20, 255}, true);
        }
        {
            std::vector<std::pair<std::string, std::string>> h = {{pad::active() ? "D-pad" : tr("Arrows"), tr("choose")}, {ui::selectKey(), tr("start")}};
            // plain words in the home screen's face: the key in bone, what it does in grey
            float hw = 0;
            for (auto& [k, what] : h) hw += gfx.textFaceWidth(Gfx::FACE_COND_BOLD, k, 22, 0.08f) + 10 + gfx.textFaceWidth(Gfx::FACE_COND, what, 22) + 34;
            float hx = W / 2 - (hw - 34) / 2;
            for (auto& [k, what] : h) {
                gfx.textFace(Gfx::FACE_COND_BOLD, k, hx, 1080 - 60, 22, {241, 236, 226, 255}, 0.08f);
                hx += gfx.textFaceWidth(Gfx::FACE_COND_BOLD, k, 22, 0.08f) + 10;
                gfx.textFace(Gfx::FACE_COND, what, hx, 1080 - 60, 22, {146, 140, 146, 255});
                hx += gfx.textFaceWidth(Gfx::FACE_COND, what, 22) + 34;
            }
        }
#ifdef MARTIAN_SEAS_VULKAN
        std::string ver = std::string("v") + kGameVersion + "  -  Vulkan";
#else
        std::string ver = std::string("v") + kGameVersion;
#endif
        if (gModified) ver = tr("MODIFIED COPY - DEV MODE - BOTS ONLY");
        gfx.textFace(Gfx::FACE_COND, ver, W - 112 - gfx.textFaceWidth(Gfx::FACE_COND, ver, 22, 0.06f), 1080 - 60, 22,
                     gModified ? Color{236, 92, 46, 255} : Color{130, 124, 130, 255}, 0.06f);
        EndDrawing();
        if (clicked) return clickedAct;
    }
    return Start::Quit;
}

int runGame(const std::string& ownerAccount) {
    loadLanguage();
    installCrashHandler();
    if (std::getenv("MARTIAN_SEAS_CLASSIC")) gfx.vivid = false;  // for screenshots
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
    if (sfx::start()) sfx::setVolume(settings.sfxVolume);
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
        gOwnerName = ownerAccount;
        loadAddons(addonFolders());
        autoLogin(prof);  // "Stay logged in"
        {
            std::string crash;
            if (takeCrashReport(crash)) crashReportScreen(prof, crash);
            sendQueuedCrashReports(prof);
        }
        gModified = !integrity::genuine();
        if (gModified && !modifiedScreen(prof)) gQuit = true;
        std::string host = "127.0.0.1";
        std::string portStr = std::to_string(kDefaultPort);
        const std::vector<std::string> modes = {modeName(Mode::FFA), modeName(Mode::TDM), modeName(Mode::LMS), modeName(Mode::GunGame),
                                                modeName(Mode::Hill), modeName(Mode::Survival)};
        const Mode modeIds[] = {Mode::FFA, Mode::TDM, Mode::LMS, Mode::GunGame, Mode::Hill, Mode::Survival};

        {
            Next next = Next::Menu;
            int sel = 0;
            std::string dailyFor;
            if (std::getenv("MARTIAN_SEAS_NOFX")) gfx.fancy = false;  // for comparing screenshots
            if (std::getenv("MARTIAN_SEAS_FIXED_QUALITY")) settings.autoQuality = false, gfx.ssaa = 1.0f;
            if (const char* q = std::getenv("MARTIAN_SEAS_QUALITY")) settings.autoQuality = false, gfx.ssaa = std::clamp(float(std::atof(q)), 0.75f, 2.0f);
            if (const char* e = std::getenv("MARTIAN_SEAS_TAA"); e && *e == '0') gfx.taa = false;
            if (const char* e = std::getenv("MARTIAN_SEAS_MOTIONBLUR"); e && *e == '0') gfx.motionBlur = false;
            if (const char* c = std::getenv("MARTIAN_SEAS_CAM")) settings.camMode = std::clamp(std::atoi(c), 0, CAM_COUNT - 1);
            // For testing: MARTIAN_SEAS_START=mars|space|ffa|tutorial|host|moon|rocky|ice|lava|ocean jumps straight in.
            if (const char* st = std::getenv("MARTIAN_SEAS_START"); st && !gQuit) {
                std::string a = st;
                Where wh = randomWhere();
                if (std::getenv("MARTIAN_SEAS_SEED")) wh = Where{};  // Jezero, for repeatable screenshots
                if (const char* si = std::getenv("MARTIAN_SEAS_SITE")) wh = Where{}, wh.site = std::atoi(si);  // a map by number
                int style = a == "moon" ? GLOBE_MOON : a == "rocky" ? STYLE_ROCKY : a == "ice" ? STYLE_ICE : a == "lava" ? STYLE_LAVA
                          : a == "ocean" ? STYLE_OCEAN : GLOBE_MARS - 1;
                if (a == "space") next = runSpace(prof, true);
                else if (a == "ffa") next = runLocal(Mode::FFA, prof, -1, "", wh);
                else if (a == "tutorial") { gTutorialNext = true; next = runLocal(Mode::FFA, prof, -1, "", wh); }
                else if (a == "host") next = runLocal(Mode::FFA, prof, kDefaultPort, "", wh);  // hosting a match
                else if (a == "join") {  // MARTIAN_SEAS_JOIN=host:port joins it; without it, the Join menu
                    std::string h = "127.0.0.1", ps = std::to_string(kDefaultPort);
                    if (const char* j = std::getenv("MARTIAN_SEAS_JOIN")) {
                        std::string js = j;
                        size_t colon = js.rfind(':');
                        h = js.substr(0, colon);
                        if (colon != std::string::npos) ps = js.substr(colon + 1);
                        next = runJoin(h, std::atoi(ps.c_str()), prof);
                    } else {
                        next = joinMenu(prof, h, ps);
                    }
                }
                else if (a == "gungame") next = runLocal(Mode::GunGame, prof, -1, "", wh);
                else if (a == "modemaker") { Rules r; modeMaker(r); }  // for screenshots
                else if (a == "custom") {  // MARTIAN_SEAS_RULES=<a mode's recipe>; without it, the Custom modes menu
                    Rules r;
                    bool host = false;
                    if (const char* e = std::getenv("MARTIAN_SEAS_RULES")) decodeRules(e, r);
                    else customModesMenu(r, host);
                    if (r.on()) { gNextRules = r; next = runLocal(Mode(r.base), prof, -1, "", wh); }
                }
                else if (a == "hill") next = runLocal(Mode::Hill, prof, -1, "", wh);
                else if (a == "survival") next = runLocal(Mode::Survival, prof, -1, "", wh);
                else if (a == "mars") next = runLocal(Mode::Explore, prof, -1, "", wh);
                else if (a == "shop") shopMenu(prof);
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
                if (!prof.guest && dailyFor != prof.who()) {  // once per account per run of the game
                    dailyFor = prof.who();
                    sendQueuedCrashReports(prof);
                    dailyReward(prof);
                }
                static bool offered = false;  // new here: offer the tutorial, once
                if (!offered && !tutorialSeen() && !std::getenv("MARTIAN_SEAS_START")) {
                    offered = true;
                    markTutorialSeen();
                    if (Menu::choose(tr("New to Martian Seas?"), {tr("Take the tutorial (2 minutes)"), tr("Skip it")}) == 0) {
                        gTrip = Trip{};
                        gTutorialNext = true;
                        next = runLocal(Mode::FFA, prof, -1, "");
                        if (gAfterTutorial && next == Next::Menu && !gQuit) { gAfterTutorial = false; next = runLocal(Mode::FFA, prof, -1, ""); }
                        continue;
                    }
                }
                Start act = startScreen(prof, sel);
                if (gQuit) break;
                Where wh;
                switch (act) {
                    case Start::FFA: case Start::TDM: case Start::LMS: case Start::GunGame: case Start::Hill: case Start::Survival: {
                        Mode m = act == Start::FFA ? Mode::FFA : act == Start::TDM ? Mode::TDM : act == Start::LMS ? Mode::LMS
                               : act == Start::GunGame ? Mode::GunGame : act == Start::Hill ? Mode::Hill : Mode::Survival;
                        gTrip = Trip{};
                        if (pickWhere(wh, prof)) next = runLocal(m, prof, -1, "", wh);
                        break;
                    }
                    case Start::Custom: {
                        Rules r;
                        bool host = false;
                        if (!customModesMenu(r, host)) break;
                        if (gModified) host = false;  // a modified copy: bot matches only
                        if (host && prof.guest) {
                            std::string n = prof.name;
                            if (!Menu::ask(tr("Your name in this game"), n)) break;
                            prof.name = sanitizeName(n);
                        }
                        gTrip = Trip{};
                        if (!pickWhere(wh, prof)) break;
                        if (host && !Menu::ask(tr("Port"), portStr)) break;
                        gNextRules = r;
                        next = runLocal(Mode(r.base), prof, host ? std::atoi(portStr.c_str()) : -1, "", wh);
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
                            if (m < 0 || !pickWhere(wh, prof) || !Menu::ask(tr("Port"), portStr)) break;
                            next = runLocal(modeIds[m], prof, std::atoi(portStr.c_str()), "", wh);
                        } else {
                            next = joinMenu(prof, host, portStr);
                        }
                        break;
                    }
                    case Start::Mars:
                        gTrip = Trip{};
                        if (pickWhere(wh, prof)) next = runLocal(Mode::Explore, prof, -1, "", wh);
                        break;
                    case Start::Space: next = runSpace(prof, true); break;
                    case Start::Shop:
                        if (prof.guest) welcome(prof);
                        if (!prof.guest) shopMenu(prof);
                        break;
                    case Start::Account:
                        if (prof.guest) welcome(prof);
                        else if (!accountMenu(prof)) prof.becomeGuest();
                        break;
                    case Start::Settings: settingsMenu(); break;
                    case Start::Language: languageMenu(); break;
                    case Start::Quit: gQuit = true; break;
                    case Start::Tutorial:
                        gTrip = Trip{};
                        gTutorialNext = true;
                        next = runLocal(Mode::FFA, prof, -1, "");
                        if (gAfterTutorial && next == Next::Menu && !gQuit) { gAfterTutorial = false; next = runLocal(Mode::FFA, prof, -1, ""); }
                        gAfterTutorial = false;
                        break;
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
