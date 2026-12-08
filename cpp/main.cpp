// BLACKHOLE = true  -> the animated black hole (also saved as blackhole.gif)
// BLACKHOLE = false -> Martian Seas, the 3D shooter on Mars
//
// Flip the flag below and rebuild.

#include <unistd.h>

#include "blackhole.hpp"
#include "game.hpp"

// ---- The flag -------------------------------------------------------------
static constexpr bool BLACKHOLE = true;

int main() {
    if constexpr (BLACKHOLE) return runBlackHole(isatty(STDOUT_FILENO));
    else return runGame();
}
