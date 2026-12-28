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

enum class Mode : int { FFA = 0, TDM = 1, LMS = 2, Explore = 3, GunGame = 4, Hill = 5 };
inline bool battleMode(int m) { return m == 0 || m == 1 || m == 2 || m == 4 || m == 5; }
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
};
constexpr int kSiteCount = 14;  // the first 8 are free; the rest are bought in the shop (Maps)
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
enum Cell : uint8_t { EMPTY = 0, ROCK = 1, METAL = 2, GLASS = 3, CLIFF = 4, BORDER = 5 };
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
    int emote = 0;         // pressed: play this emote (emotes.hpp)
};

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
    int streak = 0;        // knockouts since you last went down
    int bobStreak = 0;     // knockouts in a row with the Bob Gun
    int level = 0;         // Gun Game: place on the gun ladder
    float hillTime = 0;    // King of the Hill: seconds held
    float regenT = 0;      // health comes back: +1 every 5 seconds
    int emote = 0;         // the emote playing (emotes.hpp), while emoteT > 0
    float emoteT = 0;      // seconds of it left

    // guns: ammo[g] is 0 when you do not have gun g, -1 when it never runs out
    int gun = GUN_BOB;
    int ammo[GUN_COUNT] = {};
    bool owner = false;  // may use the Owner Gun
    bool mayOwnerGun() const { return owner || kitGun == GUN_OWNER; }  // or has it for a day (MarsGem)
    bool has(int g) const { return g >= 0 && g < GUN_COUNT && ammo[g] != 0; }
    int bestGun() const {
        int best = GUN_BOB;
        for (int g = 0; g < GUN_COUNT; ++g) if (has(g) && gunRank(g) > gunRank(best)) best = g;
        return best;
    }
    int bestOf(bool secondary) const {  // -1: none
        int best = -1;
        for (int g = 0; g < GUN_COUNT; ++g)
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
enum DropKind { DROP_HEALTH, DROP_AMMO };
struct Drop { float x, y, ttl; int kind; };

struct Pickup {
    float x, y;
    float timer = 0;  // > 0 while waiting to come back
    int gun = -1;     // -1 = medkit, otherwise a weapon crate with this gun
};

// Short-lived things to draw: black hole implosions, blasts, railgun beams.
enum EffectKind { FX_IMPLODE, FX_BLAST, FX_BEAM, FX_METEOR, FX_DEATH };  // death: gun = the player's id  // meteor: falls from (x0,y0,z0) to (x,y,z)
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

class World {
public:
    static constexpr int kMaxPlayers = 8;
    static constexpr int kTarget[3] = {15, 30, 3};  // FFA kills, TDM team kills, LMS lives

    Mode mode = Mode::FFA;
    uint32_t seed = 1;
    int W = 0, H = 0;
    std::vector<uint8_t> cells;
    std::vector<Player> players;
    std::vector<Pickup> pickups;
    std::vector<Drop> drops;
    float hillX = 0, hillY = 0;  // King of the Hill: the hill's centre
    static constexpr float kHillRadius = 3.5f, kHillTarget = 45, kDropLife = 25, kRegenEvery = 5;
    std::vector<Effect> effects;
    std::vector<Landmark> landmarks;
    std::vector<Vehicle> vehicles;
    std::vector<Helper> helpers;
    std::vector<Grenade> grenades;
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
    void setKit(int id, int suit, int gun, int hidden = 0, int secondary = -1, int gunSkin = 0);

    // Players joining / leaving a hosted game take over / give back a bot slot.
    int humanJoin(const std::string& name);
    void humanLeave(int id);

    std::string snapshot() const;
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
    void crush(Player& v, int amount);  // hurt by the world itself (no attacker)
    struct Meteor { float x, y, t; };
    std::vector<Meteor> meteors_;
    bool findPath(int from, int to, std::vector<int>& out) const;
};

float wrapAngle(float a);
