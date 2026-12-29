// Height, flight (jetpack and wingsuit) and vehicles (Rover, SUV, Sky Skiff).
#include <algorithm>
#include <cmath>

#include "i18n.hpp"
#include "world.hpp"

static constexpr float PI = 3.14159265f;

//                         name         seats  hp  maxSpd accel turn radius height flies  armored  colour
const VehicleInfo kVehicles[VEH_COUNT] = {
    {"Rover",     2, 220, 11.0f, 7.0f, 2.3f, 0.75f, 1.0f, false, false, 232, 232, 236},
    {"SUV",       4, 480,  9.0f, 5.0f, 1.8f, 0.95f, 1.5f, false, true,  190,  62,  42},
    {"Sky Skiff", 2, 200, 13.0f, 6.0f, 1.9f, 0.90f, 0.8f, true,  false,  90, 140, 205},
};

// ---------------------------------------------------------------------------
// Height queries
// ---------------------------------------------------------------------------
float World::groundAt(float x, float y, float r) const {
    float g = terrain(x, y);
    const float ox[4] = {-r, r, -r, r}, oy[4] = {-r, -r, r, r};
    for (int k = 0; k < 4; ++k) {
        float cx = x + ox[k], cy = y + oy[k];
        g = std::max(g, terrain(cx, cy));
        float top = topAt(int(std::floor(cx)), int(std::floor(cy)));
        if (top < 1e5f) g = std::max(g, top);
    }
    return g;
}

bool World::blockedAt(float x, float y, float z, float r, bool slopes) const {
    const float ox[4] = {-r, r, -r, r}, oy[4] = {-r, -r, r, r};
    for (int k = 0; k < 4; ++k) {
        float cx = x + ox[k], cy = y + oy[k];
        if (topAt(int(std::floor(cx)), int(std::floor(cy))) > z + 0.35f) return true;
        if (slopes && terrain(cx, cy) > z + 0.35f) return true;  // too steep to walk up
    }
    return false;
}

float World::castShot(float px, float py, float pz, float ang, float pitch, float maxD) const {
    float cp = std::cos(pitch), sp = std::sin(pitch);
    float best = maxD;
    float dx = std::cos(ang), dy = std::sin(ang);
    // The ground: march along the ray and refine the first point below the surface.
    {
        float step = 0.35f, prev = 0;
        for (float t = step; t <= best + step; t += step) {
            float tt = std::min(t, best);
            float hx = px + dx * cp * tt, hy = py + dy * cp * tt, hz = pz + sp * tt;
            if (hz < terrain(hx, hy)) {
                float a = prev, b = tt;
                for (int i = 0; i < 10; ++i) {
                    float m = 0.5f * (a + b);
                    if (pz + sp * m < terrain(px + dx * cp * m, py + dy * cp * m)) b = m; else a = m;
                }
                best = a;
                break;
            }
            prev = tt;
            if (tt >= best) break;
        }
    }
    if (cp < 1e-3f) return best;
    float slope = sp / cp;  // height change per unit of horizontal distance
    int mx = int(std::floor(px)), my = int(std::floor(py));
    float ddx = dx == 0 ? 1e30f : std::fabs(1 / dx), ddy = dy == 0 ? 1e30f : std::fabs(1 / dy);
    int sx, sy;
    float tx, ty;
    if (dx < 0) { sx = -1; tx = (px - mx) * ddx; } else { sx = 1; tx = (mx + 1 - px) * ddx; }
    if (dy < 0) { sy = -1; ty = (py - my) * ddy; } else { sy = 1; ty = (my + 1 - py) * ddy; }
    float hEntry = 0;
    for (int i = 0; i < 600; ++i) {
        if (hEntry / cp > best) break;
        float hExit = std::min(tx, ty);
        float top = topAt(mx, my);
        if (top > -1e8f) {
            float zIn = pz + slope * hEntry, zOut = pz + slope * hExit;
            if (zIn < top) return std::min(best, hEntry / cp);
            if (zOut < top) return std::min(best, (pz - top) / -sp);
        }
        hEntry = hExit;
        if (tx < ty) { tx += ddx; mx += sx; } else { ty += ddy; my += sy; }
    }
    return best;
}

bool World::los3(float x0, float y0, float z0, float x1, float y1, float z1) const {
    float hd = std::hypot(x1 - x0, y1 - y0), d = std::hypot(hd, z1 - z0);
    if (d < 1e-3f) return true;
    return castShot(x0, y0, z0, std::atan2(y1 - y0, x1 - x0), std::atan2(z1 - z0, hd), d) >= d - 0.05f;
}

// ---------------------------------------------------------------------------
// People: walking, jumping, jetpack and wingsuit
// ---------------------------------------------------------------------------
void World::movePerson(Player& p, Input& in, float dt) {
    float floor0 = groundAt(p.x, p.y);
    bool onGround = p.z <= floor0 + 0.02f && p.vz <= 0;
    float mv = std::clamp(in.move, -1.0f, 1.0f), st = std::clamp(in.strafe, -1.0f, 1.0f);
    float len = std::hypot(mv, st);
    if (len > 1) { mv /= len; st /= len; }
    // the old seas of a time paradox: wading and swimming are slow, and the water holds you up
    const float sea = seaNow();
    const bool swim = sea > p.z + 0.5f;
    const float speed = (mode == Mode::Explore ? 4.0f : 3.4f) * (swim ? 0.55f : sea > p.z + 0.15f ? 0.8f : 1.0f);
    float c = std::cos(p.a), s = std::sin(p.a);
    float wx = (c * mv - s * st) * speed, wy = (s * mv + c * st) * speed;

    if (in.glide) {
        if (p.gliding) p.gliding = false;
        else if (!onGround && p.z - floor0 > 0.8f) {
            p.gliding = true;
            // opening the suit catches air: a little of the fall turns into forward speed
            float hs = std::hypot(p.vx, p.vy);
            if (hs < 4) { p.vx = c * 4; p.vy = s * 4; }
            p.vz *= 0.6f;
        }
    }
    p.thrusting = false;
    float ox = p.x, oy = p.y;
    if (p.gliding) {
        // Wingsuit, flown like an elytra. Everything works on the real velocity:
        //  - lift holds you up in proportion to how level you fly and how fast you go;
        //  - diving turns falling speed into forward speed;
        //  - pulling up turns forward speed back into height (until you run out of it);
        //  - the flight path bends toward where you look.
        const float G = gravity * 2.0f;
        float pt = std::clamp(p.pitch, -1.45f, 1.2f);
        float cp = std::cos(pt), sp = std::sin(pt);
        float lx = c * cp, ly = s * cp, lz = sp;  // where you look
        float hs = std::hypot(p.vx, p.vy);
        float f2 = cp * cp;
        float lift = std::min(1.0f, hs / 7.0f);  // too slow and the wings don't hold you
        p.vz += (-G + G * 0.82f * f2 * lift) * dt;
        if (p.vz < 0 && cp > 0.01f) {  // dive: the fall feeds forward speed
            float d = -p.vz * 1.9f * f2 * dt;
            p.vz += d;
            p.vx += c * d;
            p.vy += s * d;
        }
        if (sp > 0 && hs > 0.01f) {  // climb: forward speed buys height
            float d = hs * sp * 0.9f * dt;
            p.vz += d * 2.6f;
            p.vx -= c * d;
            p.vy -= s * d;
        }
        // steer: horizontal velocity swings round to where you look
        hs = std::hypot(p.vx, p.vy);
        float k = std::min(1.0f, 2.4f * dt);
        p.vx += (c * hs - p.vx) * k;
        p.vy += (s * hs - p.vy) * k;
        // air drag
        float drag = 1 - 0.12f * dt;
        p.vx *= drag; p.vy *= drag; p.vz *= 1 - 0.3f * dt;
        // jetpack burst: shoves you along your aim, like a rocket
        if (in.up && p.fuel > 0) {
            float kk = std::min(1.0f, 1.6f * dt);
            p.vx += (lx * 20 - p.vx) * kk;
            p.vy += (ly * 20 - p.vy) * kk;
            p.vz += (lz * 20 - p.vz) * kk;
            p.fuel = std::max(0.0f, p.fuel - 0.3f * dt);
            p.thrusting = true;
        }
        float v = std::sqrt(p.vx * p.vx + p.vy * p.vy + p.vz * p.vz);
        if (v > 32) { p.vx *= 32 / v; p.vy *= 32 / v; p.vz *= 32 / v; v = 32; }
        p.glideSpeed = v;
    } else if (onGround) {
        // feet grip fast, but a landing at speed slides for a moment
        float k = std::min(1.0f, (std::hypot(p.vx, p.vy) > speed * 1.3f ? 4.0f : 14.0f) * dt);
        p.vx += (wx - p.vx) * k;
        p.vy += (wy - p.vy) * k;
        if (in.up) p.vz = jump;
        p.fuel = std::min(1.0f, p.fuel + 0.3f * dt);
    } else {
        // in the air: a little steering by body; much more with the jetpack lit
        bool jet = in.up && p.fuel > 0;
        float boost = jet ? 1.4f : 1.0f;
        float k = std::min(1.0f, (jet ? 3.5f : 1.5f) * dt);
        p.vx += (wx * boost - p.vx) * k;
        p.vy += (wy * boost - p.vy) * k;
        if (jet) {
            // thrust climbs to a steady rate, and fights a fall harder than it climbs
            float acc = p.vz < 0 ? 17.0f : 11.5f;
            if (p.vz < 3.8f) p.vz = std::min(3.8f, p.vz + acc * dt);
            p.fuel = std::max(0.0f, p.fuel - 0.42f * dt);
            p.thrusting = true;
        }
    }
    if (!p.gliding) p.vz -= gravity * dt;
    if (swim) {
        p.gliding = false;
        p.vz += gravity * 0.85f * dt;   // floating
        p.vz *= 1 - std::min(1.0f, 3 * dt);  // the water slows you
        if (in.up) p.vz = std::max(p.vz, 2.2f);  // swim up
    }

    float glideBefore = p.gliding ? std::hypot(p.vx, p.vy) : 0;
    float vx0 = p.vx, vy0 = p.vy;
    movePlayer(p, p.vx * dt, p.vy * dt);
    if (p.gliding && (p.vx != vx0 || p.vy != vy0)) {  // flew into a wall
        p.gliding = false;
        if (glideBefore > 9) {
            p.hp -= int((glideBefore - 9) * 6);
            p.hurt = 0.35f;
            if (p.hp <= 0) { addFeed(trf("{0} flew into a wall", {p.name})); kill(p, nullptr, GUN_BOB); return; }
        }
    }
    p.z += p.vz * dt;
    float g = groundAt(p.x, p.y);
    // walking down a slope: stay on the ground instead of hopping off it
    if (onGround && !in.up && !p.gliding && p.z > g && p.z - g < 0.45f) { p.z = g; p.vz = 0; }
    if (p.z <= g) {
        if (p.vz < -8.5f && sea < g + 0.5f) {  // hard landing (water breaks a fall) (flying into the ground counts too)
            p.hp -= int((-p.vz - 8.5f) * 9);
            p.hurt = 0.35f;
            if (p.hp <= 0) { addFeed(trf("{0} hit the ground too hard", {p.name})); kill(p, nullptr, GUN_BOB); return; }
        }
        p.z = g;
        p.vz = 0;
        p.gliding = false;
    }
    if (p.z > g + kMaxAltitude) { p.z = g + kMaxAltitude; p.vz = std::min(p.vz, 0.0f); }
    if (onGround) p.walk += std::hypot(p.x - ox, p.y - oy) * 2.5f;
}

// ---------------------------------------------------------------------------
// Vehicles
// ---------------------------------------------------------------------------
void World::placeVehicles(Rng& r) {
    vehicles.clear();
    bool explore = mode == Mode::Explore;
    const int kinds[] = {VEH_ROVER, VEH_SUV, VEH_SKIFF, VEH_ROVER, VEH_SUV, VEH_SKIFF};
    int count = explore ? 6 : 4;
    auto clear = [&](int cx, int cy) {
        for (int y = cy - 1; y <= cy + 1; ++y)
            for (int x = cx - 1; x <= cx + 1; ++x)
                if (cell(x, y) != EMPTY) return false;
        return true;
    };
    for (int i = 0; i < count; ++i) {
        int kind = explore ? kinds[i] : (i == 0 || i == 3 ? VEH_ROVER : i == 1 ? VEH_SUV : VEH_SKIFF);
        float bx = startX, by = startY;
        for (int tries = 0; tries < 800; ++tries) {
            int c = free_[size_t(r.range(0, int(free_.size()) - 1))];
            int x = c % W, y = c / W;
            if (!clear(x, y)) continue;
            float fx = x + 0.5f, fy = y + 0.5f;
            float dStart = std::hypot(fx - startX, fy - startY);
            if (explore && (dStart < 5 || dStart > 16) && tries < 600) continue;
            bool ok = true;
            for (auto& v : vehicles) if (std::hypot(v.spawnX - fx, v.spawnY - fy) < (explore ? 4.0f : 7.0f)) ok = false;
            if (!ok) continue;
            bx = fx; by = fy;
            break;
        }
        Vehicle v;
        v.id = int(vehicles.size());
        v.kind = kind;
        v.spawnX = v.x = bx; v.spawnY = v.y = by;
        v.spawnA = v.a = r.uni(-PI, PI);
        v.hp = float(kVehicles[kind].hp);
        vehicles.push_back(v);
    }
}

void World::leaveVehicle(Player& p) {
    if (p.vehicle < 0 || size_t(p.vehicle) >= vehicles.size()) { p.vehicle = p.seat = -1; return; }
    Vehicle& v = vehicles[size_t(p.vehicle)];
    for (int& s : v.seats) if (s == p.id) s = -1;
    const VehicleInfo& vi = kVehicles[v.kind];
    // Climb out to the side, or the back, or the front: wherever there is room.
    const float tryA[] = {PI / 2, -PI / 2, PI, 0};
    float best = -1;
    for (float off : tryA) {
        float a = v.a + off, d = vi.radius + 0.5f;
        float x = v.x + std::cos(a) * d, y = v.y + std::sin(a) * d;
        if (!blockedAt(x, y, v.z, 0.25f)) { p.x = x; p.y = y; best = 1; break; }
    }
    if (best < 0) { p.x = v.x; p.y = v.y; }
    p.z = std::max(v.z, groundAt(p.x, p.y));
    p.vx = std::cos(v.a) * v.speed * 0.5f;
    p.vy = std::sin(v.a) * v.speed * 0.5f;
    p.vz = vi.flies ? v.vz : 0;
    p.vehicle = p.seat = -1;
}

void World::enterOrExit(Player& p) {
    if (p.vehicle >= 0) { leaveVehicle(p); return; }
    Vehicle* best = nullptr;
    float bd = 1e9f;
    for (auto& v : vehicles) {
        if (!v.alive) continue;
        const VehicleInfo& vi = kVehicles[v.kind];
        float d = std::hypot(v.x - p.x, v.y - p.y);
        if (d > vi.radius + 1.3f || std::fabs(v.z - p.z) > 1.6f || d >= bd) continue;
        bool hostile = false, room = false;
        for (int s = 0; s < vi.seats; ++s) {
            if (v.seats[s] < 0) room = true;
            else if (enemies(p, players[size_t(v.seats[s])])) hostile = true;
        }
        if (room && !hostile) { best = &v; bd = d; }
    }
    if (!best) return;
    const VehicleInfo& vi = kVehicles[best->kind];
    for (int s = 0; s < vi.seats; ++s)
        if (best->seats[s] < 0) {
            best->seats[s] = p.id;
            p.vehicle = best->id;
            p.seat = s;
            p.gliding = false;
            p.vx = p.vy = p.vz = 0;
            if (p.human) addFeed(trf(s == 0 ? "{0} is driving the {1}" : "{0} hopped in the {1}", {p.name, vi.name}), 3);
            return;
        }
}

void World::destroyVehicle(Vehicle& v, Player* by) {
    const VehicleInfo& vi = kVehicles[v.kind];
    v.alive = false;
    v.hp = 0;
    v.respawn = 25;
    v.speed = v.vz = 0;
    effects.push_back({FX_BLAST, v.x, v.y, v.x, v.y, 0.8f, GUN_PLASMA, v.z + 0.5f, v.z + 0.5f});
    if (by) addFeed(trf("{0} wrecked a {1}", {by->name, vi.name}), 4);
    for (int s = 0; s < 4; ++s) {
        int id = v.seats[s];
        if (id < 0) continue;
        Player& q = players[size_t(id)];
        leaveVehicle(q);
        if (!q.alive) continue;
        if (by && enemies(*by, q) && q.shield <= 0) kill(q, by, -1 - v.kind);
        else {
            q.hp -= 50;
            q.hurt = 0.35f;
            if (q.hp <= 0) kill(q, nullptr, GUN_BOB);
        }
    }
}

void World::stepVehicle(Vehicle& v, float dt, std::vector<Input>& inputs) {
    const VehicleInfo& vi = kVehicles[v.kind];
    if (!v.alive) {
        v.respawn -= dt;
        if (v.respawn <= 0) {
            v.alive = true;
            v.x = v.spawnX; v.y = v.spawnY; v.a = v.spawnA; v.z = groundAt(v.x, v.y, kVehicles[v.kind].radius * 0.8f);
            v.hp = float(vi.hp);
            v.speed = v.vz = 0;
            for (int& s : v.seats) s = -1;
        }
        return;
    }
    // Clear out seats whose people are gone.
    for (int& s : v.seats)
        if (s >= 0 && (size_t(s) >= players.size() || !players[size_t(s)].alive || players[size_t(s)].vehicle != v.id)) s = -1;

    float throttle = 0, steer = 0;
    bool up = false, down = false;
    int d = v.driver();
    if (d >= 0 && size_t(d) < inputs.size()) {
        const Input& in = inputs[size_t(d)];
        throttle = std::clamp(in.move, -1.0f, 1.0f);
        steer = std::clamp(in.strafe, -1.0f, 1.0f);
        up = in.up;
        down = in.down;
    }
    v.steer += (steer - v.steer) * std::min(1.0f, 6 * dt);

    if (vi.flies) {
        v.speed += throttle * vi.accel * dt;
        v.speed -= v.speed * 0.6f * dt;  // air drag
        v.speed = std::clamp(v.speed, -vi.maxSpeed * 0.3f, vi.maxSpeed);
        v.a = wrapAngle(v.a + v.steer * vi.turn * dt);
        float want = d >= 0 ? (up ? 4.5f : down ? -4.5f : 0.0f) : -6.0f;  // no pilot: it sinks down
        v.vz += (want - v.vz) * std::min(1.0f, 3 * dt);
    } else {
        if (throttle != 0) {
            bool braking = (throttle > 0) != (v.speed > 0) && std::fabs(v.speed) > 0.3f;
            v.speed += throttle * vi.accel * (braking ? 2.0f : 1.0f) * dt;
        } else {
            v.speed -= v.speed * 0.9f * dt;  // rolling to a stop
        }
        if (down) v.speed -= v.speed * 3.5f * dt;  // handbrake
        v.speed = std::clamp(v.speed, -vi.maxSpeed * 0.4f, vi.maxSpeed);
        float grip = std::clamp(v.speed / 4.0f, -1.0f, 1.0f);
        v.a = wrapAngle(v.a + v.steer * vi.turn * grip * dt);
        v.vz = 0;
    }

    // Move, bouncing off walls.
    float nx = v.x + std::cos(v.a) * v.speed * dt, ny = v.y + std::sin(v.a) * v.speed * dt;
    bool hit = false;
    if (!blockedAt(nx, v.y, v.z, vi.radius, false)) v.x = nx; else hit = true;
    if (!blockedAt(v.x, ny, v.z, vi.radius, false)) v.y = ny; else hit = true;
    if (hit) {
        float impact = std::fabs(v.speed);
        if (impact > 6) {
            v.hp -= (impact - 6) * 12;
            if (v.hp <= 0) { destroyVehicle(v, nullptr); return; }
        }
        v.speed *= -0.3f;
    }
    v.wheel += v.speed * dt / 0.35f;
    float g = groundAt(v.x, v.y, vi.radius * 0.8f);
    if (vi.flies) {
        v.z += v.vz * dt;
        if (v.z < g) { v.z = g; v.vz = std::max(v.vz, 0.0f); }
        if (v.z > g + kMaxAltitude) { v.z = g + kMaxAltitude; v.vz = std::min(v.vz, 0.0f); }
    } else {
        v.z = g;
    }

    // Running people over, and pushing them aside.
    Player* drv = d >= 0 ? &players[size_t(d)] : nullptr;
    for (auto& q : players) {
        if (!q.alive || q.vehicle >= 0) continue;
        float dx = q.x - v.x, dy = q.y - v.y, dist = std::hypot(dx, dy);
        float reach = vi.radius + 0.3f;
        if (dist >= reach || q.z > v.z + vi.height || q.z + 1 < v.z) continue;
        if (std::fabs(v.speed) > 3 && drv && enemies(*drv, q)) damage(q, int(std::fabs(v.speed) * 7), *drv, -1 - v.kind);
        if (!q.alive) continue;
        if (dist < 1e-3f) { dx = 1; dist = 1; }
        float push = (reach - dist) + 0.02f;
        movePlayer(q, dx / dist * push, dy / dist * push);
    }
    // Vehicles shove each other apart.
    for (auto& o : vehicles) {
        if (o.id <= v.id || !o.alive || std::fabs(o.z - v.z) > 1.2f) continue;
        float dx = o.x - v.x, dy = o.y - v.y, dist = std::hypot(dx, dy);
        float minD = vi.radius + kVehicles[o.kind].radius;
        if (dist >= minD || dist < 1e-3f) continue;
        float push = (minD - dist) * 0.5f;
        float ux = dx / dist * push, uy = dy / dist * push;
        if (!blockedAt(o.x + ux, o.y + uy, o.z, kVehicles[o.kind].radius, false)) { o.x += ux; o.y += uy; }
        if (!blockedAt(v.x - ux, v.y - uy, v.z, vi.radius, false)) { v.x -= ux; v.y -= uy; }
        v.speed *= 0.7f;
        o.speed *= 0.7f;
    }

    // Carry the people inside.
    for (int s = 0; s < 4; ++s) {
        int id = v.seats[s];
        if (id < 0) continue;
        Player& q = players[size_t(id)];
        q.x = v.x; q.y = v.y; q.z = v.z + 0.3f;
        q.vx = q.vy = q.vz = 0;
        q.gliding = false;
        q.fuel = std::min(1.0f, q.fuel + 0.3f * dt);
    }
}
