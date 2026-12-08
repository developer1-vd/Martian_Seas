// Martian Seas: menus and the game loops for every mode.
#include "game.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <thread>

#include "accounts.hpp"
#include "net.hpp"
#include "render.hpp"
#include "space.hpp"
#include "terminal.hpp"
#include "world.hpp"

namespace {

constexpr float PI = 3.14159265f;
constexpr int kHud = 5;          // text lines under the picture
constexpr int kDefaultPort = 47100;

enum class Next { Menu, Quit, ToSpace, ToMars };

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
std::string fg(RGB c) {
    char b[32];
    std::snprintf(b, sizeof b, "\x1b[38;2;%d;%d;%dm", c.r, c.g, c.b);
    return b;
}
const std::string RESET = "\x1b[0m";
const RGB GOLD{255, 210, 90}, DIM{150, 150, 160}, WHITE{235, 235, 235}, RED{255, 90, 70};

void fitCanvas(Terminal& t, Canvas& c, int hud) {
    int cols, rows;
    t.getSize(cols, rows);
    int w = std::clamp(cols, 20, 240);
    int h = std::clamp((rows - hud) * 2, 10, 150);
    if (c.w != w || c.h != h) c.resize(w, h);
}

void frameWait(double start, double fps = 30) {
    double left = start + 1.0 / fps - nowSeconds();
    if (left > 0) std::this_thread::sleep_for(std::chrono::duration<double>(left));
}

bool isQuit(int k) { return k == 'q' || k == 'Q' || k == KEY_ESC || k == KEY_CTRL_C; }

std::string mmss(float s) {
    int t = std::max(0, int(std::ceil(s)));
    char b[16];
    std::snprintf(b, sizeof b, "%d:%02d", t / 60, t % 60);
    return b;
}

std::string sanitizeName(const std::string& in) {
    std::string out;
    for (char ch : in) {
        if (out.size() >= 12) break;
        if (ch == ' ') out += '_';
        else if (ch > 32 && ch < 127) out += ch;
    }
    return out.empty() ? "Player" : out;
}

void center(std::vector<TextSpan>& spans, const Canvas& c, int row, const std::string& text, RGB col) {
    spans.push_back({row, std::max(0, (c.w - int(text.size())) / 2), text, col});
}

// ---------------------------------------------------------------------------
// Menus (drawn over a slowly orbiting Mars)
// ---------------------------------------------------------------------------
struct MenuScreen {
    Terminal& t;
    Space& bg;
    Canvas c;
    double last = nowSeconds();

    MenuScreen(Terminal& term, Space& space) : t(term), bg(space) {}

    void draw(const std::vector<TextSpan>& extra, const std::string& hint) {
        double now = nowSeconds();
        bg.autopilot(float(std::min(0.1, now - last)));
        last = now;
        fitCanvas(t, c, 1);
        std::vector<TextSpan> spans;
        bg.render(c, spans, false);
        spans.clear();
        int rows = c.h / 2;
        center(spans, c, std::max(0, rows / 6), "  M A R T I A N   S E A S  ", GOLD);
        center(spans, c, std::max(1, rows / 6 + 1), " a shooter on the red planet ", DIM);
        spans.insert(spans.end(), extra.begin(), extra.end());
        t.present(c, spans, {fg(DIM) + hint});
    }

    // Returns the chosen index, or -1 to go back.
    int choose(const std::string& title, const std::vector<std::string>& items, int sel = 0) {
        for (;;) {
            double start = nowSeconds();
            for (int k : t.poll()) {
                if (k == KEY_UP || k == 'w' || k == 'k') sel = (sel + int(items.size()) - 1) % int(items.size());
                else if (k == KEY_DOWN || k == 's' || k == 'j') sel = (sel + 1) % int(items.size());
                else if (k == KEY_ENTER || k == ' ') return sel;
                else if (k >= '1' && k < '1' + int(items.size())) return k - '1';
                else if (isQuit(k) || k == KEY_BACKSPACE) return -1;
            }
            std::vector<TextSpan> spans;
            int row = c.h / 2 / 3 + 1;
            center(spans, c, row, " " + title + " ", WHITE);
            size_t widest = 0;
            for (auto& it : items) widest = std::max(widest, it.size());
            for (size_t i = 0; i < items.size(); ++i) {
                std::string label = std::to_string(i + 1) + ". " + items[i];
                label.resize(widest + 3, ' ');
                bool on = int(i) == sel;
                center(spans, c, row + 2 + int(i), (on ? " > " : "   ") + label + (on ? " < " : "   "), on ? GOLD : WHITE);
            }
            draw(spans, "Up/Down choose   Enter select   Esc back");
            frameWait(start, 20);
        }
    }

    // Text entry. Returns false if cancelled.
    bool ask(const std::string& label, std::string& value, bool secret = false) {
        for (;;) {
            double start = nowSeconds();
            for (int k : t.poll()) {
                if (k == KEY_ENTER) return true;
                if (k == KEY_ESC || k == KEY_CTRL_C) return false;
                if (k == KEY_BACKSPACE) { if (!value.empty()) value.pop_back(); }
                else if (k >= 32 && k < 127 && value.size() < 40) value += char(k);
            }
            std::vector<TextSpan> spans;
            int row = c.h / 2 / 2;
            center(spans, c, row, " " + label + " ", WHITE);
            std::string shown = secret ? std::string(value.size(), '*') : value;
            std::string box = " " + shown + (std::fmod(nowSeconds(), 1.0) < 0.5 ? "_" : " ");
            box.resize(std::max<size_t>(box.size(), 30), ' ');
            center(spans, c, row + 2, box, GOLD);
            draw(spans, "Type, then Enter   Esc cancel");
            frameWait(start, 20);
        }
    }

    void tell(const std::string& text) { show({text}); }

    // Several lines; the first is the heading. Waits for a key.
    void show(const std::vector<std::string>& lines) {
        t.poll();
        size_t widest = 0;
        for (auto& l : lines) widest = std::max(widest, l.size());
        for (;;) {
            double start = nowSeconds();
            for (int k : t.poll()) { (void)k; return; }
            std::vector<TextSpan> spans;
            int row = std::max(3, c.h / 2 / 3);
            for (size_t i = 0; i < lines.size(); ++i) {
                std::string l = " " + lines[i];
                l.resize(widest + 2, ' ');
                center(spans, c, row + int(i), l, i == 0 ? GOLD : WHITE);
            }
            draw(spans, "Press any key");
            frameWait(start, 20);
        }
    }
};

// ---------------------------------------------------------------------------
// Who is playing. Guests play without saving anything.
// ---------------------------------------------------------------------------
struct Profile {
    explicit Profile(AccountStore& s) : store(s) {}
    AccountStore& store;
    std::string name = "Guest";
    bool guest = true;
    std::string ownerAccount;  // from main.cpp; empty = nobody

    // Only the owner's account, logged in on this computer, gets the Owner Gun.
    bool isOwner() const {
        if (guest || ownerAccount.empty() || name.size() != ownerAccount.size()) return false;
        for (size_t i = 0; i < name.size(); ++i)
            if (std::tolower((unsigned char)name[i]) != std::tolower((unsigned char)ownerAccount[i])) return false;
        return true;
    }
    Stats pending;  // earned since the last save

    void save() {
        if (guest) { pending = Stats(); return; }
        bool any = pending.kills || pending.deaths || pending.matches || pending.wins || pending.playSeconds > 0 ||
                   !pending.landmarks.empty() || !pending.planets.empty();
        std::string err;
        if (any && store.addStats(name, pending, err)) pending = Stats();
    }
};

// Turns what happens to one player in a match into account stats.
struct MatchTracker {
    int lastKills = 0, lastDeaths = 0;
    bool wasOver = false;

    void update(const World& w, int myId, Profile& prof) {
        if (myId < 0 || size_t(myId) >= w.players.size()) return;
        const Player& me = w.players[size_t(myId)];
        if (me.kills < lastKills || me.deaths < lastDeaths) lastKills = lastDeaths = 0;  // new match
        prof.pending.kills += me.kills - lastKills;
        prof.pending.deaths += me.deaths - lastDeaths;
        lastKills = me.kills;
        lastDeaths = me.deaths;
        bool over = w.over();
        if (over && !wasOver) {
            prof.pending.matches++;
            if (w.winnerId == myId || (w.mode == Mode::TDM && w.winnerTeam == me.team)) prof.pending.wins++;
            prof.save();
        }
        wasOver = over;
    }
};

// ---------------------------------------------------------------------------
// Shared game-screen pieces
// ---------------------------------------------------------------------------
Input readInput(const Terminal& t) {
    Input in;
    in.move = float((t.held('w') || t.held(KEY_UP)) - (t.held('s') || t.held(KEY_DOWN)));
    in.strafe = float(t.held('d') - t.held('a'));
    in.turn = float((t.held(KEY_RIGHT) || t.held('l')) - (t.held(KEY_LEFT) || t.held('j')));
    in.fire = t.held(' ') || t.held('f');
    return in;
}

// The guns you carry, weakest first. Number key n picks the n-th one.
std::vector<int> carried(const Player& me) {
    std::vector<int> out;
    for (int g = 0; g < GUN_COUNT; ++g)
        if (me.has(g) && (g != GUN_OWNER || me.owner)) out.push_back(g);
    return out;
}

// 1-9 and 0 pick a carried gun; E is the next one, R the one before.
int gunKey(int k, const Player* me) {
    if (!me) return -1;
    std::vector<int> mine = carried(*me);
    if (mine.empty()) return -1;
    int slot = k >= '1' && k <= '9' ? k - '1' : k == '0' ? 9 : -1;
    if (slot >= 0) return slot < int(mine.size()) ? mine[size_t(slot)] : -1;
    int step = (k == 'e' || k == 'E') ? 1 : (k == 'r' || k == 'R') ? -1 : 0;
    if (!step) return -1;
    int at = int(std::find(mine.begin(), mine.end(), me->gun) - mine.begin());
    int n = int(mine.size());
    return mine[size_t(((at + step) % n + n) % n)];
}

const Player* findPlayer(const World& w, int id) {
    return (id >= 0 && size_t(id) < w.players.size()) ? &w.players[size_t(id)] : nullptr;
}

std::vector<std::string> combatHud(const World& w, int myId, const std::string& netInfo) {
    std::vector<std::string> hud;
    const Player* me = findPlayer(w, myId);
    if (!me) return {"", "", "", ""};
    std::string l1;
    int bars = std::clamp((me->hp + 9) / 10, 0, 10);
    RGB hpc = me->hp > 60 ? RGB{90, 220, 110} : me->hp > 30 ? RGB{240, 200, 60} : RED;
    l1 += fg(WHITE) + " HP " + fg(hpc);
    for (int i = 0; i < 10; ++i) l1 += i < bars ? "█" : "░";
    l1 += fg(WHITE) + " " + std::to_string(std::max(0, me->hp));
    l1 += fg(DIM) + "   K " + fg(WHITE) + std::to_string(me->kills) + fg(DIM) + "  D " + fg(WHITE) + std::to_string(me->deaths);
    if (w.mode == Mode::LMS) {
        l1 += fg(DIM) + "   Lives " + fg(RED);
        for (int i = 0; i < std::max(0, me->lives); ++i) l1 += "♥";
    }
    l1 += fg(DIM) + "   | " + fg(GOLD) + modeName(w.mode) + fg(DIM) + " | ";
    if (w.mode == Mode::FFA) {
        const Player* lead = &w.players[0];
        for (auto& p : w.players) if (p.kills > lead->kills) lead = &p;
        l1 += "Leader " + fg(WHITE) + lead->name + " " + std::to_string(lead->kills) + "/" + std::to_string(World::kTarget[0]);
    } else if (w.mode == Mode::TDM) {
        l1 += fg(RGB{230, 90, 50}) + "Ares " + std::to_string(w.teamScore[0]) + fg(DIM) + " - " + fg(RGB{70, 140, 240}) +
              std::to_string(w.teamScore[1]) + " Olympus" + fg(DIM) + " (to " + std::to_string(World::kTarget[1]) + ")" +
              "  you: " + (me->team == 0 ? "Ares" : "Olympus");
    } else {
        int standing = 0;
        for (auto& p : w.players) standing += (p.alive || p.lives > 0);
        l1 += "Standing " + fg(WHITE) + std::to_string(standing);
    }
    l1 += fg(DIM) + " | " + fg(WHITE) + mmss(w.timeLeft);
    hud.push_back(l1);

    std::string l2 = " ";
    int n = 0;
    for (auto it = w.feed.rbegin(); it != w.feed.rend() && n < 3; ++it, ++n) l2 += (n ? fg(DIM) + "  |  " : "") + fg(GOLD) + it->text;
    hud.push_back(l2);
    // Guns you are carrying, with their number key and ammo.
    std::string guns = " ";
    std::vector<int> mine = carried(*me);
    for (size_t slot = 0; slot < mine.size(); ++slot) {
        int g = mine[slot];
        bool on = g == me->gun;
        RGB gc{kGuns[g].r, kGuns[g].g, kGuns[g].b};
        std::string ammo = me->ammo[g] < 0 ? "\u221e" : std::to_string(me->ammo[g]);
        guns += (on ? fg(WHITE) + "[" : fg(DIM) + " ") + std::to_string((slot + 1) % 10) + " " + fg(on ? gc : scale(gc, 0.75f)) +
                kGuns[g].name + " " + fg(on ? WHITE : DIM) + ammo + (on ? "]" : " ") + " ";
    }
    hud.push_back(guns);
    hud.push_back(fg(DIM) + " WASD move  \u2190\u2192/J L turn  Space fire  1-9 pick gun  E/R next/prev  Tab scores  Q menu");
    hud.push_back(fg(RGB{120, 180, 220}) + " " + netInfo);
    return hud;
}

void combatOverlay(const World& w, int myId, bool showScores, const Canvas& c, std::vector<TextSpan>& spans) {
    const Player* me = findPlayer(w, myId);
    int rows = c.h / 2;
    if (me && !me->alive && !w.over()) {
        const Player* k = findPlayer(w, me->killedBy);
        std::string who = k ? "You were taken out by " + k->name : "You died";
        if (w.mode == Mode::LMS && me->lives <= 0) {
            center(spans, c, rows / 3, " ELIMINATED - spectating ", RED);
        } else {
            center(spans, c, rows / 3, " " + who + " ", RED);
            center(spans, c, rows / 3 + 1, " Back in " + std::to_string(int(std::ceil(std::max(0.0f, me->respawn)))) + " ", WHITE);
        }
    }
    if (w.over()) {
        center(spans, c, 2, " " + w.winner + " ", GOLD);
        center(spans, c, 3, " Next match in " + std::to_string(int(std::ceil(w.overTimer))) + " ", DIM);
    }
    if (showScores || w.over()) {
        std::vector<const Player*> order;
        for (auto& p : w.players) order.push_back(&p);
        std::sort(order.begin(), order.end(), [&](const Player* a, const Player* b) {
            if (w.mode == Mode::TDM && a->team != b->team) return a->team < b->team;
            if (w.mode == Mode::LMS && a->lives != b->lives) return a->lives > b->lives;
            return a->kills > b->kills;
        });
        int row = std::max(5, rows / 2 - int(order.size()) / 2 - 1);
        char buf[96];
        std::snprintf(buf, sizeof buf, "   %-13s %-8s %4s %4s %6s ", "NAME", w.mode == Mode::TDM ? "TEAM" : "", "K", "D",
                      w.mode == Mode::LMS ? "LIVES" : "");
        center(spans, c, row++, buf, WHITE);
        for (auto* p : order) {
            std::snprintf(buf, sizeof buf, " %s %-13s %-8s %4d %4d %6s ", p->id == myId ? ">" : " ", p->name.c_str(),
                          w.mode == Mode::TDM ? (p->team == 0 ? "Ares" : "Olympus") : (p->human ? "" : "bot"), p->kills,
                          p->deaths, w.mode == Mode::LMS ? std::to_string(std::max(0, p->lives)).c_str() : "");
            center(spans, c, row++, buf, p->id == myId ? GOLD : playerColor(w, *p));
        }
    }
}

// Who to look through: yourself, or someone still alive if you are out.
int viewTarget(const World& w, int myId) {
    const Player* me = findPlayer(w, myId);
    if (!me || w.mode != Mode::LMS || me->alive || me->lives > 0) return myId;
    for (auto& p : w.players) if (p.alive) return p.id;
    return myId;
}

// ---------------------------------------------------------------------------
// Single player, hosting, and Explore Mars all run the simulation locally.
// ---------------------------------------------------------------------------
struct Remote { Conn conn; Input input; };

Next runLocal(Terminal& t, Mode mode, Profile& prof, int port, const std::string& greeting) {
    const std::string& name = prof.name;
    World w;
    uint32_t seed = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0x7fffffff);
    w.generate(seed, mode);
    w.setupPlayers(name, prof.isOwner() && mode != Mode::Explore);
    if (!greeting.empty()) w.addFeed(greeting, 6);

    int lfd = -1;
    std::vector<Remote> remotes;
    std::string netInfo;
    if (port > 0) {
        std::string err;
        lfd = netListen(port, err);
        if (lfd < 0) {
            Space bg;
            MenuScreen(t, bg).tell("Could not host on port " + std::to_string(port) + ": " + err);
            return Next::Menu;
        }
        auto addrs = localAddresses();
        netInfo = "Hosting on port " + std::to_string(port) + (addrs.empty() ? "" : "  (join at " + addrs[0] + ")");
        w.addFeed("Server up - friends can join now", 6);
    }

    t.setGameKeys(true);
    Canvas c;
    bool scores = false;
    Next result = Next::Menu;
    double last = nowSeconds(), lastSnap = 0;
    std::vector<Input> inputs;
    MatchTracker tracker;
    int wantGun = -1;

    for (bool running = true; running;) {
        double start = nowSeconds();
        float dt = float(std::min(0.05, start - last));
        last = start;

        const Player& me0 = w.players[0];
        bool nearLander = false;
        for (auto& l : w.landmarks)
            if (l.kind == LM_LANDER && std::hypot(l.x - me0.x, l.y - me0.y) < 3) nearLander = true;

        for (int k : t.poll()) {
            if (isQuit(k)) running = false;
            else if (k == KEY_TAB) scores = !scores;
            else if (int g = gunKey(k, &w.players[0]); g >= 0) wantGun = g;
            else if ((k == 'u' || k == 'U') && nearLander) { result = Next::ToSpace; running = false; }
        }

        // --- network: accept, read inputs, handle leavers
        if (lfd >= 0) {
            for (int fd; (fd = netAccept(lfd)) >= 0;) { Remote r; r.conn.fd = fd; remotes.push_back(r); }
            for (auto& r : remotes) {
                netPump(r.conn);
                std::string line;
                while (netLine(r.conn, line)) {
                    if (line.rfind("JOIN ", 0) == 0 && r.conn.playerId < 0) {
                        int id = w.humanJoin(sanitizeName(line.substr(5)));
                        if (id < 0) { r.conn.out += "FULL\n"; continue; }
                        r.conn.playerId = id;
                        r.conn.out += "HELLO " + std::to_string(id) + " " + std::to_string(w.seed) + " " +
                                      std::to_string(int(w.mode)) + "\n";
                    } else if (line.rfind("IN ", 0) == 0) {
                        std::istringstream is(line.substr(3));
                        int f = 0;
                        int g = -1;
                        is >> r.input.move >> r.input.strafe >> r.input.angle >> f >> g;
                        r.input.fire = f != 0;
                        if (g >= 0) r.input.gun = g;  // kept until the next step uses it
                        r.input.useAngle = true;
                    }
                }
                if (r.conn.closed) {
                    if (r.conn.playerId >= 0) w.humanLeave(r.conn.playerId);
                    netClose(r.conn);
                }
            }
            remotes.erase(std::remove_if(remotes.begin(), remotes.end(), [](const Remote& r) { return r.conn.fd < 0; }),
                          remotes.end());
            int humans = 1 + int(std::count_if(remotes.begin(), remotes.end(), [](const Remote& r) { return r.conn.playerId >= 0; }));
            auto addrs = localAddresses();
            netInfo = "Hosting on port " + std::to_string(port) + (addrs.empty() ? "" : "  (others join at " + addrs[0] + ")") +
                      "   people: " + std::to_string(humans) + "  bots: " + std::to_string(World::kMaxPlayers - humans);
        }

        // --- simulate
        inputs.assign(w.players.size(), Input());
        inputs[0] = readInput(t);
        inputs[0].gun = wantGun;
        wantGun = -1;
        for (auto& r : remotes)
            if (r.conn.playerId >= 0) { inputs[size_t(r.conn.playerId)] = r.input; r.input.gun = -1; }
        w.step(dt, inputs);

        // --- account stats
        prof.pending.playSeconds += dt;
        if (mode == Mode::Explore) {
            for (auto& l : w.landmarks) if (l.found) prof.pending.landmarks.insert(l.name);
        } else {
            tracker.update(w, 0, prof);
        }

        if (lfd >= 0 && start - lastSnap > 0.05) {
            lastSnap = start;
            std::string snap = w.snapshot();
            for (auto& r : remotes) {
                if (r.conn.playerId < 0) continue;
                if (r.conn.out.size() > (1u << 20)) { r.conn.closed = true; continue; }  // too far behind
                r.conn.out += snap;
                netPump(r.conn);
            }
        }

        // --- draw
        fitCanvas(t, c, kHud);
        int viewId = viewTarget(w, 0);
        View v{viewId, w.players[size_t(viewId)].a, mode != Mode::Explore, true};
        renderWorld(c, w, v);
        std::vector<TextSpan> spans;
        std::vector<std::string> hud;
        if (mode == Mode::Explore) {
            const Player& me = w.players[0];
            const Landmark* goal = nullptr;
            float bd = 1e9f;
            for (auto& l : w.landmarks)
                if (!l.found) {
                    float d = std::hypot(l.x - me.x, l.y - me.y);
                    if (d < bd) { bd = d; goal = &l; }
                }
            std::string l1 = fg(GOLD) + " Explore Mars" + fg(DIM) + "   Discovered " + fg(WHITE) +
                             std::to_string(w.foundCount()) + "/" + std::to_string(w.landmarks.size());
            if (goal) {
                static const char* arrows[] = {"↑", "↗", "→", "↘", "↓", "↙", "←", "↖"};
                float rel = wrapAngle(std::atan2(goal->y - me.y, goal->x - me.x) - me.a);
                int idx = (int(std::lround(rel / (PI / 4))) + 8) % 8;
                l1 += fg(DIM) + "   Signal " + fg(GOLD) + arrows[idx] + fg(WHITE) + " " + std::to_string(int(bd)) + "m";
            } else {
                l1 += fg(GOLD) + "   Everything found!";
            }
            float tod = std::fmod(w.clock / 240.0f + 0.25f, 1.0f) * 24;
            char buf[48];
            std::snprintf(buf, sizeof buf, "   Sol %d  %02d:%02d", int(w.clock / 240) + 1, int(tod), int(std::fmod(tod, 1.0f) * 60));
            l1 += fg(DIM) + buf;
            hud.push_back(l1);
            std::string l2 = " ";
            if (!w.feed.empty()) l2 += fg(GOLD) + w.feed.back().text;
            hud.push_back(l2);
            hud.push_back(fg(DIM) + " WASD move  ←→/J L turn  Q menu");
            hud.push_back(nearLander ? fg(GOLD) + " Press U to launch the lander into space!" : fg(DIM) + " Find the landmarks; the signal arrow points to the nearest one.");
            for (auto& l : w.landmarks)
                if (std::hypot(l.x - me.x, l.y - me.y) < 4.5f) center(spans, c, 2, " " + l.name + " ", GOLD);
        } else {
            hud = combatHud(w, 0, netInfo);
            combatOverlay(w, 0, scores, c, spans);
        }
        t.present(c, spans, hud);
        frameWait(start);
    }

    t.setGameKeys(false);
    for (auto& r : remotes) netClose(r.conn);
    netCloseFd(lfd);
    prof.save();
    return result;
}

// ---------------------------------------------------------------------------
// Joining someone else's game
// ---------------------------------------------------------------------------
Next runJoin(Terminal& t, Space& bg, const std::string& host, int port, Profile& prof) {
    const std::string& name = prof.name;
    MenuScreen ms(t, bg);
    {
        std::vector<TextSpan> s;
        fitCanvas(t, ms.c, 1);
        center(s, ms.c, ms.c.h / 4, " Connecting to " + host + ":" + std::to_string(port) + " ... ", WHITE);
        ms.draw(s, "Esc cancel");
    }
    std::string err;
    Conn conn;
    conn.fd = netConnect(host, port, err);
    if (conn.fd < 0) { ms.tell("Could not connect: " + err); return Next::Menu; }
    conn.out = "JOIN " + sanitizeName(name) + "\n";

    int myId = -1;
    uint32_t seed = 0;
    int mode = 0;
    double deadline = nowSeconds() + 6;
    while (myId < 0) {
        netPump(conn);
        std::string line;
        while (netLine(conn, line)) {
            if (line == "FULL") { netClose(conn); ms.tell("That game is full."); return Next::Menu; }
            if (line.rfind("HELLO ", 0) == 0) {
                std::istringstream is(line.substr(6));
                is >> myId >> seed >> mode;
                break;
            }
        }
        if (conn.closed || nowSeconds() > deadline) {
            netClose(conn);
            ms.tell("No answer from the host.");
            return Next::Menu;
        }
        for (int k : t.poll()) if (isQuit(k)) { netClose(conn); return Next::Menu; }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    World w;
    w.generate(seed, Mode(std::clamp(mode, 0, 2)));
    t.setGameKeys(true);
    Canvas c;
    bool scores = false, haveAngle = false, wasAlive = false;
    float myA = 0;
    double last = nowSeconds();
    std::vector<std::string> pending;
    std::string lost;
    MatchTracker tracker;
    int wantGun = -1;

    for (bool running = true; running;) {
        double start = nowSeconds();
        float dt = float(std::min(0.05, start - last));
        last = start;
        for (int k : t.poll()) {
            if (isQuit(k)) running = false;
            else if (k == KEY_TAB) scores = !scores;
            else if (int g = gunKey(k, findPlayer(w, myId)); g >= 0) wantGun = g;
        }

        netPump(conn);
        std::string line;
        while (netLine(conn, line)) {
            if (line == "E") { w.applySnapshot(pending); pending.clear(); }
            else pending.push_back(line);
        }
        if (conn.closed) { lost = "Lost connection to the host."; break; }

        const Player* me = findPlayer(w, myId);
        Input in = readInput(t);
        prof.pending.playSeconds += dt;
        tracker.update(w, myId, prof);
        if (me) {
            if (!haveAngle || (me->alive && !wasAlive)) myA = me->a;  // take the server's facing on (re)spawn
            haveAngle = true;
            wasAlive = me->alive;
            if (me->alive) myA = wrapAngle(myA + in.turn * dt * 2.4f);
        }
        char buf[96];
        std::snprintf(buf, sizeof buf, "IN %.2f %.2f %.4f %d %d\n", in.move, in.strafe, myA, int(in.fire), wantGun);
        wantGun = -1;
        conn.out += buf;
        netPump(conn);

        fitCanvas(t, c, kHud);
        std::vector<TextSpan> spans;
        std::vector<std::string> hud;
        if (me) {
            int viewId = viewTarget(w, myId);
            View v{viewId, viewId == myId ? myA : w.players[size_t(viewId)].a, true, true};
            renderWorld(c, w, v);
            hud = combatHud(w, myId, "Connected to " + host + ":" + std::to_string(port));
            combatOverlay(w, myId, scores, c, spans);
        } else {
            for (auto& p : c.px) p = {20, 8, 6};
            center(spans, c, c.h / 4, " Waiting for the host... ", WHITE);
        }
        t.present(c, spans, hud);
        frameWait(start);
    }
    t.setGameKeys(false);
    netClose(conn);
    prof.save();
    if (!lost.empty()) ms.tell(lost);
    return Next::Menu;
}

// ---------------------------------------------------------------------------
// Explore Space
// ---------------------------------------------------------------------------
Next runSpace(Terminal& t, Profile& prof) {
    Space s;
    t.setGameKeys(true);
    Canvas c;
    double last = nowSeconds();
    Next result = Next::Menu;
    for (bool running = true; running;) {
        double start = nowSeconds();
        float dt = float(std::min(0.05, start - last));
        last = start;
        for (int k : t.poll()) if (isQuit(k)) running = false;
        SpaceInput in;
        in.thrust = float(t.held('w') - t.held('s'));
        in.yaw = float((t.held('d') || t.held(KEY_RIGHT)) - (t.held('a') || t.held(KEY_LEFT)));
        in.pitch = float(t.held(KEY_UP) - t.held(KEY_DOWN));
        in.brake = t.held(' ');
        s.update(dt, in);
        prof.pending.playSeconds += dt;
        for (auto& n : s.foundNames()) prof.pending.planets.insert(n);
        if (s.landed) { result = Next::ToMars; break; }

        fitCanvas(t, c, kHud);
        std::vector<TextSpan> spans;
        s.render(c, spans, true);
        char buf[160];
        std::snprintf(buf, sizeof buf, " Speed %s%.0f%s u/s   Nearest %s%s%s   Discovered %s%d/%d", fg(WHITE).c_str(), s.speed(),
                      fg(DIM).c_str(), fg(WHITE).c_str(), s.nearestInfo().c_str(), fg(DIM).c_str(), fg(GOLD).c_str(), s.found(),
                      s.total());
        std::vector<std::string> hud = {
            fg(GOLD) + " Explore Space" + fg(DIM) + "  |" + buf,
            " " + (s.messageT > 0 ? fg(GOLD) + s.message : std::string()),
            fg(DIM) + " W/S thrust  A/D ←→ turn  ↑↓ pitch  Space brake  Q menu",
            fg(DIM) + " Fly into Mars to land. Something strange glows far away...",
        };
        t.present(c, spans, hud);
        frameWait(start);
    }
    t.setGameKeys(false);
    prof.save();
    return result;
}

}  // namespace

namespace {

std::string playTime(double s) {
    int m = int(s / 60);
    char b[32];
    std::snprintf(b, sizeof b, "%dh %02dm", m / 60, m % 60);
    return b;
}

// Log in, create an account, or play as a guest. Returns false to quit.
bool welcome(MenuScreen& ms, Profile& prof) {
    for (;;) {
        int c = ms.choose("Welcome to Mars", {"Log in", "Create account", "Play as guest", "Quit"});
        if (c < 0 || c == 3) return false;
        if (c == 2) { prof.name = "Guest"; prof.guest = true; return true; }
        std::string name, pw, pw2, err;
        if (!ms.ask(c == 0 ? "Account name" : "Pick an account name (3-12 letters, numbers, _ -)", name)) continue;
        if (!ms.ask("Password", pw, true)) continue;
        if (c == 0) {
            if (!prof.store.login(name, pw, err)) { ms.tell(err); continue; }
        } else {
            if (!ms.ask("Type the password again", pw2, true)) continue;
            if (pw != pw2) { ms.tell("The passwords did not match."); continue; }
            if (!prof.store.create(name, pw, err)) { ms.tell(err); continue; }
            ms.tell("Account created. Welcome, " + name + "!");
        }
        prof.name = prof.store.canonicalName(name);
        prof.guest = false;
        prof.pending = Stats();
        return true;
    }
}

// Returns false when the player logged out (or deleted the account).
bool accountMenu(MenuScreen& ms, Profile& prof) {
    if (prof.guest) {
        int c = ms.choose("Playing as a guest - nothing is saved", {"Log in or create an account", "Back"});
        return c != 0;
    }
    for (;;) {
        int c = ms.choose("Account: " + prof.name, {"My stats", "Change password", "Log out", "Delete account", "Back"});
        if (c < 0 || c == 4) return true;
        std::string err;
        if (c == 0) {
            prof.save();
            const Account* a = prof.store.get(prof.name);
            if (!a) { ms.tell("Could not read your account."); continue; }
            const Stats& s = a->stats;
            char kd[32];
            std::snprintf(kd, sizeof kd, "%.2f", s.deaths ? double(s.kills) / double(s.deaths) : double(s.kills));
            ms.show({"Stats for " + a->name,
                     "",
                     "Matches played    " + std::to_string(s.matches),
                     "Matches won       " + std::to_string(s.wins),
                     "Kills             " + std::to_string(s.kills),
                     "Deaths            " + std::to_string(s.deaths),
                     "Kill/death ratio  " + std::string(kd),
                     "Landmarks found   " + std::to_string(s.landmarks.size()) + " / 8",
                     "Worlds visited    " + std::to_string(s.planets.size()) + " / 7",
                     "Time played       " + playTime(s.playSeconds)});
        } else if (c == 1) {
            std::string oldPw, newPw, again;
            if (!ms.ask("Current password", oldPw, true) || !ms.ask("New password", newPw, true) ||
                !ms.ask("New password again", again, true))
                continue;
            if (newPw != again) { ms.tell("The new passwords did not match."); continue; }
            ms.tell(prof.store.changePassword(prof.name, oldPw, newPw, err) ? "Password changed." : err);
        } else if (c == 2) {
            prof.save();
            return false;
        } else if (c == 3) {
            std::string pw;
            if (!ms.ask("Type your password to delete " + prof.name + " for good", pw, true)) continue;
            if (!prof.store.remove(prof.name, pw, err)) { ms.tell(err); continue; }
            prof.pending = Stats();
            ms.tell("Account deleted.");
            return false;
        }
    }
}

}  // namespace

int runGame(const std::string& ownerAccount) {
    Terminal t;
    if (!t.ok()) {
        std::fprintf(stderr, "Martian Seas needs an interactive terminal.\n");
        return 1;
    }
    Space bg;
    MenuScreen ms(t, bg);
    AccountStore store;
    Profile prof(store);
    prof.ownerAccount = ownerAccount;
    std::string host = "127.0.0.1";
    std::string portStr = std::to_string(kDefaultPort);
    const std::vector<std::string> modes = {"Free For All", "Team Deathmatch", "Last Man Standing"};

    if (!welcome(ms, prof)) return 0;
    Next next = Next::Menu;
    for (;;) {
        if (next == Next::ToSpace) { next = runSpace(t, prof); continue; }
        if (next == Next::ToMars) { next = runLocal(t, Mode::Explore, prof, -1, "Touchdown on Mars!"); continue; }
        if (next == Next::Quit) return 0;

        std::string who = prof.guest ? "Account (guest)" : "Account (" + prof.name + ")";
        int top = ms.choose("Main menu", {"Singleplayer (bots)", "Multiplayer", "Explore Mars", "Explore Space", who, "Quit"});
        switch (top) {
            case 0: {
                int m = ms.choose("Singleplayer - pick a mode", modes);
                if (m >= 0) next = runLocal(t, Mode(m), prof, -1, "");
                break;
            }
            case 1: {
                int how = ms.choose("Multiplayer", {"Host a game (bots fill empty slots)", "Join a game"});
                if (how < 0) break;
                if (prof.guest) {  // guests pick a name for the match; accounts use their own
                    std::string n = prof.name;
                    if (!ms.ask("Your name in this game", n)) break;
                    prof.name = sanitizeName(n);
                }
                if (how == 0) {
                    int m = ms.choose("Host - pick a mode", modes);
                    if (m < 0 || !ms.ask("Port", portStr)) break;
                    next = runLocal(t, Mode(m), prof, std::atoi(portStr.c_str()), "");
                } else {
                    if (!ms.ask("Host address", host) || !ms.ask("Port", portStr)) break;
                    next = runJoin(t, bg, host, std::atoi(portStr.c_str()), prof);
                }
                break;
            }
            case 2: next = runLocal(t, Mode::Explore, prof, -1, ""); break;
            case 3: next = runSpace(t, prof); break;
            case 4:
                if (!accountMenu(ms, prof) && !welcome(ms, prof)) return 0;
                break;
            default: prof.save(); return 0;
        }
    }
}
