#include "i18n.hpp"
#include "accounts.hpp"
#include "censor.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <random>
#include <sys/stat.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <direct.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

// A gun look or a clip from a file or the server: kept if it is short enough
// and there is room ("-" alone means none).
void addAccountItem(std::vector<std::string>& list, const std::string& item, bool gun) {
    if (item.empty() || item.find_first_of(" \t\n") != std::string::npos) return;
    if (gun ? (item.size() > kMaxGunLookText || list.size() >= size_t(kMaxGunLooks)) : (item.size() > kMaxAnimText || list.size() >= size_t(kMaxAnims))) return;
    list.push_back(item);
}

// ---------------------------------------------------------------------------
// SHA-256
// ---------------------------------------------------------------------------
namespace {
const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::vector<uint8_t> m(data, data + len);
    uint64_t bits = uint64_t(len) * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(uint8_t(bits >> (i * 8)));
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(m[off + i * 4]) << 24 | uint32_t(m[off + i * 4 + 1]) << 16 | uint32_t(m[off + i * 4 + 2]) << 8 |
                   uint32_t(m[off + i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j) out[i * 4 + j] = uint8_t(h[i] >> (24 - j * 8));
}

std::string hex(const uint8_t* d, size_t n) {
    static const char* x = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += x[d[i] >> 4]; s += x[d[i] & 15]; }
    return s;
}

// Salted and stretched, so a stolen accounts file is slow to crack.
std::string hashPassword(const std::string& salt, const std::string& password) {
    uint8_t buf[32];
    std::string first = salt + ":" + password;
    sha256(reinterpret_cast<const uint8_t*>(first.data()), first.size(), buf);
    for (int i = 0; i < 20000; ++i) {
        std::string next(reinterpret_cast<char*>(buf), 32);
        next += salt;
        sha256(reinterpret_cast<const uint8_t*>(next.data()), next.size(), buf);
    }
    return hex(buf, 32);
}

std::string newSalt() {
    uint8_t b[16] = {};
#if defined(_WIN32)
    std::random_device rd;  // the system's secure generator on Windows
    for (auto& x : b) x = uint8_t(rd());
#else
    if (FILE* f = std::fopen("/dev/urandom", "rb")) {
        if (std::fread(b, 1, sizeof b, f) != sizeof b) std::memset(b, 0, sizeof b);
        std::fclose(f);
    }
#endif
    return hex(b, sizeof b);
}

// Compare without stopping at the first difference.
bool sameHash(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= unsigned(a[i] ^ b[i]);
    return diff == 0;
}

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

std::string joinSet(const std::set<std::string>& s) {
    std::string out;
    for (auto& v : s) { if (!out.empty()) out += ','; out += v; }
    return out;
}

std::set<std::string> splitSet(const std::string& s) {
    std::set<std::string> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) if (!item.empty()) out.insert(item);
    return out;
}
}  // namespace

// mkdir -p
void makeDirs(const std::string& dir) {
    for (size_t i = 1; i <= dir.size(); ++i)
        if (i == dir.size() || dir[i] == '/' || dir[i] == '\\') {
#if defined(_WIN32)
            _mkdir(dir.substr(0, i).c_str());
#else
            mkdir(dir.substr(0, i).c_str(), 0700);
#endif
        }
}

// Holds an exclusive lock on the accounts folder while a change is made.
class FileLock {
public:
    explicit FileLock(const std::string& dir) {
        makeDirs(dir);
#if defined(_WIN32)
        h_ = CreateFileA((dir + "/accounts.lock").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h_ != INVALID_HANDLE_VALUE) {
            OVERLAPPED o{};
            LockFileEx(h_, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &o);
        }
#else
        fd_ = open((dir + "/accounts.lock").c_str(), O_CREAT | O_RDWR, 0600);
        if (fd_ >= 0) flock(fd_, LOCK_EX);
#endif
    }
    ~FileLock() {
#if defined(_WIN32)
        if (h_ != INVALID_HANDLE_VALUE) {
            OVERLAPPED o{};
            UnlockFileEx(h_, 0, 1, 0, &o);
            CloseHandle(h_);
        }
#else
        if (fd_ >= 0) { flock(fd_, LOCK_UN); close(fd_); }
#endif
    }
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;

private:
#if defined(_WIN32)
    HANDLE h_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};

std::string sha256Hex(const std::string& data) {
    uint8_t out[32];
    sha256(reinterpret_cast<const uint8_t*>(data.data()), data.size(), out);
    return hex(out, 32);
}

bool passwordMatches(const Account& a, const std::string& password) {
    return !a.hash.empty() && sameHash(a.hash, hashPassword(a.salt, password));
}

void setPassword(Account& a, const std::string& password) {
    a.salt = newSalt();
    a.hash = hashPassword(a.salt, password);
}

std::string randomHex(int bytes) {
    std::string s;
    while (int(s.size()) < bytes * 2) s += newSalt();
    return s.substr(0, size_t(bytes) * 2);
}

void mergeStatsMax(Stats& into, const Stats& from) {
    into.kills = std::max(into.kills, from.kills);
    into.deaths = std::max(into.deaths, from.deaths);
    into.matches = std::max(into.matches, from.matches);
    into.wins = std::max(into.wins, from.wins);
    into.playSeconds = std::max(into.playSeconds, from.playSeconds);
    into.landmarks.insert(from.landmarks.begin(), from.landmarks.end());
    into.planets.insert(from.planets.begin(), from.planets.end());
    into.coins = std::max(into.coins, from.coins);
    into.spent = std::max(into.spent, from.spent);
    into.owned.insert(from.owned.begin(), from.owned.end());
    if (into.skin.empty()) into.skin = from.skin;
    if (into.weapon.empty()) into.weapon = from.weapon;
    if (into.hidden < 0) into.hidden = from.hidden;
    into.gems = std::max(into.gems, from.gems);
    into.gemsSpent = std::max(into.gemsSpent, from.gemsSpent);
    into.rentals.insert(from.rentals.begin(), from.rentals.end());
    if (into.secondary.empty()) into.secondary = from.secondary;
    if (into.gunskin.empty()) into.gunskin = from.gunskin;
    into.dailyDay = std::max(into.dailyDay, from.dailyDay);
    into.dailyStreak = std::max(into.dailyStreak, from.dailyStreak);
    if (into.shields < 0) into.shields = from.shields;
    if (into.flags < 0) into.flags = from.flags;
    if (into.emotes.empty()) into.emotes = from.emotes;
    if (into.body.empty()) into.body = from.body;
    if (into.guns.empty()) into.guns = from.guns;
    if (into.anims.empty()) into.anims = from.anims;
}

// ---------------------------------------------------------------------------
// Export files
// ---------------------------------------------------------------------------
namespace {
const char* kFileMagic = "martian-seas-account\t1";
bool plainField(const std::string& s) { return s.find_first_of("\t\r\n") == std::string::npos; }
}  // namespace

std::string writeAccountFile(const AccountFile& f) {
    const Account& a = f.account;
    char nums[160];
    std::snprintf(nums, sizeof nums, "%ld\t%ld\t%ld\t%ld\t%.0f", a.stats.kills, a.stats.deaths, a.stats.matches, a.stats.wins,
                  a.stats.playSeconds);
    std::string out = std::string(kFileMagic) + "\n";
    out += "# A Martian Seas account. Import it from the game's account menu on another computer.\n";
    out += "id\t" + f.id + "\n";
    out += "source\t" + f.source + "\n";
    out += "name\t" + a.name + "\n";
    if (!a.hash.empty()) out += "password\t" + a.salt + "\t" + a.hash + "\n";
    out += std::string("stats\t") + nums + "\n";
    out += "landmarks\t" + joinSet(a.stats.landmarks) + "\n";
    out += "planets\t" + joinSet(a.stats.planets) + "\n";
    out += "shop\t" + std::to_string(a.stats.coins) + "\t" + std::to_string(a.stats.spent) + "\t" + a.stats.skin + "\t" + a.stats.weapon + "\t" +
           std::to_string(a.stats.hidden) + "\n";
    out += "owned\t" + joinSet(a.stats.owned) + "\n";
    out += "gems\t" + std::to_string(a.stats.gems) + "\t" + std::to_string(a.stats.gemsSpent) + "\t" + a.stats.secondary + "\t" +
           a.stats.gunskin + "\t" + std::to_string(a.stats.dailyDay) + "\t" + std::to_string(a.stats.dailyStreak) + "\t" +
           std::to_string(a.stats.shields) + "\t" + std::to_string(a.stats.flags) + "\n";
    out += "rentals\t" + joinSet(a.stats.rentals) + "\n";
    if (!a.stats.body.empty()) out += "body\t" + a.stats.body + "\n";
    if (!a.stats.emotes.empty()) {
        out += "emotes";
        for (auto& e : a.stats.emotes) out += "\t" + (e.empty() ? std::string("-") : e);
        out += "\n";
    }
    for (auto [tag, list] : {std::pair<const char*, const std::vector<std::string>*>{"guns", &a.stats.guns}, {"anims", &a.stats.anims}}) {
        if (list->empty()) continue;
        out += tag;
        for (auto& e : *list) out += "\t" + e;
        out += "\n";
    }
    return out;
}

bool readAccountFile(const std::string& text, AccountFile& out, std::string& err) {
    out = AccountFile();
    std::stringstream in(text);
    std::string line;
    bool magic = false, haveStats = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (!magic) {
            if (line != kFileMagic) break;
            magic = true;
            continue;
        }
        std::vector<std::string> f;
        std::stringstream ss(line);
        std::string field;
        while (std::getline(ss, field, '\t')) f.push_back(field);
        if (f.empty()) continue;
        f.resize(10);
        Account& a = out.account;
        if (f[0] == "id") out.id = f[1];
        else if (f[0] == "source") out.source = f[1];
        else if (f[0] == "name") a.name = f[1];
        else if (f[0] == "password") { a.salt = f[1]; a.hash = f[2]; }
        else if (f[0] == "stats") {
            a.stats.kills = std::max(0L, std::atol(f[1].c_str()));
            a.stats.deaths = std::max(0L, std::atol(f[2].c_str()));
            a.stats.matches = std::max(0L, std::atol(f[3].c_str()));
            a.stats.wins = std::max(0L, std::atol(f[4].c_str()));
            a.stats.playSeconds = std::max(0.0, std::atof(f[5].c_str()));
            haveStats = true;
        } else if (f[0] == "landmarks") a.stats.landmarks = splitSet(f[1]);
        else if (f[0] == "planets") a.stats.planets = splitSet(f[1]);
        else if (f[0] == "shop") {
            a.stats.coins = std::max(0L, std::atol(f[1].c_str()));
            a.stats.spent = std::clamp(std::atol(f[2].c_str()), 0L, a.stats.coins);
            a.stats.skin = f[3];
            a.stats.weapon = f[4];
            a.stats.hidden = f[5].empty() ? -1 : std::atol(f[5].c_str());
        } else if (f[0] == "owned") a.stats.owned = splitSet(f[1]);
        else if (f[0] == "rentals") a.stats.rentals = splitSet(f[1]);
        else if (f[0] == "body") a.stats.body = f[1].size() <= 260 ? f[1] : "";
        else if (f[0] == "emotes") {
            a.stats.emotes.clear();
            for (size_t i = 1; i < f.size() && i <= 8; ++i) a.stats.emotes.push_back(f[i].empty() ? "-" : f[i]);
        } else if (f[0] == "guns" || f[0] == "anims") {
            auto& list = f[0] == "guns" ? a.stats.guns : a.stats.anims;
            list.clear();
            for (size_t i = 1; i < f.size(); ++i) addAccountItem(list, f[i], f[0] == "guns");
        }
        else if (f[0] == "gems") {
            a.stats.gems = std::max(0L, std::atol(f[1].c_str()));
            a.stats.gemsSpent = std::clamp(std::atol(f[2].c_str()), 0L, a.stats.gems);
            a.stats.secondary = f[3];
            a.stats.gunskin = f[4];
            a.stats.dailyDay = f[5].empty() ? -1 : std::atol(f[5].c_str());
            a.stats.dailyStreak = f[6].empty() ? -1 : std::atol(f[6].c_str());
            a.stats.shields = f[7].empty() ? -1 : std::atol(f[7].c_str());
            a.stats.flags = f.size() > 8 && !f[8].empty() ? std::atol(f[8].c_str()) : -1;
        }
    }
    std::string nameErr;
    if (!magic || !haveStats || out.id.empty() || !validAccountName(out.account.name, nameErr) ||
        (out.account.hash.empty() != out.account.salt.empty()) || !plainField(out.id)) {
        err = tr("That file is not a Martian Seas account file.");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Store
// ---------------------------------------------------------------------------
std::string dataDir() {
    if (const char* custom = std::getenv("MARTIAN_SEAS_HOME")) return custom;
#if defined(_WIN32)
    if (const char* app = std::getenv("APPDATA")) return std::string(app) + "/MartianSeas";
#endif
    return std::string(std::getenv("HOME") ? std::getenv("HOME") : ".") + "/.martian_seas";
}

AccountStore::AccountStore() {
    dir_ = dataDir();
    path_ = dir_ + "/accounts.tsv";
}

Account* AccountStore::find(const std::string& name) {
    std::string n = lower(name);
    for (auto& a : accounts_) if (lower(a.name) == n) return &a;
    return nullptr;
}

// One account per line, tab separated:
// name salt hash kills deaths matches wins playSeconds landmarks planets
//   coins spent owned skin weapon hidden   (the shop: older files end before these)
//   gems gemsSpent rentals secondary gunskin dailyDay dailyStreak shields flags
//   emotes (space separated, "-" an empty slot) body guns anims (space separated)
//   main (a linked alt: its main account's name)
bool AccountStore::load(std::string& err) {
    accounts_.clear();
    std::ifstream in(path_);
    if (!in) return true;  // no file yet
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> f;
        std::stringstream ss(line);
        std::string field;
        while (std::getline(ss, field, '\t')) f.push_back(field);
        if (f.size() < 3) continue;
        f.resize(30);
        Account a;
        a.name = f[0];
        a.salt = f[1];
        a.hash = f[2];
        a.stats.kills = std::atol(f[3].c_str());
        a.stats.deaths = std::atol(f[4].c_str());
        a.stats.matches = std::atol(f[5].c_str());
        a.stats.wins = std::atol(f[6].c_str());
        a.stats.playSeconds = std::atof(f[7].c_str());
        a.stats.landmarks = splitSet(f[8]);
        a.stats.planets = splitSet(f[9]);
        a.stats.coins = std::atol(f[10].c_str());
        a.stats.spent = std::atol(f[11].c_str());
        a.stats.owned = splitSet(f[12]);
        a.stats.skin = f[13];
        a.stats.weapon = f[14];
        a.stats.hidden = f[15].empty() ? -1 : std::atol(f[15].c_str());
        auto num = [&](size_t i) { return f[i].empty() ? -1L : std::atol(f[i].c_str()); };
        a.stats.gems = std::max(0L, num(16));
        a.stats.gemsSpent = std::max(0L, num(17));
        a.stats.rentals = splitSet(f[18]);
        a.stats.secondary = f[19];
        a.stats.gunskin = f[20];
        a.stats.dailyDay = num(21);
        a.stats.dailyStreak = num(22);
        a.stats.shields = num(23);
        a.stats.flags = num(24);
        {
            std::stringstream es(f[25]);
            std::string e;
            while (es >> e && a.stats.emotes.size() < 8) a.stats.emotes.push_back(e);
        }
        a.stats.body = f[26].size() <= 260 ? f[26] : "";
        for (int k = 0; k < 2; ++k) {
            std::stringstream es(f[27 + size_t(k)]);
            std::string e;
            while (es >> e) addAccountItem(k ? a.stats.anims : a.stats.guns, e, k == 0);
        }
        a.main = f[29];
        accounts_.push_back(a);
    }
    if (in.bad()) { err = trf("could not read {0}", {path_}); return false; }
    return true;
}

bool AccountStore::save(std::string& err) const {
    makeDirs(dir_);
    std::string tmp = path_ + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) { err = trf("could not write {0}", {tmp}); return false; }
        out << "# Martian Seas accounts. Passwords are stored only as salted hashes.\n";
        for (auto& a : accounts_) {
            char nums[128];
            std::snprintf(nums, sizeof nums, "%ld\t%ld\t%ld\t%ld\t%.0f", a.stats.kills, a.stats.deaths, a.stats.matches,
                          a.stats.wins, a.stats.playSeconds);
            out << a.name << '\t' << a.salt << '\t' << a.hash << '\t' << nums << '\t' << joinSet(a.stats.landmarks) << '\t'
                << joinSet(a.stats.planets) << '\t' << a.stats.coins << '\t' << a.stats.spent << '\t' << joinSet(a.stats.owned) << '\t'
                << a.stats.skin << '\t' << a.stats.weapon << '\t' << a.stats.hidden << '\t' << a.stats.gems << '\t' << a.stats.gemsSpent << '\t'
                << joinSet(a.stats.rentals) << '\t' << a.stats.secondary << '\t' << a.stats.gunskin << '\t' << a.stats.dailyDay << '\t'
                << a.stats.dailyStreak << '\t' << a.stats.shields << '\t' << a.stats.flags << '\t';
            for (size_t i = 0; i < a.stats.emotes.size(); ++i) out << (i ? " " : "") << (a.stats.emotes[i].empty() ? "-" : a.stats.emotes[i]);
            out << '\t' << a.stats.body << '\t';
            for (size_t i = 0; i < a.stats.guns.size(); ++i) out << (i ? " " : "") << a.stats.guns[i];
            out << '\t';
            for (size_t i = 0; i < a.stats.anims.size(); ++i) out << (i ? " " : "") << a.stats.anims[i];
            out << '\t' << a.main << '\n';
        }
        if (!out) { err = trf("could not write {0}", {tmp}); return false; }
    }
#if defined(_WIN32)
    if (!MoveFileExA(tmp.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING)) { err = trf("could not save {0}", {path_}); return false; }
#else
    chmod(tmp.c_str(), 0600);
    if (std::rename(tmp.c_str(), path_.c_str()) != 0) { err = trf("could not save {0}", {path_}); return false; }
#endif
    return true;
}

bool validAccountName(const std::string& name, std::string& err) {
    if (name.size() < 3 || name.size() > 12) { err = tr("Name must be 3 to 12 characters."); return false; }
    for (char c : name)
        if (!std::isalnum((unsigned char)c) && c != '_' && c != '-') { err = tr("Use only letters, numbers, _ and -."); return false; }
    if (lower(name) == "guest" || lower(name) == "player") { err = tr("That name is reserved."); return false; }
    if (!nameAllowed(name)) { err = tr("That name is not allowed. Pick another."); return false; }
    return true;
}

bool isTestAccountName(const std::string& name) { return lower(name) == "test" || lower(name) == "demo"; }

bool AccountStore::create(const std::string& name, const std::string& password, std::string& err) {
    if (!validAccountName(name, err)) return false;
    if (password.size() < 4) { err = tr("Password must be at least 4 characters."); return false; }
    FileLock lock(dir_);
    if (!load(err)) return false;
    if (find(name)) { err = tr("That name is taken."); return false; }
    Account a;
    a.name = name;
    a.salt = newSalt();
    a.hash = hashPassword(a.salt, password);
    accounts_.push_back(a);
    return save(err);
}

bool AccountStore::login(const std::string& name, const std::string& password, std::string& err) {
    if (!load(err)) return false;
    Account* a = find(name);
    // Same message either way, so it does not reveal which names exist.
    if (!a || !sameHash(a->hash, hashPassword(a->salt, password))) { err = tr("Wrong name or password."); return false; }
    return true;
}

bool AccountStore::changePassword(const std::string& name, const std::string& oldPw, const std::string& newPw, std::string& err) {
    FileLock lock(dir_);
    if (!load(err)) return false;
    Account* a = find(name);
    if (!a) { err = tr("Account not found."); return false; }
    if (!sameHash(a->hash, hashPassword(a->salt, oldPw))) { err = tr("Current password is wrong."); return false; }
    if (newPw.size() < 4) { err = tr("New password must be at least 4 characters."); return false; }
    a->salt = newSalt();
    a->hash = hashPassword(a->salt, newPw);
    return save(err);
}

bool AccountStore::remove(const std::string& name, const std::string& password, std::string& err) {
    FileLock lock(dir_);
    if (!load(err)) return false;
    Account* a = find(name);
    if (!a || !sameHash(a->hash, hashPassword(a->salt, password))) { err = tr("Wrong password."); return false; }
    std::string n = lower(name);
    accounts_.erase(std::remove_if(accounts_.begin(), accounts_.end(), [&](const Account& x) { return lower(x.name) == n; }),
                    accounts_.end());
    return save(err);
}

Stats sharedPart(const Stats& s) {
    Stats o;
    o.coins = s.coins, o.spent = s.spent, o.gems = s.gems, o.gemsSpent = s.gemsSpent;
    o.owned = s.owned, o.rentals = s.rentals;
    return o;
}

Stats personalPart(const Stats& s) {
    Stats o = s;
    o.coins = o.spent = o.gems = o.gemsSpent = 0;
    o.owned.clear(), o.rentals.clear();
    return o;
}

void overlayShared(Stats& s, const Stats& m) {
    s.coins = m.coins, s.spent = m.spent, s.gems = m.gems, s.gemsSpent = m.gemsSpent;
    s.owned = m.owned, s.rentals = m.rentals;
}

bool AccountStore::link(const std::string& altName, const std::string& mainName, const std::string& pw, std::string& err) {
    FileLock lock(dir_);
    if (!load(err)) return false;
    Account* alt = find(altName);
    Account* m = find(mainName);
    if (!alt) { err = tr("Account not found."); return false; }
    if (!m || !sameHash(m->hash, hashPassword(m->salt, pw))) { err = tr("Wrong name or password for the main account."); return false; }
    if (alt == m) { err = tr("An account can't be its own alt."); return false; }
    if (isTestAccountName(alt->name) || isTestAccountName(m->name)) { err = tr("Test accounts can't be linked."); return false; }
    if (!m->main.empty()) { err = trf("{0} is an alt itself. Link to its main, {1}.", {m->name, m->main}); return false; }
    if (!alt->main.empty()) { err = trf("This account is already an alt of {0}.", {alt->main}); return false; }
    for (auto& x : accounts_)
        if (lower(x.main) == lower(alt->name)) { err = tr("This account has alts of its own, so it can't be an alt."); return false; }
    // what the alt had moves to the main
    m->stats.coins += alt->stats.balance();
    m->stats.gems += alt->stats.gemBalance();
    m->stats.owned.insert(alt->stats.owned.begin(), alt->stats.owned.end());
    m->stats.rentals.insert(alt->stats.rentals.begin(), alt->stats.rentals.end());
    alt->stats.coins = alt->stats.spent = alt->stats.gems = alt->stats.gemsSpent = 0;
    alt->stats.owned.clear(), alt->stats.rentals.clear();
    alt->main = m->name;
    return save(err);
}

bool AccountStore::unlink(const std::string& altName, std::string& err) {
    FileLock lock(dir_);
    if (!load(err)) return false;
    Account* alt = find(altName);
    if (!alt) { err = tr("Account not found."); return false; }
    alt->main.clear();
    return save(err);
}

std::vector<std::string> AccountStore::altsOf(const std::string& mainName) {
    std::vector<std::string> out;
    std::string e;
    if (!load(e)) return out;
    for (auto& x : accounts_) if (!x.main.empty() && lower(x.main) == lower(mainName)) out.push_back(x.name);
    return out;
}

bool AccountStore::addStats(const std::string& name, const Stats& dIn, std::string& err) {
    FileLock lock(dir_);
    if (!load(err)) return false;
    Account* a = find(name);
    if (!a) { err = tr("Account not found."); return false; }
    Stats d = dIn;
    if (!a->main.empty()) {  // an alt: MarsCoin, MarsGems and items go to the main
        if (Account* m = find(a->main)) {
            Stats sh = sharedPart(d);
            m->stats.coins += sh.coins, m->stats.spent += sh.spent, m->stats.gems += sh.gems, m->stats.gemsSpent += sh.gemsSpent;
            m->stats.owned.insert(sh.owned.begin(), sh.owned.end());
            m->stats.rentals.insert(sh.rentals.begin(), sh.rentals.end());
            d = personalPart(d);
        } else {
            a->main.clear();  // the main was deleted: this one stands alone again
        }
    }
    a->stats.kills += d.kills;
    a->stats.deaths += d.deaths;
    a->stats.matches += d.matches;
    a->stats.wins += d.wins;
    a->stats.playSeconds += d.playSeconds;
    a->stats.landmarks.insert(d.landmarks.begin(), d.landmarks.end());
    a->stats.planets.insert(d.planets.begin(), d.planets.end());
    a->stats.coins += d.coins;
    a->stats.spent += d.spent;
    a->stats.owned.insert(d.owned.begin(), d.owned.end());
    if (!d.skin.empty()) a->stats.skin = d.skin;  // "-": back to the default
    if (!d.weapon.empty()) a->stats.weapon = d.weapon;
    if (d.hidden >= 0) a->stats.hidden = d.hidden;
    a->stats.gems += d.gems;
    a->stats.gemsSpent += d.gemsSpent;
    a->stats.rentals.insert(d.rentals.begin(), d.rentals.end());
    if (!d.secondary.empty()) a->stats.secondary = d.secondary;
    if (!d.gunskin.empty()) a->stats.gunskin = d.gunskin;
    if (!d.emotes.empty()) a->stats.emotes = d.emotes;
    if (!d.body.empty()) a->stats.body = d.body;
    if (!d.guns.empty()) a->stats.guns = d.guns;
    if (!d.anims.empty()) a->stats.anims = d.anims;
    if (d.dailyDay >= 0) a->stats.dailyDay = d.dailyDay;
    if (d.dailyStreak >= 0) a->stats.dailyStreak = d.dailyStreak;
    if (d.shields >= 0) a->stats.shields = d.shields;
    if (d.flags >= 0) a->stats.flags = d.flags;
    return save(err);
}

bool AccountStore::importAccount(const Account& in, std::string& err) {
    if (!validAccountName(in.name, err)) return false;
    FileLock lock(dir_);
    if (!load(err)) return false;
    if (Account* a = find(in.name)) {
        mergeStatsMax(a->stats, in.stats);
    } else {
        if (in.hash.empty()) { err = tr("Account not found."); return false; }
        accounts_.push_back(in);
    }
    return save(err);
}

const Account* AccountStore::get(const std::string& name) {
    std::string err;
    load(err);
    return find(name);
}

std::string AccountStore::canonicalName(const std::string& name) {
    const Account* a = get(name);
    return a ? a->name : name;
}
