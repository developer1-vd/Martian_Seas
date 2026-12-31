#include "addons.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

#include "censor.hpp"
#include "json.hpp"

namespace fs = std::filesystem;

const NamedColor kPalette[] = {
    {"White", {236, 236, 232}}, {"Silver", {170, 174, 184}}, {"Graphite", {62, 62, 70}},    {"Black", {24, 22, 28}},
    {"Mars red", {200, 76, 50}}, {"Crimson", {160, 30, 40}},  {"Orange", {240, 140, 40}},   {"Gold", {236, 190, 80}},
    {"Sand", {214, 186, 138}},  {"Olive", {110, 124, 80}},    {"Green", {80, 200, 110}},    {"Teal", {40, 190, 190}},
    {"Sky", {120, 180, 240}},   {"Blue", {50, 90, 220}},      {"Purple", {150, 90, 220}},   {"Pink", {240, 110, 190}},
};
const int kPaletteSize = int(sizeof(kPalette) / sizeof(kPalette[0]));

// ---------------------------------------------------------------------------
// Custom guns
// ---------------------------------------------------------------------------
bool customBaseAllowed(int base) {
    if (base == GUN_BOB) return true;
    for (const auto& it : kShop)
        if ((it.kind == SHOP_WEAPON || it.kind == SHOP_SECONDARY) && it.gun == base && it.price > 0 && it.limited == LIMIT_NONE) return true;
    return false;
}

std::vector<int> customBases() {
    std::vector<int> v;
    for (int g = 0; g < GUN_COUNT; ++g)
        if (customBaseAllowed(g)) v.push_back(g);
    return v;
}

float gunStrength(const GunInfo& g) {
    float shot = float(g.damage * std::max(1, g.pellets)) + float(g.blastDamage) * (g.blast > 0 ? 0.6f + 0.1f * std::min(g.blast, 4.0f) : 0.0f);
    float dps = shot / std::max(0.04f, g.cooldown) * (g.pierce ? 1.25f : 1.0f);
    float reach = 0.7f + 0.3f * std::min(g.range, 120.0f) / 120.0f;
    float aim = g.pellets > 1 ? 1.0f : 1.0f - 0.25f * std::min(g.spread, 0.2f) / 0.2f;
    return dps * reach * aim;
}

float gunBudget() {
    static float best = 0;
    if (best > 0) return best;
    for (int g : customBases()) best = std::max(best, gunStrength(kGuns[g]));
    return best = std::max(best, 60.0f);
}

int ownGunShape(const CustomGun& c) {
    if (c.pistol) return c.laser ? GUN_SPARK : c.damage * c.pellets >= 40 ? GUN_HANDCANNON : GUN_SIDEARM;
    if (c.blast > 0.5f) return GUN_ROCKET;
    if (c.laser) return c.rate >= 6 ? GUN_PULSAR : GUN_SOL;
    if (c.pellets >= 4) return GUN_SCATTER;
    if (c.rate >= 9) return GUN_MINIGUN;
    if (c.damage * c.pellets >= 60) return GUN_SNIPER;
    return GUN_REGOLITH;
}

namespace {
// A gun of its own: its numbers, kept in their ranges and inside the budget.
GunInfo buildOwnGun(const CustomGun& c) {
    GunInfo g = kGuns[ownGunShape(c)];
    g.pellets = std::clamp(c.pellets, 1, 12);
    g.damage = std::clamp(c.damage, 1, 100);
    if (g.damage * g.pellets > 110) g.damage = std::max(1, 110 / g.pellets);  // no shot takes more than a full health bar
    g.cooldown = 1.0f / std::clamp(c.rate, 0.5f, 14.0f);
    g.spread = std::clamp(c.spread, 0.0f, 15.0f) * 0.01745329f;
    g.range = std::clamp(c.range, 8.0f, 160.0f);
    g.pierce = c.pierce;
    g.laser = c.laser;
    g.blast = std::clamp(c.blast, 0.0f, 4.0f);
    g.blastDamage = g.blast > 0 ? std::clamp(c.blastDamage, 0, 80) : 0;
    g.pull = 0;
    // over the budget: every hit lands softer until it fits
    float s = gunStrength(g), budget = gunBudget();
    if (s > budget) {
        float k = budget / s;
        g.damage = std::max(1, int(std::floor(g.damage * k)));
        g.blastDamage = int(std::floor(g.blastDamage * k));
        while (gunStrength(g) > budget * 1.001f && g.cooldown < 2.0f) g.cooldown *= 1.05f;  // (1-damage guns: slower instead)
    }
    // a crate holds about the same damage whatever the gun
    float shot = float(g.damage * g.pellets + g.blastDamage);
    g.ammo = std::clamp(std::min(c.ammo, int(3000.0f / std::max(1.0f, shot))), 3, 300);
    g.crateWeight = 0;
    g.r = c.color.r, g.g = c.color.g, g.b = c.color.b;
    return g;
}
}  // namespace

GunInfo buildGun(const CustomGun& c) {
    if (c.own) return buildOwnGun(c);
    int base = customBaseAllowed(c.base) ? c.base : GUN_BOB;
    GunInfo g = kGuns[base];
    float p = std::clamp(c.power, -1.0f, 1.0f), f = std::clamp(c.focus, -1.0f, 1.0f);
    // power: more damage a shot, fewer shots; damage per second stays the same (or drops a hair)
    int dmg = std::max(1, int(std::round(g.damage * (1 + 0.6f * p))));
    float cool = std::max(0.04f, kGuns[base].cooldown * float(dmg) / float(kGuns[base].damage));
    if (cool > kGuns[base].cooldown * float(dmg) / float(kGuns[base].damage) + 1e-4f)  // the floor made it faster: hit less hard
        dmg = std::max(1, int(std::floor(kGuns[base].damage * cool / kGuns[base].cooldown)));
    g.damage = dmg;
    g.cooldown = cool;
    if (g.blastDamage > 0) g.blastDamage = std::max(1, int(std::round(g.blastDamage * (1 + 0.6f * p))));
    // focus: aim and reach against ammo
    g.spread = g.spread * (1 - 0.5f * f) + (f < 0 ? -f * 0.03f : 0);
    g.range = g.range * (1 + 0.2f * f);
    if (g.ammo > 0) g.ammo = std::max(1, int(std::round(g.ammo * (1 - 0.3f * f))));
    g.crateWeight = 0;
    g.r = c.color.r, g.g = c.color.g, g.b = c.color.b;
    return g;
}

// ---------------------------------------------------------------------------
// Recipes: comma-separated, the name percent-encoded
// ---------------------------------------------------------------------------
namespace {
std::string cleanName(std::string s, const char* fallback) {
    std::string out;
    for (unsigned char ch : s)
        if (ch >= 32 && ch != 127) out += char(ch);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out[0] == ' ') out.erase(0, 1);
    if (out.size() > 32) out.resize(32);
    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();  // a cut UTF-8 letter
    if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0x80)) {
        unsigned char lead = static_cast<unsigned char>(out.back());
        if (lead >= 0xC0) out.pop_back();
    }
    if (out.empty() || !nameAllowed(out)) out = fallback;
    return out;
}
std::string pct(const std::string& s) {
    std::string o;
    char buf[4];
    for (unsigned char ch : s) {
        if (std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_') o += char(ch);
        else { std::snprintf(buf, sizeof buf, "%%%02X", ch); o += buf; }
    }
    return o;
}
std::string unpct(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) { o += char(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; }
        else o += s[i];
    }
    return o;
}
std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> v;
    std::string cur;
    for (char ch : s) {
        if (ch == ',') { v.push_back(cur); cur.clear(); }
        else cur += ch;
    }
    v.push_back(cur);
    return v;
}
int num(const std::string& s) { return std::atoi(s.c_str()); }
unsigned char byte(const std::string& s) { return (unsigned char)std::clamp(num(s), 0, 255); }
std::string rgb(Rgb c) { return std::to_string(c.r) + "," + std::to_string(c.g) + "," + std::to_string(c.b); }
Rgb rgbAt(const std::vector<std::string>& v, size_t i) { return {byte(v[i]), byte(v[i + 1]), byte(v[i + 2])}; }
int pc(float f) { return int(std::round(f * 100)); }
}  // namespace

std::string encode(const CustomGun& g) {
    if (g.own)  // x,name,pistol,damage,rate x10,pellets,spread x10,range,pierce,laser,blast x10,blast damage,ammo,r,g,b
        return "x," + pct(g.name) + "," + (g.pistol ? "1" : "0") + "," + std::to_string(g.damage) + "," + std::to_string(int(std::lround(g.rate * 10))) + "," +
               std::to_string(g.pellets) + "," + std::to_string(int(std::lround(g.spread * 10))) + "," + std::to_string(int(std::lround(g.range))) + "," +
               (g.pierce ? "1" : "0") + "," + (g.laser ? "1" : "0") + "," + std::to_string(int(std::lround(g.blast * 10))) + "," +
               std::to_string(g.blastDamage) + "," + std::to_string(g.ammo) + "," + rgb(g.color);
    return "g," + pct(g.name) + "," + std::to_string(g.base) + "," + std::to_string(pc(g.power)) + "," + std::to_string(pc(g.focus)) + "," + rgb(g.color);
}
std::string encode(const CustomSuit& s) {
    return "s," + pct(s.name) + "," + std::to_string(s.style) + "," + rgb(s.color) + "," + rgb(s.second) + "," + (s.hasSecond ? "1" : "0") + "," +
           rgb(s.visor) + "," + std::to_string(pc(s.shine));
}
std::string encode(const CustomSkin& s) { return "k," + pct(s.name) + "," + rgb(s.color) + "," + rgb(s.second) + "," + std::to_string(pc(s.glow)); }

bool decode(const std::string& r, CustomGun& g) {
    auto v = split(r);
    if (v.size() == 16 && v[0] == "x") {
        g = CustomGun{};
        g.own = true;
        g.name = cleanName(unpct(v[1]), "Custom gun");
        g.pistol = num(v[2]) != 0;
        g.damage = std::clamp(num(v[3]), 1, 100);
        g.rate = std::clamp(num(v[4]) / 10.0f, 0.5f, 14.0f);
        g.pellets = std::clamp(num(v[5]), 1, 12);
        g.spread = std::clamp(num(v[6]) / 10.0f, 0.0f, 15.0f);
        g.range = float(std::clamp(num(v[7]), 8, 160));
        g.pierce = num(v[8]) != 0;
        g.laser = num(v[9]) != 0;
        g.blast = std::clamp(num(v[10]) / 10.0f, 0.0f, 4.0f);
        g.blastDamage = std::clamp(num(v[11]), 0, 80);
        g.ammo = std::clamp(num(v[12]), 3, 300);
        g.color = rgbAt(v, 13);
        g.base = ownGunShape(g);
        return true;
    }
    if (v.size() != 8 || v[0] != "g") return false;
    g.name = cleanName(unpct(v[1]), "Custom gun");
    g.base = num(v[2]);
    if (!customBaseAllowed(g.base)) return false;
    g.power = std::clamp(num(v[3]) / 100.0f, -1.0f, 1.0f);
    g.focus = std::clamp(num(v[4]) / 100.0f, -1.0f, 1.0f);
    g.color = rgbAt(v, 5);
    return true;
}
bool decode(const std::string& r, CustomSuit& s) {
    auto v = split(r);
    if (v.size() != 14 || v[0] != "s") return false;
    s.name = cleanName(unpct(v[1]), "Custom suit");
    s.style = std::clamp(num(v[2]), int(STYLE_PLAIN), int(STYLE_COMMANDER));
    s.color = rgbAt(v, 3);
    s.second = rgbAt(v, 6);
    s.hasSecond = num(v[9]) != 0;
    s.visor = rgbAt(v, 10);
    s.shine = std::clamp(num(v[13]) / 100.0f, 0.0f, 1.0f);
    return true;
}
bool decode(const std::string& r, CustomSkin& s) {
    auto v = split(r);
    if (v.size() != 9 || v[0] != "k") return false;
    s.name = cleanName(unpct(v[1]), "Custom skin");
    s.color = rgbAt(v, 2);
    s.second = rgbAt(v, 5);
    s.glow = std::clamp(num(v[8]) / 100.0f, 0.0f, 1.0f);
    return true;
}

// ---------------------------------------------------------------------------
// Slots
// ---------------------------------------------------------------------------
namespace {
std::string gSuitNames[kCustomSlots], gSkinNames[kCustomSlots];
}

bool applyGun(int slot, const std::string& recipe) {
    if (slot < 0 || slot >= kCustomSlots) return false;
    CustomGun c;
    bool ok = decode(recipe, c);
    if (!ok) c = CustomGun{}, c.name = "Custom gun", c.color = {kGuns[GUN_BOB].r, kGuns[GUN_BOB].g, kGuns[GUN_BOB].b};
    CustomGunSlot& s = gCustomGun[slot];
    s.base = ok ? c.base : GUN_BOB;
    std::snprintf(s.name, sizeof s.name, "%s", c.name.c_str());
    kGuns[GUN_COUNT + slot] = buildGun(c);
    kGuns[GUN_COUNT + slot].name = s.name;
    return ok;
}

bool applySuit(int slot, const std::string& recipe) {
    if (slot < 0 || slot >= kCustomSlots) return false;
    CustomSuit c;
    ShopItem& it = gCustomSuit[slot];
    if (!decode(recipe, c)) { it = ShopItem{}; return false; }
    gSuitNames[slot] = c.name;
    it = ShopItem{"custom", gSuitNames[slot].c_str(), 0, SHOP_SUIT, c.color.r, c.color.g, c.color.b, c.shine, -1, c.style,
                  c.second.r, c.second.g, c.second.b, (unsigned char)(c.hasSecond ? 255 : 0), c.visor.r, c.visor.g, c.visor.b};
    return true;
}

bool applySkin(int slot, const std::string& recipe) {
    if (slot < 0 || slot >= kCustomSlots) return false;
    CustomSkin c;
    ShopItem& it = gCustomSkin[slot];
    if (!decode(recipe, c)) { it = ShopItem{}; return false; }
    gSkinNames[slot] = c.name;
    it = ShopItem{"custom", gSkinNames[slot].c_str(), 0, SHOP_GUNSKIN, c.color.r, c.color.g, c.color.b, c.glow, -1, 0,
                  c.second.r, c.second.g, c.second.b, 255};
    return true;
}

// ---------------------------------------------------------------------------
// Packs
// ---------------------------------------------------------------------------
namespace {
std::deque<std::unique_ptr<AddonItem>> gStore;
std::vector<AddonItem*> gItems;
std::vector<std::string> gProblems;
std::vector<std::string> gFolders;
int gPacks = 0;

bool parseColor(const Json& j, Rgb& out) {
    std::string s = j.text();
    if (s.size() == 7 && s[0] == '#') {
        long v = std::strtol(s.c_str() + 1, nullptr, 16);
        out = {(unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v};
        return true;
    }
    for (int i = 0; i < kPaletteSize; ++i)
        if (s == kPalette[i].name) { out = kPalette[i].c; return true; }
    if (j.type == Json::Array && j.arr.size() == 3) {
        out = {(unsigned char)std::clamp(int(j.arr[0].number()), 0, 255), (unsigned char)std::clamp(int(j.arr[1].number()), 0, 255),
               (unsigned char)std::clamp(int(j.arr[2].number()), 0, 255)};
        return true;
    }
    return false;
}
std::string hex(Rgb c) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}
const char* kStyleNames[] = {"plain", "armor", "scout", "heavy", "commander"};

int baseFrom(const Json& j) {
    if (j.type == Json::Number) return int(j.number());
    std::string s = j.text();
    for (int g = 0; g < GUN_COUNT; ++g) {
        std::string n = kGuns[g].name;
        if (n.size() == s.size() && std::equal(n.begin(), n.end(), s.begin(), [](char a, char b) { return std::tolower(a) == std::tolower(b); })) return g;
    }
    return -1;
}

int basePrice(int base) {
    for (const auto& it : kShop)
        if ((it.kind == SHOP_WEAPON || it.kind == SHOP_SECONDARY) && it.gun == base) return it.price;
    return 0;
}

// One item from a pack's list; "" and a problem if it is no good.
std::string recipeFrom(const Json& j, int& kind, int& price, std::string& problem) {
    std::string type = j["type"].text();
    std::string name = j["name"].text();
    price = std::max(100, int(j["price"].number(300)));
    if (type == "gun" || type == "pistol") {
        CustomGun g;
        g.name = name;
        g.base = baseFrom(j["base"]);
        if (!customBaseAllowed(g.base)) { problem = "\"base\" must be the Bob Gun or a gun sold for MarsCoin"; return ""; }
        g.power = float(j["power"].number(0));
        g.focus = float(j["focus"].number(0));
        if (!parseColor(j["color"], g.color)) g.color = {kGuns[g.base].r, kGuns[g.base].g, kGuns[g.base].b};
        kind = isSecondary(g.base) ? SHOP_SECONDARY : SHOP_WEAPON;
        price = std::max(price, basePrice(g.base));  // never cheaper than the gun it is made from
        CustomGun back;
        std::string r = encode(g);
        decode(r, back);  // cleans the name
        return encode(back);
    }
    if (type == "suit") {
        CustomSuit s;
        s.name = name;
        std::string st = j["design"].text("plain");
        for (int i = 0; i < 5; ++i) if (st == kStyleNames[i]) s.style = i;
        parseColor(j["color"], s.color);
        s.hasSecond = parseColor(j["second"], s.second);
        parseColor(j["visor"], s.visor);
        s.shine = float(j["shine"].number(0.3));
        kind = SHOP_SUIT;
        CustomSuit back;
        decode(encode(s), back);
        return encode(back);
    }
    if (type == "skin") {
        CustomSkin s;
        s.name = name;
        parseColor(j["color"], s.color);
        parseColor(j["second"], s.second);
        s.glow = float(j["glow"].number(0));
        kind = SHOP_GUNSKIN;
        CustomSkin back;
        decode(encode(s), back);
        return encode(back);
    }
    problem = "\"type\" must be gun, pistol, suit or skin";
    return "";
}

bool safeId(const std::string& s) {
    if (s.empty() || s.size() > 40) return false;
    for (unsigned char ch : s)
        if (!std::isalnum(ch) && ch != '-' && ch != '_') return false;
    return true;
}

void loadPack(const fs::path& dir, bool workshop) {
    std::string pack = dir.filename().string();
    std::ifstream in(dir / "addon.json", std::ios::binary);
    if (!in) return;
    std::stringstream ss;
    ss << in.rdbuf();
    Json j;
    if (!Json::parse(ss.str(), j) || j.type != Json::Object) { gProblems.push_back(pack + ": addon.json is not valid JSON"); return; }
    if (!safeId(pack)) { gProblems.push_back(pack + ": the folder name may only have letters, digits, - and _"); return; }
    ++gPacks;
    std::string author = j["author"].text();
    int n = 0;
    for (const Json& it : j["items"].arr) {
        if (++n > 60) { gProblems.push_back(pack + ": only the first 60 items are used"); break; }
        std::string id = it["id"].text();
        if (!safeId(id)) { gProblems.push_back(pack + ": item " + std::to_string(n) + " needs an \"id\" (letters, digits, - and _)"); continue; }
        std::string full = "addon:" + pack + ":" + id;
        bool dup = false;
        for (auto* a : gItems) dup |= a->id == full;
        if (dup) continue;  // the same pack in two folders: the first one wins
        int kind = 0, price = 0;
        std::string problem;
        std::string recipe = recipeFrom(it, kind, price, problem);
        if (recipe.empty()) { gProblems.push_back(pack + ": " + id + ": " + problem); continue; }
        auto a = std::make_unique<AddonItem>();
        a->id = full;
        a->pack = pack;
        a->author = author;
        a->recipe = recipe;
        a->workshop = workshop;
        if (kind == SHOP_WEAPON || kind == SHOP_SECONDARY) { CustomGun g; decode(recipe, g); a->name = g.name; }
        else if (kind == SHOP_SUIT) { CustomSuit s; decode(recipe, s); a->name = s.name; }
        else { CustomSkin s; decode(recipe, s); a->name = s.name; }
        ShopItem& si = a->item;
        si.id = a->id.c_str();
        si.name = a->name.c_str();
        si.price = price;
        si.kind = kind;
        si.gun = -1;
        if (kind == SHOP_SUIT) {
            CustomSuit s;
            decode(recipe, s);
            si = ShopItem{a->id.c_str(), a->name.c_str(), price, kind, s.color.r, s.color.g, s.color.b, s.shine, -1, s.style,
                          s.second.r, s.second.g, s.second.b, (unsigned char)(s.hasSecond ? 255 : 0), s.visor.r, s.visor.g, s.visor.b};
        } else if (kind == SHOP_GUNSKIN) {
            CustomSkin s;
            decode(recipe, s);
            si = ShopItem{a->id.c_str(), a->name.c_str(), price, kind, s.color.r, s.color.g, s.color.b, s.glow, -1, 0, s.second.r, s.second.g, s.second.b, 255};
        }
        gItems.push_back(a.get());
        gStore.push_back(std::move(a));
    }
}
}  // namespace

void loadAddons(const std::vector<std::string>& folders) {
    gItems.clear();  // the old items stay in gStore: a pointer kept somewhere stays good
    gProblems.clear();
    gPacks = 0;
    gFolders = folders;
    for (size_t f = 0; f < folders.size(); ++f) {
        std::error_code ec;
        fs::path root(folders[f]);
        if (!fs::is_directory(root, ec)) continue;
        std::vector<fs::path> dirs;
        for (const auto& e : fs::directory_iterator(root, ec))
            if (e.is_directory(ec)) dirs.push_back(e.path());
        std::sort(dirs.begin(), dirs.end());
        for (const auto& d : dirs) loadPack(d, f == 0 && d.filename() == "workshop");
    }
}

const std::vector<AddonItem*>& addonItems() { return gItems; }
const AddonItem* addonItem(const std::string& id) {
    if (id.rfind("addon:", 0) != 0) return nullptr;
    for (auto* a : gItems)
        if (a->id == id) return a;
    return nullptr;
}
const std::vector<std::string>& addonProblems() { return gProblems; }
int addonPackCount() { return gPacks; }
std::string workshopFolder() { return gFolders.empty() ? std::string("addons/workshop") : gFolders[0] + "/workshop"; }

namespace {
// The Workshop pack, written out again from its items.
bool saveWorkshop(const std::vector<std::pair<std::string, const AddonItem*>>& items, const std::string& extraId, int extraKind,
                  const std::string& extraRecipe, int extraPrice, std::string& err) {
    std::error_code ec;
    fs::create_directories(workshopFolder(), ec);
    std::string out = "{\n  \"name\": \"Workshop\",\n  \"author\": \"made in the Martian Seas Workshop\",\n  \"items\": [\n";
    bool first = true;
    auto item = [&](const std::string& id, int kind, const std::string& recipe, int price) {
        std::string line = "    {\"id\": " + jsonQuote(id) + ", ";
        if (kind == SHOP_WEAPON || kind == SHOP_SECONDARY) {
            CustomGun g;
            decode(recipe, g);
            char buf[160];
            std::snprintf(buf, sizeof buf, "\"power\": %.2f, \"focus\": %.2f, ", g.power, g.focus);
            line += "\"type\": \"gun\", \"name\": " + jsonQuote(g.name) + ", \"base\": " + jsonQuote(kGuns[g.base].name) + ", " + buf +
                    "\"color\": \"" + hex(g.color) + "\"";
        } else if (kind == SHOP_SUIT) {
            CustomSuit s;
            decode(recipe, s);
            char buf[40];
            std::snprintf(buf, sizeof buf, "\"shine\": %.2f", s.shine);
            line += "\"type\": \"suit\", \"name\": " + jsonQuote(s.name) + ", \"design\": \"" + kStyleNames[s.style] + "\", \"color\": \"" +
                    hex(s.color) + "\", " + (s.hasSecond ? "\"second\": \"" + hex(s.second) + "\", " : "") + "\"visor\": \"" + hex(s.visor) + "\", " + buf;
        } else {
            CustomSkin s;
            decode(recipe, s);
            char buf[40];
            std::snprintf(buf, sizeof buf, "\"glow\": %.2f", s.glow);
            line += "\"type\": \"skin\", \"name\": " + jsonQuote(s.name) + ", \"color\": \"" + hex(s.color) + "\", \"second\": \"" + hex(s.second) +
                    "\", " + buf;
        }
        line += ", \"price\": " + std::to_string(price) + "}";
        out += (first ? "" : ",\n") + line;
        first = false;
    };
    for (auto& [id, a] : items) item(id, a->item.kind, a->recipe, a->item.price);
    if (!extraId.empty()) item(extraId, extraKind, extraRecipe, extraPrice);
    out += "\n  ]\n}\n";
    std::string path = workshopFolder() + "/addon.json", tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) { err = "could not write " + path; return false; }
        f << out;
        if (!f) { err = "could not write " + path; return false; }
    }
    fs::rename(tmp, path, ec);
    if (ec) { err = ec.message(); return false; }
    return true;
}
std::vector<std::pair<std::string, const AddonItem*>> workshopItems() {
    std::vector<std::pair<std::string, const AddonItem*>> v;
    for (auto* a : gItems)
        if (a->workshop) v.push_back({a->id.substr(std::string("addon:workshop:").size()), a});
    return v;
}
}  // namespace

std::string addWorkshopItem(int kind, const std::string& recipe, int price, std::string& err) {
    auto items = workshopItems();
    int n = 1;
    for (bool taken = true; taken; ++n) {
        taken = false;
        for (auto& [id, a] : items) taken |= id == "w" + std::to_string(n);
        if (!taken) break;
    }
    std::string id = "w" + std::to_string(n);
    if (!saveWorkshop(items, id, kind, recipe, price, err)) return "";
    loadAddons(gFolders);
    return addonItem("addon:workshop:" + id) ? "addon:workshop:" + id : "";
}

bool removeWorkshopItem(const std::string& full) {
    auto items = workshopItems();
    auto it = std::find_if(items.begin(), items.end(), [&](auto& p) { return p.second->id == full; });
    if (it == items.end()) return false;
    items.erase(it);
    std::string err;
    if (!saveWorkshop(items, "", 0, "", 0, err)) return false;
    loadAddons(gFolders);
    return true;
}
