#pragma once
// Gun looks, made in the Gun maker (Shop > Gun looks).
//
// A look changes only how a gun looks and sounds: it shoots exactly like the
// gun it dresses. It is built from a kit of parts (body, barrel, stock, grip,
// sight, magazine, muzzle and an extra) in your own colours, or it is a model
// imported from Blender or 3ds Max (.glb or .obj, like a body model; a piece
// named "mag" or "magazine" is the magazine). It picks a shot sound, and it
// can have Fire, Equip, Reload and Inspect animations made in the Animator.
//
// Like an emote, a look is a recipe on one line, saved on your account (16 at
// most) and sent into games, where everyone sees and hears it.
#include <string>
#include <vector>

enum GunBody { GB_BOXY, GB_ROUND, GB_SLEEK, GB_CHUNKY, GB_RETRO, GB_COUNT };
enum GunBarrel { GBR_SINGLE, GBR_DOUBLE, GBR_TRIPLE, GBR_WIDE, GBR_COIL, GBR_ROTARY, GBR_COUNT };
enum GunStock { GS_NONE, GS_SHORT, GS_LONG, GS_FRAME, GS_COUNT };
enum GunGrip { GG_STRAIGHT, GG_ANGLED, GG_FOREGRIP, GG_COUNT };
enum GunSight { GSI_NONE, GSI_DOT, GSI_SCOPE, GSI_LASER, GSI_HOLO, GSI_COUNT };
enum GunMag { GM_NONE, GM_BOX, GM_DRUM, GM_LONG, GM_CELLS, GM_COUNT };
enum GunMuzzle { GMZ_PLAIN, GMZ_BRAKE, GMZ_SILENCER, GMZ_RING, GMZ_FLARED, GMZ_COUNT };
enum GunExtra { GX_NONE, GX_BLADE, GX_FINS, GX_SPIKES, GX_ANTENNA, GX_COUNT };
enum ShotSound { SND_GAME, SND_BANG, SND_PEW, SND_ZAP, SND_BOOM, SND_POP, SND_THUMP, SND_CHIRP, SND_CRACK, SND_SILENT, SND_COUNT };
enum GunAnim { GA_FIRE, GA_EQUIP, GA_RELOAD, GA_INSPECT, GA_COUNT };

inline const char* kGunBodyNames[GB_COUNT] = {"Boxy", "Round", "Sleek", "Chunky", "Retro"};
inline const char* kGunBarrelNames[GBR_COUNT] = {"Single", "Double", "Triple", "Wide", "Coil", "Rotary"};
inline const char* kGunStockNames[GS_COUNT] = {"None", "Short", "Long", "Frame"};
inline const char* kGunGripNames[GG_COUNT] = {"Straight", "Angled", "With a front grip"};
inline const char* kGunSightNames[GSI_COUNT] = {"None", "Red dot", "Scope", "Laser", "Holo"};
inline const char* kGunMagNames[GM_COUNT] = {"None", "Box", "Drum", "Long", "Power cells"};
inline const char* kGunMuzzleNames[GMZ_COUNT] = {"Plain", "Brake", "Silencer", "Glow ring", "Flared"};
inline const char* kGunExtraNames[GX_COUNT] = {"None", "Blade", "Fins", "Spikes", "Antenna"};
inline const char* kShotSoundNames[SND_COUNT] = {"The gun's own", "Bang", "Pew", "Zap", "Boom", "Pop", "Thump", "Chirp", "Crack", "Silent"};
inline const char* kGunAnimNames[GA_COUNT] = {"Fire", "Equip", "Reload", "Inspect"};

struct GunLook {
    int gun = 0;              // the built-in gun it dresses (guns.hpp), -1: every gun without its own look
    std::string name = "My gun";
    int body = GB_BOXY, barrel = GBR_SINGLE, stock = GS_SHORT, grip = GG_ANGLED, sight = GSI_NONE, mag = GM_BOX, muzzle = GMZ_PLAIN,
        extra = GX_NONE;
    float bodyLen = 1;    // 0.6 .. 1.6
    float barrelLen = 1;  // 0.5 .. 2
    float size = 1;       // 0.7 .. 1.4
    float glow = 0.4f;    // 0 .. 1: how much the light colour shines
    unsigned char main[3] = {200, 200, 210}, dark[3] = {55, 56, 62}, light[3] = {255, 200, 80};
    std::string model;    // an imported model's hash ("" none): it takes the parts' place
    int modelTurn = 0;    // quarter turns
    int sound = SND_GAME;
    float pitch = 1;      // 0.5 .. 2
    std::string anim[GA_COUNT];  // Animator clips (clip.hpp hashes), "" none
};

constexpr size_t kMaxGunLookRecipe = 400;
std::string encodeGunLook(const GunLook& g);
bool decodeGunLook(const std::string& recipe, GunLook& g);
const GunLook* gunLookFor(const std::string& recipe);  // decoded and kept (nullptr: broken)
// The look a player shows for this gun: one made for it, else one made for every gun.
std::string pickGunLook(const std::vector<std::string>& looks, int gun);
