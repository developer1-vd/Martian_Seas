#pragma once
// Touch controls: an on-screen joystick, drag-to-look, buttons for every
// action, and an on-screen keyboard for chat and names.
//
// In a browser the fingers are tracked directly (several at once). On a
// desktop, where the window only gets mouse events, the mouse stands in for
// one finger (touch screens on Windows and Linux arrive as a mouse).
#include <string>

#include "raylib.h"

namespace touch {

enum Mode { AUTO, ON, OFF, MODE_COUNT };
extern int mode;              // the Settings choice
const char* modeName(int m);  // translated

// Controls are shown: On, or Auto once a finger has touched the screen (browser).
bool active();

// Called once per frame (by closing()): reads the fingers and works out the controls.
void poll();

// What the game shows this frame; call before poll() each frame of a game.
struct Scene {
    bool space = false;     // flying a ship (Explore Space)
    bool vehicle = false;   // in a vehicle: show "Down"
    bool chat = false;      // multiplayer with text chat on
    bool talk = false;      // multiplayer with voice chat on
    bool lander = false;    // next to the lander: show "Launch"
    bool explore = false;   // no guns
    bool survival = false;  // Survival: show "Upgrade"
};
void gameFrame(const Scene& s);

enum Button {
    FIRE, JUMP, DOWN, WING, USE, ROVER, GUN, CAMERA, SCORES, MENU, CHAT, TALK, LAUNCH, BRAKE, BOOST, MELEE, GRENADE, PISTOL, STARMAP, EMOTE, UPGRADE, BUTTON_COUNT
};
bool held(Button b);
bool pressed(Button b);   // went down this frame
Vector2 stick();          // joystick, -1..1 (y down)
Vector2 look();           // drag-to-look this frame, in 1080p units
bool tap(Vector2& at);    // a finger came down this frame: where (1080p units)

void draw();              // the game controls, over the HUD

// On-screen keyboard. poll returns 1 for Enter, -1 for cancel, 0 otherwise;
// letters tapped are added to text (at most maxLen bytes).
int keyboard(std::string& text, size_t maxLen, bool secret = false);
void drawKeyboard();
float keyboardTop();      // where the keyboard starts, in 1080p units

}  // namespace touch
