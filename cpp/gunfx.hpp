#pragma once
// Particles: the ones the scenes make (dust, sparks, jets) and the ones a gun
// look's Particle maker sets up (gunlook.hpp GunFx).
#include <vector>

#include "gfx.hpp"
#include "gunlook.hpp"

struct Particle {
    Vector3 p, v;
    float life, maxLife, size;
    Color c;
    bool additive;
    Color c2{0, 0, 0, 0};  // its colour at the end (a 0: the same as c)
    float grav = 0;        // m/s² down (negative rises)
    float drag = 1.5f;
};

// One shot: the muzzle, the trail from the muzzle to where it landed, and the hit.
void emitGunShot(const GunFx& fx, Vector3 muzzle, Vector3 end, bool hitSomething, std::vector<Particle>& out);
// While the gun is held: acc carries part-particles from frame to frame.
void emitGunHeld(const GunFx& fx, Vector3 muzzle, Vector3 dir, float dt, float& acc, std::vector<Particle>& out);
void stepParticles(std::vector<Particle>& ps, float dt);
void drawParticleList(const std::vector<Particle>& ps, const Camera3D& cam);
