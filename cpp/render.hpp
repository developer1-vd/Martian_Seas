#pragma once
#include "terminal.hpp"
#include "world.hpp"

struct View {
    int playerId = 0;    // whose eyes
    float angle = 0;     // facing (the local player's own, for snappy turning)
    bool gun = true;
    bool minimap = true;
};

// Draws the first-person view of the Martian surface into the canvas.
void renderWorld(Canvas& c, const World& w, const View& v);

// Team / player colours used by the renderer and the HUD.
RGB playerColor(const World& w, const Player& p);
