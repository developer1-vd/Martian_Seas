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
};

struct Account {
    std::string name, salt, hash;
    Stats stats;
};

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
// 3-12 letters, numbers, _ and -, and not a reserved name. Fills err if not.
bool validAccountName(const std::string& name, std::string& err);

// The folder for this player's saved files: accounts and settings.
std::string dataDir();
void makeDirs(const std::string& dir);  // mkdir -p
