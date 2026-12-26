#pragma once
// The shop: suits and starting weapons, bought with coins earned by playing.
// What you own and wear is part of your account's stats (accounts.hpp), so it
// is saved on this computer or on the online (Nakama) server with the rest.
#include <cstring>
#include <string>

#include "guns.hpp"

enum ShopKind { SHOP_SUIT, SHOP_WEAPON };

struct ShopItem {
    const char* id;    // saved in the account (never change one)
    const char* name;
    int price;
    int kind;
    unsigned char r, g, b;  // suit colour
    float shine;            // suit gloss (0.3 is the plain suit)
    int gun;                // weapon: the gun you start every life with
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
constexpr int kSuitCount = 8;  // the suits come first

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
