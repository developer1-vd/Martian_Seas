#include "touch.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

#include "gfx.hpp"
#include "i18n.hpp"

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>

// The browser's fingers, kept by id in canvas pixels. raylib's own touch data
// keeps counting a finger after it lifts, so the game reads them here instead.
EM_JS(void, msTouchInstall, (), {
    if (Module.msTouch) return;
    var T = Module.msTouch = {pts: {}, seen: 0};
    var c = Module.canvas;
    function on(e) {
        var r = c.getBoundingClientRect();
        for (var i = 0; i < e.changedTouches.length; i++) {
            var t = e.changedTouches[i];
            if (e.type == 'touchend' || e.type == 'touchcancel') delete T.pts[t.identifier];
            else T.pts[t.identifier] = {x: (t.clientX - r.left) * c.width / r.width, y: (t.clientY - r.top) * c.height / r.height};
        }
        T.seen = 1;
    }
    ['touchstart', 'touchmove', 'touchend', 'touchcancel'].forEach(function(n) { c.addEventListener(n, on, {passive: true}); });
});
EM_JS(int, msTouchSeen, (), { return Module.msTouch ? Module.msTouch.seen : 0; });
EM_JS(int, msTouchCount, (), { return Module.msTouch ? Object.keys(Module.msTouch.pts).length : 0; });
EM_JS(int, msTouchGet, (int i, float* x, float* y), {
    var k = Object.keys(Module.msTouch.pts);
    var p = Module.msTouch.pts[k[i]];
    HEAPF32[x >> 2] = p.x;
    HEAPF32[y >> 2] = p.y;
    return Number(k[i]) & 0x7fffffff;
});
#endif

namespace touch {

int mode = AUTO;

const char* modeName(int m) { return tr(m == ON ? "On" : m == OFF ? "Off" : "Auto"); }

namespace {

float K() { return gfx.ui(); }
float RW() { return GetScreenWidth() / K(); }

struct Finger {
    int id;
    Vector2 p;  // 1080p units
};
std::vector<Finger> fingers, lastFingers;
std::vector<Vector2> taps;  // fingers that touched down this frame

// What each finger is doing in the game.
enum Owner { O_STICK = -1, O_LOOK = -2 };
std::map<int, int> owner;  // finger id -> button, O_STICK or O_LOOK
Scene scene;
bool sceneFresh = false, sceneLive = false;
bool heldB[BUTTON_COUNT], pressedB[BUTTON_COUNT];
Vector2 stickCenter{0, 0}, stickVec{0, 0}, lookD{0, 0};
const float kStickR = 110;

struct Spot {
    float x, y, r;
    const char* label;
    bool shown;
};

// Where each button goes for this scene (1080p units).
Spot spot(Button b) {
    float W = RW();
    const Scene& s = scene;
    switch (b) {
        case FIRE: return {W - 230, 800, 100, "Fire", !s.space && !s.explore};
        case JUMP: return {W - 420, 905, 72, "Jump", !s.space};
        case DOWN: return {W - 430, 760, 55, "Down", !s.space && s.vehicle};
        case WING: return {W - 590, 950, 58, "Glide", !s.space};
        case USE: return {W - 340, 610, 52, "Drive", !s.space};
        case ROVER: return {W - 480, 640, 52, "Rover", !s.space};
        case GUN: return {W - 200, 600, 52, "Gun", !s.space && !s.explore};
        case MENU: return {W - 60, 190, 40, "Menu", true};
        case CAMERA: return {W - 60, 280, 40, "Cam", true};
        case SCORES: return {W - 60, 370, 40, "Scores", !s.space && !s.explore};
        case CHAT: return {W - 60, 460, 40, "Chat", !s.space && s.chat};
        case TALK: return {W - 60, 550, 40, "Talk", !s.space && s.talk};
        case LAUNCH: return {W / 2, 760, 70, "Launch", !s.space && s.lander};
        case BRAKE: return {W - 420, 905, 72, "Brake", s.space};
        case BOOST: return {W - 230, 800, 100, "Boost", s.space};
        case MELEE: return {W - 90, 950, 52, "Melee", !s.space && !s.explore};
        case GRENADE: return {W - 560, 800, 52, "Grenade", !s.space && !s.explore};
        case STARMAP: return {W - 60, 640, 40, "Stars", s.space};
        case PISTOL: return {W - 360, 960, 46, "Pistol", !s.space && !s.explore};
        case EMOTE: return {W - 60, 640, 40, "Emote", !s.space};
        case UPGRADE: return {W - 60, 730, 40, "Upgrade", !s.space && s.survival};
        default: return {0, 0, 0, "", false};
    }
}

bool inside(Vector2 p, const Spot& s) {
    float dx = p.x - s.x, dy = p.y - s.y;
    float r = s.r + 14;  // a little larger than drawn: easier to hit
    return dx * dx + dy * dy <= r * r;
}

void readFingers() {
    lastFingers = fingers;
    fingers.clear();
#if defined(__EMSCRIPTEN__)
    msTouchInstall();
    int n = msTouchCount();
    for (int i = 0; i < n; ++i) {
        float x = 0, y = 0;
        int id = msTouchGet(i, &x, &y);
        fingers.push_back({id, {x / K(), y / K()}});
    }
#endif
    // the mouse as one finger (a desktop, or a browser with a mouse)
    if (fingers.empty() && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        Vector2 m = GetMousePosition();
        fingers.push_back({1 << 30, {m.x / K(), m.y / K()}});
    }
    taps.clear();
    for (auto& f : fingers) {
        bool was = std::any_of(lastFingers.begin(), lastFingers.end(), [&](const Finger& o) { return o.id == f.id; });
        if (!was) taps.push_back(f.p);
    }
}

const Finger* lastOf(int id) {
    for (auto& f : lastFingers) if (f.id == id) return &f;
    return nullptr;
}

}  // namespace

bool active() {
    if (mode == ON) return true;
    if (mode == OFF) return false;
#if defined(__EMSCRIPTEN__)
    msTouchInstall();
    return msTouchSeen() != 0;
#else
    return false;
#endif
}

void gameFrame(const Scene& s) {
    scene = s;
    sceneFresh = true;
}

void poll() {
    readFingers();
    std::fill(std::begin(pressedB), std::end(pressedB), false);
    std::fill(std::begin(heldB), std::end(heldB), false);
    stickVec = lookD = {0, 0};
    sceneLive = sceneFresh && active();
    sceneFresh = false;
    if (!sceneLive) {
        owner.clear();
        return;
    }
    // fingers that lifted give up what they held
    for (auto it = owner.begin(); it != owner.end();) {
        bool still = std::any_of(fingers.begin(), fingers.end(), [&](const Finger& f) { return f.id == it->first; });
        it = still ? std::next(it) : owner.erase(it);
    }
    for (auto& f : fingers) {
        auto it = owner.find(f.id);
        if (it == owner.end()) {  // a new finger: a button, the stick or looking
            int got = O_LOOK;
            for (int b = 0; b < BUTTON_COUNT; ++b) {
                Spot s = spot(Button(b));
                if (s.shown && inside(f.p, s)) { got = b; break; }
            }
            if (got == O_LOOK && f.p.x < RW() * 0.42f && f.p.y > 300 &&
                std::none_of(owner.begin(), owner.end(), [](const std::pair<const int, int>& o) { return o.second == O_STICK; })) {
                got = O_STICK;
                stickCenter = {std::clamp(f.p.x, kStickR + 20, RW() * 0.42f), std::clamp(f.p.y, 300.0f, 1080 - kStickR - 20)};
            }
            it = owner.emplace(f.id, got).first;
            if (got >= 0) pressedB[got] = true;
        }
        int o = it->second;
        if (o >= 0) heldB[o] = true;
        else if (o == O_STICK) {
            Vector2 d{(f.p.x - stickCenter.x) / kStickR, (f.p.y - stickCenter.y) / kStickR};
            float l = std::sqrt(d.x * d.x + d.y * d.y);
            if (l > 1) d = {d.x / l, d.y / l};
            stickVec = d;
        } else if (const Finger* was = lastOf(f.id)) {
            lookD.x += f.p.x - was->p.x;
            lookD.y += f.p.y - was->p.y;
        }
    }
}

bool held(Button b) { return sceneLive && heldB[b]; }
bool tap(Vector2& at) {
    if (taps.empty()) return false;
    at = taps.front();
    return true;
}

bool pressed(Button b) { return sceneLive && pressedB[b]; }
Vector2 stick() { return sceneLive ? stickVec : Vector2{0, 0}; }
Vector2 look() { return sceneLive ? lookD : Vector2{0, 0}; }

void draw() {
    if (!active()) return;
    const float k = K();
    // the joystick: where the thumb went down, or a hint where to put it
    bool stickOn = std::any_of(owner.begin(), owner.end(), [](const std::pair<const int, int>& o) { return o.second == O_STICK; });
    Vector2 c = stickOn ? stickCenter : Vector2{230, 820};
    DrawCircleV({c.x * k, c.y * k}, kStickR * k, {0, 0, 0, (unsigned char)(stickOn ? 70 : 40)});
    DrawRing({c.x * k, c.y * k}, (kStickR - 3) * k, kStickR * k, 0, 360, 48, {255, 255, 255, (unsigned char)(stickOn ? 150 : 80)});
    Vector2 knob{c.x + stickVec.x * kStickR, c.y + stickVec.y * kStickR};
    DrawCircleV({knob.x * k, knob.y * k}, 46 * k, {255, 255, 255, (unsigned char)(stickOn ? 120 : 60)});
    if (!stickOn) gfx.textCentered(tr(scene.space ? "Fly" : "Move"), c.x, c.y + kStickR + 8, 22, {255, 255, 255, 110});

    for (int b = 0; b < BUTTON_COUNT; ++b) {
        Spot s = spot(Button(b));
        if (!s.shown) continue;
        bool on = heldB[b];
        DrawCircleV({s.x * k, s.y * k}, s.r * k, on ? Color{255, 205, 90, 150} : Color{0, 0, 0, 90});
        DrawRing({s.x * k, s.y * k}, (s.r - 3) * k, s.r * k, 0, 360, 40, {255, 255, 255, 150});
        std::string label = tr(s.label);
        float size = std::min(s.r * 0.5f, 30.0f);
        while (size > 12 && gfx.textWidth(label, size, true) > s.r * 1.8f) size -= 1;
        gfx.textCentered(label, s.x, s.y - size * 0.62f, size, on ? Color{30, 20, 5, 255} : Color{255, 255, 255, 220}, true);
    }
}

// ---------------------------------------------------------------------------
// On-screen keyboard
// ---------------------------------------------------------------------------
namespace {
bool shift = false;
enum { K_SHIFT = -1, K_BACK = -2, K_CANCEL = -3, K_DONE = -4 };
struct Key {
    float x, y, w, h;
    int code;
    std::string label;
};
const float kKeyH = 84, kGap = 8, kRows = 5;

std::vector<Key> layout() {
    std::vector<Key> keys;
    float W = RW();
    float unit = std::min(140.0f, (W - 40) / 10.0f);
    float left = (W - unit * 10) / 2;
    float top = 1080 - kRows * (kKeyH + kGap) - 12;
    auto row = [&](int r, float indent, const std::string& chars) {
        for (size_t i = 0; i < chars.size(); ++i) {
            char ch = chars[i];
            if (shift && ch >= 'a' && ch <= 'z') ch = char(ch - 32);
            keys.push_back({left + indent + i * unit, top + r * (kKeyH + kGap), unit - kGap, kKeyH, ch, std::string(1, ch)});
        }
    };
    row(0, 0, "1234567890");
    row(1, 0, "qwertyuiop");
    row(2, unit * 0.5f, "asdfghjkl");
    float y3 = top + 3 * (kKeyH + kGap), y4 = top + 4 * (kKeyH + kGap);
    keys.push_back({left, y3, unit * 1.5f - kGap, kKeyH, K_SHIFT, tr("Shift")});
    row(3, unit * 1.5f, "zxcvbnm");
    keys.push_back({left + unit * 8.5f, y3, unit * 1.5f - kGap, kKeyH, K_BACK, tr("Delete")});
    keys.push_back({left, y4, unit * 1.5f - kGap, kKeyH, K_CANCEL, tr("Cancel")});
    row(4, unit * 1.5f, "-_.@");
    keys.push_back({left + unit * 5.5f, y4, unit * 2 - kGap, kKeyH, ' ', tr("Space")});
    keys.push_back({left + unit * 7.5f, y4, unit * 1 - kGap, kKeyH, '?', "?"});
    keys.push_back({left + unit * 8.5f, y4, unit * 1.5f - kGap, kKeyH, K_DONE, tr("Done")});
    return keys;
}
}  // namespace

float keyboardTop() { return 1080 - kRows * (kKeyH + kGap) - 12; }

int keyboard(std::string& text, size_t maxLen, bool) {
    if (!active()) return 0;
    int result = 0;
    std::vector<Key> keys = layout();
    for (Vector2 t : taps)
        for (auto& key : keys) {
            if (t.x < key.x || t.x > key.x + key.w + kGap || t.y < key.y || t.y > key.y + key.h + kGap) continue;
            if (key.code == K_SHIFT) shift = !shift;
            else if (key.code == K_BACK) {
                while (!text.empty() && ((unsigned char)text.back() & 0xC0) == 0x80) text.pop_back();
                if (!text.empty()) text.pop_back();
            } else if (key.code == K_CANCEL) result = -1;
            else if (key.code == K_DONE) result = 1;
            else if (text.size() < maxLen) {
                text += char(key.code);
                shift = false;
            }
            break;
        }
    return result;
}

void drawKeyboard() {
    if (!active()) return;
    const float k = K();
    float top = keyboardTop();
    DrawRectangleRec({0, (top - 12) * k, float(GetScreenWidth()), (1080 - top + 12) * k}, {8, 6, 12, 215});
    for (auto& key : layout()) {
        bool special = key.code < 0 || key.code == ' ';
        bool lit = key.code == K_SHIFT && shift;
        Color bg = lit ? Color{255, 205, 90, 220} : special ? Color{60, 52, 78, 230} : Color{38, 33, 52, 230};
        DrawRectangleRounded({key.x * k, key.y * k, key.w * k, key.h * k}, 0.18f, 6, bg);
        float size = key.label.size() > 1 ? 26 : 38;
        gfx.textCentered(key.label, key.x + key.w / 2, key.y + key.h / 2 - size * 0.62f, size, lit ? Color{30, 20, 5, 255} : Color{240, 236, 230, 255},
                         key.label.size() > 1);
    }
}

}  // namespace touch
