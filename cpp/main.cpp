// BLACKHOLE = true  -> the animated black hole (also saved as blackhole.gif)
// BLACKHOLE = false -> Martian Seas, the 3D shooter on Mars
//
// Flip the flag below and rebuild.

#if defined(_WIN32)
#include <io.h>
#define isatty _isatty
#define STDOUT_FILENO 1
#else
#include <unistd.h>
#endif

#include "blackhole.hpp"
#include "game.hpp"

// ---- The flag -------------------------------------------------------------
static constexpr bool BLACKHOLE = true;
// (The release builds on GitHub set MARTIAN_SEAS_FORCE_GAME so the downloads start the game.)

// ---- The owner -------------------------------------------------------------
// Your Martian Seas account name. Only that account, logged in, can use the
// Owner Gun. Leave it empty and nobody can.
static constexpr const char* OWNER_ACCOUNT = "developer1xd";

int main() {
#ifdef MARTIAN_SEAS_FORCE_GAME
    if constexpr (false)
#else
    if constexpr (BLACKHOLE)
#endif
        return runBlackHole(isatty(STDOUT_FILENO));
    else return runGame(OWNER_ACCOUNT);
}
