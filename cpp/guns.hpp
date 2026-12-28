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
    // early access (shop.hpp: a MarsGem a day, no crates, not in Gun Game yet);
    // kept at the end so older gun numbers stay the same
    GUN_BURST,      // Deimos Burst Rifle: three rounds at once
    GUN_CRYO,       // Cryo Beam: a short, fast freezing laser
    GUN_ARC,        // Arc Thrower: a fan of lightning that goes through people
    GUN_MINIGUN,    // Hellas Minigun: a storm of small rounds
    GUN_SNIPER,     // Valles Sniper: one huge shot from far away
    GUN_ROCKET,     // Olympus Rocket Launcher: a big blast
    GUN_GRAVITON,   // Graviton Mortar: a blast that drags people in
    GUN_SPARK,      // Spark Pistol: a laser pistol (secondary)
    GUN_HANDCANNON, // Tharsis Hand Cannon: a heavy pistol (secondary)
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

// Custom guns (addons.hpp) come after the built-in ones: one slot per player in
// a game, and one for the menus. A slot's numbers are filled in when its player
// joins with a gun from the Workshop or an add-on.
constexpr int kCustomSlots = 9;            // World::kMaxPlayers, then the menus' preview
constexpr int kPreviewSlot = 8;
constexpr int GUN_SLOTS = GUN_COUNT + kCustomSlots;
inline bool isCustomGun(int g) { return g >= GUN_COUNT && g < GUN_SLOTS; }
struct CustomGunSlot {
    int base = GUN_BOB;     // the built-in gun it was made from: its model, and whether it is a pistol
    char name[40] = "Custom gun";
};
inline CustomGunSlot gCustomGun[kCustomSlots];
// The model to draw for gun g (a custom gun looks like the gun it was made from).
inline int gunShape(int g) { return isCustomGun(g) ? gCustomGun[g - GUN_COUNT].base : g; }

inline GunInfo kGuns[GUN_SLOTS] = {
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
    {"Deimos Burst Rifle",  17, 0.45f, 3, 0.022f, 45, false, false, 0,    0,   0,    45,  0,  150, 160, 120},
    {"Cryo Beam",            7, 0.05f, 1, 0.010f, 18, false, true,  0,    0,   0,   150,  0,  140, 225, 255},
    {"Arc Thrower",          9, 0.35f, 4, 0.220f, 14, true,  true,  0,    0,   0,    40,  0,  190, 160, 255},
    {"Hellas Minigun",       8, 0.045f,1, 0.070f, 32, false, false, 0,    0,   0,   200,  0,  120, 125, 135},
    {"Valles Sniper",       80, 1.30f, 1, 0.000f, 90, false, false, 0,    0,   0,     6,  0,   90, 140,  80},
    {"Olympus Rocket Launcher", 30, 1.20f, 1, 0.000f, 50, false, false, 2.6f, 60, 0,    6,  0,  230,  70,  40},
    {"Graviton Mortar",     20, 1.00f, 1, 0.010f, 35, false, false, 3.2f, 45,  2.0f,  8,  0,   80, 230, 190},
    {"Spark Pistol",        14, 0.18f, 1, 0.015f, 26, false, true,  0,    0,   0,    60,  0,  255, 230, 110},
    {"Tharsis Hand Cannon", 60, 0.90f, 1, 0.012f, 35, false, false, 0,    0,   0,     8,  0,  110,  80,  60},
};
// Until a player brings one, a custom slot holds a copy of the Bob Gun.
inline const bool kCustomGunsReady = [] {
    for (int i = 0; i < kCustomSlots; ++i) { kGuns[GUN_COUNT + i] = kGuns[GUN_BOB]; kGuns[GUN_COUNT + i].name = gCustomGun[i].name; }
    return true;
}();

inline bool isSecondary(int g) {
    g = gunShape(g);
    return (g >= GUN_SIDEARM && g <= GUN_FLARE) || g == GUN_SPARK || g == GUN_HANDCANNON;
}
// Which gun is better, for picking one up or falling back to: the Bob Gun, then
// the secondaries, then the main guns, each from weakest to strongest.
inline int gunRank(int g) {
    static constexpr int kRank[GUN_COUNT] = {
        0,    // Bob Gun
        110,  // Dust Spitter
        120,  // Dust Pistol
        130,  // Sol Laser
        150,  // Regolith Rifle
        160,  // Tharsis Scattergun
        180,  // Canyon Cutter
        200,  // Plasma Repeater
        220,  // Phobos Railgun
        240,  // Ion Lance
        260,  // Laser Pulsar Gun
        300,  // Black Hole Gun
        400,  // Owner Gun
        10,   // Rover Sidearm
        30,   // Olympus Revolver
        20,   // Dust Devil
        50,   // Flare Pistol
        140,  // Deimos Burst Rifle
        170,  // Cryo Beam
        190,  // Arc Thrower
        210,  // Hellas Minigun
        230,  // Valles Sniper
        250,  // Olympus Rocket Launcher
        270,  // Graviton Mortar
        25,   // Spark Pistol
        40,   // Tharsis Hand Cannon
    };
    if (isCustomGun(g)) return gunRank(gunShape(g)) + 1;  // a little above what it was made from
    return g >= 0 && g < GUN_COUNT ? kRank[g] : 0;
}
