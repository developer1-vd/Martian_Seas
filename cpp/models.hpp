#pragma once
#include "emotes.hpp"
#include "body.hpp"
#include "clip.hpp"

struct GunLook;
#include <functional>
// Every model in the game, built in code from cubes, cylinders and spheres.
// Models face +X with +Y up; pass a base transform to place them.
#include "gfx.hpp"
#include "world.hpp"

// Everything drawAstronaut needs to pose the body. Most of it comes from an
// Animator (anim.hpp), which follows a player over time.
struct AstroPose {
    float gait = 0;        // stride phase in radians (one cycle = two steps)
    float moving = 0;      // 0 standing .. 1 striding (how much of the gait shows)
    float run = 0;         // 0 walk .. 1 run
    float legYaw = 0;      // legs turn toward the way you move (strafing), radians
    float lean = 0;        // forward lean, radians
    float bank = 0;        // sideways lean into turns, radians
    float air = 0;         // 0 on the ground .. 1 in the air
    float rise = 0;        // vertical speed while in the air (m/s, + up)
    float land = 0;        // landing squash 0..1
    float recoil = 0;      // 0..1 right after a shot
    float melee = 0;       // 0..1 through a melee jab or a throw (0: none)
    float ready = 1;       // 1 gun up and aimed .. 0 lowered while running
    float flinch = 0;      // 0..1 right after being hit
    float idle = 0;        // 0..1 standing still for a while
    float slope = 0;       // ground slope under you along your facing, radians
    // Ground height (render y) at a render-space (x, z), for planting each foot
    // on the ground under it; empty: flat ground at the body's feet.
    std::function<float(float x, float z)> ground;
    float dead = -1;       // seconds since death (< 0 alive)
    float spawn = -1;      // seconds since spawning, while the beam-in plays (< 0: done)
    float glide = 0;       // wingsuit dive angle, radians (+ nose down)
    float aimPitch = 0;    // arm and gun follow the aim
    bool gliding = false;  // wingsuit open
    bool thrusting = false;
    bool seated = false;
    bool driving = false;  // hands on the controls
    Color team{230, 120, 50, 255};
    Color suit{255, 255, 255, 255};  // multiplies the white suit (shop suits)
    float suitShine = 0.3f;
    int style = 0;                     // SuitStyle (shop.hpp)
    Color accent{0, 0, 0, 0};          // a design's second colour (a = 0: none)
    Color visor{255, 196, 92, 255};
    int hidden = 0;                    // suit parts switched off
    int gun = GUN_BOB;
    int gunSkin = 0;
    bool showGun = true;
    float time = 0;
    float hurt = 0;
    float shield = 0;
    const CustomEmote* emote = nullptr;  // emote playing (emotes.hpp)
    float emoteK = 0;      // 0..1: how far the emote has blended in
    float emoteAge = 0;    // seconds since it started
    float crouch = 0;      // 0..1: knees bent (set from the emote)
    const FaceDots* face = nullptr;  // face lit on the visor (emotes.hpp)
    Color faceColor{140, 235, 255, 255};
    float faceK = 0;       // 0..1: how bright
    const CustomBody* body = nullptr;  // a custom body (body.hpp); nullptr: the plain astronaut
    const AnimClip* gunClip = nullptr;  // a custom gun's Fire, Equip, Reload or Inspect clip, playing
    float gunClipT = 0;                 // seconds into it
    const GunLook* gunLook = nullptr;   // the gun's look (gunlook.hpp), nullptr its own
    const AnimClip* clip = nullptr;     // any clip (the Animator's preview): all its channels, clipK of them
    float clipT = 0, clipK = 1;
    bool measure = false;               // draw nothing; with boneOut, find where the parts are
    Matrix* boneOut = nullptr;          // BONE_COUNT + 2: each bone's frame, then the gun's, then the whole body's
    bool fine = true;      // small details (off far away and in the shadow pass)
    int lod = 0;           // body mesh: 0 dense (near), 1 light (far)
};

void drawAstronaut(const AstroPose& pose, Matrix base);
// An imported model's meshes, ready to draw (nullptr: not here, or broken).
// Asking for one that isn't here notes it in missingModels() for the game to fetch.
struct ImportedModel;
const ImportedModel* importedModel(const std::string& hash, int turn, bool gun = false);  // gun: shaped for a gun look
std::vector<std::string> missingModels();  // and forgets them
void forgetImportedModel(const std::string& hash);  // after it arrives: load it again
// A visor face (emotes.hpp) as round dots: (u, v) across and up in metres on the
// glass (+u is the wearer's right), d the dot's width.
void faceDots(const FaceDots& f, Color c, const std::function<void(float u, float v, float d, Color c)>& dot);
// skin: shop.hpp weapon skin number. look: a gun look (gunlook.hpp) drawn in the gun's place.
void drawGunModel(int gun, Matrix base, float time, float flash = 0, int skin = 0, const GunLook* look = nullptr);
// A gun look's animation (GunAnim) at t seconds, if it has one and it is still playing.
const AnimClip* gunClipNow(const GunLook* look, int anim, float t);
// A gun clip's move of the gun (identity when none), and how far its magazine is out.
Matrix gunClipMatrix(const AnimClip* c, float t);
void setGunMag(float out);  // for the next drawGunModel calls (0 when done)
void drawDrop(int kind, Matrix base, float time, float fade);  // what a fallen player leaves (DropKind)
void drawPiece(Matrix base, Color c, float fade);  // a placed barricade (kitbashing), one map cell
// A gloved hand: wrist at the origin, fingers toward -Y, palm toward -Z... curled into a grip.
void drawGlove(Matrix base, Color cuff, bool fine = true);
void drawVehicle(const Vehicle& v, Matrix base, float time, bool wrecked);
// A rover bot: base faces its body heading, the turret turns by turretYaw (radians, relative).
// accent: its owner's colour.
void drawRoverBot(Matrix base, float turretYaw, float wheelSpin, float flash, float hpFrac, Color accent, float time);
Vector3 seatOffset(int kind, int seat);  // where a seated astronaut goes, in the vehicle's frame
void drawShip(Matrix base, float thrust, float time);
void drawLandmark(int kind, Matrix base, float time);
void drawPickup(int gun, Matrix base, float time);

// World placement helpers: grid (x, y) with height z -> 3D, model facing grid angle a.
inline Vector3 to3(float x, float y, float z) { return {x, z, y}; }
inline Matrix place(float x, float y, float z, float a, float s = 1) {
    return MatrixMultiply(MatrixMultiply(MatrixScale(s, s, s), MatrixRotateY(-a)), MatrixTranslate(x, z, y));
}
