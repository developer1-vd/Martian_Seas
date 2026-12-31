#include "pad.hpp"

#include <cctype>
#include <cmath>
#include <string>

namespace pad {
namespace {
int gPad = -1;              // the controller in use
bool gActive = false;
double gPlayAt = -10;       // the last time the game asked for game controls
Brand gBrand = XBOX;
// edges for the stick used as a D-pad in menus
bool gStick[4] = {}, gStickWas[4] = {};
double gStickAt[4] = {};
bool gRepeat[4] = {};
Vector2 gLastMouse{};

float dz(float v, float zone = 0.18f) {
    float a = std::fabs(v);
    if (a < zone) return 0;
    return std::copysign((a - zone) / (1 - zone), v);
}
Vector2 stick(int ax, int ay) {
    if (gPad < 0) return {0, 0};
    float x = GetGamepadAxisMovement(gPad, ax), y = GetGamepadAxisMovement(gPad, ay);
    float len = std::sqrt(x * x + y * y);
    if (len < 0.18f) return {0, 0};
    float k = std::fmin(1.0f, (len - 0.18f) / 0.82f) / len;
    return {x * k, y * k};
}
}  // namespace

void poll() {
    if (gPad < 0 || !IsGamepadAvailable(gPad)) {
        gPad = -1;
        for (int i = 0; i < 4; ++i)
            if (IsGamepadAvailable(i)) { gPad = i; break; }
        if (gPad >= 0) {
            std::string n = GetGamepadName(gPad) ? GetGamepadName(gPad) : "";
            for (auto& c : n) c = char(std::tolower((unsigned char)c));
            bool ps = n.find("playstation") != std::string::npos || n.find("dualsense") != std::string::npos ||
                      n.find("dualshock") != std::string::npos || n.find("ps4") != std::string::npos || n.find("ps5") != std::string::npos ||
                      n.find("sony") != std::string::npos || n.find("wireless controller") != std::string::npos;
            gBrand = ps ? PLAYSTATION : XBOX;
        }
    }
    // which was used last: the controller, or the mouse and keys
    Vector2 m = GetMousePosition();
    if (std::fabs(m.x - gLastMouse.x) + std::fabs(m.y - gLastMouse.y) > 2 || GetKeyPressed() != 0) gActive = false;
    gLastMouse = m;
    if (gPad >= 0) {
        for (int b = 1; b <= 17; ++b) if (IsGamepadButtonDown(gPad, b)) gActive = true;
        Vector2 l = leftStick(), r = rightStick();
        if (l.x || l.y || r.x || r.y) gActive = true;
        if (trigger(false) > 0.2f || trigger(true) > 0.2f) gActive = true;
    }
    // the left stick as arrow keys (up, down, left, right), repeating while held
    Vector2 l = leftStick();
    bool now[4] = {l.y < -0.5f, l.y > 0.5f, l.x < -0.5f, l.x > 0.5f};
    double t = GetTime();
    for (int i = 0; i < 4; ++i) {
        gStickWas[i] = gStick[i];
        gStick[i] = now[i];
        gRepeat[i] = false;
        if (now[i] && !gStickWas[i]) gStickAt[i] = t + 0.35;
        else if (now[i] && t > gStickAt[i]) gRepeat[i] = true, gStickAt[i] = t + 0.09;
    }
}

bool connected() { return gPad >= 0; }
bool active() { return gPad >= 0 && gActive; }
Brand brand() { return gBrand; }
Vector2 leftStick() { return stick(GAMEPAD_AXIS_LEFT_X, GAMEPAD_AXIS_LEFT_Y); }
Vector2 rightStick() { return stick(GAMEPAD_AXIS_RIGHT_X, GAMEPAD_AXIS_RIGHT_Y); }
float trigger(bool right) {
    if (gPad < 0) return 0;
    float a = GetGamepadAxisMovement(gPad, right ? GAMEPAD_AXIS_RIGHT_TRIGGER : GAMEPAD_AXIS_LEFT_TRIGGER);
    float v = (a + 1) * 0.5f;  // -1 (let go) .. 1 (pulled)
    if (IsGamepadButtonDown(gPad, right ? GAMEPAD_BUTTON_RIGHT_TRIGGER_2 : GAMEPAD_BUTTON_LEFT_TRIGGER_2)) v = std::fmax(v, 1.0f);
    return dz(std::fmin(1.0f, std::fmax(0.0f, v)), 0.08f);
}
bool down(int b) { return gPad >= 0 && IsGamepadButtonDown(gPad, b); }
bool pressed(int b) { return gPad >= 0 && IsGamepadButtonPressed(gPad, b); }
void gameplay() { gPlayAt = GetTime(); }
bool playing() { return GetTime() - gPlayAt < 0.15; }

const char* name(int b) {
    bool ps = gBrand == PLAYSTATION;
    switch (b) {
        case GAMEPAD_BUTTON_RIGHT_FACE_DOWN: return ps ? "Cross" : "A";
        case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: return ps ? "Circle" : "B";
        case GAMEPAD_BUTTON_RIGHT_FACE_LEFT: return ps ? "Square" : "X";
        case GAMEPAD_BUTTON_RIGHT_FACE_UP: return ps ? "Triangle" : "Y";
        case GAMEPAD_BUTTON_LEFT_TRIGGER_1: return ps ? "L1" : "LB";
        case GAMEPAD_BUTTON_LEFT_TRIGGER_2: return ps ? "L2" : "LT";
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_1: return ps ? "R1" : "RB";
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_2: return ps ? "R2" : "RT";
        case GAMEPAD_BUTTON_MIDDLE_LEFT: return ps ? "Create" : "View";
        case GAMEPAD_BUTTON_MIDDLE_RIGHT: return ps ? "Options" : "Menu";
        case GAMEPAD_BUTTON_LEFT_THUMB: return ps ? "L3" : "LS";
        case GAMEPAD_BUTTON_RIGHT_THUMB: return ps ? "R3" : "RS";
        case GAMEPAD_BUTTON_LEFT_FACE_UP: return "D-pad up";
        case GAMEPAD_BUTTON_LEFT_FACE_DOWN: return "D-pad down";
        case GAMEPAD_BUTTON_LEFT_FACE_LEFT: return "D-pad left";
        case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: return "D-pad right";
        default: return "?";
    }
}
}  // namespace pad

// The keys the controller stands in for.
//   Menus:   D-pad / left stick = arrows, A = Enter, B = Esc, Menu = Esc,
//            LB / RB = Q / E (tabs), Y = Tab.
//   Playing: Menu = Esc, View (held) = Tab, LS = V (camera), D-pad down (held) = H (emotes).
namespace {
int padKeyFor(int key, bool& held) {
    using namespace pad;
    held = false;
    if (playing()) {
        switch (key) {
            case KEY_ESCAPE: return GAMEPAD_BUTTON_MIDDLE_RIGHT;
            case KEY_TAB: held = true; return GAMEPAD_BUTTON_MIDDLE_LEFT;
            case KEY_V: return GAMEPAD_BUTTON_LEFT_THUMB;
            case KEY_H: return GAMEPAD_BUTTON_LEFT_FACE_DOWN;
            default: return -1;
        }
    }
    switch (key) {
        case KEY_UP: return GAMEPAD_BUTTON_LEFT_FACE_UP;
        case KEY_DOWN: return GAMEPAD_BUTTON_LEFT_FACE_DOWN;
        case KEY_LEFT: return GAMEPAD_BUTTON_LEFT_FACE_LEFT;
        case KEY_RIGHT: return GAMEPAD_BUTTON_LEFT_FACE_RIGHT;
        case KEY_ENTER: return GAMEPAD_BUTTON_RIGHT_FACE_DOWN;
        case KEY_ESCAPE: return GAMEPAD_BUTTON_RIGHT_FACE_RIGHT;
        case KEY_Q: return GAMEPAD_BUTTON_LEFT_TRIGGER_1;
        case KEY_E: return GAMEPAD_BUTTON_RIGHT_TRIGGER_1;
        case KEY_TAB: return GAMEPAD_BUTTON_RIGHT_FACE_UP;
        default: return -1;
    }
}
int stickDir(int key) {
    switch (key) {
        case KEY_UP: return 0;
        case KEY_DOWN: return 1;
        case KEY_LEFT: return 2;
        case KEY_RIGHT: return 3;
        default: return -1;
    }
}
}  // namespace

namespace pad {
bool stickPressed(int d) { return pad::gStick[d] && (!pad::gStickWas[d] || pad::gRepeat[d]); }
}

bool msKeyPressed(int key) {
    if (IsKeyPressed(key)) return true;
    if (!pad::connected()) return false;
    bool held;
    int b = padKeyFor(key, held);
    if (b >= 0 && pad::pressed(b)) return true;
    if (key == KEY_ESCAPE && !pad::playing() && pad::pressed(GAMEPAD_BUTTON_MIDDLE_RIGHT)) return true;
    int d = stickDir(key);
    return d >= 0 && !pad::playing() && pad::stickPressed(d);
}
bool msKeyPressedRepeat(int key) { return IsKeyPressedRepeat(key) || msKeyPressed(key); }
bool msKeyDown(int key) {
    if (IsKeyDown(key)) return true;
    if (!pad::connected()) return false;
    bool held;
    int b = padKeyFor(key, held);
    if (b >= 0 && pad::down(b)) return true;
    int d = stickDir(key);
    return d >= 0 && !pad::playing() && pad::gStick[d];
}
void msEndDrawing() {
    EndDrawing();
    pad::poll();
}
