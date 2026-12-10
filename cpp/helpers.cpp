// Rover bots: small robot rovers a player deploys (B). Each follows its owner,
// turns its turret on the owner's enemies (people and rival rover bots) and
// shoots short laser bursts. Kills count for the owner. Enemies can shoot them.
#include <algorithm>
#include <cmath>

#include "i18n.hpp"
#include "world.hpp"

namespace {
constexpr float kPi = 3.14159265f;
constexpr float kRadius = 0.4f;     // body, for collisions and being hit
constexpr float kHeight = 0.75f;
constexpr float kGunZ = 0.62f;      // the turret's barrel, above the ground
constexpr float kSpeed = 5.2f;      // a little faster than a running astronaut
constexpr float kRange = 15.0f;
constexpr int kDamage = 9;
constexpr float kFireGap = 0.42f;

float stepAngle(float a, float want, float maxStep) {
    float d = wrapAngle(want - a);
    return wrapAngle(a + std::clamp(d, -maxStep, maxStep));
}
}  // namespace

int World::helpersOf(int owner) const {
    int n = 0;
    for (auto& h : helpers) n += h.owner == owner;
    return n;
}

void World::spawnHelper(Player& p) {
    if (!p.alive || p.helperCool > 0 || helpersOf(p.id) >= kMaxHelpers || over()) return;
    // Put it down beside the owner, on whichever side has room.
    float side = helpersOf(p.id) == 0 ? 1.0f : -1.0f;
    float gz = groundAt(p.x, p.y, kRadius);
    float sx = p.x, sy = p.y;
    for (float s : {side, -side}) {
        float tx = p.x + std::cos(p.a + s * 1.9f) * 1.2f, ty = p.y + std::sin(p.a + s * 1.9f) * 1.2f;
        if (!blockedAt(tx, ty, groundAt(tx, ty, kRadius), kRadius)) { sx = tx; sy = ty; side = s; break; }
    }
    Helper h;
    h.id = nextHelperId_++;
    h.owner = p.id;
    h.x = sx;
    h.y = sy;
    h.z = std::max(gz, groundAt(sx, sy, kRadius));
    h.a = h.turret = p.a;
    h.hp = kHelperHp;
    h.side = side;
    h.cool = 0.8f;  // a moment to get its bearings
    helpers.push_back(h);
    p.helperCool = kHelperCooldown;
    effects.push_back({FX_BEAM, sx, sy, sx, sy, 0.4f, GUN_ION, h.z + 0.3f, h.z + 9});  // dropped in from orbit
    addFeed(trf("{0} deployed a rover bot", {p.name}), 3);
}

void World::destroyHelper(Helper& h, Player* by) {
    if (h.hp <= -1000) return;  // already gone
    h.hp = -1000;
    effects.push_back({FX_BLAST, h.x, h.y, h.x, h.y, 0.6f, GUN_SCATTER, h.z + 0.4f, h.z + 0.4f});
    if (h.owner >= 0 && size_t(h.owner) < players.size()) addFeed(trf("{0}'s rover bot was destroyed", {players[size_t(h.owner)].name}), 3);
    if (by) by->hitMark = 0.15f;
}

void World::helperShoot(Helper& h, float tx, float ty, float tz, Player* victim, Helper* rival) {
    Player& owner = players[size_t(h.owner)];
    h.cool = kFireGap;
    h.flash = 0.08f;
    float gz = h.z + kGunZ;
    float d = std::hypot(tx - h.x, ty - h.y);
    // Further away is harder to hit, and a moving target harder still.
    float chance = std::clamp(0.92f - d * 0.03f, 0.45f, 0.92f);
    if (victim && (std::fabs(victim->vx) + std::fabs(victim->vy) > 2.5f)) chance -= 0.15f;
    bool hit = rng_.uni() < chance;
    float ex = tx, ey = ty, ez = tz;
    if (!hit) {  // a near miss you can see
        ex += rng_.uni(-0.8f, 0.8f);
        ey += rng_.uni(-0.8f, 0.8f);
        ez += rng_.uni(-0.3f, 0.6f);
    }
    effects.push_back({FX_BEAM, ex, ey, h.x + std::cos(h.turret) * 0.45f, h.y + std::sin(h.turret) * 0.45f, 0.18f, GUN_CUTTER, ez, gz});
    if (!hit) return;
    if (victim) {
        damage(*victim, kDamage, owner, GUN_HELPER);
    } else if (rival) {
        rival->hp -= kDamage;
        owner.hitMark = 0.15f;
        if (rival->hp <= 0) destroyHelper(*rival, &owner);
    }
}

void World::stepHelpers(float dt) {
    for (auto& h : helpers) {
        if (h.owner < 0 || size_t(h.owner) >= players.size()) { h.hp = -1000; continue; }
        Player& o = players[size_t(h.owner)];
        if (mode == Mode::LMS && o.lives <= 0) { destroyHelper(h, nullptr); continue; }
        h.cool = std::max(0.0f, h.cool - dt);
        h.flash = std::max(0.0f, h.flash - dt);
        h.think -= dt;

        // --- pick a target: the nearest visible enemy person or rover bot
        if (h.think <= 0) {
            h.think = 0.25f;
            h.target = -1;
            float best = kRange;
            if (mode != Mode::Explore) {
                for (auto& q : players) {
                    if (!q.alive || !enemies(o, q) || q.shield > 0) continue;
                    if (q.vehicle >= 0 && kVehicles[vehicles[size_t(q.vehicle)].kind].armored) continue;
                    float d = std::hypot(q.x - h.x, q.y - h.y);
                    if (d < best && los3(h.x, h.y, h.z + kGunZ, q.x, q.y, q.z + 0.6f)) { best = d; h.target = q.id; }
                }
                for (auto& r : helpers) {
                    if (r.hp <= 0 || r.owner < 0 || !enemies(o, players[size_t(r.owner)])) continue;
                    float d = std::hypot(r.x - h.x, r.y - h.y);
                    if (d < best && los3(h.x, h.y, h.z + kGunZ, r.x, r.y, r.z + 0.4f)) { best = d; h.target = -2 - r.id; }
                }
            }
        }
        Player* victim = nullptr;
        Helper* rival = nullptr;
        float tx = 0, ty = 0, tz = 0;
        if (h.target >= 0 && size_t(h.target) < players.size() && players[size_t(h.target)].alive) {
            victim = &players[size_t(h.target)];
            tx = victim->x; ty = victim->y; tz = victim->z + 0.6f;
        } else if (h.target <= -2) {
            for (auto& r : helpers)
                if (r.id == -2 - h.target && r.hp > 0) { rival = &r; tx = r.x; ty = r.y; tz = r.z + 0.4f; }
        }
        if (!victim && !rival) h.target = -1;

        // --- drive: keep station beside and a little behind the owner
        float gx = h.x, gy = h.y;
        if (o.alive) {
            float back = o.a + kPi * (1 - 0.3f * h.side);
            gx = o.x + std::cos(back) * 1.8f;
            gy = o.y + std::sin(back) * 1.8f;
            float far = std::hypot(o.x - h.x, o.y - h.y);
            if (far > 28 || (h.stuck > 2.5f && far > 4)) {  // left far behind or stuck: catch up
                h.x = gx; h.y = gy;
                if (blockedAt(h.x, h.y, groundAt(h.x, h.y, kRadius), kRadius)) { h.x = o.x; h.y = o.y; }
                h.z = groundAt(h.x, h.y, kRadius);
                h.stuck = 0;
                effects.push_back({FX_BEAM, h.x, h.y, h.x, h.y, 0.4f, GUN_ION, h.z + 0.3f, h.z + 9});
            }
        }
        float dx = gx - h.x, dy = gy - h.y, dist = std::hypot(dx, dy);
        float want = dist > 0.6f ? std::min(kSpeed, dist * 2.2f) : 0.0f;
        if (want > 0) h.a = stepAngle(h.a, std::atan2(dy, dx), 4.0f * dt);
        else if (victim || rival) h.a = stepAngle(h.a, std::atan2(ty - h.y, tx - h.x), 2.0f * dt);
        float facing = std::cos(wrapAngle(std::atan2(dy, dx) - h.a));
        h.speed += (want * std::max(0.2f, facing) - h.speed) * std::min(1.0f, dt * 4);
        float mx = std::cos(h.a) * h.speed * dt, my = std::sin(h.a) * h.speed * dt;
        float ox = h.x, oy = h.y;
        auto freeAt = [&](float x, float y) { return !blockedAt(x, y, h.z, kRadius); };
        if (freeAt(h.x + mx, h.y + my)) { h.x += mx; h.y += my; }
        else if (freeAt(h.x + mx, h.y)) h.x += mx;
        else if (freeAt(h.x, h.y + my)) h.y += my;
        float moved = std::hypot(h.x - ox, h.y - oy);
        h.stuck = (want > 0.5f && moved < want * dt * 0.25f) ? h.stuck + dt : 0;
        h.wheel += moved / 0.16f;
        float gzNew = groundAt(h.x, h.y, kRadius);
        h.z += (gzNew - h.z) * std::min(1.0f, dt * 12);  // settle onto the ground

        // --- aim and shoot
        if (victim || rival) {
            float aim = std::atan2(ty - h.y, tx - h.x);
            h.turret = stepAngle(h.turret, aim, 5.0f * dt);
            if (h.cool <= 0 && std::fabs(wrapAngle(aim - h.turret)) < 0.12f && !over()) helperShoot(h, tx, ty, tz, victim, rival);
        } else {
            h.turret = stepAngle(h.turret, h.a, 2.5f * dt);
        }
    }
    helpers.erase(std::remove_if(helpers.begin(), helpers.end(), [](const Helper& h) { return h.hp <= 0; }), helpers.end());
}
