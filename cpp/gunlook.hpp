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

// Particles a gun look makes (the Particle maker): one emitter each for the
// muzzle (every shot), the trail (along the shot), the hit (where it lands) and
// while held (all the time, at the muzzle).
enum FxEmitterKind { FXE_MUZZLE, FXE_TRAIL, FXE_HIT, FXE_HELD, FXE_COUNT };
enum FxShape { FXS_OFF, FXS_SPRAY, FXS_BURST, FXS_RING, FXS_SPIRAL, FXS_FOUNTAIN, FXS_SPARKS, FXS_SMOKE, FXS_CONFETTI, FXS_COUNT };
inline const char* kFxEmitterNames[FXE_COUNT] = {"Muzzle", "Trail", "Hit", "While held"};
inline const char* kFxShapeNames[FXS_COUNT] = {"Off", "Spray", "Burst", "Ring", "Spiral", "Fountain", "Sparks", "Smoke", "Confetti"};
struct FxEmitter {
    int shape = FXS_OFF;
    int count = 12;        // 1 .. 120 (while held: a second)
    float speed = 3;       // 0 .. 25 m/s
    float spread = 30;     // 0 .. 180 degrees
    float size = 0.12f;    // 0.02 .. 1.5 m
    float life = 0.5f;     // 0.05 .. 4 s
    float gravity = 0;     // -10 .. 10 (up is negative: smoke rises)
    float drag = 1.5f;     // 0 .. 6
    unsigned char a[3] = {255, 210, 120}, b[3] = {255, 80, 30};  // colour from a to b over its life
    bool glow = true;      // adds light (else a soft puff, like smoke)
};
struct GunFx {
    FxEmitter e[FXE_COUNT];
    bool any() const {
        for (auto& x : e) if (x.shape != FXS_OFF) return true;
        return false;
    }
};
constexpr int kFxPresetCount = 10;
inline const char* kFxPresetNames[kFxPresetCount] = {"None", "Fire", "Plasma", "Ice", "Lightning", "Toxic", "Confetti", "Smoke", "Stars", "Void"};
GunFx fxPreset(int i);
std::string encodeGunFx(const GunFx& f);  // "" when it makes none
bool decodeGunFx(const std::string& s, GunFx& f);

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
    GunFx fx;             // the Particle maker's particles
};

constexpr size_t kMaxGunLookRecipe = 600;
std::string encodeGunLook(const GunLook& g);
bool decodeGunLook(const std::string& recipe, GunLook& g);
const GunLook* gunLookFor(const std::string& recipe);  // decoded and kept (nullptr: broken)
// The look a player shows for this gun: one made for it, else one made for every gun.
std::string pickGunLook(const std::vector<std::string>& looks, int gun);
