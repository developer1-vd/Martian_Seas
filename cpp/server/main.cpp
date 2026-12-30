// martian_seas_server: a match server with no window, for running official
// games on a server (see server/README.md). It runs one match after another in
// one mode, fills empty places with bots, and speaks the same protocol as a
// player hosting a game (app.cpp), so the normal game joins it with
// "Join a game". Nobody plays on it, so nobody can cheat as the host; the
// anti-cheat (world.cpp, and the message limits below) covers every player.
//
//   martian_seas_server --mode ffa --port 47100 [--name "Official FFA"] [--site N]
//
// Modes: ffa, tdm, lms, gungame, hill, survival. Bans: "name:<name>" and
// "ip:<address>" lines in bans.txt in the data folder (read at every join).
// Reports and anti-cheat removals are written to reports.txt there and to the log.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#if defined(_WIN32)
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

#include "accounts.hpp"
#include "body.hpp"
#include "censor.hpp"
#include "emotes.hpp"
#include "net.hpp"
#include "world.hpp"

#ifndef MARTIAN_SEAS_VERSION
#define MARTIAN_SEAS_VERSION "dev"
#endif
static const char* const kGameVersion = MARTIAN_SEAS_VERSION;

namespace {

volatile std::sig_atomic_t gStop = 0;
void onSignal(int) { gStop = 1; }

double now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void logLine(const std::string& s) {
    char when[32];
    std::time_t t = std::time(nullptr);
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::gmtime(&t));
    std::printf("%s  %s\n", when, s.c_str());
    std::fflush(stdout);
}

std::string lower(std::string s) {
    for (auto& ch : s) ch = char(std::tolower((unsigned char)ch));
    return s;
}

// The same rules as the game's (app.cpp sanitizeName, cleanChat).
std::string cleanName(const std::string& in) {
    std::string out;
    for (char ch : in) {
        if (out.size() >= 12) break;
        if (ch == ' ') out += '_';
        else if (ch > 32 && ch < 127) out += ch;
    }
    if (!out.empty() && !nameAllowed(out)) return "Player";
    return out.empty() ? "Player" : out;
}

std::string cleanChat(const std::string& in) {
    std::string out;
    int letters = 0;
    for (size_t i = 0; i < in.size() && letters < 100; ++i) {
        unsigned char c = (unsigned char)in[i];
        if (c < 32 || c == 127) continue;
        if ((c & 0xC0) != 0x80) ++letters;
        out += char(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out[0] == ' ') out.erase(0, 1);
    return out;
}

bool banned(const std::string& name, const std::string& addr) {
    std::ifstream in(dataDir() + "/bans.txt");
    std::string line, n = "name:" + lower(name), ip = "ip:" + addr;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == n || (!addr.empty() && (line == ip || line.rfind(ip + " ", 0) == 0))) return true;
    }
    return false;
}

void writeReport(const std::string& from, const std::string& who, const std::string& why, const std::deque<std::string>& chat) {
    makeDirs(dataDir());
    std::ofstream out(dataDir() + "/reports.txt", std::ios::app);
    char when[32];
    std::time_t t = std::time(nullptr);
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::gmtime(&t));
    out << "=== " << when << " UTC  " << from << " reported " << who << ": " << why << "\n";
    for (auto& l : chat) out << "    " << l << "\n";
    logLine(from + " reported " + who + ": " + why);
}

struct Remote {
    Conn conn;
    Input input;
    std::string addr, version;
    std::deque<double> said;
    std::string lastSaid;
    double lastSaidAt = 0, closeAt = 0;
    double budget = 800, voxBudget = 50, budgetAt = 0, dropSince = 0;
    int dropped = 0;
    int modelsSent = 0;
};

const char* kReasons[] = {"Cheating", "Abusive chat", "Abusive voice", "Offensive name", "Spam"};

struct ModeName { const char* arg; Mode mode; const char* label; };
const ModeName kModes[] = {
    {"ffa", Mode::FFA, "Free For All"},   {"tdm", Mode::TDM, "Team Deathmatch"}, {"lms", Mode::LMS, "Last Man Standing"},
    {"gungame", Mode::GunGame, "Gun Game"}, {"hill", Mode::Hill, "King of the Hill"}, {"survival", Mode::Survival, "Survival"},
};

}  // namespace

int main(int argc, char** argv) {
    std::string modeArg = "ffa", name;
    int port = 47100, site = -1;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--mode") modeArg = lower(next());
        else if (a == "--port") port = std::atoi(next().c_str());
        else if (a == "--name") name = next();
        else if (a == "--site") site = std::atoi(next().c_str());
        else if (a == "--version") { std::printf("%s\n", kGameVersion); return 0; }
        else {
            std::fprintf(stderr, "usage: %s [--mode ffa|tdm|lms|gungame|hill|survival] [--port 47100] [--name text] [--site N]\n", argv[0]);
            return 2;
        }
    }
    const ModeName* mode = nullptr;
    for (auto& m : kModes) if (modeArg == m.arg) mode = &m;
    if (!mode) { std::fprintf(stderr, "unknown mode: %s\n", modeArg.c_str()); return 2; }
    if (name.empty()) name = std::string("Official ") + mode->label;
    for (auto& ch : name) if (ch == '\n' || ch == '\r') ch = ' ';

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#if !defined(_WIN32)
    std::signal(SIGPIPE, SIG_IGN);
#endif

    std::string err;
    int lfd = netListen(port, err);
    if (lfd < 0) { std::fprintf(stderr, "can't listen on port %d: %s\n", port, err.c_str()); return 1; }

    std::seed_seq seeds{std::random_device{}(), unsigned(std::time(nullptr)), unsigned(getpid()),
                        unsigned(std::chrono::steady_clock::now().time_since_epoch().count())};
    std::mt19937 rng(seeds);
    World w;
    uint32_t seed = rng() & 0x7fffffff;
    if (site < 0) site = int(rng() % 14);  // the free places on Mars (the shop's city maps are 14 and up)
    w.generate(seed, mode->mode, site);
    w.setupPlayers(w.siteName);
    w.players[0].human = false;  // nobody plays here: the host's place is a bot too
    w.players[0].name = "Ares";
    logLine(std::string("Martian Seas ") + kGameVersion + " server \"" + name + "\": " + mode->label + " at " + w.siteName +
            ", port " + std::to_string(port));

    std::vector<Remote> remotes;
    std::deque<std::string> chatLog;
    auto broadcast = [&](const std::string& line, int except) {
        for (auto& r : remotes)
            if (r.conn.playerId >= 0 && r.conn.playerId != except && r.closeAt == 0) r.conn.out += line;
    };
    ModelInbox modelInbox;  // custom models players send (kept in the data folder's models)
    auto nameOf = [&](int id) { return id >= 0 && size_t(id) < w.players.size() ? w.players[size_t(id)].name : std::string("?"); };
    auto notice = [&](const std::string& code, const std::string& who) { broadcast("SYS " + code + " " + who + "\n", -1); };
    auto cheatKick = [&](Remote& r, const std::string& why) {
        if (r.closeAt > 0) return;
        std::string who = r.conn.playerId >= 0 ? nameOf(r.conn.playerId) : r.addr;
        r.conn.out += "CHEAT\n";
        r.closeAt = now() + 0.5;
        if (r.conn.playerId >= 0) w.humanLeave(r.conn.playerId);
        r.conn.playerId = -1;
        notice("cheat", who);
        std::deque<std::string> ctx = chatLog;
        ctx.push_back("[anti-cheat] " + why + " (" + r.addr + ")");
        writeReport("anti-cheat", who, "Cheating", ctx);
    };

    const double kStep = 1.0 / 60;
    double next = now(), lastSnap = 0, lastStatus = now();
    std::vector<Input> inputs;
    while (!gStop) {
        // --- network
        std::string addr;
        for (int fd; (fd = netAccept(lfd, &addr)) >= 0;) {
            Remote r;
            r.conn.fd = fd;
            r.addr = addr;
            remotes.push_back(r);
        }
        for (auto& r : remotes) {
            netPump(r.conn);
            double t = now();
            if (r.closeAt > 0) {
                r.conn.in.clear();
                if (t > r.closeAt) r.conn.closed = true;
            }
            double gap = r.budgetAt > 0 ? t - r.budgetAt : 0;
            r.budgetAt = t;
            r.budget = std::min(800.0, r.budget + 400 * gap);
            r.voxBudget = std::min(50.0, r.voxBudget + 30 * gap);
            if (t - r.dropSince > 10) { r.dropSince = t; r.dropped = 0; }
            std::string line;
            while (netLine(r.conn, line)) {
                if (r.closeAt > 0) break;
                if (r.budget < 1) {
                    if (++r.dropped > 1500) cheatKick(r, "flooding the game with messages");
                    continue;
                }
                r.budget -= 1;
                if (line == "INFO") {  // for the game's list of servers: answer and hang up
                    int people = int(std::count_if(remotes.begin(), remotes.end(), [](const Remote& x) { return x.conn.playerId >= 0; }));
                    r.conn.out += std::string("INFO ") + kGameVersion + " " + std::to_string(int(w.mode)) + " " + std::to_string(people) + " " +
                                  std::to_string(World::kMaxPlayers) + " " + std::to_string(w.site) + " " + name + "\n";
                    r.closeAt = t + 0.5;
                } else if (line.rfind("VER ", 0) == 0) {
                    r.version = line.substr(4, 20);
                } else if (line.rfind("JOIN ", 0) == 0 && r.conn.playerId < 0) {
                    if (r.version != kGameVersion) {
                        r.conn.out += std::string("OLD ") + kGameVersion + "\n";
                        r.closeAt = t + 0.5;
                        continue;
                    }
                    std::string who = cleanName(line.substr(5));
                    if (banned(who, r.addr)) { r.conn.out += "BANNED\n"; r.closeAt = t + 0.5; continue; }
                    int id = w.humanJoin(who);
                    if (id < 0) { r.conn.out += "FULL\n"; r.closeAt = t + 0.5; continue; }
                    r.conn.playerId = id;
                    r.conn.out += "HELLO " + std::to_string(id) + " " + std::to_string(w.seed) + " " + std::to_string(int(w.mode)) + " " +
                                  std::to_string(w.site) + " " + std::to_string(w.lat) + " " + std::to_string(w.lon) + " " +
                                  std::to_string(w.globe.style) + " " + std::to_string(w.globe.seed) + " " + w.globe.name + "\n";
                    logLine(who + " joined from " + r.addr);
                } else if (line.rfind("IN ", 0) == 0 && r.conn.playerId >= 0) {
                    std::istringstream is(line.substr(3));
                    int f = 0, g = -1, up = 0, down = 0, glide = 0, use = 0, helper = 0, mel = 0, gren = 0, swp = 0, emo = 0, upg = 0;
                    float pitch = 0;
                    is >> r.input.move >> r.input.strafe >> r.input.angle >> f >> g >> pitch >> up >> down >> glide >> use >> helper;
                    int insp = 0;
                    is >> mel >> gren >> swp >> emo >> upg >> insp;
                    if (upg == 1) r.input.upgrade = true;
                    if (insp == 1) r.input.inspect = true;
                    if (emo > 0 && emo <= kMaxEmotes) r.input.emote = emo;
                    if (swp == 1) r.input.swap = true;
                    if (mel == 1) r.input.melee = true;
                    if (gren == 1) r.input.grenade = true;
                    r.input.fire = f != 0;
                    r.input.pitch = pitch;
                    r.input.up = up;
                    r.input.down = down;
                    if (glide) r.input.glide = true;
                    if (use) r.input.use = true;
                    if (helper) r.input.helper = true;
                    if (g >= 0) r.input.gun = g;
                    r.input.useAngle = true;
                } else if (line.rfind("KIT ", 0) == 0 && r.conn.playerId >= 0) {
                    std::istringstream is(line.substr(4));
                    int suit = 0, gun = -1, hidden = 0, sec = -1, skin = 0;
                    is >> suit >> gun >> hidden >> sec >> skin;
                    std::string rg, rs, rk;
                    is >> rg >> rs >> rk;
                    for (auto* x : {&rg, &rs, &rk}) if (*x == "-") x->clear();
                    w.setCustom(r.conn.playerId, rg, rs, rk);
                    w.setKit(r.conn.playerId, suit, gun, hidden, sec, skin);
                } else if (line.rfind("EMOTES ", 0) == 0 && r.conn.playerId >= 0) {  // the emotes they made
                    std::istringstream is(line.substr(7));
                    std::vector<std::string> list;
                    for (std::string e; list.size() < size_t(kMaxEmotes) && is >> e;) list.push_back(e == "-" ? "" : e);
                    w.setEmotes(r.conn.playerId, list);
                    askAssets(r.conn.out, list);
                } else if (line.rfind("BODY ", 0) == 0 && r.conn.playerId >= 0) {  // their custom body; fetch its model once
                    w.setBody(r.conn.playerId, line.substr(5));
                    askAssets(r.conn.out, {line.substr(5)});
                } else if (line.rfind("GUNS ", 0) == 0 && r.conn.playerId >= 0) {  // their gun looks, and the models and clips they use
                    std::istringstream is(line.substr(5));
                    std::vector<std::string> list;
                    for (std::string g; list.size() < size_t(kMaxGunLooks) && is >> g;) list.push_back(g);
                    w.setGunLooks(r.conn.playerId, list);
                    askAssets(r.conn.out, list);
                } else if (line.rfind("MFILE ", 0) == 0 && r.conn.playerId >= 0) {
                    std::string done;
                    if (modelInbox.add(line, done)) logLine("got model " + done + " from " + nameOf(r.conn.playerId));
                } else if (line.rfind("MGET ", 0) == 0 && r.conn.playerId >= 0) {  // pass a model on
                    if (r.modelsSent++ < 24)
                        for (auto& c : modelChunks(line.substr(5))) r.conn.out += c + "\n";
                } else if (line.rfind("SAY ", 0) == 0 && r.conn.playerId >= 0) {
                    std::string text = cleanChat(line.substr(4));
                    while (!r.said.empty() && t - r.said.front() > 10) r.said.pop_front();
                    if (text.empty()) continue;
                    if (r.said.size() >= 5 || (text == r.lastSaid && t - r.lastSaidAt < 4)) { r.conn.out += "SYS slow\n"; continue; }
                    r.said.push_back(t);
                    r.lastSaid = text;
                    r.lastSaidAt = t;
                    std::string clean = censorText(text);
                    chatLog.push_back(nameOf(r.conn.playerId) + ": " + clean);
                    while (chatLog.size() > 30) chatLog.pop_front();
                    broadcast("CHAT " + std::to_string(r.conn.playerId) + " " + clean + "\n", -1);
                } else if (line.rfind("VOX ", 0) == 0 && r.conn.playerId >= 0) {
                    if (r.voxBudget < 1) { ++r.dropped; continue; }
                    r.voxBudget -= 1;
                    std::string pk = line.substr(4);
                    if (pk.size() > 1200) continue;
                    broadcast("VOX " + std::to_string(r.conn.playerId) + " " + pk + "\n", r.conn.playerId);
                } else if (line.rfind("REPORT ", 0) == 0 && r.conn.playerId >= 0) {
                    std::istringstream is(line.substr(7));
                    int target = -1, reason = 0;
                    is >> target >> reason;
                    if (target >= 0 && size_t(target) < w.players.size() && w.players[size_t(target)].human)
                        writeReport(nameOf(r.conn.playerId), nameOf(target), kReasons[std::clamp(reason, 0, 4)], chatLog);
                }
            }
            if (r.conn.closed) {
                if (r.conn.playerId >= 0) {
                    logLine(nameOf(r.conn.playerId) + " left");
                    w.humanLeave(r.conn.playerId);
                }
                netClose(r.conn);
            }
        }
        remotes.erase(std::remove_if(remotes.begin(), remotes.end(), [](const Remote& r) { return r.conn.fd < 0; }), remotes.end());

        // --- the match: fixed steps of 1/60 s, caught up if we fell behind (not more than 5 at once)
        double t = now();
        int steps = 0;
        while (t >= next && steps < 5) {
            inputs.assign(w.players.size(), Input());
            for (auto& r : remotes)
                if (r.conn.playerId >= 0) {
                    inputs[size_t(r.conn.playerId)] = r.input;
                    r.input.gun = -1;
                    r.input.glide = r.input.use = r.input.helper = r.input.melee = r.input.grenade = r.input.swap = false;
                    r.input.emote = 0;
                    r.input.upgrade = false;
                    r.input.inspect = false;
                }
            w.step(float(kStep), inputs);
            for (int id : w.cheaters)
                for (auto& r : remotes)
                    if (r.conn.playerId == id) cheatKick(r, "aimbot: snapped dead onto targets again and again");
            w.cheaters.clear();
            next += kStep;
            ++steps;
        }
        if (t - next > 1) next = t;  // a long stall: don't try to catch up

        if (t - lastSnap > 1.0 / 30) {
            lastSnap = t;
            std::string snap = w.snapshot();
            for (auto& r : remotes) {
                if (r.conn.playerId < 0 || r.closeAt > 0) continue;
                r.conn.out += snap;
                netPump(r.conn);
            }
        }
        if (t - lastStatus > 300) {
            lastStatus = t;
            int people = int(std::count_if(remotes.begin(), remotes.end(), [](const Remote& x) { return x.conn.playerId >= 0; }));
            logLine("players: " + std::to_string(people));
        }
        double wait = next - now();
        if (wait > 0) std::this_thread::sleep_for(std::chrono::duration<double>(std::min(wait, 0.01)));
    }
    for (auto& r : remotes) { r.conn.out += "KICK\n"; netPump(r.conn); netClose(r.conn); }
    logLine("stopped");
    return 0;
}
