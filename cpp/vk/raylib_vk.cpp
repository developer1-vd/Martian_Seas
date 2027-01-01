// The part of raylib's API the game uses, implemented with GLFW and the Vulkan
// renderer in vkr.cpp. The declarations (and the types and raymath) come from
// raylib's own headers, so the game code is the same for both builds.
#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <vector>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "stb_image.h"
#include "stb_truetype.h"
#include "vkr.hpp"

#if defined(_WIN32)
extern "C" __declspec(dllimport) unsigned long __stdcall GetModuleFileNameA(void*, char*, unsigned long);
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

namespace {

struct Core {
    GLFWwindow* win = nullptr;
    unsigned flags = 0;
    bool ready = false;
    int screenW = 1, screenH = 1;
    double start = 0, last = 0, frameTime = 1.0 / 60, target = 0;
    double fpsTimes[30]{};
    int fpsAt = 0;
    int exitKey = KEY_ESCAPE;
    int logLevel = LOG_INFO;
    // input
    char keys[512]{}, prevKeys[512]{}, repeat[512]{};
    int keyQueue[16]{}, keyCount = 0, keyRead = 0;
    int charQueue[16]{}, charCount = 0, charRead = 0;
    char buttons[8]{}, prevButtons[8]{};
    char releaseLater[8]{};  // a click pressed and released before any frame saw it: let go after one frame
    unsigned pollNo = 0, pressedIn[8]{};
    Vector2 mouse{}, prevMouse{};
    float wheel = 0, wheelNext = 0;
    // window
    bool borderless = false;
    int savedX = 0, savedY = 0, savedW = 0, savedH = 0;
    // projection
    double nearPlane = RL_CULL_DISTANCE_NEAR, farPlane = RL_CULL_DISTANCE_FAR;
    // values the planet shader takes through SetShaderValue
    float plAtmo = 0, plEmissive = 0, plAtmoColor[3] = {1, 1, 1};
};
Core C;

double now() { return glfwGetTime(); }
struct Pad {
    GLFWgamepadstate st{};
    unsigned char prev[15]{};
    bool ok = false;
};
Pad gPads[4];
// raylib's GamepadButton to GLFW's (-1: none)
int glfwButton(int b) {
    switch (b) {
        case GAMEPAD_BUTTON_LEFT_FACE_UP: return GLFW_GAMEPAD_BUTTON_DPAD_UP;
        case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: return GLFW_GAMEPAD_BUTTON_DPAD_RIGHT;
        case GAMEPAD_BUTTON_LEFT_FACE_DOWN: return GLFW_GAMEPAD_BUTTON_DPAD_DOWN;
        case GAMEPAD_BUTTON_LEFT_FACE_LEFT: return GLFW_GAMEPAD_BUTTON_DPAD_LEFT;
        case GAMEPAD_BUTTON_RIGHT_FACE_UP: return GLFW_GAMEPAD_BUTTON_Y;
        case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: return GLFW_GAMEPAD_BUTTON_B;
        case GAMEPAD_BUTTON_RIGHT_FACE_DOWN: return GLFW_GAMEPAD_BUTTON_A;
        case GAMEPAD_BUTTON_RIGHT_FACE_LEFT: return GLFW_GAMEPAD_BUTTON_X;
        case GAMEPAD_BUTTON_LEFT_TRIGGER_1: return GLFW_GAMEPAD_BUTTON_LEFT_BUMPER;
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_1: return GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER;
        case GAMEPAD_BUTTON_MIDDLE_LEFT: return GLFW_GAMEPAD_BUTTON_BACK;
        case GAMEPAD_BUTTON_MIDDLE: return GLFW_GAMEPAD_BUTTON_GUIDE;
        case GAMEPAD_BUTTON_MIDDLE_RIGHT: return GLFW_GAMEPAD_BUTTON_START;
        case GAMEPAD_BUTTON_LEFT_THUMB: return GLFW_GAMEPAD_BUTTON_LEFT_THUMB;
        case GAMEPAD_BUTTON_RIGHT_THUMB: return GLFW_GAMEPAD_BUTTON_RIGHT_THUMB;
        default: return -1;
    }
}

void onKey(GLFWwindow*, int key, int, int action, int) {
    if (key < 0 || key >= 512) return;
    if (action == GLFW_PRESS) {
        C.keys[key] = 1;
        if (C.keyCount < 16) C.keyQueue[C.keyCount++] = key;
        if (key == C.exitKey && C.exitKey != KEY_NULL) glfwSetWindowShouldClose(C.win, GLFW_TRUE);
    } else if (action == GLFW_RELEASE) {
        C.keys[key] = 0;
    } else if (action == GLFW_REPEAT) {
        C.repeat[key] = 1;
    }
}
std::vector<std::string> gDropped;  // files dropped on the window
void onDrop(GLFWwindow*, int n, const char** paths) {
    gDropped.clear();
    for (int i = 0; i < n && i < 64; ++i) gDropped.push_back(paths[i]);
}

void onChar(GLFWwindow*, unsigned int cp) {
    if (C.charCount < 16) C.charQueue[C.charCount++] = int(cp);
}
void onButton(GLFWwindow*, int b, int action, int) {
    if (b < 0 || b >= 8) return;
    if (action == GLFW_PRESS) {
        C.buttons[b] = 1;
        C.releaseLater[b] = 0;
        C.pressedIn[b] = C.pollNo;
    } else if (C.pressedIn[b] == C.pollNo) {
        C.releaseLater[b] = 1;  // quick click: keep it down for one frame so it is not lost
    } else {
        C.buttons[b] = 0;
    }
}
void onScroll(GLFWwindow*, double, double y) { C.wheelNext += float(y); }
void onCursor(GLFWwindow*, double x, double y) { C.mouse = {float(x), float(y)}; }
void onSize(GLFWwindow*, int w, int h) {
    if (w <= 0 || h <= 0) return;
    C.screenW = w;
    C.screenH = h;
    vkr::setScreenSize(w, h);
}
void onFramebuffer(GLFWwindow*, int, int) { vkr::windowResized(); }
void onError(int code, const char* msg) { std::fprintf(stderr, "GLFW error %d: %s\n", code, msg); }

void pollInput() {
    std::memcpy(C.prevKeys, C.keys, sizeof(C.keys));
    std::memset(C.repeat, 0, sizeof(C.repeat));
    C.keyCount = C.keyRead = 0;
    C.charCount = C.charRead = 0;
    std::memcpy(C.prevButtons, C.buttons, sizeof(C.buttons));
    for (int b = 0; b < 8; ++b)
        if (C.releaseLater[b]) { C.buttons[b] = 0; C.releaseLater[b] = 0; }
    ++C.pollNo;
    C.prevMouse = C.mouse;
    C.wheelNext = 0;
    glfwPollEvents();
    C.wheel = C.wheelNext;
    // controllers (GLFW's gamepad mappings: Xbox and PlayStation pads alike)
    for (int j = 0; j < 4; ++j) {
        Pad& p = gPads[j];
        std::memcpy(p.prev, p.st.buttons, sizeof p.prev);
        p.ok = glfwJoystickIsGamepad(GLFW_JOYSTICK_1 + j) && glfwGetGamepadState(GLFW_JOYSTICK_1 + j, &p.st);
        if (!p.ok) std::memset(&p.st, 0, sizeof p.st);
    }
}

GLFWmonitor* monitor(int m) {
    int n = 0;
    GLFWmonitor** list = glfwGetMonitors(&n);
    if (!list || m < 0 || m >= n) return glfwGetPrimaryMonitor();
    return list[m];
}


// ---- 2D/3D batch helpers --------------------------------------------------
void put(vkr::Vtx& v, float x, float y, float z, float u, float t, Color c) {
    v = {x, y, z, u, t, {c.r, c.g, c.b, c.a}};
}

// a quad as two triangles: corners a b c d in order around it
void quad(int tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d, Vector2 ta, Vector2 tb, Vector2 tc, Vector2 td, Color ca, Color cb, Color cc, Color cd) {
    vkr::Vtx* v = vkr::triangles(tex, 6);
    put(v[0], a.x, a.y, a.z, ta.x, ta.y, ca);
    put(v[1], b.x, b.y, b.z, tb.x, tb.y, cb);
    put(v[2], c.x, c.y, c.z, tc.x, tc.y, cc);
    put(v[3], a.x, a.y, a.z, ta.x, ta.y, ca);
    put(v[4], c.x, c.y, c.z, tc.x, tc.y, cc);
    put(v[5], d.x, d.y, d.z, td.x, td.y, cd);
}

void rect(float x, float y, float w, float h, Color tl, Color bl, Color br, Color tr) {
    quad(0, {x, y, 0}, {x, y + h, 0}, {x + w, y + h, 0}, {x + w, y, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}, tl, bl, br, tr);
}

void tri(Vector2 a, Vector2 b, Vector2 c, Color col) {
    vkr::Vtx* v = vkr::triangles(0, 3);
    put(v[0], a.x, a.y, 0, 0, 0, col);
    put(v[1], b.x, b.y, 0, 0, 0, col);
    put(v[2], c.x, c.y, 0, 0, 0, col);
}

void fan(Vector2 c, float r, float a0, float a1, int segs, Color col) {
    float step = (a1 - a0) / segs;
    for (int i = 0; i < segs; ++i) {
        float s0 = (a0 + step * i) * DEG2RAD, s1 = (a0 + step * (i + 1)) * DEG2RAD;
        tri(c, {c.x + std::cos(s0) * r, c.y + std::sin(s0) * r}, {c.x + std::cos(s1) * r, c.y + std::sin(s1) * r}, col);
    }
}

// ---- text -----------------------------------------------------------------
int nextCodepoint(const char* s, int* bytes) {
    const unsigned char* u = (const unsigned char*)s;
    if (u[0] < 0x80) return *bytes = 1, u[0];
    if ((u[0] & 0xE0) == 0xC0 && u[1]) return *bytes = 2, ((u[0] & 0x1F) << 6) | (u[1] & 0x3F);
    if ((u[0] & 0xF0) == 0xE0 && u[1] && u[2]) return *bytes = 3, ((u[0] & 0x0F) << 12) | ((u[1] & 0x3F) << 6) | (u[2] & 0x3F);
    if ((u[0] & 0xF8) == 0xF0 && u[1] && u[2] && u[3])
        return *bytes = 4, ((u[0] & 0x07) << 18) | ((u[1] & 0x3F) << 12) | ((u[2] & 0x3F) << 6) | (u[3] & 0x3F);
    return *bytes = 1, '?';
}

int glyphIndex(const Font& f, int cp) {
    // The game's fonts start with ASCII in order.
    if (cp >= 32 && cp < 127 && cp - 32 < f.glyphCount && f.glyphs[cp - 32].value == cp) return cp - 32;
    int fallback = 0;
    for (int i = 0; i < f.glyphCount; ++i) {
        if (f.glyphs[i].value == cp) return i;
        if (f.glyphs[i].value == '?') fallback = i;
    }
    return fallback;
}

// half floats for the R32 -> R16F conversion
uint16_t toHalf(float f) {
    uint32_t x;
    std::memcpy(&x, &f, 4);
    uint32_t sign = (x >> 16) & 0x8000;
    int exp = int((x >> 23) & 0xFF) - 127 + 15;
    uint32_t mant = x & 0x7FFFFF;
    if (exp <= 0) return uint16_t(sign);
    if (exp >= 31) return uint16_t(sign | 0x7C00);
    return uint16_t(sign | uint32_t(exp) << 10 | (mant + 0x1000) >> 13);
}

}  // namespace

// ===========================================================================
// Window
// ===========================================================================
void SetConfigFlags(unsigned int flags) { C.flags |= flags; }

void InitWindow(int width, int height, const char* title) {
#if defined(__APPLE__)
    // The macOS download carries its own Vulkan loader and MoltenVK driver (inside
    // the .app bundle, or next to a bare program); point the loader at that driver
    // unless one was chosen already.
    if (!std::getenv("VK_DRIVER_FILES") && !std::getenv("VK_ICD_FILENAMES")) {
        for (const char* rel : {"../Resources/vulkan/icd.d/MoltenVK_icd.json", "vulkan/icd.d/MoltenVK_icd.json"}) {
            std::string icd = std::string(GetApplicationDirectory()) + rel;
            struct stat st;
            if (stat(icd.c_str(), &st) == 0) { setenv("VK_DRIVER_FILES", icd.c_str(), 0); break; }
        }
    }
#endif
    glfwSetErrorCallback(onError);
    if (!glfwInit()) return;
    if (!glfwVulkanSupported()) {
        std::fprintf(stderr, "Martian Seas: no Vulkan driver found\n");
        glfwTerminate();
        return;
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, (C.flags & FLAG_WINDOW_RESIZABLE) ? GLFW_TRUE : GLFW_FALSE);
    C.win = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (!C.win) {
        glfwTerminate();
        return;
    }
    glfwSetKeyCallback(C.win, onKey);
    glfwSetCharCallback(C.win, onChar);
    glfwSetDropCallback(C.win, onDrop);
    glfwSetMouseButtonCallback(C.win, onButton);
    glfwSetScrollCallback(C.win, onScroll);
    glfwSetCursorPosCallback(C.win, onCursor);
    glfwSetWindowSizeCallback(C.win, onSize);
    glfwSetFramebufferSizeCallback(C.win, onFramebuffer);
    int w, h;
    glfwGetWindowSize(C.win, &w, &h);
    onSize(C.win, w, h);
    if (!vkr::init(C.win, (C.flags & FLAG_VSYNC_HINT) != 0)) {
        vkr::shutdown();
        glfwDestroyWindow(C.win);
        glfwTerminate();
        C.win = nullptr;
        return;
    }
    vkr::setScreenSize(C.screenW, C.screenH);
    TraceLog(LOG_INFO, "Martian Seas: Vulkan on %s", vkr::deviceName());
    double x, y;
    glfwGetCursorPos(C.win, &x, &y);
    C.mouse = C.prevMouse = {float(x), float(y)};
    C.start = C.last = now();
    C.ready = true;
}

void CloseWindow() {
    if (!C.win) return;
    vkr::shutdown();
    glfwDestroyWindow(C.win);
    glfwTerminate();
    C.win = nullptr;
    C.ready = false;
}

bool WindowShouldClose() { return !C.win || glfwWindowShouldClose(C.win); }
bool IsWindowReady() { return C.ready; }
bool IsWindowFullscreen() { return C.win && glfwGetWindowMonitor(C.win) != nullptr; }
bool IsWindowState(unsigned int flag) { return (C.flags & flag) == flag; }
int GetScreenWidth() { return C.screenW; }
int GetScreenHeight() { return C.screenH; }

void SetWindowMinSize(int w, int h) {
    if (C.win) glfwSetWindowSizeLimits(C.win, w, h, GLFW_DONT_CARE, GLFW_DONT_CARE);
}
void SetWindowSize(int w, int h) {
    if (!C.win) return;
    glfwSetWindowSize(C.win, w, h);
    onSize(C.win, w, h);
}
void SetWindowPosition(int x, int y) {
    if (C.win) glfwSetWindowPos(C.win, x, y);
}

int GetCurrentMonitor() {
    int n = 0;
    GLFWmonitor** list = glfwGetMonitors(&n);
    if (!C.win || !list) return 0;
    int wx, wy, ww, wh;
    glfwGetWindowPos(C.win, &wx, &wy);
    glfwGetWindowSize(C.win, &ww, &wh);
    int cx = wx + ww / 2, cy = wy + wh / 2;
    for (int i = 0; i < n; ++i) {
        int mx, my;
        glfwGetMonitorPos(list[i], &mx, &my);
        const GLFWvidmode* m = glfwGetVideoMode(list[i]);
        if (m && cx >= mx && cx < mx + m->width && cy >= my && cy < my + m->height) return i;
    }
    return 0;
}
int GetMonitorWidth(int m) {
    GLFWmonitor* mon = monitor(m);
    const GLFWvidmode* v = mon ? glfwGetVideoMode(mon) : nullptr;
    return v ? v->width : 0;
}
int GetMonitorHeight(int m) {
    GLFWmonitor* mon = monitor(m);
    const GLFWvidmode* v = mon ? glfwGetVideoMode(mon) : nullptr;
    return v ? v->height : 0;
}

void ToggleBorderlessWindowed() {
    if (!C.win) return;
    if (!C.borderless) {
        glfwGetWindowPos(C.win, &C.savedX, &C.savedY);
        glfwGetWindowSize(C.win, &C.savedW, &C.savedH);
        GLFWmonitor* mon = monitor(GetCurrentMonitor());
        const GLFWvidmode* v = mon ? glfwGetVideoMode(mon) : nullptr;
        if (!v) return;
        int mx, my;
        glfwGetMonitorPos(mon, &mx, &my);
        glfwSetWindowAttrib(C.win, GLFW_DECORATED, GLFW_FALSE);
        glfwSetWindowMonitor(C.win, nullptr, mx, my, v->width, v->height, GLFW_DONT_CARE);
        onSize(C.win, v->width, v->height);
        C.borderless = true;
        C.flags |= FLAG_BORDERLESS_WINDOWED_MODE;
    } else {
        glfwSetWindowAttrib(C.win, GLFW_DECORATED, (C.flags & FLAG_WINDOW_UNDECORATED) ? GLFW_FALSE : GLFW_TRUE);
        glfwSetWindowMonitor(C.win, nullptr, C.savedX, C.savedY, C.savedW, C.savedH, GLFW_DONT_CARE);
        onSize(C.win, C.savedW, C.savedH);
        C.borderless = false;
        C.flags &= ~unsigned(FLAG_BORDERLESS_WINDOWED_MODE);
    }
    vkr::windowResized();
}

// The window itself (the game's own title bar moves, sizes and closes it).
void* GetWindowHandle() { return C.win; }
Vector2 GetWindowPosition() {
    int x = 0, y = 0;
    if (C.win) glfwGetWindowPos(C.win, &x, &y);
    return {float(x), float(y)};
}
void MinimizeWindow() { if (C.win) glfwIconifyWindow(C.win); }
void MaximizeWindow() { if (C.win) glfwMaximizeWindow(C.win); }
void RestoreWindow() { if (C.win) glfwRestoreWindow(C.win); }
bool IsWindowMaximized() { return C.win && glfwGetWindowAttrib(C.win, GLFW_MAXIMIZED); }
void SetWindowState(unsigned int flags) {
    if (flags & FLAG_WINDOW_UNDECORATED) {
        C.flags |= FLAG_WINDOW_UNDECORATED;
        if (C.win && !C.borderless) glfwSetWindowAttrib(C.win, GLFW_DECORATED, GLFW_FALSE);
    }
}
void ClearWindowState(unsigned int flags) {
    if (flags & FLAG_WINDOW_UNDECORATED) {
        C.flags &= ~unsigned(FLAG_WINDOW_UNDECORATED);
        if (C.win && !C.borderless) glfwSetWindowAttrib(C.win, GLFW_DECORATED, GLFW_TRUE);
    }
}
bool IsCursorHidden() { return C.win && glfwGetInputMode(C.win, GLFW_CURSOR) == GLFW_CURSOR_DISABLED; }
void SetMouseCursor(int cursor) {
    static GLFWcursor* made[11]{};
    if (!C.win || cursor < 0 || cursor > 10) return;
    static const int shapes[11] = {GLFW_ARROW_CURSOR, GLFW_ARROW_CURSOR, GLFW_IBEAM_CURSOR, GLFW_CROSSHAIR_CURSOR, GLFW_POINTING_HAND_CURSOR,
                                   GLFW_RESIZE_EW_CURSOR, GLFW_RESIZE_NS_CURSOR, GLFW_RESIZE_NWSE_CURSOR, GLFW_RESIZE_NESW_CURSOR,
                                   GLFW_RESIZE_ALL_CURSOR, GLFW_NOT_ALLOWED_CURSOR};
    if (cursor == 0) { glfwSetCursor(C.win, nullptr); return; }
    if (!made[cursor]) made[cursor] = glfwCreateStandardCursor(shapes[cursor]);
    glfwSetCursor(C.win, made[cursor]);
}

void EnableCursor() {
    if (!C.win) return;
    glfwSetInputMode(C.win, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    double x, y;
    glfwGetCursorPos(C.win, &x, &y);
    C.mouse = C.prevMouse = {float(x), float(y)};
}
void DisableCursor() {
    if (!C.win) return;
    glfwSetInputMode(C.win, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    if (glfwRawMouseMotionSupported()) glfwSetInputMode(C.win, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    double x, y;
    glfwGetCursorPos(C.win, &x, &y);
    C.mouse = C.prevMouse = {float(x), float(y)};
}

// ===========================================================================
// Timing, logging, files, memory
// ===========================================================================
void SetTargetFPS(int fps) { C.target = fps > 0 ? 1.0 / fps : 0; }
float GetFrameTime() { return float(C.frameTime); }
double GetTime() { return now() - C.start; }
int GetFPS() {
    double sum = 0;
    int n = 0;
    for (double t : C.fpsTimes)
        if (t > 0) sum += t, ++n;
    return n && sum > 0 ? int(std::lround(n / sum)) : 0;
}
void SetExitKey(int key) { C.exitKey = key; }
void SetTraceLogLevel(int level) { C.logLevel = level; }
void TraceLog(int level, const char* text, ...) {
    if (level < C.logLevel) return;
    const char* tag = level >= LOG_ERROR ? "ERROR" : level == LOG_WARNING ? "WARNING" : level == LOG_INFO ? "INFO" : "DEBUG";
    std::fprintf(stderr, "%s: ", tag);
    va_list ap;
    va_start(ap, text);
    std::vfprintf(stderr, text, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}
int GetRandomValue(int min, int max) {
    static std::mt19937 rng{std::random_device{}()};
    if (min > max) std::swap(min, max);
    return std::uniform_int_distribution<int>(min, max)(rng);
}
void* MemAlloc(unsigned int size) { return std::calloc(size, 1); }
void* MemRealloc(void* p, unsigned int size) { return std::realloc(p, size); }
void MemFree(void* p) { std::free(p); }
bool FileExists(const char* path) {
    struct stat st;
    return path && stat(path, &st) == 0;
}
void SetWindowIcon(Image image) {
    if (!C.win || !image.data || image.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) return;
#if !defined(__APPLE__)  // macOS windows have no icon of their own: the app bundle's is used
    GLFWimage gi{image.width, image.height, (unsigned char*)image.data};
    glfwSetWindowIcon(C.win, 1, &gi);
#endif
}

const char* GetApplicationDirectory() {
    static std::string dir;
    char buf[4096] = {0};
#if defined(_WIN32)
    GetModuleFileNameA(nullptr, buf, sizeof(buf) - 1);
#elif defined(__APPLE__)
    uint32_t size = sizeof(buf);
    if (_NSGetExecutablePath(buf, &size) != 0) buf[0] = 0;
#else
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    buf[n > 0 ? n : 0] = 0;
#endif
    dir = buf;
    size_t cut = dir.find_last_of("/\\");
    dir = cut == std::string::npos ? std::string("./") : dir.substr(0, cut + 1);
    return dir.c_str();
}

// ===========================================================================
// Input
// ===========================================================================
bool IsKeyDown(int key) { return key > 0 && key < 512 && C.keys[key]; }
bool IsFileDropped() { return !gDropped.empty(); }
FilePathList LoadDroppedFiles() {
    FilePathList l{};
    l.count = l.capacity = unsigned(gDropped.size());
    l.paths = (char**)std::calloc(gDropped.size() + 1, sizeof(char*));
    for (size_t i = 0; i < gDropped.size(); ++i) {
        l.paths[i] = (char*)std::malloc(gDropped[i].size() + 1);
        std::memcpy(l.paths[i], gDropped[i].c_str(), gDropped[i].size() + 1);
    }
    gDropped.clear();
    return l;
}
void UnloadDroppedFiles(FilePathList l) {
    for (unsigned i = 0; i < l.count; ++i) std::free(l.paths[i]);
    std::free(l.paths);
}
bool IsKeyPressed(int key) { return key > 0 && key < 512 && C.keys[key] && !C.prevKeys[key]; }
bool IsKeyPressedRepeat(int key) { return key > 0 && key < 512 && C.repeat[key]; }
const char* GetClipboardText(void) { return C.win ? glfwGetClipboardString(C.win) : nullptr; }
bool IsGamepadAvailable(int g) { return g >= 0 && g < 4 && gPads[g].ok; }
const char* GetGamepadName(int g) { return IsGamepadAvailable(g) ? glfwGetGamepadName(GLFW_JOYSTICK_1 + g) : ""; }
static bool padTrigger(int g, int b, bool prev) {  // the triggers, read as buttons
    int ax = b == GAMEPAD_BUTTON_LEFT_TRIGGER_2 ? GLFW_GAMEPAD_AXIS_LEFT_TRIGGER : GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER;
    (void)prev;
    return gPads[g].st.axes[ax] > 0.3f;
}
bool IsGamepadButtonDown(int g, int b) {
    if (!IsGamepadAvailable(g)) return false;
    if (b == GAMEPAD_BUTTON_LEFT_TRIGGER_2 || b == GAMEPAD_BUTTON_RIGHT_TRIGGER_2) return padTrigger(g, b, false);
    int k = glfwButton(b);
    return k >= 0 && gPads[g].st.buttons[k] == GLFW_PRESS;
}
bool IsGamepadButtonPressed(int g, int b) {
    if (!IsGamepadAvailable(g)) return false;
    int k = glfwButton(b);
    return k >= 0 && gPads[g].st.buttons[k] == GLFW_PRESS && gPads[g].prev[k] != GLFW_PRESS;
}
float GetGamepadAxisMovement(int g, int axis) {
    if (!IsGamepadAvailable(g) || axis < 0 || axis > 5) return 0;
    return gPads[g].st.axes[axis];  // raylib's axes are in GLFW's order
}
bool IsKeyReleased(int key) { return key > 0 && key < 512 && !C.keys[key] && C.prevKeys[key]; }
bool IsKeyUp(int key) { return !IsKeyDown(key); }
int GetKeyPressed() { return C.keyRead < C.keyCount ? C.keyQueue[C.keyRead++] : 0; }
int GetCharPressed() { return C.charRead < C.charCount ? C.charQueue[C.charRead++] : 0; }
bool IsMouseButtonDown(int b) { return b >= 0 && b < 8 && C.buttons[b]; }
bool IsMouseButtonPressed(int b) { return b >= 0 && b < 8 && C.buttons[b] && !C.prevButtons[b]; }
bool IsMouseButtonReleased(int b) { return b >= 0 && b < 8 && !C.buttons[b] && C.prevButtons[b]; }
Vector2 GetMousePosition() { return C.mouse; }
Vector2 GetMouseDelta() { return {C.mouse.x - C.prevMouse.x, C.mouse.y - C.prevMouse.y}; }
float GetMouseWheelMove() { return C.wheel; }

// ===========================================================================
// Frames and drawing state
// ===========================================================================
void BeginDrawing() {
    vkr::setTarget(0);
    vkr::set2D();
}

void EndDrawing() {
    vkr::endFrame();
    // frame pacing like raylib: wait out the rest of the target frame time
    double t = now();
    if (C.target > 0 && t - C.last < C.target) {
        double wait = C.target - (t - C.last);
        if (wait > 0.002) std::this_thread::sleep_for(std::chrono::duration<double>(wait - 0.001));
        while (now() - C.last < C.target) {
        }
        t = now();
    }
    C.frameTime = t - C.last;
    C.last = t;
    C.fpsTimes[C.fpsAt] = C.frameTime;
    C.fpsAt = (C.fpsAt + 1) % 30;
    pollInput();
}

void ClearBackground(Color c) { vkr::clear(c); }

void BeginMode3D(Camera3D cam) {
    double aspect = double(vkr::targetWidth()) / std::max(1, vkr::targetHeight());
    Matrix proj;
    if (cam.projection == CAMERA_ORTHOGRAPHIC) {
        double top = cam.fovy / 2.0, right = top * aspect;
        proj = MatrixOrtho(-right, right, -top, top, C.nearPlane, C.farPlane);
    } else {
        proj = MatrixPerspective(cam.fovy * DEG2RAD, aspect, C.nearPlane, C.farPlane);
    }
    vkr::set3D(MatrixLookAt(cam.position, cam.target, cam.up), proj);
}
void EndMode3D() { vkr::set2D(); }

void BeginBlendMode(int mode) { vkr::setBlend(mode); }
void EndBlendMode() { vkr::setBlend(BLEND_ALPHA); }
void BeginScissorMode(int x, int y, int w, int h) { vkr::setScissor(true, x, y, w, h); }
void EndScissorMode() { vkr::setScissor(false, 0, 0, 0, 0); }

void rlDisableBackfaceCulling() { vkr::setCull(false); }
void rlEnableBackfaceCulling() { vkr::setCull(true); }
void rlDisableDepthMask() { vkr::setDepthWrite(false); }
void rlEnableDepthMask() { vkr::setDepthWrite(true); }
void rlDrawRenderBatchActive() { vkr::flush(); }
void rlSetClipPlanes(double n, double f) {
    C.nearPlane = n;
    C.farPlane = f;
}
double rlGetCullDistanceNear() { return C.nearPlane; }
double rlGetCullDistanceFar() { return C.farPlane; }

Vector2 GetWorldToScreenEx(Vector3 position, Camera cam, int width, int height) {
    Matrix proj = MatrixIdentity();
    double aspect = double(width) / std::max(1, height);
    if (cam.projection == CAMERA_PERSPECTIVE) proj = MatrixPerspective(cam.fovy * DEG2RAD, aspect, C.nearPlane, C.farPlane);
    else proj = MatrixOrtho(-cam.fovy / 2.0 * aspect, cam.fovy / 2.0 * aspect, -cam.fovy / 2.0, cam.fovy / 2.0, C.nearPlane, C.farPlane);
    Matrix view = MatrixLookAt(cam.position, cam.target, cam.up);
    Quaternion p = {position.x, position.y, position.z, 1};
    p = QuaternionTransform(p, view);
    p = QuaternionTransform(p, proj);
    Vector3 ndc = {p.x / p.w, -p.y / p.w, p.z / p.w};
    return {(ndc.x + 1) / 2 * width, (ndc.y + 1) / 2 * height};
}

// ===========================================================================
// Shaders and meshes
// ===========================================================================
void SetShaderValue(Shader shader, int loc, const void* value, int) {
    if (shader.id != vkr::PROG_PLANET || !value) return;
    const float* v = (const float*)value;
    if (loc == 1) C.plAtmo = v[0];
    else if (loc == 2) std::memcpy(C.plAtmoColor, v, sizeof(C.plAtmoColor));
    else if (loc == 3) C.plEmissive = v[0];
}

void UploadMesh(Mesh* mesh, bool) { mesh->vaoId = unsigned(vkr::createMesh(*mesh)); }

void UnloadMesh(Mesh mesh) {
    vkr::destroyMesh(int(mesh.vaoId));
    for (void* p : {(void*)mesh.vertices, (void*)mesh.texcoords, (void*)mesh.texcoords2, (void*)mesh.normals, (void*)mesh.tangents,
                    (void*)mesh.colors, (void*)mesh.indices, (void*)mesh.animVertices, (void*)mesh.animNormals, (void*)mesh.boneIds,
                    (void*)mesh.boneWeights, (void*)mesh.boneMatrices, (void*)mesh.vboId})
        std::free(p);
}

void DrawMesh(Mesh mesh, Material material, Matrix transform) {
    vkr::Push p{};
    std::memcpy(p.model, MatrixToFloatV(transform).v, sizeof(p.model));
    Color c = material.maps ? material.maps[MATERIAL_MAP_DIFFUSE].color : WHITE;
    p.color[0] = c.r / 255.0f;
    p.color[1] = c.g / 255.0f;
    p.color[2] = c.b / 255.0f;
    p.color[3] = c.a / 255.0f;
    int tex = material.maps ? int(material.maps[MATERIAL_MAP_DIFFUSE].texture.id) : 0;
    vkr::Prog prog = vkr::PROG_LIT;
    switch (material.shader.id) {
        case vkr::PROG_PLANET:
            prog = vkr::PROG_PLANET;
            p.p0[0] = C.plAtmo;
            p.p0[1] = C.plEmissive;
            std::memcpy(p.p1, C.plAtmoColor, sizeof(C.plAtmoColor));
            break;
        case vkr::PROG_SKY: prog = vkr::PROG_SKY; break;
        case vkr::PROG_DEPTH: prog = vkr::PROG_DEPTH; break;
        default: p.p0[1] = 0.2f; break;
    }
    vkr::drawMesh(prog, int(mesh.vaoId), p, tex);
}

Mesh GenMeshCube(float w, float h, float l) {
    const float v[] = {-w / 2, -h / 2, l / 2,  w / 2, -h / 2, l / 2,  w / 2, h / 2, l / 2,   -w / 2, h / 2, l / 2,  -w / 2, -h / 2, -l / 2,
                       -w / 2, h / 2, -l / 2,  w / 2, h / 2, -l / 2,  w / 2, -h / 2, -l / 2, -w / 2, h / 2, -l / 2,  -w / 2, h / 2, l / 2,
                       w / 2, h / 2, l / 2,    w / 2, h / 2, -l / 2,  -w / 2, -h / 2, -l / 2, w / 2, -h / 2, -l / 2, w / 2, -h / 2, l / 2,
                       -w / 2, -h / 2, l / 2,  w / 2, -h / 2, -l / 2, w / 2, h / 2, -l / 2,  w / 2, h / 2, l / 2,    w / 2, -h / 2, l / 2,
                       -w / 2, -h / 2, -l / 2, -w / 2, -h / 2, l / 2, -w / 2, h / 2, l / 2,  -w / 2, h / 2, -l / 2};
    const float t[] = {0, 0, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 1, 1,
                       1, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 1, 0, 1, 0, 0, 0, 0, 1, 0, 1, 1, 0, 1};
    const float nrm[6][3] = {{0, 0, 1}, {0, 0, -1}, {0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {-1, 0, 0}};
    Mesh m{};
    m.vertexCount = 24;
    m.triangleCount = 12;
    m.vertices = (float*)MemAlloc(sizeof(v));
    m.texcoords = (float*)MemAlloc(sizeof(t));
    m.normals = (float*)MemAlloc(24 * 3 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(36 * sizeof(unsigned short));
    std::memcpy(m.vertices, v, sizeof(v));
    std::memcpy(m.texcoords, t, sizeof(t));
    for (int i = 0; i < 24; ++i) std::memcpy(m.normals + 3 * i, nrm[i / 4], 3 * sizeof(float));
    for (int k = 0, i = 0; k < 6; ++k) {
        unsigned short b = (unsigned short)(4 * k);
        unsigned short idx[6] = {b, (unsigned short)(b + 1), (unsigned short)(b + 2), b, (unsigned short)(b + 2), (unsigned short)(b + 3)};
        for (unsigned short x : idx) m.indices[i++] = x;
    }
    UploadMesh(&m, false);
    return m;
}

// A cylinder standing on y = 0, `height` tall, with caps (like raylib's).
Mesh GenMeshCylinder(float radius, float height, int slices) {
    slices = std::max(3, slices);
    std::vector<float> v, n, t;
    std::vector<unsigned short> idx;
    auto vert = [&](float x, float y, float z, float nx, float ny, float nz, float u, float w) {
        v.insert(v.end(), {x, y, z});
        n.insert(n.end(), {nx, ny, nz});
        t.insert(t.end(), {u, w});
        return (unsigned short)(v.size() / 3 - 1);
    };
    for (int i = 0; i <= slices; ++i) {  // side
        float a = float(i) / slices * 2 * PI, c = std::cos(a), s = std::sin(a);
        vert(c * radius, 0, s * radius, c, 0, s, float(i) / slices, 1);
        vert(c * radius, height, s * radius, c, 0, s, float(i) / slices, 0);
    }
    for (int i = 0; i < slices; ++i) {
        unsigned short b0 = (unsigned short)(2 * i), t0 = (unsigned short)(b0 + 1), b1 = (unsigned short)(b0 + 2), t1 = (unsigned short)(b0 + 3);
        idx.insert(idx.end(), {b0, t0, b1, t0, t1, b1});
    }
    for (int cap = 0; cap < 2; ++cap) {
        float y = cap ? height : 0, ny = cap ? 1.0f : -1.0f;
        unsigned short c = vert(0, y, 0, 0, ny, 0, 0.5f, 0.5f);
        unsigned short first = (unsigned short)(c + 1);
        for (int i = 0; i <= slices; ++i) {
            float a = float(i) / slices * 2 * PI;
            vert(std::cos(a) * radius, y, std::sin(a) * radius, 0, ny, 0, 0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a));
        }
        for (int i = 0; i < slices; ++i) {
            unsigned short p0 = (unsigned short)(first + i), p1 = (unsigned short)(first + i + 1);
            if (cap) idx.insert(idx.end(), {c, p1, p0});
            else idx.insert(idx.end(), {c, p0, p1});
        }
    }
    Mesh m{};
    m.vertexCount = int(v.size() / 3);
    m.triangleCount = int(idx.size() / 3);
    m.vertices = (float*)MemAlloc(unsigned(v.size() * sizeof(float)));
    m.normals = (float*)MemAlloc(unsigned(n.size() * sizeof(float)));
    m.texcoords = (float*)MemAlloc(unsigned(t.size() * sizeof(float)));
    m.indices = (unsigned short*)MemAlloc(unsigned(idx.size() * sizeof(unsigned short)));
    std::memcpy(m.vertices, v.data(), v.size() * sizeof(float));
    std::memcpy(m.normals, n.data(), n.size() * sizeof(float));
    std::memcpy(m.texcoords, t.data(), t.size() * sizeof(float));
    std::memcpy(m.indices, idx.data(), idx.size() * sizeof(unsigned short));
    UploadMesh(&m, false);
    return m;
}

// ===========================================================================
// Images and textures
// ===========================================================================
Image LoadImage(const char* fileName) {
    Image img{};
    int w, h, comp;
    unsigned char* data = stbi_load(fileName, &w, &h, &comp, 4);
    if (!data) {
        TraceLog(LOG_WARNING, "IMAGE: cannot load %s", fileName);
        return img;
    }
    img.data = MemAlloc(unsigned(w * h * 4));
    std::memcpy(img.data, data, size_t(w) * h * 4);
    stbi_image_free(data);
    img.width = w;
    img.height = h;
    img.mipmaps = 1;
    img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return img;
}

Image GenImageColor(int w, int h, Color c) {
    Image img{};
    Color* px = (Color*)MemAlloc(unsigned(w * h * 4));
    for (int i = 0; i < w * h; ++i) px[i] = c;
    img.data = px;
    img.width = w;
    img.height = h;
    img.mipmaps = 1;
    img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return img;
}

void UnloadImage(Image img) { std::free(img.data); }

Texture2D LoadTextureFromImage(Image img) {
    Texture2D t{};
    if (!img.data || img.width <= 0 || img.height <= 0) return t;
    size_t n = size_t(img.width) * img.height;
    int id = 0;
    if (img.format == PIXELFORMAT_UNCOMPRESSED_R32) {
        std::vector<uint16_t> half(n);
        const float* f = (const float*)img.data;
        for (size_t i = 0; i < n; ++i) half[i] = toHalf(f[i]);
        id = vkr::createTexture(img.width, img.height, vkr::FMT_R16F, half.data());
    } else {
        std::vector<unsigned char> rgba(n * 4);
        const unsigned char* s = (const unsigned char*)img.data;
        for (size_t i = 0; i < n; ++i) {
            unsigned char* d = &rgba[i * 4];
            switch (img.format) {
                case PIXELFORMAT_UNCOMPRESSED_GRAYSCALE: d[0] = d[1] = d[2] = s[i]; d[3] = 255; break;
                case PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA: d[0] = d[1] = d[2] = s[2 * i]; d[3] = s[2 * i + 1]; break;
                case PIXELFORMAT_UNCOMPRESSED_R8G8B8: d[0] = s[3 * i]; d[1] = s[3 * i + 1]; d[2] = s[3 * i + 2]; d[3] = 255; break;
                case PIXELFORMAT_UNCOMPRESSED_R8G8B8A8: std::memcpy(d, s + 4 * i, 4); break;
                default:
                    TraceLog(LOG_WARNING, "TEXTURE: pixel format %d is not supported by the Vulkan build", img.format);
                    return t;
            }
        }
        id = vkr::createTexture(img.width, img.height, vkr::FMT_RGBA8, rgba.data());
    }
    t.id = unsigned(id);
    t.width = img.width;
    t.height = img.height;
    t.mipmaps = 1;
    t.format = img.format;
    return t;
}

void UnloadTexture(Texture2D t) { vkr::destroyTexture(int(t.id)); }
void GenTextureMipmaps(Texture2D* t) {
    vkr::useMipmaps(int(t->id));
    t->mipmaps = vkr::mipLevels(int(t->id));
}
void SetTextureFilter(Texture2D t, int filter) { vkr::setSampler(int(t.id), filter, -1); }
void SetTextureWrap(Texture2D t, int wrap) { vkr::setSampler(int(t.id), -1, wrap); }

// ===========================================================================
// Shapes and textures in 2D
// ===========================================================================
void DrawRectangleRec(Rectangle r, Color c) { rect(r.x, r.y, r.width, r.height, c, c, c, c); }
void DrawRectangle(int x, int y, int w, int h, Color c) { rect(float(x), float(y), float(w), float(h), c, c, c, c); }
void DrawRectangleGradientV(int x, int y, int w, int h, Color top, Color bottom) {
    rect(float(x), float(y), float(w), float(h), top, bottom, bottom, top);
}
void DrawRectangleGradientH(int x, int y, int w, int h, Color left, Color right) {
    rect(float(x), float(y), float(w), float(h), left, left, right, right);
}
void DrawRectangleLinesEx(Rectangle r, float t, Color c) {
    if (t > r.width || t > r.height) t = r.width >= r.height ? r.height / 2 : r.width / 2;
    DrawRectangleRec({r.x, r.y, r.width, t}, c);
    DrawRectangleRec({r.x, r.y + r.height - t, r.width, t}, c);
    DrawRectangleRec({r.x, r.y + t, t, r.height - 2 * t}, c);
    DrawRectangleRec({r.x + r.width - t, r.y + t, t, r.height - 2 * t}, c);
}
void DrawRectangleRounded(Rectangle r, float roundness, int segments, Color c) {
    if (roundness <= 0 || r.width < 1 || r.height < 1) {
        DrawRectangleRec(r, c);
        return;
    }
    roundness = std::min(roundness, 1.0f);
    float rad = (r.width > r.height ? r.height : r.width) * roundness / 2;
    if (rad <= 0) return;
    if (segments < 4) segments = 8;
    DrawRectangleRec({r.x + rad, r.y, r.width - 2 * rad, r.height}, c);
    DrawRectangleRec({r.x, r.y + rad, rad, r.height - 2 * rad}, c);
    DrawRectangleRec({r.x + r.width - rad, r.y + rad, rad, r.height - 2 * rad}, c);
    fan({r.x + rad, r.y + rad}, rad, 180, 270, segments, c);
    fan({r.x + r.width - rad, r.y + rad}, rad, 270, 360, segments, c);
    fan({r.x + r.width - rad, r.y + r.height - rad}, rad, 0, 90, segments, c);
    fan({r.x + rad, r.y + r.height - rad}, rad, 90, 180, segments, c);
}
void DrawTriangle(Vector2 a, Vector2 b, Vector2 c, Color col) { tri(a, b, c, col); }
void DrawCircleV(Vector2 c, float r, Color col) { fan(c, r, 0, 360, 36, col); }
void DrawRing(Vector2 c, float inner, float outer, float startAngle, float endAngle, int segments, Color col) {
    if (segments < 4) segments = 36;
    float a0 = startAngle * PI / 180, a1 = endAngle * PI / 180;
    for (int i = 0; i < segments; ++i) {
        float u = a0 + (a1 - a0) * i / segments, v = a0 + (a1 - a0) * (i + 1) / segments;
        Vector2 p0{c.x + std::cos(u) * inner, c.y + std::sin(u) * inner}, p1{c.x + std::cos(u) * outer, c.y + std::sin(u) * outer};
        Vector2 p2{c.x + std::cos(v) * outer, c.y + std::sin(v) * outer}, p3{c.x + std::cos(v) * inner, c.y + std::sin(v) * inner};
        tri(p0, p1, p2, col);
        tri(p0, p2, p3, col);
    }
}
void DrawCircleLinesV(Vector2 c, float r, Color col) {
    const int segs = 36;
    for (int i = 0; i < segs; ++i) {
        float a0 = float(i) / segs * 2 * PI, a1 = float(i + 1) / segs * 2 * PI;
        DrawLineEx({c.x + std::cos(a0) * r, c.y + std::sin(a0) * r}, {c.x + std::cos(a1) * r, c.y + std::sin(a1) * r}, 1, col);
    }
}
void DrawLineEx(Vector2 a, Vector2 b, float thick, Color c) {
    Vector2 d = {b.x - a.x, b.y - a.y};
    float len = std::sqrt(d.x * d.x + d.y * d.y);
    if (len <= 0 || thick <= 0) return;
    float s = thick / (2 * len);
    Vector2 n = {-d.y * s, d.x * s};
    quad(0, {a.x - n.x, a.y - n.y, 0}, {a.x + n.x, a.y + n.y, 0}, {b.x + n.x, b.y + n.y, 0}, {b.x - n.x, b.y - n.y, 0}, {0, 0}, {0, 1}, {1, 1},
         {1, 0}, c, c, c, c);
}

void DrawTexturePro(Texture2D tex, Rectangle src, Rectangle dst, Vector2 origin, float rotation, Color tint) {
    if (tex.id == 0) return;
    float W = float(tex.width), H = float(tex.height);
    bool flipX = false;
    if (src.width < 0) {
        flipX = true;
        src.width *= -1;
    }
    if (src.height < 0) src.y -= src.height;
    Vector3 tl, tr, bl, br;
    if (rotation == 0) {
        float x = dst.x - origin.x, y = dst.y - origin.y;
        tl = {x, y, 0};
        tr = {x + dst.width, y, 0};
        bl = {x, y + dst.height, 0};
        br = {x + dst.width, y + dst.height, 0};
    } else {
        float s = std::sin(rotation * DEG2RAD), c = std::cos(rotation * DEG2RAD);
        float x = dst.x, y = dst.y, dx = -origin.x, dy = -origin.y;
        tl = {x + dx * c - dy * s, y + dx * s + dy * c, 0};
        tr = {x + (dx + dst.width) * c - dy * s, y + (dx + dst.width) * s + dy * c, 0};
        bl = {x + dx * c - (dy + dst.height) * s, y + dx * s + (dy + dst.height) * c, 0};
        br = {x + (dx + dst.width) * c - (dy + dst.height) * s, y + (dx + dst.width) * s + (dy + dst.height) * c, 0};
    }
    float u0 = (flipX ? src.x + src.width : src.x) / W, u1 = (flipX ? src.x : src.x + src.width) / W;
    float v0 = src.y / H, v1 = (src.y + src.height) / H;
    quad(int(tex.id), tl, bl, br, tr, {u0, v0}, {u0, v1}, {u1, v1}, {u1, v0}, tint, tint, tint, tint);
}

void DrawBillboard(Camera cam, Texture2D tex, Vector3 pos, float scale, Color tint) {
    if (tex.id == 0) return;
    Vector2 size = {scale * std::fabs(float(tex.width) / tex.height), scale};
    Matrix view = MatrixLookAt(cam.position, cam.target, cam.up);
    Vector3 right = Vector3Scale({view.m0, view.m4, view.m8}, size.x);
    Vector3 up = Vector3Scale({0, 1, 0}, size.y);
    Vector3 o = Vector3Add(Vector3Scale(Vector3Normalize(right), size.x / 2), Vector3Scale(Vector3Normalize(up), size.y / 2));
    Vector3 p0 = Vector3Add(Vector3Subtract(Vector3Zero(), o), pos);
    Vector3 p1 = Vector3Add(Vector3Subtract(right, o), pos);
    Vector3 p2 = Vector3Add(Vector3Subtract(Vector3Add(up, right), o), pos);
    Vector3 p3 = Vector3Add(Vector3Subtract(up, o), pos);
    quad(int(tex.id), p0, p1, p2, p3, {0, 1}, {1, 1}, {1, 0}, {0, 0}, tint, tint, tint, tint);
}

// ===========================================================================
// Fonts and text
// ===========================================================================
Font LoadFontEx(const char* fileName, int fontSize, int* codepoints, int count) {
    Font font{};
    FILE* f = std::fopen(fileName, "rb");
    if (!f) {
        TraceLog(LOG_WARNING, "FONT: cannot open %s", fileName);
        return font;
    }
    std::vector<unsigned char> data;
    std::fseek(f, 0, SEEK_END);
    data.resize(size_t(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    size_t got = std::fread(data.data(), 1, data.size(), f);
    std::fclose(f);
    stbtt_fontinfo info;
    if (got != data.size() || !stbtt_InitFont(&info, data.data(), 0)) return font;

    std::vector<int> cps;
    if (codepoints && count > 0) cps.assign(codepoints, codepoints + count);
    else
        for (int c = 32; c < 127; ++c) cps.push_back(c);
    const int pad = 4;
    float scale = stbtt_ScaleForPixelHeight(&info, float(fontSize));
    int ascent, descent, gap;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);

    struct G {
        unsigned char* bmp = nullptr;
        int w = 0, h = 0;
    };
    std::vector<G> bm(cps.size());
    font.glyphCount = int(cps.size());
    font.glyphPadding = pad;
    font.baseSize = fontSize;
    font.glyphs = (GlyphInfo*)MemAlloc(unsigned(cps.size() * sizeof(GlyphInfo)));
    font.recs = (Rectangle*)MemAlloc(unsigned(cps.size() * sizeof(Rectangle)));
    double area = 0;
    for (size_t i = 0; i < cps.size(); ++i) {
        GlyphInfo& g = font.glyphs[i];
        g.value = cps[i];
        if (stbtt_FindGlyphIndex(&info, cps[i]) > 0) {
            bm[i].bmp = stbtt_GetCodepointBitmap(&info, scale, scale, cps[i], &bm[i].w, &bm[i].h, &g.offsetX, &g.offsetY);
            int adv;
            stbtt_GetCodepointHMetrics(&info, cps[i], &adv, nullptr);
            g.advanceX = int(float(adv) * scale);
            g.offsetY += int(float(ascent) * scale);
            if (cps[i] == 32) {  // an empty box for the space, as raylib makes
                bm[i].w = g.advanceX;
                bm[i].h = fontSize;
            }
        }
        area += double(bm[i].w + 2 * pad) * (bm[i].h + 2 * pad);
    }
    // shelf packing
    int W = 64;
    while (double(W) * W < area * 1.3) W *= 2;
    int x = 0, y = 0, row = 0;
    for (size_t i = 0; i < cps.size(); ++i) {
        int w = bm[i].w + 2 * pad, h = bm[i].h + 2 * pad;
        if (x + w > W) {
            x = 0;
            y += row;
            row = 0;
        }
        font.recs[i] = {float(x + pad), float(y + pad), float(bm[i].w), float(bm[i].h)};
        x += w;
        row = std::max(row, h);
    }
    int H = y + row;
    std::vector<unsigned char> px(size_t(W) * H * 4, 0);
    for (size_t i = 0; i < px.size(); i += 4) px[i] = px[i + 1] = px[i + 2] = 255;
    for (size_t i = 0; i < cps.size(); ++i) {
        if (bm[i].bmp && cps[i] != 32)
            for (int r = 0; r < bm[i].h; ++r)
                for (int c = 0; c < bm[i].w; ++c)
                    px[(size_t(font.recs[i].y + r) * W + size_t(font.recs[i].x + c)) * 4 + 3] = bm[i].bmp[r * bm[i].w + c];
        if (bm[i].bmp) stbtt_FreeBitmap(bm[i].bmp, nullptr);
    }
    Image atlas{px.data(), W, H, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    font.texture = LoadTextureFromImage(atlas);
    return font;
}

void UnloadFont(Font font) {
    UnloadTexture(font.texture);
    std::free(font.recs);
    std::free(font.glyphs);
}

void DrawTextEx(Font font, const char* text, Vector2 pos, float fontSize, float spacing, Color tint) {
    if (!font.glyphs || !text) return;
    float k = fontSize / font.baseSize, ox = 0, oy = 0;
    for (int i = 0; text[i];) {
        int bytes = 0, cp = nextCodepoint(text + i, &bytes);
        int gi = glyphIndex(font, cp);
        if (cp == '\n') {
            oy += fontSize;
            ox = 0;
        } else {
            if (cp != ' ' && cp != '\t') {
                const GlyphInfo& g = font.glyphs[gi];
                const Rectangle& r = font.recs[gi];
                float p = float(font.glyphPadding);
                Rectangle dst = {pos.x + ox + g.offsetX * k - p * k, pos.y + oy + g.offsetY * k - p * k, (r.width + 2 * p) * k, (r.height + 2 * p) * k};
                Rectangle src = {r.x - p, r.y - p, r.width + 2 * p, r.height + 2 * p};
                DrawTexturePro(font.texture, src, dst, {0, 0}, 0, tint);
            }
            const GlyphInfo& g = font.glyphs[gi];
            ox += (g.advanceX == 0 ? font.recs[gi].width : float(g.advanceX)) * k + spacing;
        }
        i += bytes;
    }
}

Vector2 MeasureTextEx(Font font, const char* text, float fontSize, float spacing) {
    Vector2 size{};
    if (!font.glyphs || !text || !text[0]) return size;
    float k = fontSize / font.baseSize, w = 0, widest = 0, h = fontSize;
    int count = 0, most = 0;
    for (int i = 0; text[i];) {
        int bytes = 0, cp = nextCodepoint(text + i, &bytes);
        int gi = glyphIndex(font, cp);
        i += bytes;
        ++count;
        if (cp != '\n') {
            if (font.glyphs[gi].advanceX > 0) w += font.glyphs[gi].advanceX;
            else w += font.recs[gi].width + font.glyphs[gi].offsetX;
        } else {
            widest = std::max(widest, w);
            count = 0;
            w = 0;
            h += fontSize;
        }
        most = std::max(most, count);
    }
    widest = std::max(widest, w);
    size.x = widest * k + float(most - 1) * spacing;
    size.y = h;
    return size;
}
