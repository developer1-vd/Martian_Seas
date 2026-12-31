#pragma once
// Custom items and add-ons.
//
// The Workshop (a tab in the shop) makes your own guns, suits and weapon skins.
// Add-on packs add more of them to the shop: a folder with an addon.json in
// it, dropped into the "addons" folder next to your accounts or next to the
// game. What you make in the Workshop is saved the same way, as the pack
// "workshop", so you can hand it to a friend.
//
// A custom gun is always made from a built-in gun (the Bob Gun or one sold for
// MarsCoin) and keeps its damage per second: more power means a slower gun,
// a tighter aim means less ammo. So nothing from an add-on beats the shop.
//
// Every custom item is a short recipe that fits on one line. It travels with
// you into a game: the host and everyone else see your suit, skin and gun even
// if they don't have the add-on.
#include <string>
#include <vector>

#include "guns.hpp"
#include "shop.hpp"

struct Rgb { unsigned char r = 255, g = 255, b = 255; };

struct CustomGun {
    std::string name = "My gun";
    int base = GUN_BOB;
    float power = 0;  // -1 fast and light .. 1 slow and heavy
    float focus = 0;  // -1 wide, short, more ammo .. 1 tight, long, less ammo
    Rgb color{255, 200, 80};
    // A gun with its own numbers (the Gun maker), made from no built-in gun.
    // buildGun keeps it inside the fair budget (kGunBudget) on every machine.
    bool own = false;
    bool pistol = false, pierce = false, laser = false;
    int damage = 18, pellets = 1, blastDamage = 0, ammo = 80;
    float rate = 5;     // shots a second, 0.5 .. 14
    float spread = 1.5f;  // degrees, 0 .. 15
    float range = 70;   // metres, 8 .. 160
    float blast = 0;    // blast radius, metres, 0 .. 4
};
// How strong a gun is: damage a second, weighted by reach and aim. A custom
// gun of its own may be as strong as the strongest gun in the shop, no more.
float gunStrength(const GunInfo& g);
float gunBudget();
// The built-in gun a gun of its own is drawn like (and whether it is a pistol).
int ownGunShape(const CustomGun& g);
struct CustomSuit {
    std::string name = "My suit";
    int style = STYLE_PLAIN;
    Rgb color{230, 230, 230}, second{60, 60, 70}, visor{214, 160, 60};
    bool hasSecond = false;
    float shine = 0.3f;
};
struct CustomSkin {
    std::string name = "My skin";
    Rgb color{120, 120, 130}, second{255, 200, 80};
    float glow = 0;
};

// Guns a custom gun may be made from.
bool customBaseAllowed(int base);
std::vector<int> customBases();
// The custom gun's numbers: balanced against the gun it was made from.
GunInfo buildGun(const CustomGun& g);

std::string encode(const CustomGun& g);
std::string encode(const CustomSuit& s);
std::string encode(const CustomSkin& s);
// A recipe starts with g (gun), s (suit) or k (skin). False: not one of those, or broken.
bool decode(const std::string& recipe, CustomGun& g);
bool decode(const std::string& recipe, CustomSuit& s);
bool decode(const std::string& recipe, CustomSkin& s);

// Put a recipe into a slot (a player's number in a game, or kPreviewSlot).
// An empty or broken recipe clears it. True if the slot now holds that item.
bool applyGun(int slot, const std::string& recipe);
bool applySuit(int slot, const std::string& recipe);
bool applySkin(int slot, const std::string& recipe);

// The shop's add-on items.
struct AddonItem {
    ShopItem item{};        // what the shop shows (id and name point into this struct)
    std::string id, name;   // id: "addon:<pack>:<item>"
    std::string pack, author;
    std::string recipe;
    bool workshop = false;  // made in the Workshop
};
// Reads every pack (again). Problems found are kept for addonProblems().
void loadAddons(const std::vector<std::string>& folders);
const std::vector<AddonItem*>& addonItems();
const AddonItem* addonItem(const std::string& id);
const std::vector<std::string>& addonProblems();
int addonPackCount();
std::string workshopFolder();  // where the Workshop's pack is saved
// Saves a new Workshop item; returns its id ("" if it could not be saved).
std::string addWorkshopItem(int kind, const std::string& recipe, int price, std::string& err);
bool removeWorkshopItem(const std::string& id);

// A small palette for the Workshop's colours.
struct NamedColor { const char* name; Rgb c; };
extern const NamedColor kPalette[];
extern const int kPaletteSize;
