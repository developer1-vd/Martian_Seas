#include "world.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <queue>
#include <sstream>

static constexpr float PI = 3.14159265f;

const char* modeName(Mode m) {
    switch (m) {
        case Mode::FFA: return "Free For All";
        case Mode::TDM: return "Team Deathmatch";
        case Mode::LMS: return "Last Man Standing";
        case Mode::Explore: return "Explore Mars";
    }
    return "?";
}

float wallHeight(int type) {
    switch (type) {
        case ROCK: return 1.0f;
        case METAL: return 1.3f;
        case GLASS: return 1.3f;
        case CLIFF: return 2.6f;
        case BORDER: return 3.2f;
        default: return 1.0f;
    }
}

float wrapAngle(float a) {
    while (a > PI) a -= 2 * PI;
    while (a < -PI) a += 2 * PI;
    return a;
}

static const char* kBotNames[] = {"Rusty", "Dusty", "Tharsis", "Hellas", "Valles", "Gale", "Jezero",
                                  "Elysium", "Utopia", "Arcadia", "Crater", "Regolith", "Dune", "Noctis"};

// ---------------------------------------------------------------------------
// Map generation
// ---------------------------------------------------------------------------
void World::generate(uint32_t s, Mode m) {
    seed = s;
    mode = m;
    Rng r(s);
    bool explore = m == Mode::Explore;
    W = H = explore ? 96 : 40;
    cells.assign(size_t(W) * H, EMPTY);
    for (int x = 0; x < W; ++x) { cells[x] = BORDER; cells[size_t(H - 1) * W + x] = BORDER; }
    for (int y = 0; y < H; ++y) { cells[size_t(y) * W] = BORDER; cells[size_t(y) * W + W - 1] = BORDER; }
    auto set = [&](int x, int y, uint8_t v) { if (x > 0 && y > 0 && x < W - 1 && y < H - 1) cells[size_t(y) * W + x] = v; };
    auto get = [&](int x, int y) { return cell(x, y); };

    // Habitat buildings: walls of metal with glass windows and doorways.
    auto building = [&](int bx, int by, int bw, int bh) {
        for (int x = bx; x < bx + bw; ++x)
            for (int y = by; y < by + bh; ++y) {
                bool edge = x == bx || y == by || x == bx + bw - 1 || y == by + bh - 1;
                if (edge) set(x, y, (r.range(0, 3) == 0 && (x + y) % 2) ? GLASS : METAL);
                else set(x, y, EMPTY);
            }
        for (int d = 0; d < 2; ++d) {  // two doorways, two cells wide
            int side = r.range(0, 3);
            if (side < 2) {
                int x = bx + r.range(1, bw - 3), y = side == 0 ? by : by + bh - 1;
                set(x, y, EMPTY); set(x + 1, y, EMPTY);
            } else {
                int y = by + r.range(1, bh - 3), x = side == 2 ? bx : bx + bw - 1;
                set(x, y, EMPTY); set(x, y + 1, EMPTY);
            }
        }
    };
    auto blob = [&](int cx, int cy, int rad, uint8_t type) {
        for (int y = cy - rad; y <= cy + rad; ++y)
            for (int x = cx - rad; x <= cx + rad; ++x) {
                float d = std::hypot(float(x - cx), float(y - cy));
                if (d <= rad + r.uni(-0.6f, 0.4f) && get(x, y) == EMPTY) set(x, y, type);
            }
    };

    if (!explore) {
        for (int i = 0; i < 4; ++i) {
            int bw = r.range(6, 9), bh = r.range(5, 8);
            building(r.range(2, W - bw - 3), r.range(2, H - bh - 3), bw, bh);
        }
        for (int i = 0; i < 28; ++i) blob(r.range(2, W - 3), r.range(2, H - 3), r.range(0, 1), ROCK);
        for (int i = 0; i < 3; ++i) blob(r.range(4, W - 5), r.range(4, H - 5), 2, CLIFF);
    } else {
        for (int i = 0; i < 14; ++i) blob(r.range(4, W - 5), r.range(4, H - 5), r.range(2, 5), CLIFF);
        for (int i = 0; i < 140; ++i) blob(r.range(2, W - 3), r.range(2, H - 3), r.range(0, 1), ROCK);
        // Home base in the middle
        int cx = W / 2, cy = H / 2;
        for (int y = cy - 7; y <= cy + 7; ++y) for (int x = cx - 7; x <= cx + 7; ++x) set(x, y, EMPTY);
        building(cx - 4, cy - 3, 9, 7);
    }

    // Keep only the area reachable from the middle; seal off the rest.
    int startIdx = -1;
    {
        float best = 1e9f;
        for (int y = 1; y < H - 1; ++y)
            for (int x = 1; x < W - 1; ++x)
                if (get(x, y) == EMPTY) {
                    float d = std::hypot(float(x - W / 2), float(y - H / 2));
                    if (d < best) { best = d; startIdx = y * W + x; }
                }
        std::vector<char> seen(cells.size(), 0);
        std::queue<int> q;
        q.push(startIdx);
        seen[size_t(startIdx)] = 1;
        while (!q.empty()) {
            int c = q.front(); q.pop();
            int x = c % W, y = c / W;
            const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k) {
                int nx = x + dx[k], ny = y + dy[k];
                if (get(nx, ny) != EMPTY) continue;
                int ni = ny * W + nx;
                if (!seen[size_t(ni)]) { seen[size_t(ni)] = 1; q.push(ni); }
            }
        }
        free_.clear();
        for (size_t i = 0; i < cells.size(); ++i) {
            if (cells[i] != EMPTY) continue;
            if (!seen[i]) cells[i] = ROCK;
            else free_.push_back(int(i));
        }
    }
    startX = startIdx % W + 0.5f;
    startY = startIdx / W + 0.5f;

    auto randomFree = [&](float minDistFromStart) {
        for (int tries = 0; tries < 500; ++tries) {
            int c = free_[size_t(r.range(0, int(free_.size()) - 1))];
            float x = c % W + 0.5f, y = c / W + 0.5f;
            if (std::hypot(x - startX, y - startY) >= minDistFromStart) return std::make_pair(x, y);
        }
        int c = free_[0];
        return std::make_pair(c % W + 0.5f, c / W + 0.5f);
    };

    pickups.clear();
    landmarks.clear();
    if (!explore) {
        for (int i = 0; i < 6; ++i) { auto p = randomFree(0); pickups.push_back({p.first, p.second, 0, -1}); }
        for (int i = 0; i < 8; ++i) {  // weapon crates
            auto p = randomFree(0);
            int total = 0;
            for (auto& g : kGuns) total += g.crateWeight;
            int roll = r.range(0, total - 1), gun = GUN_DUST;
            for (int g = 0; g < GUN_COUNT; ++g) { if (roll < kGuns[g].crateWeight) { gun = g; break; } roll -= kGuns[g].crateWeight; }
            pickups.push_back({p.first, p.second, 0, gun});
        }
    } else {
        struct Def { int kind; const char* name; };
        const Def defs[] = {
            {LM_LANDER, "Ares Lander"},      {LM_ROVER, "Abandoned Rover"}, {LM_MONOLITH, "Red Monolith"},
            {LM_FLAG, "First Flag"},         {LM_ICE, "Ice Spring"},        {LM_BEACON, "Signal Beacon"},
            {LM_DISH, "Deep Dish Array"},    {LM_SKULL, "Fossil Bed"},
        };
        for (const auto& d : defs) {
            std::pair<float, float> p;
            for (int tries = 0; tries < 200; ++tries) {
                // The lander is close to home; everything else is out in the wild.
                p = d.kind == LM_LANDER ? randomFree(9) : randomFree(18);
                if (d.kind == LM_LANDER && std::hypot(p.first - startX, p.second - startY) > 16) continue;
                bool ok = true;
                for (auto& l : landmarks) if (std::hypot(l.x - p.first, l.y - p.second) < 14) ok = false;
                if (ok) break;
            }
            landmarks.push_back({p.first, p.second, d.kind, d.name, false});
        }
    }
}

void World::setupPlayers(const std::string& humanName, bool ownerHere) {
    players.clear();
    botNames_.assign(std::begin(kBotNames), std::end(kBotNames));
    Rng r(seed ^ 0xB07);
    for (size_t i = botNames_.size(); i > 1; --i) std::swap(botNames_[i - 1], botNames_[size_t(r.range(0, int(i) - 1))]);
    int n = mode == Mode::Explore ? 1 : kMaxPlayers;
    for (int i = 0; i < n; ++i) {
        Player p;
        p.id = i;
        p.human = i == 0;
        p.name = i == 0 ? humanName : botNames_[size_t(i - 1)];
        p.team = mode == Mode::TDM ? i % 2 : 0;
        p.owner = i == 0 && ownerHere;
        players.push_back(p);
    }
    newMatch();
}

void World::newMatch() {
    rng_ = Rng(uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()) ^ seed);
    teamScore[0] = teamScore[1] = 0;
    timeLeft = mode == Mode::LMS ? 360 : 300;
    overTimer = 0;
    winner.clear();
    winnerId = winnerTeam = -1;
    feed.clear();
    effects.clear();
    for (auto& pk : pickups) pk.timer = 0;
    for (auto& p : players) {
        p.kills = p.deaths = 0;
        p.lives = kTarget[2];
        p.alive = false;
        p.killedBy = -1;
        spawn(p);
    }
    if (mode == Mode::Explore) {
        Player& p = players[0];
        p.x = startX; p.y = startY; p.a = -PI / 2;
        clock = 40;  // start mid-morning
    }
}

bool World::enemies(const Player& a, const Player& b) const {
    if (a.id == b.id || mode == Mode::Explore) return false;
    return mode != Mode::TDM || a.team != b.team;
}

void World::spawn(Player& p) {
    float bestScore = -1e9f, bx = startX, by = startY;
    for (int i = 0; i < 24 && !free_.empty(); ++i) {
        int c = free_[size_t(rng_.range(0, int(free_.size()) - 1))];
        float x = c % W + 0.5f, y = c / W + 0.5f;
        float nearest = 40;
        for (auto& q : players)
            if (q.alive && enemies(p, q)) nearest = std::min(nearest, std::hypot(q.x - x, q.y - y));
        float score = nearest;
        if (mode == Mode::TDM) score += ((p.team == 0) == (x < W / 2.0f)) ? 10 : 0;
        if (score > bestScore) { bestScore = score; bx = x; by = y; }
    }
    p.x = bx; p.y = by;
    p.a = std::atan2(H / 2.0f - by, W / 2.0f - bx);
    p.hp = 100;
    p.alive = true;
    armPlayer(p);
    p.respawn = 0;
    p.hurt = p.flash = 0;
    p.shield = 1.5f;  // a moment of spawn protection
    p.enemy = -1;
    p.hasGoal = false;
    p.path.clear();
}

// ---------------------------------------------------------------------------
// Rays
// ---------------------------------------------------------------------------
float World::cast(float px, float py, float ang, int* type, float* u, int* side) const {
    float dx = std::cos(ang), dy = std::sin(ang);
    int mx = int(std::floor(px)), my = int(std::floor(py));
    float ddx = dx == 0 ? 1e30f : std::fabs(1 / dx), ddy = dy == 0 ? 1e30f : std::fabs(1 / dy);
    int sx, sy;
    float tx, ty;
    if (dx < 0) { sx = -1; tx = (px - mx) * ddx; } else { sx = 1; tx = (mx + 1 - px) * ddx; }
    if (dy < 0) { sy = -1; ty = (py - my) * ddy; } else { sy = 1; ty = (my + 1 - py) * ddy; }
    for (int i = 0; i < 400; ++i) {
        int s;
        float d;
        if (tx < ty) { d = tx; tx += ddx; mx += sx; s = 0; }
        else { d = ty; ty += ddy; my += sy; s = 1; }
        uint8_t c = cell(mx, my);
        if (c != EMPTY) {
            if (type) *type = c;
            if (u) {
                float hit = s == 0 ? py + d * dy : px + d * dx;
                *u = hit - std::floor(hit);
            }
            if (side) *side = s;
            return d;
        }
    }
    return 100;
}

bool World::los(float x0, float y0, float x1, float y1) const {
    float d = std::hypot(x1 - x0, y1 - y0);
    return cast(x0, y0, std::atan2(y1 - y0, x1 - x0)) >= d;
}

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------
void World::movePlayer(Player& p, float dx, float dy) {
    const float r = 0.25f;
    auto blocked = [&](float x, float y) {
        return solid(x - r, y - r) || solid(x + r, y - r) || solid(x - r, y + r) || solid(x + r, y + r);
    };
    if (!blocked(p.x + dx, p.y)) p.x += dx;
    if (!blocked(p.x, p.y + dy)) p.y += dy;
}

// Everyone starts each life with the Bob Gun; the owner also gets the Owner Gun.
void World::armPlayer(Player& p) {
    for (int g = 0; g < GUN_COUNT; ++g) p.ammo[g] = 0;
    p.ammo[GUN_BOB] = -1;
    p.gun = GUN_BOB;
    if (p.owner) { p.ammo[GUN_OWNER] = -1; p.gun = GUN_OWNER; }
}

int World::rollCrate() {
    int total = 0;
    for (auto& g : kGuns) total += g.crateWeight;
    int roll = rng_.range(0, total - 1);
    for (int g = 0; g < GUN_COUNT; ++g) { if (roll < kGuns[g].crateWeight) return g; roll -= kGuns[g].crateWeight; }
    return GUN_DUST;
}

void World::damage(Player& v, int amount, Player& p, int gun) {
    if (!v.alive || !enemies(p, v)) return;
    p.hitMark = 0.15f;
    if (v.shield > 0) return;
    v.hp -= amount;
    v.hurt = 0.35f;
    if (!v.human && v.enemy < 0) { v.enemy = p.id; v.think = 0; v.react = 0.25f; }
    if (v.hp <= 0) kill(v, &p, gun);
}

void World::fire(Player& p) {
    if (!p.has(p.gun) || (p.gun == GUN_OWNER && !p.owner)) p.gun = p.owner ? p.bestGun() : GUN_BOB;
    const int gun = p.gun;
    const GunInfo& g = kGuns[gun];
    p.cooldown = g.cooldown * (p.human ? 1.0f : 1.3f);
    p.flash = 0.09f;
    p.shield = 0;  // shooting ends spawn protection
    if (p.ammo[gun] > 0 && --p.ammo[gun] == 0) p.gun = p.bestGun();  // out of ammo: next best gun

    for (int pellet = 0; pellet < g.pellets; ++pellet) {
        float aim = p.a + rng_.uni(-g.spread, g.spread);
        if (!p.human) aim += rng_.uni(-0.05f, 0.05f);  // bots are not perfect shots
        float dx = std::cos(aim), dy = std::sin(aim);
        float wallT = std::min(cast(p.x, p.y, aim), g.range);
        // Everyone the shot passes through, nearest first.
        std::vector<std::pair<float, Player*>> hits;
        for (auto& q : players) {
            if (!q.alive || !enemies(p, q)) continue;
            float rx = q.x - p.x, ry = q.y - p.y;
            float t = rx * dx + ry * dy;
            float perp = std::fabs(rx * dy - ry * dx);
            if (t > 0.1f && t < wallT && perp < 0.3f) hits.push_back({t, &q});
        }
        std::sort(hits.begin(), hits.end(), [](auto& a, auto& b) { return a.first < b.first; });
        float endT = wallT;
        if (!g.pierce && !hits.empty()) { hits.resize(1); endT = hits[0].first; }
        for (auto& h : hits) damage(*h.second, g.damage, p, gun);

        float ex = p.x + dx * (endT - 0.05f), ey = p.y + dy * (endT - 0.05f);
        if (g.pierce) effects.push_back({FX_BEAM, ex, ey, p.x, p.y, 0.25f, gun});
        if (g.blast > 0) {
            effects.push_back({gun == GUN_BLACKHOLE ? FX_IMPLODE : FX_BLAST, ex, ey, ex, ey, 0.6f, gun});
            for (auto& q : players) {
                if (!q.alive || !enemies(p, q)) continue;
                float d = std::hypot(q.x - ex, q.y - ey);
                if (d > g.blast || !los(ex, ey, q.x, q.y)) continue;
                if (g.pull > 0 && d > 0.01f) {  // the black hole drags you in
                    float k = std::min(d, g.pull * (1 - d / g.blast) + 0.2f) / d;
                    movePlayer(q, (ex - q.x) * k, (ey - q.y) * k);
                }
                damage(q, int(g.blastDamage * (1 - 0.5f * d / g.blast)), p, gun);
            }
        }
    }
}

void World::kill(Player& v, Player* k, int gun) {
    static const char* verbs[] = {"vaporized", "zapped", "blasted", "dusted", "fried", "melted"};
    v.alive = false;
    v.hp = 0;
    v.deaths++;
    v.respawn = 3;
    v.killedBy = k ? k->id : -1;
    if (mode == Mode::LMS) v.lives--;
    if (k) {
        k->kills++;
        if (mode == Mode::TDM) teamScore[k->team]++;
        addFeed(k->name + " " + verbs[rng_.range(0, 5)] + " " + v.name + " [" + kGuns[gun].name + "]");
    }
    if (mode == Mode::LMS && v.lives <= 0) addFeed(v.name + " is out!");
}

void World::checkWin() {
    if (mode == Mode::Explore || over()) return;
    bool done = false;
    if (mode == Mode::FFA) {
        for (auto& p : players) if (p.kills >= kTarget[0]) done = true;
        if (done || timeLeft <= 0) {
            const Player* best = &players[0];
            for (auto& p : players) if (p.kills > best->kills) best = &p;
            winner = best->name + " wins with " + std::to_string(best->kills) + " kills!";
            winnerId = best->id;
            done = true;
        }
    } else if (mode == Mode::TDM) {
        if (teamScore[0] >= kTarget[1] || teamScore[1] >= kTarget[1] || timeLeft <= 0) {
            done = true;
            if (teamScore[0] == teamScore[1]) winner = "It's a draw!";
            else {
                winnerTeam = teamScore[0] > teamScore[1] ? 0 : 1;
                winner = std::string("Team ") + (winnerTeam == 0 ? "Ares" : "Olympus") + " wins!";
            }
        }
    } else if (mode == Mode::LMS) {
        int standing = 0;
        const Player* last = nullptr;
        for (auto& p : players) if (p.alive || p.lives > 0) { standing++; last = &p; }
        if (standing <= 1 || timeLeft <= 0) {
            done = true;
            if (standing == 1) { winner = last->name + " is the last one standing!"; winnerId = last->id; }
            else {
                const Player* best = &players[0];
                for (auto& p : players)
                    if (p.lives > best->lives || (p.lives == best->lives && p.kills > best->kills)) best = &p;
                winner = "Time! " + best->name + " wins.";
                winnerId = best->id;
            }
        }
    }
    if (done) {
        overTimer = 8;
        addFeed(winner, 8);
    }
}

void World::step(float dt, std::vector<Input>& inputs) {
    clock += dt;
    for (auto& f : feed) f.ttl -= dt;
    while (!feed.empty() && feed.front().ttl <= 0) feed.pop_front();
    if (over()) {
        overTimer -= dt;
        if (overTimer <= 0) newMatch();
        return;
    }
    if (mode != Mode::Explore) timeLeft -= dt;
    for (auto& pk : pickups) {
        if (pk.timer <= 0) continue;
        pk.timer -= dt;
        if (pk.timer <= 0 && pk.gun >= 0) pk.gun = rollCrate();  // crates come back with a new gun
    }
    for (auto& e : effects) e.ttl -= dt;
    effects.erase(std::remove_if(effects.begin(), effects.end(), [](const Effect& e) { return e.ttl <= 0; }), effects.end());
    inputs.resize(players.size());

    for (size_t i = 0; i < players.size(); ++i) {
        Player& p = players[i];
        p.cooldown = std::max(0.0f, p.cooldown - dt);
        p.flash = std::max(0.0f, p.flash - dt);
        p.hurt = std::max(0.0f, p.hurt - dt);
        p.hitMark = std::max(0.0f, p.hitMark - dt);
        p.shield = std::max(0.0f, p.shield - dt);
        if (!p.alive) {
            if (mode == Mode::LMS && p.lives <= 0) continue;
            p.respawn -= dt;
            if (p.respawn <= 0) spawn(p);
            continue;
        }
        Input& in = inputs[i];
        if (!p.human) { in = Input(); botThink(p, in, dt); }
        if (in.useAngle) p.a = in.angle;
        else p.a += in.turn * dt * 2.4f;
        p.a = wrapAngle(p.a);
        float mv = std::clamp(in.move, -1.0f, 1.0f), st = std::clamp(in.strafe, -1.0f, 1.0f);
        float len = std::hypot(mv, st);
        if (len > 1) { mv /= len; st /= len; }
        const float speed = mode == Mode::Explore ? 4.0f : 3.4f;
        float c = std::cos(p.a), s = std::sin(p.a);
        float ox = p.x, oy = p.y;
        movePlayer(p, (c * mv - s * st) * speed * dt, (s * mv + c * st) * speed * dt);
        p.walk += std::hypot(p.x - ox, p.y - oy) * 2.5f;
        if (in.gun >= 0 && p.has(in.gun) && (in.gun != GUN_OWNER || p.owner)) p.gun = in.gun;
        if (in.fire && p.cooldown <= 0 && mode != Mode::Explore) fire(p);

        for (auto& pk : pickups) {
            if (pk.timer > 0 || std::hypot(pk.x - p.x, pk.y - p.y) > 0.6f) continue;
            if (pk.gun < 0) {
                if (p.hp >= 100) continue;
                p.hp = std::min(100, p.hp + 50);
                pk.timer = 15;
            } else {
                bool fresh = !p.has(pk.gun);
                p.ammo[pk.gun] = std::max(0, p.ammo[pk.gun]) + kGuns[pk.gun].ammo;
                if (fresh && pk.gun > p.gun) p.gun = pk.gun;  // pick up something better: hold it
                if (p.human) addFeed(p.name + " picked up the " + kGuns[pk.gun].name, 3);
                pk.timer = 20;
            }
        }
        for (auto& l : landmarks)
            if (!l.found && std::hypot(l.x - p.x, l.y - p.y) < 2.5f) {
                l.found = true;
                addFeed("Discovered: " + l.name, 6);
            }
    }
    checkWin();
}

int World::foundCount() const {
    int n = 0;
    for (auto& l : landmarks) n += l.found;
    return n;
}

// ---------------------------------------------------------------------------
// Bots
// ---------------------------------------------------------------------------
bool World::findPath(int from, int to, std::vector<int>& out) const {
    out.clear();
    if (from == to) return true;
    std::vector<int> prev(cells.size(), -1);
    std::queue<int> q;
    q.push(from);
    prev[size_t(from)] = from;
    while (!q.empty()) {
        int c = q.front(); q.pop();
        if (c == to) break;
        int x = c % W, y = c / W;
        const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
        for (int k = 0; k < 4; ++k) {
            int nx = x + dx[k], ny = y + dy[k];
            if (cell(nx, ny) != EMPTY) continue;
            int ni = ny * W + nx;
            if (prev[size_t(ni)] < 0) { prev[size_t(ni)] = c; q.push(ni); }
        }
    }
    if (prev[size_t(to)] < 0) return false;
    for (int c = to; c != from; c = prev[size_t(c)]) out.push_back(c);  // back() = next step
    return true;
}

static float turnToward(float a, float want, float maxStep) {
    float d = wrapAngle(want - a);
    if (d > maxStep) d = maxStep;
    if (d < -maxStep) d = -maxStep;
    return wrapAngle(a + d);
}

void World::botThink(Player& p, Input& in, float dt) {
    p.think -= dt;
    p.react -= dt;
    p.strafeT -= dt;
    p.stuckT += dt;
    in.useAngle = true;
    in.angle = p.a;

    if (p.enemy >= 0 && (size_t(p.enemy) >= players.size() || !players[size_t(p.enemy)].alive)) p.enemy = -1;

    if (p.think <= 0) {
        p.think = 0.2f;
        int best = -1;
        float bd = 1e9f;
        for (auto& q : players) {
            if (!q.alive || !enemies(p, q)) continue;
            float d = std::hypot(q.x - p.x, q.y - p.y);
            if (d > 22) continue;
            float off = std::fabs(wrapAngle(std::atan2(q.y - p.y, q.x - p.x) - p.a));
            bool aware = off < 1.2f || d < 4 || (q.flash > 0 && d < 15) || q.id == p.enemy;
            if (!aware || !los(p.x, p.y, q.x, q.y)) continue;
            if (d < bd) { bd = d; best = q.id; }
        }
        if (best >= 0 && best != p.enemy) {
            p.react = rng_.uni(0.5f, 0.9f);
            p.aimErr = rng_.uni(-0.35f, 0.35f);
        }
        if (best < 0 && p.enemy >= 0) {  // lost sight: go to where they were
            const Player& q = players[size_t(p.enemy)];
            p.goalX = q.x; p.goalY = q.y; p.hasGoal = true; p.path.clear();
        }
        p.enemy = best;
    }

    if (p.enemy >= 0) {
        const Player& q = players[size_t(p.enemy)];
        float trueA = std::atan2(q.y - p.y, q.x - p.x);
        p.aimErr *= std::max(0.0f, 1 - dt * 1.8f);
        float na = turnToward(p.a, trueA + p.aimErr, 2.6f * dt);
        in.angle = na;
        float d = std::hypot(q.x - p.x, q.y - p.y);
        in.move = d > 7 ? 1.0f : d < 3 ? -0.6f : 0.0f;
        if (p.strafeT <= 0) { p.strafeDir = rng_.range(0, 1) ? 1 : -1; p.strafeT = rng_.uni(0.5f, 1.6f); }
        in.strafe = p.strafeDir * 0.8f;
        in.gun = p.bestGun();
        if (in.gun == GUN_SCATTER && d > kGuns[GUN_SCATTER].range * 0.8f) in.gun = GUN_BOB;
        if (p.react <= 0 && std::fabs(wrapAngle(trueA - na)) < 0.1f) in.fire = true;
        return;
    }

    // Wander, or go for a medkit when hurt.
    if (p.hp < 60) {
        float bd = 1e9f;
        for (auto& pk : pickups)
            if (pk.timer <= 0) {
                float d = std::hypot(pk.x - p.x, pk.y - p.y);
                if (d < bd) { bd = d; p.goalX = pk.x; p.goalY = pk.y; }
            }
        if (bd < 1e9f && !p.hasGoal) { p.hasGoal = true; p.path.clear(); }
    }
    if (!p.hasGoal && rng_.range(0, 2) == 0) {  // fetch a better gun
        float bd = 1e9f;
        for (auto& pk : pickups)
            if (pk.timer <= 0 && pk.gun > p.bestGun()) {
                float d = std::hypot(pk.x - p.x, pk.y - p.y);
                if (d < bd) { bd = d; p.goalX = pk.x; p.goalY = pk.y; }
            }
        if (bd < 1e9f) { p.hasGoal = true; p.path.clear(); }
    }
    if (!p.hasGoal && !free_.empty()) {
        int c = free_[size_t(rng_.range(0, int(free_.size()) - 1))];
        p.goalX = c % W + 0.5f;
        p.goalY = c / W + 0.5f;
        p.hasGoal = true;
        p.path.clear();
    }
    if (!p.hasGoal) return;
    int here = int(p.y) * W + int(p.x), goal = int(p.goalY) * W + int(p.goalX);
    if (p.path.empty()) {
        if (here == goal || !findPath(here, goal, p.path) || p.path.empty()) { p.hasGoal = false; return; }
    }
    int n = p.path.back();
    float tx = n % W + 0.5f, ty = n / W + 0.5f;
    if (std::hypot(tx - p.x, ty - p.y) < 0.35f) {
        p.path.pop_back();
        if (p.path.empty()) { p.hasGoal = false; return; }
        n = p.path.back();
        tx = n % W + 0.5f;
        ty = n / W + 0.5f;
    }
    float want = std::atan2(ty - p.y, tx - p.x);
    in.angle = turnToward(p.a, want, 4.5f * dt);
    in.move = std::fabs(wrapAngle(want - in.angle)) < 0.7f ? 1.0f : 0.15f;

    if (p.stuckT > 1.2f) {
        if (std::hypot(p.x - p.lastX, p.y - p.lastY) < 0.3f) { p.hasGoal = false; p.path.clear(); }
        p.stuckT = 0;
        p.lastX = p.x;
        p.lastY = p.y;
    }
}

// ---------------------------------------------------------------------------
// Multiplayer slots
// ---------------------------------------------------------------------------
int World::humanJoin(const std::string& name) {
    for (auto& p : players) {
        if (p.human) continue;
        p.human = true;
        p.name = name;
        p.kills = p.deaths = 0;
        p.enemy = -1;
        p.path.clear();
        addFeed(name + " joined");
        return p.id;
    }
    return -1;
}

void World::humanLeave(int id) {
    if (id < 0 || size_t(id) >= players.size()) return;
    Player& p = players[size_t(id)];
    addFeed(p.name + " left");
    p.human = false;
    p.name = botNames_[size_t(id - 1) % botNames_.size()];
}

// ---------------------------------------------------------------------------
// Snapshots (host -> clients), one text line per item, ending with "E"
// ---------------------------------------------------------------------------
std::string World::snapshot() const {
    std::string s;
    char buf[256];
    std::snprintf(buf, sizeof buf, "S %d %.2f %.2f %d %d %.2f %d %d\n", int(mode), timeLeft, overTimer, teamScore[0],
                  teamScore[1], clock, winnerId, winnerTeam);
    s += buf;
    s += "W " + winner + "\n";
    for (auto& p : players) {
        std::snprintf(buf, sizeof buf, "P %d %d %d %d %.3f %.3f %.3f %d %d %d %d %.2f %.2f %.2f %.2f %.2f %d %d %d", p.id,
                      int(p.human), p.hp, int(p.alive), p.x, p.y, p.a, p.team, p.kills, p.deaths, p.lives, p.flash,
                      p.hurt, p.hitMark, p.shield, p.respawn, p.killedBy, p.gun, int(p.owner));
        s += buf;
        for (int g = 0; g < GUN_COUNT; ++g) s += " " + std::to_string(p.ammo[g]);
        s += " " + p.name + "\n";
    }
    for (size_t i = 0; i < pickups.size(); ++i) {
        std::snprintf(buf, sizeof buf, "K %zu %.1f %d\n", i, pickups[i].timer, pickups[i].gun);
        s += buf;
    }
    for (auto& e : effects) {
        std::snprintf(buf, sizeof buf, "X %d %.2f %.2f %.2f %.2f %.2f %d\n", e.kind, e.x, e.y, e.x0, e.y0, e.ttl, e.gun);
        s += buf;
    }
    for (auto& f : feed) {
        std::snprintf(buf, sizeof buf, "F %.2f ", f.ttl);
        s += buf + f.text + "\n";
    }
    s += "E\n";
    return s;
}

void World::applySnapshot(const std::vector<std::string>& lines) {
    feed.clear();
    effects.clear();
    for (const auto& line : lines) {
        if (line.size() < 1) continue;
        std::istringstream in(line.substr(1));
        switch (line[0]) {
            case 'S': {
                int m;
                in >> m >> timeLeft >> overTimer >> teamScore[0] >> teamScore[1] >> clock >> winnerId >> winnerTeam;
                break;
            }
            case 'W': winner = line.size() > 2 ? line.substr(2) : ""; break;
            case 'P': {
                int id, human, alive;
                in >> id;
                if (id < 0 || id >= kMaxPlayers) break;
                if (size_t(id) >= players.size()) players.resize(size_t(id) + 1);
                Player& p = players[size_t(id)];
                p.id = id;
                in >> human >> p.hp >> alive >> p.x >> p.y >> p.a >> p.team >> p.kills >> p.deaths >> p.lives >>
                    p.flash >> p.hurt >> p.hitMark >> p.shield >> p.respawn >> p.killedBy;
                int owner = 0;
                in >> p.gun >> owner;
                p.owner = owner;
                for (int g = 0; g < GUN_COUNT; ++g) in >> p.ammo[g];
                in >> p.name;
                p.gun = std::clamp(p.gun, 0, GUN_COUNT - 1);
                p.human = human;
                p.alive = alive;
                break;
            }
            case 'K': {
                size_t i;
                float t;
                int gun = -1;
                in >> i >> t >> gun;
                if (i < pickups.size()) { pickups[i].timer = t; pickups[i].gun = std::clamp(gun, -1, GUN_COUNT - 1); }
                break;
            }
            case 'X': {
                Effect e{};
                in >> e.kind >> e.x >> e.y >> e.x0 >> e.y0 >> e.ttl >> e.gun;
                e.gun = std::clamp(e.gun, 0, GUN_COUNT - 1);
                effects.push_back(e);
                break;
            }
            case 'F': {
                float ttl;
                in >> ttl;
                std::string rest;
                std::getline(in, rest);
                if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
                feed.push_back({rest, ttl});
                break;
            }
            default: break;
        }
    }
}
