#pragma once
// The game world: a grid map of Mars, the players (people and bots), the
// match rules for each mode, and snapshot (de)serialisation for multiplayer.
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "emotes.hpp"
#include "guns.hpp"
#include "rng.hpp"
#include "space.hpp"

struct Vector3f { float x = 0, y = 0, z = 0; };

enum class Mode : int { FFA = 0, TDM = 1, LMS = 2, Explore = 3, GunGame = 4, Hill = 5, Survival = 6 };
inline bool battleMode(int m) { return m == 0 || m == 1 || m == 2 || m == 4 || m == 5 || m == 6; }

// Survival: everyone on the server together against worlds crashing into Mars.
// Each wave is a moon or planet falling out of the sky (shoot it to pieces
// before it lands) or a meteor storm from another star system (shoot the rocks).
struct Invader {
    const char* name;   // what is coming
    const char* from;   // where from
    int style;          // planet look (space.hpp PlanetStyle)
    unsigned seed;      // planet look
    float radius, hp;   // size (world units) and how much shooting it takes
    float approach;     // seconds until it lands (a storm: how long it lasts)
    float rate;         // falling rocks per second
    float impact;       // colony damage if it lands untouched
    bool storm;         // a meteor storm: no world, just rocks
};
inline constexpr Invader kInvaders[] = {
    {"Deimos", "the moon of Mars", 0, 11, 27, 700, 55, 0.25f, 25, false},
    {"Phobos", "the other moon of Mars", 0, 23, 36, 1100, 60, 0.35f, 30, false},
    {"Meteor storm", "Alpha Centauri", 0, 5, 0, 0, 40, 1.1f, 0, true},
    {"Ceres", "the asteroid belt", 2, 41, 45, 1700, 60, 0.4f, 30, false},
    {"Io", "Jupiter", 3, 57, 51, 2300, 65, 0.5f, 35, false},
    {"Europa", "Jupiter", 2, 71, 54, 2800, 65, 0.5f, 35, false},
    {"Meteor storm", "Sirius", 0, 9, 0, 0, 45, 1.5f, 0, true},
    {"Mercury", "the inner Solar System", 0, 83, 60, 3500, 70, 0.6f, 40, false},
    {"Ganymede", "Jupiter", 2, 97, 66, 4200, 70, 0.6f, 40, false},
    {"Titan", "Saturn", 1, 113, 72, 5000, 75, 0.7f, 45, false},
    {"Meteor storm", "Betelgeuse", 0, 13, 0, 0, 50, 2.0f, 0, true},
    {"Venus", "the inner Solar System", 1, 131, 84, 6200, 80, 0.8f, 50, false},
    {"The Moon", "Earth", 0, 149, 78, 6800, 80, 0.9f, 55, false},
    {"EARTH", "the final boss", 4, 167, 120, 11000, 110, 1.2f, 100, false},
};
constexpr int kWaves = int(sizeof(kInvaders) / sizeof(kInvaders[0]));
// Weapon upgrades in Survival: each level costs more oil than the last.
inline constexpr int kUpgradeCost[] = {25, 50, 90, 140, 200, 280, 380, 500};
constexpr int kMaxUpgrade = int(sizeof(kUpgradeCost) / sizeof(kUpgradeCost[0]));
inline float upgradeMul(int level) { return 1 + 0.4f * level; }  // damage
// A pumpjack: it fills its tank with oil; stand next to it to take the oil.
struct Pump { float x = 0, y = 0, a = 0, oil = 0; };
// Gun Game: every knockout moves you to the next gun; a knockout with the last one wins.
inline constexpr int kGunLadder[] = {GUN_SIDEARM, GUN_DUST, GUN_SOL, GUN_SCATTER, GUN_REGOLITH, GUN_AUTOPISTOL, GUN_CUTTER,
                                     GUN_PLASMA, GUN_REVOLVER, GUN_ION, GUN_RAIL, GUN_PULSAR, GUN_FLARE, GUN_BLACKHOLE};
// When the early-access guns are released, add them here, e.g. GUN_SPARK, GUN_BURST, GUN_CRYO, GUN_ARC,
// GUN_MINIGUN, GUN_SNIPER, GUN_ROCKET, GUN_HANDCANNON, GUN_GRAVITON (by strength).
constexpr int kGunLadderSize = int(sizeof(kGunLadder) / sizeof(kGunLadder[0]));

// Where on Mars a match takes place. Each place shapes the ground differently.
struct SiteStyle {
    const char* name;
    float lat, lon;  // degrees, north and east positive
    float hills, craters, canyon, dunes, mound, mesas, maze, slope;
    bool ice;
    const char* blurb;
    int city = 0;  // a settlement instead of wild ground: CITY_*
};
enum CityKind { CITY_NONE, CITY_DOWNTOWN, CITY_SPACEPORT, CITY_DOMES, CITY_TOWN };
constexpr int kSiteCount = 18;  // the first 8 are free; the rest are bought in the shop (Maps)
constexpr int kFreeSites = 8;
extern const SiteStyle kSites[kSiteCount];
// A spot anywhere on the planet: its look is worked out from the coordinates.
SiteStyle randomSite(float lat, float lon);
std::string siteLabel(float lat, float lon);

// Which world a game is on: Mars, one of its moons, or a planet made up by
// Explore Space. `style` is a PlanetStyle (space.hpp) or one of these.
enum : int { GLOBE_MARS = -1, GLOBE_MOON = 10 };
struct Globe {
    int style = GLOBE_MARS;
    uint32_t seed = 0;
    std::string name = "Mars";
    bool mars() const { return style == GLOBE_MARS; }
    float gravity() const;   // pull at the surface, in the game's units (Mars: kGravity)
};
Globe randomGlobe(int style);  // a made-up world of this style, with a new name
std::string globeName(uint32_t seed);
std::string globeNameFor(int style, uint32_t seed);  // also knows Mars, Phobos and Deimos
const char* modeName(Mode m);

// Wall types
enum Cell : uint8_t { EMPTY = 0, ROCK = 1, METAL = 2, GLASS = 3, CLIFF = 4, BORDER = 5, TOWER = 6, SKYSCRAPER = 7 };
constexpr int kCellKinds = 8;
// Things in a city that are only for looks: street lamps, landing pads, domes over the glass rings, farm rows, statues.
enum DecorKind { DEC_LAMP, DEC_PAD, DEC_DOME, DEC_FARM, DEC_STATUE };
struct Decor { float x, y, r; int kind; };
float wallHeight(int type);
// Height of a wall's top in world units (the border can never be crossed).
float wallTop(int type);

// Movement constants (world units: one map cell = 1, an astronaut is 1 tall)
constexpr float kGravity = 4.5f;      // Mars is light: jumps are floaty
constexpr float kJump = 3.3f;
constexpr float kEye = 0.8f;
constexpr float kMaxAltitude = 40.0f;

enum VehicleKind { VEH_ROVER, VEH_SUV, VEH_SKIFF, VEH_COUNT };
struct VehicleInfo {
    const char* name;
    int seats, hp;
    float maxSpeed, accel, turn, radius, height;
    bool flies, armored;  // armored: people inside cannot be shot
    unsigned char r, g, b;
};
extern const VehicleInfo kVehicles[VEH_COUNT];

constexpr int kPartSlots = 8, kBagSize = 4;  // kitbashing in a match (see DropKind)
struct Input {
    float move = 0, strafe = 0, turn = 0;
    float angle = 0;
    bool useAngle = false;  // set the facing directly (remote players own their aim)
    bool fire = false;
    int gun = -1;  // switch to this gun (-1 = keep the current one)
    float pitch = 0;       // aim up/down
    bool up = false;       // jump / jetpack / climb
    bool down = false;     // descend (Sky Skiff) / brake
    bool glide = false;    // pressed: open or close the wingsuit
    bool use = false;      // pressed: get in or out of a vehicle
    bool helper = false;   // pressed: deploy a rover bot
    bool melee = false;    // pressed: punch with the gun butt
    bool grenade = false;  // pressed: throw a grenade
    bool swap = false;     // pressed: to your secondary (pistol) and back
    int emote = 0;         // pressed: play the emote in this slot, 1 to kMaxEmotes (emotes.hpp)
    bool upgrade = false;  // pressed: spend oil on a weapon upgrade (Survival)
    bool inspect = false;  // pressed: look your gun over (a gun look's Inspect animation)
    int kit = -1;          // pressed: snap bag part 0..3 onto the held gun, or kKitPlace: place a barricade
};
constexpr int kKitPlace = 9;

struct Player {
    int id = 0;
    std::string name;
    bool human = false;
    float x = 0, y = 0, a = 0;
    int hp = 100, team = 0;
    bool alive = false;
    float respawn = 0;
    float cooldown = 0, flash = 0, hurt = 0, hitMark = 0, shield = 0;
    int kills = 0, deaths = 0, lives = 3;
    int killedBy = -1;
    float walk = 0;  // walk cycle, for view bob

    // height and flight
    float z = 0, vz = 0, vx = 0, vy = 0, pitch = 0;
    float fuel = 1;        // jetpack fuel 0..1
    bool gliding = false;  // wingsuit open
    float glideSpeed = 0;
    bool thrusting = false;
    int vehicle = -1, seat = -1;
    float helperCool = 0;  // seconds until another rover bot can be deployed
    float meleeT = 0;      // > 0 while a melee swing plays
    float meleeCool = 0, throwCool = 0;
    int grenades = 0;      // grenades carried
    int suit = 0;          // the suit worn (shop.hpp: 0 plain)
    int kitGun = -1;       // a gun bought in the shop: every life starts with it
    int hidden = 0;        // suit parts switched off (shop.hpp)
    int kitSec = -1;       // a secondary bought in the shop: every life starts with it too
    int gunSkin = 0;       // weapon skin (shop.hpp: 0 none)
    std::string custom[3]; // Workshop and add-on recipes (addons.hpp): gun, suit, skin ("" none)
    int streak = 0;        // knockouts since you last went down
    int bobStreak = 0;     // knockouts in a row with the Bob Gun
    int bag[kBagSize] = {-1, -1, -1, -1};  // gun kit parts picked up in this match (kitbashing)
    int level = 0;         // Gun Game: place on the gun ladder
    float hillTime = 0;    // King of the Hill: seconds held
    float regenT = 0;      // health comes back: +1 every 5 seconds
    int emote = 0;         // the slot of the emote playing (1 to kMaxEmotes), while emoteT > 0
    float emoteT = 0;      // seconds of it left
    float emoteLen = 0;    // how long it plays in all
    std::string emoteNow;
    std::string body;      // custom body recipe (body.hpp), "" the plain astronaut  // its recipe (emotes.hpp), for drawing it
    std::string emotes[kMaxEmotes];  // the emotes this person made (recipes; "" = an empty slot)
    std::vector<std::string> gunLooks;  // their gun looks (gunlook.hpp recipes): only the host has these
    std::string gunLook;   // the look of the gun in their hands ("" the gun's own)
    mutable std::string lookSent;  // host: the look last put in a snapshot
    int gunAnim = -1;      // a look's animation playing (GunAnim), -1 none
    float gunAnimT = 0;    // seconds into it
    int lastGun = -1;      // to see a gun change (Equip)
    // True if their body, emotes or gun looks use this model or clip (a hash).
    bool uses(const std::string& hash) const;
    float oil = 0;         // Survival: oil carried
    int up = 0;            // Survival: weapon upgrade level

    // guns: ammo[g] is 0 when you do not have gun g, -1 when it never runs out
    int gun = GUN_BOB;
    int ammo[GUN_SLOTS] = {};  // custom guns too: each player's own slot (addons.hpp)
    bool owner = false;  // may use the Owner Gun
    // Anti-cheat (host only): a big jump in aim that lands dead on someone.
    float snapWindow = 0;  // > 0 just after such a jump
    float snapScore = 0;   // dead-on hits right after a jump; slowly goes back down
    bool mayOwnerGun() const { return owner || kitGun == GUN_OWNER; }  // or has it for a day (MarsGem)
    bool has(int g) const { return g >= 0 && g < GUN_SLOTS && ammo[g] != 0; }
    int bestGun() const {
        int best = GUN_BOB;
        for (int g = 0; g < GUN_SLOTS; ++g) if (has(g) && gunRank(g) > gunRank(best)) best = g;
        return best;
    }
    int bestOf(bool secondary) const {  // -1: none
        int best = -1;
        for (int g = 0; g < GUN_SLOTS; ++g)
            if (has(g) && isSecondary(g) == secondary && g != GUN_BOB && (best < 0 || gunRank(g) > gunRank(best))) best = g;
        return best;
    }

    // bot brain (host only)
    int enemy = -1;
    float think = 0, react = 0, aimErr = 0, strafeT = 0, stuckT = 0, lastX = 0, lastY = 0;
    int strafeDir = 1;
    bool hasGoal = false;
    float goalX = 0, goalY = 0;
    std::vector<int> path;
};

// Dropped where someone went down: a health kit or an ammo reload, for a while.
enum DropKind { DROP_HEALTH, DROP_AMMO, DROP_PART };
struct Drop { float x, y, ttl; int kind; int part = -1; };  // part: a gun kit part (DROP_PART)

// Kitbashing in a match: a gun kit part (gunlook.hpp) is slot * 16 + value;
// slots are body, barrel, stock, grip, sight, magazine, muzzle, extra.
int partCount(int slot);           // how many values a slot has
std::string partName(int part);    // "Scope (sight)", in the player's language
// Placed kit pieces: a barricade on one open map cell, for a while.
struct Piece { int x, y, owner; float ttl; unsigned char r, g, b; int side = 0; };  // side 1: the plate runs along y

struct Pickup {
    float x, y;
    float timer = 0;  // > 0 while waiting to come back
    int gun = -1;     // -1 = medkit, otherwise a weapon crate with this gun
};

// Short-lived things to draw: black hole implosions, blasts, railgun beams.
enum EffectKind { FX_IMPLODE, FX_BLAST, FX_BEAM, FX_METEOR, FX_DEATH, FX_ROCK, FX_SHATTER, FX_IMPACT };
// FX_ROCK: a falling rock in Survival (falls for kRockFall s); FX_SHATTER: an incoming world shot to
// pieces at (x, y, z), gun = wave; FX_IMPACT: one that landed, at (x, y), gun = wave  // death: gun = the player's id  // meteor: falls from (x0,y0,z0) to (x,y,z)
struct Effect { int kind; float x, y, x0, y0, ttl; int gun; float z = 0.5f, z0 = 0.5f; };
struct Landmark { float x, y; int kind; std::string name; bool found = false; };
struct Vehicle {
    int id = 0, kind = VEH_ROVER;
    float x = 0, y = 0, z = 0, a = 0, speed = 0, vz = 0, hp = 0;
    float spawnX = 0, spawnY = 0, spawnA = 0, respawn = 0, wheel = 0, steer = 0;
    bool alive = true;
    int seats[4] = {-1, -1, -1, -1};
    int driver() const { return seats[0]; }
};
struct FeedItem { std::string text; float ttl; };
// A thrown grenade: it arcs, bounces off the ground and walls, then goes off.
struct Grenade { float x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0, fuse = 0; int owner = -1; };

// A small robot rover that follows its owner and shoots the owner's enemies.
struct Helper {
    int id = 0, owner = -1;
    float x = 0, y = 0, z = 0, a = 0;  // a: which way the body faces
    float turret = 0;                  // which way the gun points
    float hp = 0, cool = 0, think = 0, stuck = 0, wheel = 0, speed = 0, flash = 0;
    int target = -1;       // a player id, or -2 - helper id for an enemy rover bot
    float side = 1;        // follows on this side of its owner
};

enum LandmarkKind { LM_BEACON, LM_ROVER, LM_LANDER, LM_MONOLITH, LM_FLAG, LM_ICE, LM_DISH, LM_SKULL };

// Asks (MGET lines into out) for every model and clip these recipes use that we don't have.
void askAssets(std::string& out, const std::vector<std::string>& recipes);
// A custom game mode (the Mode maker): a built-in battle mode with its rules
// changed. The host sends it to everyone who joins; the host's world runs it.
struct Rules {
    std::string name;            // "" = the mode's own rules
    int base = int(Mode::FFA);   // FFA, TDM, LMS, GunGame or Hill
    int target = 0;              // kills / team kills / hill seconds to win (0: the mode's own)
    int lives = 0;               // Last Man Standing lives (0: 3)
    int minutes = 0;             // the time limit (0: the mode's own)
    int gravity = 100;           // percent of the world's
    int damage = 100;            // percent: how hard every hit lands
    int weapons = 0;             // WEAPONS_*
    int gun = GUN_REGOLITH;      // WEAPONS_ONE: the gun everyone has
    bool grenades = true, regen = true;
    int paradox = -1, doom = -1; // 0 never, 1 sometimes, 2 often; -1: the host's settings
    bool on() const { return !name.empty(); }
};
enum { WEAPONS_CRATES, WEAPONS_ONE, WEAPONS_BOB, WEAPONS_FISTS, WEAPONS_COUNT };
std::string encodeRules(const Rules& r);
bool decodeRules(const std::string& s, Rules& r);  // false: broken (r is then the default)
// Guns a mode may hand everyone (no owner gun, no custom gun slots).
bool rulesGunAllowed(int gun);

class World;
// Looks up every clip the players' gun looks, emotes and walks use, so the
// missing ones show in missingClips() before they are first played.
void touchClips(const World& w);

class World {
public:
    static constexpr int kMaxPlayers = 8;
    static constexpr int kTarget[3] = {15, 30, 3};  // FFA kills, TDM team kills, LMS lives

    Mode mode = Mode::FFA;
    Rules rules;  // a custom mode's rules (rules.on()); set before setupPlayers, after generate
    void applyRules();  // gravity and the like, once rules is set
    int target(int i) const;  // what wins: kTarget, or the custom mode's
    float hillTarget() const { return rules.on() && rules.target > 0 && mode == Mode::Hill ? float(rules.target) : kHillTarget; }
    uint32_t seed = 1;
    int W = 0, H = 0;
    std::vector<uint8_t> cells;
    std::vector<Player> players;
    std::vector<Pickup> pickups;
    std::vector<Drop> drops;
    std::vector<Piece> pieces;  // placed barricades
    static constexpr int kMaxPieces = 3;   // each
    static constexpr float kPieceLife = 60, kPieceHeight = 1.4f;
    void kitSnap(Player& p, int i);  // snap bag part i onto the gun in their hands
    void kitPlace(Player& p);        // spend a part on a barricade in front of them
    void breakPieces(float x, float y, float r);
    void piecesChanged();            // after pieces changes: walls and shots see them
    float hillX = 0, hillY = 0;  // King of the Hill: the hill's centre
    static constexpr float kHillRadius = 3.5f, kHillTarget = 45, kDropLife = 25, kRegenEvery = 5;
    std::vector<Effect> effects;
    std::vector<Landmark> landmarks;
    std::vector<Decor> decor;  // city props (made by generate(), the same on every machine)
    std::vector<Vehicle> vehicles;
    std::vector<Helper> helpers;
    std::vector<int> cheaters;  // people anti-cheat caught aimbotting; the host reads and clears it
    std::vector<Grenade> grenades;

    // Survival
    std::vector<Pump> pumps;
    static constexpr float kPumpCap = 80, kPumpRate = 1.6f, kCollectRate = 30, kPumpReach = 1.9f;
    static constexpr float kFirstBreak = 25, kWaveBreak = 15, kRockFall = 5.0f, kRockRadius = 1.1f;
    int wave = 0;           // which attack (kInvaders)
    bool waveOn = false;    // false: the break before it
    float waveT = 0;        // seconds into the wave (or the break)
    float invHp = 0, invHpMax = 1;
    float colony = 100;     // Mars holds out while this is above 0
    float invA = 0;         // the direction it comes from
    const Invader& invader() const { return kInvaders[wave < 0 ? 0 : wave >= kWaves ? kWaves - 1 : wave]; }
    bool invaderUp() const { return mode == Mode::Survival && waveOn && !invader().storm && invHp > 0 && !over(); }
    Vector3f invaderPos() const { return invaderAt(waveT); }
    Vector3f invaderAt(float t) const;
    static constexpr int kMaxGrenades = 3, kStartGrenades = 2;
    static constexpr float kGrenadeFuse = 2.6f, kGrenadeRadius = 3.2f, kGrenadeSpeed = 9.0f;
    static constexpr int kGrenadeDamage = 90, kMeleeDamage = 55;
    static constexpr float kMeleeRange = 1.6f;
    static constexpr int kMaxHelpers = 2;          // rover bots per player at once
    static constexpr float kHelperCooldown = 20;   // seconds between deployments
    static constexpr float kHelperHp = 70;
    int helpersOf(int owner) const;
    std::deque<FeedItem> feed;
    int teamScore[2] = {0, 0};
    float timeLeft = 0, overTimer = 0, clock = 0;
    std::string winner;
    int winnerId = -1, winnerTeam = -1;  // who won the last match (-1: nobody / draw)
    float startX = 0, startY = 0;

    // site: index into kSites, or -1 for a spot anywhere (lat/lon then say where)
    void generate(uint32_t seed, Mode m, int site = -1, float lat = 0, float lon = 0, const Globe& globe = Globe{});
    Globe globe;
    float gravity = kGravity, jump = kJump;

    // The doomsday rocket (on Mars): now and then a giant rocket lifts off on
    // the horizon, blows up, and takes the planet with it.
    static constexpr float kDoomBlow = 22;  // seconds after lift-off it explodes
    static constexpr float kDoomEnd = 36;   // ... and Mars is gone
    int doomRate = 1;        // 0 never, 1 sometimes, 2 often (set before setupPlayers)
    float doomT = -1;        // seconds since lift-off (-1: no rocket)
    float doomX = 0, doomY = 0;  // the launch pad, far beyond the map edge
    float doomIn = -1;       // seconds until lift-off (-1: not this time)
    bool doomDone = false;   // Mars is gone
    void startDoom();
    Vector3f doomRocket() const { return doomRocketAt(doomT); }  // x, y on the map; z up
    Vector3f doomRocketAt(float t) const;
    // Time paradoxes: now and then time itself goes wrong for a while.
    enum Paradox { PARA_NONE, PARA_REWIND, PARA_SLOW, PARA_FAST, PARA_FREEZE, PARA_ECHO, PARA_SEAS, PARA_COUNT };
    static constexpr float kRewindBack = 5;   // a rewind pulls everyone this many seconds back
    static constexpr float kEchoBack = 6;     // echoes walk where everyone was this long ago
    int paradoxRate = 1;      // 0 never, 1 sometimes, 2 often (set before setupPlayers)
    int paradox = PARA_NONE;  // the one going on now
    float paraT = 0, paraLen = 0;  // seconds into it, and how long it lasts
    int paraHero = -1;        // PARA_FREEZE: the one person time didn't stop for
    float paraSea = 0;        // PARA_SEAS: the level the old seas rise to
    float paraIn = -1;        // seconds until the next one (-1: none coming)
    void startParadox(int kind);
    float timeScale() const;   // how fast time runs now (1: normal)
    float seaNow() const;      // the old seas' surface now (-1e9: none)
    bool frozen(const Player& p) const { return paradox == PARA_FREEZE && p.id != paraHero && paraT > 0.3f && paraT < paraLen - 0.3f; }
    // Where everyone was, a few times a second over the last seconds (for rewinds and echoes).
    struct Past { float x, y, z, a, walk; int hp; bool alive; int vehicle; };
    struct PastFrame { float clock; std::vector<Past> who; };
    std::deque<PastFrame> past;
    const PastFrame* pastAt(float secondsAgo) const;
    void remember();           // the host after every step, a guest after every snapshot
    int site = -1;
    float lat = 0, lon = 0;
    SiteStyle style{};
    std::string siteName;

    // The ground: a height map with a sample at every whole grid point.
    float terrain(float x, float y) const;      // smooth ground height anywhere in the map
    float siteHeight(float x, float y) const;  // the same shape, worked out directly (also outside the map)
    float wallBase(int x, int y) const { return (x < 0 || y < 0 || x >= W || y >= H) ? 0 : base_[size_t(y) * W + x]; }
    // top of whatever stands in cell (x, y): -1e9 for none, 1e6 for the border
    float topAt(int x, int y) const;
    std::vector<float> pieceTop_;  // per cell: a barricade's top (-1e9 none), empty when there are none
    // Player 0 is the local person, the rest bots. ownerHere: player 0 is the owner.
    void setupPlayers(const std::string& humanName, bool ownerHere = false);
    void newMatch();
    void step(float dt, std::vector<Input>& inputs);  // bots fill in their own inputs

    uint8_t cell(int x, int y) const { return (x < 0 || y < 0 || x >= W || y >= H) ? uint8_t(BORDER) : cells[size_t(y) * W + x]; }
    bool solid(float x, float y) const { return cell(int(std::floor(x)), int(std::floor(y))) != EMPTY; }
    // Distance along the ray to the first wall; type/u/side describe the hit.
    float cast(float x, float y, float ang, int* type = nullptr, float* u = nullptr, int* side = nullptr) const;
    bool los(float x0, float y0, float x1, float y1) const;
    // 3D: height of the ground (or the wall top you stand on) under a footprint of radius r
    float groundAt(float x, float y, float r = 0.25f) const;
    // 3D shot: distance along a ray with this heading and pitch until it hits a wall or the ground
    float castShot(float x, float y, float z, float ang, float pitch, float maxD) const;
    bool los3(float x0, float y0, float z0, float x1, float y1, float z1) const;
    bool blockedAt(float x, float y, float z, float r, bool slopes = true) const;  // slopes: steep ground blocks too
    bool enemies(const Player& a, const Player& b) const;
    bool over() const { return overTimer > 0; }
    int foundCount() const;
    void addFeed(const std::string& s, float ttl = 5) { feed.push_back({s, ttl}); while (feed.size() > 4) feed.pop_front(); }

    // What a player bought in the shop: their suit and the gun every life starts with.
    // suit kSuitCount + 1, gun or secondary GUN_COUNT and skin kGunSkinCount + 1 mean "my custom one":
    // call setCustom first with the recipes.
    void setKit(int id, int suit, int gun, int hidden = 0, int secondary = -1, int gunSkin = 0);
    void setCustom(int id, const std::string& gun, const std::string& suit, const std::string& skin);
    // The emotes a player made (recipes, slot 1 first; broken ones are left out).
    void setEmotes(int id, const std::vector<std::string>& recipes);
    void setBody(int id, const std::string& recipe);
    void setGunLooks(int id, const std::vector<std::string>& recipes);

    // Players joining / leaving a hosted game take over / give back a bot slot.
    int humanJoin(const std::string& name);
    void humanLeave(int id);

    std::string snapshot() const;
    mutable int snapN_ = 0;  // snapshots sent (custom items go out with every 20th)
    void applySnapshot(const std::vector<std::string>& lines);
    void knockOut(int id) { if (id >= 0 && size_t(id) < players.size() && players[size_t(id)].alive) kill(players[size_t(id)], nullptr, GUN_BOB); }  // for tests

private:
    Rng rng_{1};
    std::vector<float> hgt_;   // (W + 1) x (H + 1) ground heights at grid points
    std::vector<float> base_;  // per cell: the ground under a wall
    struct Crater { float x, y, r; };
    std::vector<Crater> craters_;
    float ox_ = 0, oy_ = 0;    // noise offsets for this site
public:
    float hOffset_ = 0;        // siteHeight() minus this gives terrain()
private:
    std::vector<int> free_;  // free cell indices
    std::vector<std::string> botNames_;

    void spawn(Player& p);
    void botThink(Player& p, Input& in, float dt);
    void movePlayer(Player& p, float dx, float dy);
    void movePerson(Player& p, Input& in, float dt);
    void stepVehicle(Vehicle& v, float dt, std::vector<Input>& inputs);
    void enterOrExit(Player& p);
    void leaveVehicle(Player& p);
    void destroyVehicle(Vehicle& v, Player* by);
    void placeVehicles(Rng& r);
    void spawnHelper(Player& p);
    void stepHelpers(float dt);
    void helperShoot(Helper& h, float tx, float ty, float tz, Player* victim, Helper* rival);
    void destroyHelper(Helper& h, Player* by);
    int nextHelperId_ = 0;
    void fire(Player& p);
    void melee(Player& p);
    void throwGrenade(Player& p);
    void stepGrenades(float dt);
    void explodeGrenade(const Grenade& g);
    void damage(Player& victim, int amount, Player& attacker, int gun);
    void kill(Player& victim, Player* killer, int gun);
    void armPlayer(Player& p);
    int rollCrate();
    void checkWin();
    void stepDoom(float dt);
    void stepParadox(float dt);
    void crush(Player& v, int amount);  // hurt by the world itself (no attacker)
    struct Meteor { float x, y, t; float sx = 0, sy = 0, z0 = 0, zg = 0, hp = 0; };  // hp > 0: a Survival rock you can shoot
    Vector3f rockPos(const Meteor& m) const;
    void stepRocks(float dt);
    void stepSurvival(float dt);
    void dropRock(bool fromWorld);
    void nextWave();
    float testWaveT_ = 0;
    std::vector<Meteor> meteors_;
    bool findPath(int from, int to, std::vector<int>& out) const;
};

float wrapAngle(float a);
