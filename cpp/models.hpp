#pragma once
// Every model in the game, built in code from cubes, cylinders and spheres.
// Models face +X with +Y up; pass a base transform to place them.
#include "gfx.hpp"
#include "world.hpp"

struct AstroPose {
    float walk = 0;        // walk cycle
    float moving = 0;      // 0 standing .. 1 running
    float aimPitch = 0;    // arm and gun follow the aim
    bool gliding = false;  // wingsuit open
    bool thrusting = false;
    bool seated = false;
    bool airborne = false;
    Color team{230, 120, 50, 255};
    int gun = GUN_BOB;
    bool showGun = true;
    float time = 0;
    float hurt = 0;
    float shield = 0;
    bool fine = true;      // small details (off far away and in the shadow pass)
    int lod = 0;           // body mesh: 0 dense (near), 1 light (far)
};

void drawAstronaut(const AstroPose& pose, Matrix base);
void drawGunModel(int gun, Matrix base, float time, float flash = 0);
// A gloved hand: wrist at the origin, fingers toward -Y, palm toward -Z... curled into a grip.
void drawGlove(Matrix base, Color cuff, bool fine = true);
void drawVehicle(const Vehicle& v, Matrix base, float time, bool wrecked);
Vector3 seatOffset(int kind, int seat);  // where a seated astronaut goes, in the vehicle's frame
void drawShip(Matrix base, float thrust, float time);
void drawLandmark(int kind, Matrix base, float time);
void drawPickup(int gun, Matrix base, float time);

// World placement helpers: grid (x, y) with height z -> 3D, model facing grid angle a.
inline Vector3 to3(float x, float y, float z) { return {x, z, y}; }
inline Matrix place(float x, float y, float z, float a, float s = 1) {
    return MatrixMultiply(MatrixMultiply(MatrixScale(s, s, s), MatrixRotateY(-a)), MatrixTranslate(x, z, y));
}
