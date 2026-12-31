#pragma once
// Controllers: Xbox, PlayStation and other gamepads.
//
// In menus the controller works the menus (D-pad or left stick to move, A /
// Cross to pick, B / Circle to go back). While playing it is the game's
// controls (readInput). The game's screens read keys through msKey*(), which
// also answer for the controller, so every screen works with one.
#include "raylib.h"

namespace pad {
enum Brand { XBOX, PLAYSTATION };
void poll();         // once a frame, after the frame is shown (msEndDrawing does it)
bool connected();
bool active();       // the controller was the last thing used (not the mouse or keys)
Brand brand();
Vector2 leftStick();   // -1..1, with a dead zone (y down)
Vector2 rightStick();
float trigger(bool right);  // 0..1
bool down(int button);      // raylib GamepadButton
bool pressed(int button);
void gameplay();     // call every frame while playing: buttons are game controls, not menu keys
bool playing();
const char* name(int button);  // "A" or "Cross", "LB" or "L1"...
}

bool msKeyPressed(int key);
bool msKeyPressedRepeat(int key);
bool msKeyDown(int key);
void msEndDrawing();
