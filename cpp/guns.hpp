#pragma once
// Every gun in the game, weakest first.
//
// Everyone starts with the Bob Gun. The others come from weapon crates on the
// map; the higher the gun, the rarer its crate. The lasers run from the Dust
// Spitter (worst) through the Sol Laser, Canyon Cutter and Ion Lance to the
// Laser Pulsar Gun (best). The Black Hole Gun is the
// best gun you can find. The Owner Gun is only for the owner's account.

enum Gun : int {
    GUN_BOB,        // weakest: everyone starts with it, never runs out
    GUN_SPITTER,    // Dust Spitter: the worst laser
    GUN_DUST,       // Dust Pistol
    GUN_SOL,        // Sol Laser
    GUN_REGOLITH,   // Regolith Rifle
    GUN_SCATTER,    // Tharsis Scattergun
    GUN_CUTTER,     // Canyon Cutter (laser)
    GUN_PLASMA,     // Plasma Repeater
    GUN_RAIL,       // Phobos Railgun
    GUN_ION,        // Ion Lance (laser)
    GUN_PULSAR,     // Laser Pulsar Gun: the best laser
    GUN_BLACKHOLE,  // best you can find
    GUN_OWNER,      // owner only
    // secondaries (pistols and such): Q swaps to and from your best one
    GUN_SIDEARM,    // Rover Sidearm
    GUN_REVOLVER,   // Olympus Revolver
    GUN_AUTOPISTOL, // Dust Devil machine pistol
    GUN_FLARE,      // Flare Pistol: a small blast
    GUN_COUNT
};
// Not guns: what kill() is told when a rover bot, a melee hit or a grenade made the kill.
constexpr int GUN_HELPER = 100;
constexpr int GUN_MELEE = 101;
constexpr int GUN_GRENADE = 102;


struct GunInfo {
    const char* name;
    int damage;        // per pellet
    float cooldown;    // seconds between shots
    int pellets;       // shotgun pellets per shot
    float spread;      // radians of random spread
    float range;       // how far a shot reaches
    bool pierce;       // goes through every target in line
    bool laser;        // draws a laser beam
    float blast;       // radius of the blast where the shot lands (0 = none)
    int blastDamage;
    float pull;        // how hard the blast drags people into its centre
    int ammo;          // ammo in one crate (-1 = never runs out)
    int crateWeight;   // how common its crate is (0 = no crates)
    unsigned char r, g, b;  // colour on screen
};

inline const GunInfo kGuns[GUN_COUNT] = {
    // name                 dmg  cool  pel spread range pierce laser blast bdmg pull ammo weight  colour
    {"Bob Gun",             10, 0.38f, 1, 0.030f, 30, false, false, 0,    0,   0,    -1,  0,  250, 220,  60},
    {"Dust Spitter",        12, 0.20f, 1, 0.050f, 16, false, true,  0,    0,   0,    80, 32,  230, 140,  90},
    {"Dust Pistol",         18, 0.30f, 1, 0.020f, 35, false, false, 0,    0,   0,    40, 30,  200, 170, 120},
    {"Sol Laser",           16, 0.15f, 1, 0.020f, 30, false, true,  0,    0,   0,    60, 26,  255, 120,  40},
    {"Regolith Rifle",      22, 0.16f, 1, 0.025f, 40, false, false, 0,    0,   0,    60, 25,  170,  80,  50},
    {"Tharsis Scattergun",  14, 0.70f, 7, 0.140f, 12, false, false, 0,    0,   0,    16, 18,   95,  95, 105},
    {"Canyon Cutter",       11, 0.06f, 1, 0.015f, 22, true,  true,  0,    0,   0,   120, 16,   90, 255, 120},
    {"Plasma Repeater",     20, 0.09f, 1, 0.035f, 40, false, false, 0,    0,   0,    80, 14,   70, 220, 240},
    {"Phobos Railgun",      95, 1.10f, 1, 0.000f, 60, true,  true,  0,    0,   0,     8,  9,  190, 200, 255},
    {"Ion Lance",           60, 0.55f, 1, 0.000f, 55, true,  true,  0,    0,   0,    14,  8,  120, 140, 255},
    {"Laser Pulsar Gun",    45, 0.30f, 3, 0.040f, 55, true,  true,  0,    0,   0,    30,  6,  255,  60, 200},
    {"Black Hole Gun",      60, 1.40f, 1, 0.000f, 45, false, false, 2.8f, 70,  1.6f,  4,  4,  150,  60, 220},
    {"Owner Gun",         1000, 0.10f, 1, 0.000f, 80, true,  true,  3.0f, 1000, 0,   -1,  0,  255, 215,  40},
    {"Rover Sidearm",       16, 0.22f, 1, 0.025f, 30, false, false, 0,    0,   0,    48, 22,  180, 182, 192},
    {"Olympus Revolver",    42, 0.60f, 1, 0.010f, 42, false, false, 0,    0,   0,    18, 14,  205, 170,  90},
    {"Dust Devil",           9, 0.07f, 1, 0.060f, 22, false, false, 0,    0,   0,    90, 16,  120, 205, 160},
    {"Flare Pistol",        20, 0.90f, 1, 0.020f, 30, false, false, 1.4f, 35,  0,    10,  8,  255,  90,  60},
};

inline bool isSecondary(int g) { return g >= GUN_SIDEARM && g < GUN_COUNT; }
// Which gun is better, for picking one up or falling back to: the Bob Gun, then
// the secondaries, then the main guns in order.
inline int gunRank(int g) { return g == GUN_BOB ? 0 : isSecondary(g) ? 1 + (g - GUN_SIDEARM) : 10 + g; }
