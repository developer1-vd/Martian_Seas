// BLACKHOLE = true  -> the animated black hole (also saved as blackhole.gif)
// BLACKHOLE = false -> Martian Seas, the 3D shooter on Mars
//
// Flip the flag below and rebuild.

#include <unistd.h>

#include "blackhole.hpp"
#include "game.hpp"

// ---- The flag -------------------------------------------------------------
static constexpr bool BLACKHOLE = true;

// ---- The owner -------------------------------------------------------------
// Your Martian Seas account name. Only that account, logged in, can use the
// Owner Gun. Leave it empty and nobody can.
static constexpr const char* OWNER_ACCOUNT = "";

int main() {
    if constexpr (BLACKHOLE) return runBlackHole(isatty(STDOUT_FILENO));
    else return runGame(OWNER_ACCOUNT);
}
