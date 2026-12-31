#pragma once
// Online accounts on a Nakama server (https://heroiclabs.com/nakama): one login
// and one set of stats on every computer. The server is set under
// Settings -> Online server and saved in online.txt next to the local accounts.
//
// Server-side, an account is a Nakama user whose username is the account name
// in lower case (so "Dev" and "dev" can never be two accounts), with the name as
// typed as its display name. Its stats are the storage object stats/profile.
// Nakama logs in by email or username; the game uses the username, and gives
// each account a made-up email address that is never used to send mail.
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <vector>
#include <thread>

#include "accounts.hpp"

struct OnlineServer {
    std::string host;  // empty: online accounts are off
    int port = 7350;
    std::string key = "defaultkey";  // the server's socket.server_key
    bool tls = false;                // HTTPS: required for a server outside the home network
    bool on() const { return !host.empty(); }
    std::string label() const;  // "host:port", or "https://host" (":port" when not 443)
};

OnlineServer loadOnlineServer();
bool saveOnlineServer(const OnlineServer& s, std::string& err);
// Reads "host", "host:port" or "https://host[:port]" into out (an empty text
// turns online accounts off). A server on this computer or the home network may
// use plain HTTP (port 7350 unless given); any other server must use HTTPS (port
// 443 unless given), so passwords never cross the internet unencrypted.
bool parseServerAddress(const std::string& text, OnlineServer& out, std::string& err);
// Asks the server whether it is up (and, over HTTPS, that its certificate is good).
bool checkOnlineServer(const OnlineServer& s, std::string& err);

class Online {
public:
    enum Result { OK, REFUSED, UNREACHABLE };  // REFUSED: the server answered no (err says why)

    Online() = default;
    ~Online();
    Online(const Online&) = delete;
    Online& operator=(const Online&) = delete;

    Result create(const OnlineServer& server, const std::string& name, const std::string& password, std::string& err);
    Result login(const OnlineServer& server, const std::string& name, const std::string& password, std::string& err);
    // Logs back in with a refresh token saved by "Stay logged in", without the
    // password. REFUSED means the token is no good any more (ran out, password
    // changed, account deleted); UNREACHABLE that the server did not answer.
    Result resume(const OnlineServer& server, const std::string& refreshToken, std::string& err);
    std::string refreshToken() const;  // the session's current one, for "Stay logged in"
    void logout();  // sends any stats still waiting first (for a few seconds at most)

    bool loggedIn() const;
    std::string username() const;     // as the server has it: lower case
    std::string displayName() const;  // as it was typed when the account was made
    std::string serverLabel() const;

    // The account's stats, including any still waiting to be sent.
    bool fetchStats(Stats& out, std::string& err);
    // Adds to the account's stats in the background. Stats that cannot be sent
    // before the game closes are kept on this computer and sent at the next login.
    void queueStats(const Stats& delta);
    bool changePassword(const std::string& oldPw, const std::string& newPw, std::string& err);
    bool remove(const std::string& password, std::string& err);
    // Stores a report on the server (storage collection "reports", readable only
    // by the server's admins in its console), with the chat lines around it.
    bool report(const std::string& target, const std::string& reason, const std::deque<std::string>& chat, std::string& err);
    // A crash report (a JSON object), kept on the server for its admins.
    bool sendCrashReport(const std::string& json, std::string& err);

    // Linked alts: this account becomes an alt of main (its password proves it
    // is yours) and they share MarsCoin, MarsGems and items, kept on the main.
    bool linkMain(const std::string& main, const std::string& password, std::string& err);
    // alt "": this account stops being an alt; else a main lets that alt go.
    bool unlink(const std::string& alt, std::string& err);
    // What this account is linked to (asks the server again).
    bool links(std::string& main, std::vector<std::string>& alts, std::string& err);
    std::string mainAccount() const;  // "" if this is not an alt (as last asked)

private:
    struct Reply;
    mutable std::mutex m_;      // guards everything below except the worker's own use of call()
    std::mutex callM_;          // one request at a time
    OnlineServer server_;
    std::string token_, refresh_, userId_, username_, display_;
    std::string main_;          // linked alt: the main's name
    Stats queued_;              // waiting to be sent
    bool hasQueued_ = false, stop_ = false;
    std::thread worker_;
    std::condition_variable cv_;

    Result authenticate(const OnlineServer& server, const std::string& name, const std::string& password, bool create,
                        std::string& err);
    Result call(const std::string& method, const std::string& path, const std::string& body, bool asUser, Reply& r,
                std::string& err);
    bool refreshSession(bool* reached = nullptr);
    Result loadAccount(std::string& err);
    Result loadAccountOnly(std::string& err);
    bool readStats(Stats& out, std::string& version, std::string& err);
    Result rpc(const std::string& id, const std::string& payload, std::string& out, std::string& err);
    bool readLinks(std::string& main, std::vector<std::string>& alts, Stats* wallet, std::string& err);
    bool sendStats(const Stats& delta, std::string& err);
    void startWorker();
    void stopWorker();
    void work();
    void keepUnsent();
    void loadUnsent();
};

// Adds b to a (counts summed, discoveries combined).
void addStatsTo(Stats& a, const Stats& b);
bool statsEmpty(const Stats& s);
