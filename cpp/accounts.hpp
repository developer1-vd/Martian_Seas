#pragma once
// Player accounts, saved on this computer in ~/.martian_seas/accounts.tsv.
// Passwords are never stored: only a salted, stretched SHA-256 hash.
#include <set>
#include <string>
#include <vector>

struct Stats {
    long kills = 0, deaths = 0, matches = 0, wins = 0;
    double playSeconds = 0;
    std::set<std::string> landmarks;  // Explore Mars discoveries
    std::set<std::string> planets;    // Explore Space discoveries
    // The shop: coins earned by playing and spent on items (the balance is
    // coins - spent), what you own, and what you wear and carry ("" = default).
    long coins = 0, spent = 0;
    std::set<std::string> owned;
    std::string skin, weapon;  // in a stats change: set when chosen, else empty
    long hidden = -1;          // suit parts switched off (shop.hpp); -1: never set / unchanged
    // MarsGems (balance gems - gemsSpent), and items owned for a day with one:
    // "id@unix time it ends"
    long gems = 0, gemsSpent = 0;
    std::set<std::string> rentals;
    std::string secondary, gunskin;  // like skin and weapon
    // The daily reward: the last day (days since 1970) it was taken, the streak,
    // streak shields held, and account settings (bit 1: owner plays with normal
    // balances). -1: never set / unchanged.
    long dailyDay = -1, dailyStreak = -1, shields = -1, flags = -1;
    // The emotes you made (emotes.hpp recipes, slot 1 first, "-" an empty slot).
    // In a stats change: set when changed (all of them), else empty.
    std::vector<std::string> emotes;
    // The custom body (body.hpp recipe; "-" the plain astronaut). In a change: "" unchanged.
    std::string body;
    // Your custom gun looks (guns.hpp GunLook recipes) and the Animator's clips
    // (clip.hpp text). Like emotes: in a change, all of them or empty ("-" alone: none).
    std::vector<std::string> guns, anims;
    long gemBalance() const { return gems - gemsSpent; }
    long balance() const { return coins - spent; }
};

struct Account {
    std::string name, salt, hash;
    Stats stats;
    // An alt account names its main: they share MarsCoin, MarsGems and what they
    // own (kept on the main). "" = not linked.
    std::string main;
};

// MarsCoin, MarsGems, owned and rented items: what a linked alt shares with its main.
Stats sharedPart(const Stats& s);
// The rest (stats, what you wear, emotes, body, gun looks...): kept by each account.
Stats personalPart(const Stats& s);
// s with its shared fields taken from main's.
void overlayShared(Stats& s, const Stats& main);

// Every change re-reads the file first and saves straight away, so two copies
// of the game on one computer (say, a host and a client) do not undo each
// other's changes. Accounts are referred to by name.
class AccountStore {
public:
    AccountStore();

    // Each returns false and fills err on failure.
    bool create(const std::string& name, const std::string& password, std::string& err);
    bool login(const std::string& name, const std::string& password, std::string& err);
    bool changePassword(const std::string& name, const std::string& oldPw, const std::string& newPw, std::string& err);
    bool remove(const std::string& name, const std::string& password, std::string& err);
    bool addStats(const std::string& name, const Stats& delta, std::string& err);
    // Adds an account read from an export file, keeping its password. If one with
    // that name is already here, its stats become the larger of the two (so
    // importing the same file twice changes nothing) and its password stays.
    // The caller checks the passwords first.
    bool importAccount(const Account& a, std::string& err);
    // Linking an alt to a main account (its password proves it is yours): the
    // alt's MarsCoin, MarsGems and items move to the main, and from then on both
    // use them. A main can't be an alt, and an alt can't have alts.
    bool link(const std::string& alt, const std::string& main, const std::string& mainPassword, std::string& err);
    bool unlink(const std::string& alt, std::string& err);  // the shared things stay with the main
    std::vector<std::string> altsOf(const std::string& main);

    // Latest saved copy (nullptr if there is none). Valid until the next call.
    const Account* get(const std::string& name);
    // The exact spelling the account was created with.
    std::string canonicalName(const std::string& name);
    const std::string& path() const { return path_; }

private:
    std::vector<Account> accounts_;
    std::string dir_, path_;
    bool load(std::string& err);
    bool save(std::string& err) const;
    Account* find(const std::string& name);
};

std::string sha256Hex(const std::string& data);
constexpr int kMaxGunLooks = 16, kMaxAnims = 24;  // what an account keeps (Stats::guns, Stats::anims)
constexpr size_t kMaxGunLookText = 400, kMaxAnimText = 5000;
void addAccountItem(std::vector<std::string>& list, const std::string& item, bool gun);
bool passwordMatches(const Account& a, const std::string& password);
void setPassword(Account& a, const std::string& password);  // new salt and hash
std::string randomHex(int bytes);
// Keeps the larger count of each and both sets of discoveries.
void mergeStatsMax(Stats& into, const Stats& from);

// Export files (.msacct): an account to carry to another computer. A local
// account keeps its salted password hash, so it opens with the same password;
// an online account's file has only its stats.
struct AccountFile {
    std::string id;      // random, so a file is only added once to an online account
    std::string source;  // "local", or "online <server>"
    Account account;     // salt and hash empty for an online account
    bool hasPassword() const { return !account.hash.empty(); }
};
std::string writeAccountFile(const AccountFile& f);
bool readAccountFile(const std::string& text, AccountFile& out, std::string& err);
// 3-12 letters, numbers, _ and -, and not a reserved name. Fills err if not.
bool validAccountName(const std::string& name, std::string& err);
// "test" and "demo" (any case): local accounts in test mode; the online server refuses them.
bool isTestAccountName(const std::string& name);

// The folder for this player's saved files: accounts and settings.
std::string dataDir();
void makeDirs(const std::string& dir);  // mkdir -p
