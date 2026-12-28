#pragma once
// The shop: suits, starting guns, secondaries and weapon skins, bought with
// MarsCoin earned by playing. Unreleased and owner-only items are not for
// sale: a MarsGem lets you own one for a day. What you own and wear is part of
// your account's stats (accounts.hpp), so it is saved on this computer or on
// the online (Nakama) server with the rest.
#include <cstring>
#include <string>

#include "emotes.hpp"
#include "guns.hpp"

enum ShopKind { SHOP_SUIT, SHOP_WEAPON, SHOP_SECONDARY, SHOP_GUNSKIN, SHOP_MAP, SHOP_EMOTE };  // an emote's "gun" is its number  // a map's "gun" is its place in kSites
// Suit designs: more than a colour. Each adds its own pieces to the astronaut.
enum SuitStyle { STYLE_PLAIN, STYLE_ARMOR, STYLE_SCOUT, STYLE_HEAVY, STYLE_COMMANDER };
enum Limited { LIMIT_NONE, LIMIT_UNRELEASED, LIMIT_OWNER, LIMIT_EARLY };  // early access: new, a MarsGem a day until released

struct ShopItem {
    const char* id;    // saved in the account (never change one)
    const char* name;
    int price;         // MarsCoin (0: not for sale, only for MarsGems)
    int kind;
    unsigned char r, g, b;  // suit colour; a weapon skin's main colour
    float shine;            // suit gloss (0.3 is the plain suit); a skin's glow
    int gun;                // weapon: the gun you start every life with
    int style = STYLE_PLAIN;
    unsigned char ar = 0, ag = 0, ab = 0, aa = 0;  // second colour: shins, boots, forearms, style pieces (aa 0: none)
    unsigned char vr = 214, vg = 160, vb = 60;     // visor (gold)
    int limited = LIMIT_NONE;  // unreleased or owner-only: a MarsGem a day
    int gems = 0;
};

inline constexpr ShopItem kShop[] = {
    // suits: their number is their place among the suits plus one (0 is the plain white suit)
    {"suit_dune",    "Dune Tan",        120, SHOP_SUIT, 214, 186, 138, 0.3f, -1},
    {"suit_rust",    "Rust Red",        150, SHOP_SUIT, 200,  86,  64, 0.3f, -1},
    {"suit_jezero",  "Jezero Green",    200, SHOP_SUIT, 104, 156, 100, 0.3f, -1},
    {"suit_glacier", "Glacier Blue",    250, SHOP_SUIT, 120, 168, 226, 0.35f, -1},
    {"suit_nebula",  "Nebula Purple",   400, SHOP_SUIT, 156, 106, 214, 0.4f, -1},
    {"suit_phobos",  "Phobos Black",    600, SHOP_SUIT,  62,  62,  70, 0.55f, -1},
    {"suit_gold",    "Olympus Gold",   1000, SHOP_SUIT, 236, 188,  84, 0.85f, -1},
    {"suit_chrome",  "Chrome",         1500, SHOP_SUIT, 222, 226, 236, 1.0f, -1},
    {"suit_racer",   "Canyon Racer",    350, SHOP_SUIT, 236, 234, 228, 0.45f, -1, STYLE_SCOUT,  220, 60, 50, 255,   40, 50, 70},
    {"suit_scout",   "Valles Scout",    450, SHOP_SUIT, 120, 130, 96, 0.3f, -1,  STYLE_SCOUT,   70, 74, 60, 255,   70, 200, 120},
    {"suit_trooper", "Ares Trooper",    700, SHOP_SUIT, 226, 228, 232, 0.5f, -1, STYLE_ARMOR,   52, 56, 66, 255,   30, 40, 60},
    {"suit_crimson", "Crimson Guard",   900, SHOP_SUIT, 150, 36, 40, 0.5f, -1,   STYLE_ARMOR,  230, 190, 90, 255,  240, 200, 80},
    {"suit_hauler",  "Hellas Hauler",   800, SHOP_SUIT, 238, 160, 40, 0.3f, -1,  STYLE_HEAVY,   48, 48, 54, 255,   60, 70, 80},
    {"suit_frost",   "Polar Heavy",    1100, SHOP_SUIT, 210, 228, 240, 0.4f, -1, STYLE_HEAVY,   90, 150, 210, 255, 120, 200, 255},
    {"suit_command", "Commander",      1800, SHOP_SUIT,  36, 44, 80, 0.6f, -1,   STYLE_COMMANDER, 200, 40, 50, 255, 240, 200, 80},
    {"suit_void",    "Void Walker",    2500, SHOP_SUIT,  24, 22, 30, 0.9f, -1,   STYLE_COMMANDER, 150, 80, 255, 255, 170, 90, 255},
    // not released yet, and owner-only: a MarsGem a day
    {"suit_flare",   "Solar Flare",       0, SHOP_SUIT, 255, 150, 40, 0.9f, -1,  STYLE_ARMOR,  255, 230, 120, 255, 255, 90, 30, LIMIT_UNRELEASED, 1},
    {"suit_quantum", "Quantum Prototype", 0, SHOP_SUIT,  40, 200, 220, 0.8f, -1, STYLE_SCOUT,   20, 40, 60, 255,   90, 255, 240, LIMIT_UNRELEASED, 1},
    {"suit_founder", "Founder",           0, SHOP_SUIT,  20, 18, 16, 1.0f, -1,   STYLE_COMMANDER, 255, 205, 60, 255, 255, 215, 60, LIMIT_OWNER, 2},
    // starting guns
    {"gun_dust",     "Dust Pistol",       200, SHOP_WEAPON, 0, 0, 0, 0, GUN_DUST},
    {"gun_sol",      "Sol Laser",         300, SHOP_WEAPON, 0, 0, 0, 0, GUN_SOL},
    {"gun_regolith", "Regolith Rifle",    450, SHOP_WEAPON, 0, 0, 0, 0, GUN_REGOLITH},
    {"gun_scatter",  "Tharsis Scattergun",550, SHOP_WEAPON, 0, 0, 0, 0, GUN_SCATTER},
    {"gun_plasma",   "Plasma Repeater",   800, SHOP_WEAPON, 0, 0, 0, 0, GUN_PLASMA},
    {"gun_cutter",   "Canyon Cutter",     950, SHOP_WEAPON, 0, 0, 0, 0, GUN_CUTTER},
    {"gun_rail",     "Phobos Railgun",   1500, SHOP_WEAPON, 0, 0, 0, 0, GUN_RAIL},
    {"gun_burst", "Deimos Burst Rifle", 0, SHOP_WEAPON, 0, 0, 0, 0, GUN_BURST, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"gun_cryo", "Cryo Beam", 0, SHOP_WEAPON, 0, 0, 0, 0, GUN_CRYO, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"gun_arc", "Arc Thrower", 0, SHOP_WEAPON, 0, 0, 0, 0, GUN_ARC, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"gun_minigun", "Hellas Minigun", 0, SHOP_WEAPON, 0, 0, 0, 0, GUN_MINIGUN, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"gun_sniper", "Valles Sniper", 0, SHOP_WEAPON, 0, 0, 0, 0, GUN_SNIPER, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"gun_rocket", "Olympus Rocket Launcher", 0, SHOP_WEAPON, 0, 0, 0, 0, GUN_ROCKET, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"gun_graviton", "Graviton Mortar", 0, SHOP_WEAPON, 0, 0, 0, 0, GUN_GRAVITON, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"gun_blackhole","Black Hole Gun",      0, SHOP_WEAPON, 0, 0, 0, 0, GUN_BLACKHOLE, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_UNRELEASED, 2},
    {"gun_owner",    "Owner Gun",           0, SHOP_WEAPON, 0, 0, 0, 0, GUN_OWNER, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_OWNER, 5},
    // secondaries: every life starts with it too; Q swaps to it
    {"sec_sidearm",  "Rover Sidearm",     150, SHOP_SECONDARY, 0, 0, 0, 0, GUN_SIDEARM},
    {"sec_devil",    "Dust Devil",        350, SHOP_SECONDARY, 0, 0, 0, 0, GUN_AUTOPISTOL},
    {"sec_revolver", "Olympus Revolver",  500, SHOP_SECONDARY, 0, 0, 0, 0, GUN_REVOLVER},
    {"sec_spark", "Spark Pistol", 0, SHOP_SECONDARY, 0, 0, 0, 0, GUN_SPARK, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"sec_cannon", "Tharsis Hand Cannon", 0, SHOP_SECONDARY, 0, 0, 0, 0, GUN_HANDCANNON, 0, 0, 0, 0, 0, 0, 0, 0, LIMIT_EARLY, 1},
    {"sec_flare",    "Flare Pistol",      700, SHOP_SECONDARY, 0, 0, 0, 0, GUN_FLARE},
    // weapon skins: every gun you hold wears it (colour, second colour, glow)
    {"skin_desert",  "Desert Camo",       150, SHOP_GUNSKIN, 196, 170, 120, 0, -1, 0, 120, 96, 60, 255},
    {"skin_arctic",  "Arctic",            200, SHOP_GUNSKIN, 236, 240, 244, 0, -1, 0, 150, 170, 190, 255},
    {"skin_crimson", "Crimson",           300, SHOP_GUNSKIN, 170, 30, 36, 0, -1, 0, 40, 30, 30, 255},
    {"skin_carbon",  "Carbon",            400, SHOP_GUNSKIN, 34, 34, 38, 0, -1, 0, 80, 80, 90, 255},
    {"skin_toxic",   "Toxic",             600, SHOP_GUNSKIN, 60, 70, 50, 0.6f, -1, 0, 120, 255, 60, 255},
    {"skin_neon",    "Neon",              800, SHOP_GUNSKIN, 30, 20, 50, 0.8f, -1, 0, 255, 60, 200, 255},
    {"skin_gold",    "Gold",             1200, SHOP_GUNSKIN, 240, 190, 70, 0.2f, -1, 0, 255, 230, 150, 255},
    {"skin_nebula",  "Nebula Swirl",        0, SHOP_GUNSKIN, 60, 30, 110, 0.7f, -1, 0, 120, 200, 255, 255, 0, 0, 0, LIMIT_UNRELEASED, 1},
    {"skin_owner",   "Owner Gold",          0, SHOP_GUNSKIN, 255, 215, 40, 0.9f, -1, 0, 255, 250, 200, 255, 0, 0, 0, LIMIT_OWNER, 2},
    // maps: places on Mars to battle and explore (gun: the place in kSites)
    {"map_arsia",    "Arsia Mons",        400, SHOP_MAP, 170,  80,  50, 0, 8},
    {"map_medusae",  "Medusae Fossae",    450, SHOP_MAP, 205, 160, 110, 0, 9},
    {"map_elysium",  "Elysium Planitia",  300, SHOP_MAP, 120,  90,  80, 0, 10},
    {"map_hebes",    "Hebes Chasma",      550, SHOP_MAP, 180, 100,  70, 0, 11},
    {"map_argyre",   "Argyre Basin",      600, SHOP_MAP, 200, 190, 200, 0, 12},
    {"map_southcap", "South Polar Cap",   700, SHOP_MAP, 230, 235, 245, 0, 13},
    // civilization maps: cities and settlements people have built
    {"map_newares",  "New Ares City",     900, SHOP_MAP, 120, 135, 165, 0, 14},
    {"map_spaceport","Olympus Spaceport", 800, SHOP_MAP, 150, 150, 155, 0, 15},
    {"map_domes",    "Hellas Dome Colony",750, SHOP_MAP, 130, 190, 200, 0, 16},
    {"map_jezero",   "Old Jezero Town",   650, SHOP_MAP, 190, 150, 120, 0, 17},
    // emotes ("Look both ways before crossing the road" is free for everyone)
    {"emote_serious", "Are you serious right now?", 200, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_SERIOUS},
    {"emote_happy", "Happy", 150, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_HAPPY},
    {"emote_mad", "Mad", 150, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_MAD},
    {"emote_sus", "YOU ARE SUSSY", 250, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_SUS},
    {"emote_gg", "GoodGame :)", 200, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_GG},
    {"emote_cool", "Cool", 300, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_COOL},
    {"emote_goofy", "Goofy", 250, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_GOOFY},
    {"emote_point", "Pointing", 150, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_POINT},
    {"emote_goodgame", "Good game", 200, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_GOODGAME},
    {"emote_victory", "Victory dance", 400, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_VICTORY},
    {"emote_loss", "Loss dance", 300, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_LOSS},
    {"emote_sleep", "Sleeping", 250, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_SLEEP},
    {"emote_wave", "Wave", 150, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_WAVE},
    {"emote_handup", "...", 200, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_HANDUP},
    {"emote_omg", "NO WAY OH MY GOD OH MY GOD", 350, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_OMG},
    {"emote_tspin", "T-Pose spin", 500, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_TSPIN},
    {"emote_giggle", "Giggle >:)", 250, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_GIGGLE},
    {"emote_shock", "Shock", 200, SHOP_EMOTE, 0, 0, 0, 0, EMOTE_SHOCK},
};
constexpr int kShopCount = int(sizeof(kShop) / sizeof(kShop[0]));
constexpr int countKind(int kind) {
    int n = 0;
    for (const auto& it : kShop) n += it.kind == kind;
    return n;
}
constexpr int kSuitCount = countKind(SHOP_SUIT);
constexpr int kGunSkinCount = countKind(SHOP_GUNSKIN);

inline const ShopItem* shopItem(const std::string& id) {
    for (auto& it : kShop) if (id == it.id) return &it;
    return nullptr;
}
// The n-th item of a kind, counted from 1 (nullptr for 0: the default).
inline const ShopItem* nthOfKind(int kind, int n) {
    for (auto& it : kShop) if (it.kind == kind && --n == 0) return &it;
    return nullptr;
}
inline int numberOf(int kind, const std::string& id) {
    int n = 0;
    for (auto& it : kShop)
        if (it.kind == kind) { ++n; if (id == it.id) return n; }
    return 0;
}
inline const ShopItem* mapItem(int site) {  // nullptr: a free map
    for (auto& it : kShop) if (it.kind == SHOP_MAP && it.gun == site) return &it;
    return nullptr;
}
inline const ShopItem* emoteItem(int e) {  // nullptr: free (the starter emote)
    for (auto& it : kShop) if (it.kind == SHOP_EMOTE && it.gun == e) return &it;
    return nullptr;
}
// Custom suits and weapon skins (addons.hpp): one slot per player, and one for
// the menus. Suit number kSuitCount + 1 + slot wears slot's suit; the same for skins.
inline ShopItem gCustomSuit[kCustomSlots] = {};
inline ShopItem gCustomSkin[kCustomSlots] = {};
constexpr int customSuitNumber(int slot) { return kSuitCount + 1 + slot; }
constexpr int customSkinNumber(int slot) { return kGunSkinCount + 1 + slot; }
constexpr int kSuitNumbers = kSuitCount + kCustomSlots;      // the highest suit number
constexpr int kGunSkinNumbers = kGunSkinCount + kCustomSlots;
inline const ShopItem* suitItem(int n) {
    if (n > kSuitCount) return n <= kSuitNumbers && gCustomSuit[n - kSuitCount - 1].id ? &gCustomSuit[n - kSuitCount - 1] : nullptr;
    return nthOfKind(SHOP_SUIT, n);
}
inline const ShopItem* gunSkinItem(int n) {
    if (n > kGunSkinCount) return n <= kGunSkinNumbers && gCustomSkin[n - kGunSkinCount - 1].id ? &gCustomSkin[n - kGunSkinCount - 1] : nullptr;
    return nthOfKind(SHOP_GUNSKIN, n);
}
inline int suitNumber(const std::string& id) { return numberOf(SHOP_SUIT, id); }      // 0: plain
inline int gunSkinNumber(const std::string& id) { return numberOf(SHOP_GUNSKIN, id); }
// The gun a weapon or secondary item starts you with (-1: none).
inline int kitGunOf(const std::string& id) {
    const ShopItem* it = shopItem(id);
    return it && (it->kind == SHOP_WEAPON || it->kind == SHOP_SECONDARY) ? it->gun : -1;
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
