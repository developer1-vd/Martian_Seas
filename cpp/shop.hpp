#pragma once
// The shop: suits and starting weapons, bought with coins earned by playing.
// What you own and wear is part of your account's stats (accounts.hpp), so it
// is saved on this computer or on the online (Nakama) server with the rest.
#include <cstring>
#include <string>

#include "guns.hpp"

enum ShopKind { SHOP_SUIT, SHOP_WEAPON };
// Suit designs: more than a colour. Each adds its own pieces to the astronaut.
enum SuitStyle { STYLE_PLAIN, STYLE_ARMOR, STYLE_SCOUT, STYLE_HEAVY, STYLE_COMMANDER };

struct ShopItem {
    const char* id;    // saved in the account (never change one)
    const char* name;
    int price;
    int kind;
    unsigned char r, g, b;  // suit colour
    float shine;            // suit gloss (0.3 is the plain suit)
    int gun;                // weapon: the gun you start every life with
    int style = STYLE_PLAIN;
    unsigned char ar = 0, ag = 0, ab = 0, aa = 0;  // second colour: shins, boots, forearms, style pieces (aa 0: none)
    unsigned char vr = 214, vg = 160, vb = 60;     // visor (gold)
};

inline const ShopItem kShop[] = {
    // suits: the number of a suit is its place here plus one (0 is the plain white suit)
    {"suit_dune",    "Dune Tan",        120, SHOP_SUIT, 214, 186, 138, 0.3f, -1},
    {"suit_rust",    "Rust Red",        150, SHOP_SUIT, 200,  86,  64, 0.3f, -1},
    {"suit_jezero",  "Jezero Green",    200, SHOP_SUIT, 104, 156, 100, 0.3f, -1},
    {"suit_glacier", "Glacier Blue",    250, SHOP_SUIT, 120, 168, 226, 0.35f, -1},
    {"suit_nebula",  "Nebula Purple",   400, SHOP_SUIT, 156, 106, 214, 0.4f, -1},
    {"suit_phobos",  "Phobos Black",    600, SHOP_SUIT,  62,  62,  70, 0.55f, -1},
    {"suit_gold",    "Olympus Gold",   1000, SHOP_SUIT, 236, 188,  84, 0.85f, -1},
    {"suit_chrome",  "Chrome",         1500, SHOP_SUIT, 222, 226, 236, 1.0f, -1},
    // designs: their own pieces, a second colour and a visor of their own
    {"suit_racer",   "Canyon Racer",    350, SHOP_SUIT, 236, 234, 228, 0.45f, -1, STYLE_SCOUT,  220, 60, 50, 255,   40, 50, 70},
    {"suit_scout",   "Valles Scout",    450, SHOP_SUIT, 120, 130, 96, 0.3f, -1,  STYLE_SCOUT,   70, 74, 60, 255,   70, 200, 120},
    {"suit_trooper", "Ares Trooper",    700, SHOP_SUIT, 226, 228, 232, 0.5f, -1, STYLE_ARMOR,   52, 56, 66, 255,   30, 40, 60},
    {"suit_crimson", "Crimson Guard",   900, SHOP_SUIT, 150, 36, 40, 0.5f, -1,   STYLE_ARMOR,  230, 190, 90, 255,  240, 200, 80},
    {"suit_hauler",  "Hellas Hauler",   800, SHOP_SUIT, 238, 160, 40, 0.3f, -1,  STYLE_HEAVY,   48, 48, 54, 255,   60, 70, 80},
    {"suit_frost",   "Polar Heavy",    1100, SHOP_SUIT, 210, 228, 240, 0.4f, -1, STYLE_HEAVY,   90, 150, 210, 255, 120, 200, 255},
    {"suit_command", "Commander",      1800, SHOP_SUIT,  36, 44, 80, 0.6f, -1,   STYLE_COMMANDER, 200, 40, 50, 255, 240, 200, 80},
    {"suit_void",    "Void Walker",    2500, SHOP_SUIT,  24, 22, 30, 0.9f, -1,   STYLE_COMMANDER, 150, 80, 255, 255, 170, 90, 255},
    // weapons: start every life with it (and a crate's worth of ammo)
    {"gun_dust",     "Dust Pistol",       200, SHOP_WEAPON, 0, 0, 0, 0, GUN_DUST},
    {"gun_sol",      "Sol Laser",         300, SHOP_WEAPON, 0, 0, 0, 0, GUN_SOL},
    {"gun_regolith", "Regolith Rifle",    450, SHOP_WEAPON, 0, 0, 0, 0, GUN_REGOLITH},
    {"gun_scatter",  "Tharsis Scattergun",550, SHOP_WEAPON, 0, 0, 0, 0, GUN_SCATTER},
    {"gun_plasma",   "Plasma Repeater",   800, SHOP_WEAPON, 0, 0, 0, 0, GUN_PLASMA},
    {"gun_cutter",   "Canyon Cutter",     950, SHOP_WEAPON, 0, 0, 0, 0, GUN_CUTTER},
    {"gun_rail",     "Phobos Railgun",   1500, SHOP_WEAPON, 0, 0, 0, 0, GUN_RAIL},
};
constexpr int kShopCount = int(sizeof(kShop) / sizeof(kShop[0]));
constexpr int kSuitCount = 16;  // the suits come first

inline const ShopItem* shopItem(const std::string& id) {
    for (auto& it : kShop) if (id == it.id) return &it;
    return nullptr;
}
// 0 for the plain suit, else 1 + the suit's place in kShop.
inline int suitNumber(const std::string& id) {
    for (int i = 0; i < kSuitCount; ++i) if (id == kShop[i].id) return i + 1;
    return 0;
}
// The gun a weapon item starts you with (-1: none).
inline int kitGunOf(const std::string& id) {
    const ShopItem* it = shopItem(id);
    return it && it->kind == SHOP_WEAPON ? it->gun : -1;
}
inline bool kitGunAllowed(int g) {
    for (auto& it : kShop) if (it.kind == SHOP_WEAPON && it.gun == g) return true;
    return false;
}

// Suit parts that can be switched off (free, in the shop's Parts tab). A
// player's "hidden" mask has a bit set for each part switched off.
struct SuitPart {
    int bit;
    const char* name;
    const char* note;
};
inline const SuitPart kSuitParts[] = {
    {1, "Gold visor", "off: clear glass"},
    {2, "Thrusters", "the jetpack nozzles"},
    {4, "Chest gear", "display, dials, lights, hoses"},
    {8, "Shoulder pads", ""},
    {16, "Antenna", ""},
    {32, "Helmet lamps", "lamps and camera"},
    {64, "Trim", "straps, rings and bands"},
    {128, "Badges", "mission patch and buckle"},
    {256, "Design pieces", "a design suit's armour, fin, pack or cape"},
};
constexpr int kSuitPartCount = int(sizeof(kSuitParts) / sizeof(kSuitParts[0]));
constexpr int kAllSuitParts = 511;
