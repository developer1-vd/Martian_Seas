#include "online.hpp"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

#include "i18n.hpp"
#include "json.hpp"
#include "net.hpp"

namespace {

const char* kCollection = "stats";
const char* kKey = "profile";
const char* kEmailDomain = "@players.martianseas.invalid";  // never mailed: .invalid is reserved

std::string lowerCase(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

std::string base64(const std::string& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        unsigned v = (unsigned char)in[i] << 16 | (unsigned char)in[i + 1] << 8 | (unsigned char)in[i + 2];
        out += t[v >> 18];
        out += t[(v >> 12) & 63];
        out += t[(v >> 6) & 63];
        out += t[v & 63];
    }
    if (i + 1 == in.size()) {
        unsigned v = (unsigned char)in[i] << 16;
        out += t[v >> 18];
        out += t[(v >> 12) & 63];
        out += "==";
    } else if (i + 2 == in.size()) {
        unsigned v = (unsigned char)in[i] << 16 | (unsigned char)in[i + 1] << 8;
        out += t[v >> 18];
        out += t[(v >> 12) & 63];
        out += t[(v >> 6) & 63];
        out += '=';
    }
    return out;
}

std::string settingsPath() { return dataDir() + "/online.txt"; }
std::string unsentPath() { return dataDir() + "/online_unsent.txt"; }

std::string statsJson(const Stats& s) {
    auto list = [](const std::set<std::string>& names) {
        std::string out = "[";
        for (auto& n : names) out += (out.size() > 1 ? "," : "") + jsonQuote(n);
        return out + "]";
    };
    char nums[200];
    std::snprintf(nums, sizeof nums, "\"kills\":%ld,\"deaths\":%ld,\"matches\":%ld,\"wins\":%ld,\"play_seconds\":%.0f", s.kills,
                  s.deaths, s.matches, s.wins, s.playSeconds);
    return std::string("{") + nums + ",\"landmarks\":" + list(s.landmarks) + ",\"planets\":" + list(s.planets) +
           ",\"coins\":" + std::to_string(s.coins) + ",\"spent\":" + std::to_string(s.spent) + ",\"owned\":" + list(s.owned) +
           ",\"skin\":" + jsonQuote(s.skin) + ",\"weapon\":" + jsonQuote(s.weapon) + ",\"hidden\":" + std::to_string(s.hidden) +
           ",\"gems\":" + std::to_string(s.gems) + ",\"gems_spent\":" + std::to_string(s.gemsSpent) + ",\"rentals\":" + list(s.rentals) +
           ",\"secondary\":" + jsonQuote(s.secondary) + ",\"gunskin\":" + jsonQuote(s.gunskin) +
           ",\"daily_day\":" + std::to_string(s.dailyDay) + ",\"daily_streak\":" + std::to_string(s.dailyStreak) +
           ",\"shields\":" + std::to_string(s.shields) + ",\"flags\":" + std::to_string(s.flags) + ",\"emotes\":" + [&] {
               std::string out = "[";
               for (auto& e : s.emotes) out += (out.size() > 1 ? "," : "") + jsonQuote(e);
               return out + "]";
           }() + ",\"body\":" + jsonQuote(s.body) + ",\"guns\":" + [&] {
               std::string out = "[";
               for (auto& e : s.guns) out += (out.size() > 1 ? "," : "") + jsonQuote(e);
               return out + "]";
           }() + ",\"anims\":" + [&] {
               std::string out = "[";
               for (auto& e : s.anims) out += (out.size() > 1 ? "," : "") + jsonQuote(e);
               return out + "]";
           }() + "}";
}

Stats statsFrom(const Json& j) {
    Stats s;
    s.kills = long(j["kills"].number());
    s.deaths = long(j["deaths"].number());
    s.matches = long(j["matches"].number());
    s.wins = long(j["wins"].number());
    s.playSeconds = j["play_seconds"].number();
    for (auto& n : j["landmarks"].arr) if (n.type == Json::String) s.landmarks.insert(n.str);
    for (auto& n : j["planets"].arr) if (n.type == Json::String) s.planets.insert(n.str);
    s.coins = long(j["coins"].number());
    s.spent = long(j["spent"].number());
    for (auto& n : j["owned"].arr) if (n.type == Json::String) s.owned.insert(n.str);
    if (j["skin"].type == Json::String) s.skin = j["skin"].str;
    if (j["weapon"].type == Json::String) s.weapon = j["weapon"].str;
    s.hidden = j["hidden"].type == Json::Number ? long(j["hidden"].number()) : -1;
    s.gems = long(j["gems"].number());
    s.gemsSpent = long(j["gems_spent"].number());
    for (auto& n : j["rentals"].arr) if (n.type == Json::String) s.rentals.insert(n.str);
    if (j["secondary"].type == Json::String) s.secondary = j["secondary"].str;
    if (j["gunskin"].type == Json::String) s.gunskin = j["gunskin"].str;
    s.dailyDay = long(j["daily_day"].number(-1));
    s.dailyStreak = long(j["daily_streak"].number(-1));
    s.shields = long(j["shields"].number(-1));
    s.flags = long(j["flags"].number(-1));
    for (auto& n : j["emotes"].arr) if (n.type == Json::String && s.emotes.size() < 8) s.emotes.push_back(n.str);
    s.body = j["body"].text().size() <= 260 ? j["body"].text() : "";
    for (auto& n : j["guns"].arr) if (n.type == Json::String) addAccountItem(s.guns, n.str, true);
    for (auto& n : j["anims"].arr) if (n.type == Json::String) addAccountItem(s.anims, n.str, false);
    return s;
}

bool privateHost(const std::string& host) {
    std::string h = lowerCase(host);
    if (h == "localhost" || h.find('.') == std::string::npos) return true;  // this computer, or a name on the home network
    if (h.size() > 6 && h.compare(h.size() - 6, 6, ".local") == 0) return true;
    unsigned a, b, c, d;
    char extra;
    if (std::sscanf(h.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return false;
    return a == 127 || a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) || (a == 100 && b >= 64 && b < 128);
}

}  // namespace

void addStatsTo(Stats& a, const Stats& b) {
    a.kills += b.kills;
    a.deaths += b.deaths;
    a.matches += b.matches;
    a.wins += b.wins;
    a.playSeconds += b.playSeconds;
    a.landmarks.insert(b.landmarks.begin(), b.landmarks.end());
    a.planets.insert(b.planets.begin(), b.planets.end());
    a.coins += b.coins;
    a.spent += b.spent;
    a.owned.insert(b.owned.begin(), b.owned.end());
    // what you wear and carry: the newest choice wins ("-" is the default)
    if (!b.skin.empty()) a.skin = b.skin;
    if (!b.weapon.empty()) a.weapon = b.weapon;
    if (b.hidden >= 0) a.hidden = b.hidden;
    a.gems += b.gems;
    a.gemsSpent += b.gemsSpent;
    a.rentals.insert(b.rentals.begin(), b.rentals.end());
    if (!b.secondary.empty()) a.secondary = b.secondary;
    if (!b.gunskin.empty()) a.gunskin = b.gunskin;
    if (b.dailyDay >= 0) a.dailyDay = b.dailyDay;
    if (b.dailyStreak >= 0) a.dailyStreak = b.dailyStreak;
    if (b.shields >= 0) a.shields = b.shields;
    if (b.flags >= 0) a.flags = b.flags;
    if (!b.emotes.empty()) a.emotes = b.emotes;
    if (!b.body.empty()) a.body = b.body;
    if (!b.guns.empty()) a.guns = b.guns;
    if (!b.anims.empty()) a.anims = b.anims;
}

bool statsEmpty(const Stats& s) {
    return !s.kills && !s.deaths && !s.matches && !s.wins && s.playSeconds <= 0 && s.landmarks.empty() && s.planets.empty() &&
           !s.coins && !s.spent && s.owned.empty() && s.skin.empty() && s.weapon.empty() && s.hidden < 0 &&
           !s.gems && !s.gemsSpent && s.rentals.empty() && s.secondary.empty() && s.gunskin.empty() && s.dailyDay < 0 && s.dailyStreak < 0 &&
           s.shields < 0 && s.flags < 0 && s.emotes.empty() && s.body.empty() && s.guns.empty() && s.anims.empty();
}

// ---------------------------------------------------------------------------
// The server setting
// ---------------------------------------------------------------------------
std::string OnlineServer::label() const {
    if (tls) return "https://" + host + (port == 443 ? "" : ":" + std::to_string(port));
    return host + ":" + std::to_string(port);
}

namespace {
bool serverHttp(const OnlineServer& s, const std::string& method, const std::string& path, const std::vector<std::string>& headers,
                const std::string& body, HttpReply& reply, std::string& err) {
    return s.tls ? netHttps(s.host, s.port, method, path, headers, body, reply, err)
                 : netHttp(s.host, s.port, method, path, headers, body, reply, err);
}
}  // namespace

OnlineServer loadOnlineServer() {
    OnlineServer s;
    std::ifstream in(settingsPath());
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "host") s.host = v;
        else if (k == "port") s.port = std::atoi(v.c_str());
        else if (k == "key") s.key = v;
        else if (k == "tls") s.tls = v == "1";
    }
    if (s.port <= 0 || s.port > 65535) s.port = 7350;
    if (s.on() && !s.tls && !privateHost(s.host)) s.host.clear();  // never plain HTTP across the internet
    return s;
}

bool saveOnlineServer(const OnlineServer& s, std::string& err) {
    makeDirs(dataDir());
    std::ofstream out(settingsPath(), std::ios::trunc);
    if (!out) { err = trf("could not write {0}", {settingsPath()}); return false; }
    out << "# Martian Seas online server (Settings -> Online server). Empty host: off.\n"
        << "host=" << s.host << "\nport=" << s.port << "\nkey=" << s.key << "\ntls=" << (s.tls ? 1 : 0) << "\n";
    return bool(out);
}

bool checkOnlineServer(const OnlineServer& s, std::string& err) {
    HttpReply r;
    std::string netErr;
    if (!serverHttp(s, "GET", "/healthcheck", {"Accept: application/json"}, "", r, netErr)) {
        err = trf("Could not reach the online server {0}: {1}", {s.label(), netErr});
        return false;
    }
    if (r.status != 200) {
        err = trf("{0} answered, but it does not look like a Martian Seas server.", {s.label()});
        return false;
    }
    return true;
}

bool parseServerAddress(const std::string& text, OnlineServer& out, std::string& err) {
    std::string t;
    for (char c : text) if (c != ' ') t += c;
    int scheme = 0;  // 1: http://, 2: https://
    if (lowerCase(t).compare(0, 8, "https://") == 0) { scheme = 2; t.erase(0, 8); }
    else if (lowerCase(t).compare(0, 7, "http://") == 0) { scheme = 1; t.erase(0, 7); }
    if (!t.empty() && t.back() == '/') t.pop_back();
    if (t.empty()) { out.host.clear(); return true; }
    int port = 0;
    size_t colon = t.rfind(':');
    if (colon != std::string::npos) {
        port = std::atoi(t.c_str() + colon + 1);
        t.erase(colon);
        if (port <= 0 || port > 65535) { err = tr("That port number is not right."); return false; }
    }
    for (char c : t)
        if (!std::isalnum((unsigned char)c) && c != '.' && c != '-') { err = tr("That server address is not right."); return false; }
    bool home = privateHost(t);
    bool tls = scheme == 2 || (scheme == 0 && !home);
    if (!tls && !home) {
        err = tr("A server outside your home network needs https:// (see the server's README).");
        return false;
    }
    out.host = t;
    out.tls = tls;
    out.port = port ? port : tls ? 443 : 7350;
    return true;
}

// ---------------------------------------------------------------------------
// Talking to the server
// ---------------------------------------------------------------------------
struct Online::Reply {
    int status = 0;
    Json json;
    std::string message() const { return json["message"].text("HTTP " + std::to_string(status)); }
};

Online::~Online() { stopWorker(); }

Online::Result Online::call(const std::string& method, const std::string& path, const std::string& body, bool asUser,
                            Reply& r, std::string& err) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        OnlineServer server;
        std::string token;
        {
            std::lock_guard<std::mutex> g(m_);
            server = server_;
            token = token_;
        }
        std::vector<std::string> headers = {"Content-Type: application/json", "Accept: application/json",
                                            asUser ? "Authorization: Bearer " + token : "Authorization: Basic " + base64(server.key + ":")};
        HttpReply http;
        std::string netErr;
        if (!serverHttp(server, method, path, headers, body, http, netErr)) {
            err = trf("Could not reach the online server {0}: {1}", {server.label(), netErr});
            return UNREACHABLE;
        }
        r.status = http.status;
        Json::parse(http.body, r.json);
        if (asUser && r.status == 401 && attempt == 0 && refreshSession()) continue;  // the session ran out: renew it once
        if (r.status >= 200 && r.status < 300) return OK;
        if (!asUser && r.status == 401 && r.message() == "Server key invalid") {
            err = tr("The server key is wrong: check Settings -> Online server.");
            r.status = 0;  // not a wrong password
            return REFUSED;
        }
        err = trf("The online server said: {0}", {r.message()});
        return REFUSED;
    }
    err = tr("Your online session has ended. Log in again.");
    return REFUSED;
}

bool Online::refreshSession(bool* reached) {
    OnlineServer server;
    std::string refresh;
    {
        std::lock_guard<std::mutex> g(m_);
        server = server_;
        refresh = refresh_;
    }
    if (refresh.empty()) return false;
    HttpReply http;
    std::string err;
    if (!serverHttp(server, "POST", "/v2/account/session/refresh",
                 {"Content-Type: application/json", "Authorization: Basic " + base64(server.key + ":")},
                 "{\"token\":" + jsonQuote(refresh) + "}", http, err))
        return false;
    if (reached) *reached = true;
    if (http.status != 200) return false;
    Json j;
    if (!Json::parse(http.body, j) || j["token"].text().empty()) return false;
    std::lock_guard<std::mutex> g(m_);
    token_ = j["token"].text();
    if (!j["refresh_token"].text().empty()) refresh_ = j["refresh_token"].text();
    return true;
}

Online::Result Online::authenticate(const OnlineServer& server, const std::string& name, const std::string& password,
                                    bool create, std::string& err) {
    if (!validAccountName(name, err)) return REFUSED;
    if (create && isTestAccountName(name)) { err = tr("test and demo are only for local test accounts. Pick another name."); return REFUSED; }
    if (password.size() < 8) { err = tr("Online passwords must be at least 8 characters."); return REFUSED; }
    std::lock_guard<std::mutex> calls(callM_);
    std::string user = lowerCase(name);
    {
        std::lock_guard<std::mutex> g(m_);
        server_ = server;
    }
    // Logging in sends no email: Nakama then looks the account up by username.
    std::string body = create ? "{\"email\":" + jsonQuote(user + kEmailDomain) + ",\"password\":" + jsonQuote(password) + "}"
                              : "{\"password\":" + jsonQuote(password) + "}";
    Reply r;
    Result res = call("POST", std::string("/v2/account/authenticate/email?create=") + (create ? "true" : "false") + "&username=" + user,
                      body, false, r, err);
    if (res == UNREACHABLE) return res;
    if (res == REFUSED) {
        if (create && r.status == 409) err = tr("That name is taken.");
        else if (!create && (r.status == 401 || r.status == 404)) err = tr("Wrong name or password.");  // the same either way
        else if (r.status == 403) err = tr("This account is banned from the online server.");
        return REFUSED;
    }
    if (create && !r.json["created"].b) {  // the made-up email already had an account: treat it as taken
        err = tr("That name is taken.");
        return REFUSED;
    }
    {
        std::lock_guard<std::mutex> g(m_);
        token_ = r.json["token"].text();
        refresh_ = r.json["refresh_token"].text();
    }
    if (create) {
        Reply ignore;
        std::string e;
        call("PUT", "/v2/account", "{\"display_name\":" + jsonQuote(name) + "}", true, ignore, e);
    }
    return loadAccount(err);
}

Online::Result Online::loadAccount(std::string& err) {
    Result res0 = loadAccountOnly(err);
    if (res0 != OK) return res0;
    std::string m, e;
    std::vector<std::string> alts;
    readLinks(m, alts, nullptr, e);  // an older server without links: not an alt
    return OK;
}

Online::Result Online::loadAccountOnly(std::string& err) {
    Reply acct;
    Result res = call("GET", "/v2/account", "", true, acct, err);
    if (res != OK) return res;
    std::lock_guard<std::mutex> g(m_);
    userId_ = acct.json["user"]["id"].text();
    username_ = acct.json["user"]["username"].text();
    display_ = acct.json["user"]["display_name"].text(username_);
    if (display_.empty()) display_ = username_;
    if (userId_.empty() || username_.empty()) {
        token_.clear();
        err = tr("Your online session has ended. Log in again.");
        return REFUSED;
    }
    return OK;
}

Online::Result Online::resume(const OnlineServer& server, const std::string& refreshToken, std::string& err) {
    stopWorker();
    Result res;
    {
        std::lock_guard<std::mutex> calls(callM_);
        {
            std::lock_guard<std::mutex> g(m_);
            server_ = server;
            token_.clear();
            refresh_ = refreshToken;
        }
        bool reached = false;
        if (!refreshSession(&reached)) {
            std::lock_guard<std::mutex> g(m_);
            refresh_.clear();
            if (!reached) {
                err = trf("Could not reach the online server {0}", {server.label()});
                return UNREACHABLE;
            }
            err = tr("Your online session has ended. Log in again.");
            return REFUSED;
        }
        res = loadAccount(err);
    }
    if (res == OK) startWorker();
    else {
        std::lock_guard<std::mutex> g(m_);
        token_.clear();
        refresh_.clear();
    }
    return res;
}

std::string Online::refreshToken() const {
    std::lock_guard<std::mutex> g(m_);
    return refresh_;
}

Online::Result Online::create(const OnlineServer& server, const std::string& name, const std::string& password, std::string& err) {
    stopWorker();
    Result r = authenticate(server, name, password, true, err);
    if (r == OK) startWorker();
    return r;
}

Online::Result Online::login(const OnlineServer& server, const std::string& name, const std::string& password, std::string& err) {
    stopWorker();
    Result r = authenticate(server, name, password, false, err);
    if (r == OK) startWorker();
    return r;
}

void Online::logout() {
    stopWorker();
    std::lock_guard<std::mutex> g(m_);
    token_.clear();
    refresh_.clear();
    userId_.clear();
    username_.clear();
    main_.clear();
    display_.clear();
}

bool Online::loggedIn() const {
    std::lock_guard<std::mutex> g(m_);
    return !token_.empty();
}
std::string Online::username() const {
    std::lock_guard<std::mutex> g(m_);
    return username_;
}
std::string Online::displayName() const {
    std::lock_guard<std::mutex> g(m_);
    return display_;
}
std::string Online::serverLabel() const {
    std::lock_guard<std::mutex> g(m_);
    return server_.label();
}

// ---------------------------------------------------------------------------
// Stats
// ---------------------------------------------------------------------------
bool Online::readStats(Stats& out, std::string& version, std::string& err) {
    std::string id;
    {
        std::lock_guard<std::mutex> g(m_);
        id = userId_;
    }
    Reply r;
    std::string body = std::string("{\"object_ids\":[{\"collection\":\"") + kCollection + "\",\"key\":\"" + kKey +
                       "\",\"user_id\":" + jsonQuote(id) + "}]}";
    if (call("POST", "/v2/storage", body, true, r, err) != OK) return false;
    out = Stats();
    version.clear();
    const Json& objs = r.json["objects"];
    if (objs.type == Json::Array && !objs.arr.empty()) {
        Json value;
        Json::parse(objs.arr[0]["value"].text(), value);
        out = statsFrom(value);
        version = objs.arr[0]["version"].text();
    }
    bool linked;
    {
        std::lock_guard<std::mutex> g(m_);
        linked = !main_.empty();
    }
    if (linked) {  // a linked alt: MarsCoin, MarsGems and items are the main's
        std::string m;
        std::vector<std::string> alts;
        Stats w;
        if (!readLinks(m, alts, &w, err)) return false;
        if (!m.empty()) overlayShared(out, w);
    }
    return true;
}

bool Online::sendStats(const Stats& delta, std::string& err) {
    // Read, add, then write back only if nobody else wrote in between (the
    // version check); another computer playing at the same time just means a retry.
    for (int attempt = 0; attempt < 5; ++attempt) {
        Stats now;
        std::string version;
        if (!readStats(now, version, err)) return false;
        addStatsTo(now, delta);
        std::string body = std::string("{\"objects\":[{\"collection\":\"") + kCollection + "\",\"key\":\"" + kKey +
                           "\",\"value\":" + jsonQuote(statsJson(now)) + ",\"version\":" + jsonQuote(version.empty() ? "*" : version) +
                           ",\"permission_read\":1,\"permission_write\":1}]}";
        Reply r;
        Result res = call("PUT", "/v2/storage", body, true, r, err);
        if (res == OK) return true;
        if (res == UNREACHABLE || r.json["code"].number() != 9) return false;  // 9: someone else wrote first
    }
    err = tr("The online server was too busy to save your stats.");
    return false;
}

bool Online::fetchStats(Stats& out, std::string& err) {
    std::string version;
    {
        std::lock_guard<std::mutex> calls(callM_);
        if (!readStats(out, version, err)) return false;
    }
    std::lock_guard<std::mutex> g(m_);
    if (hasQueued_) addStatsTo(out, queued_);
    return true;
}

void Online::queueStats(const Stats& delta) {
    if (statsEmpty(delta)) return;
    {
        std::lock_guard<std::mutex> g(m_);
        addStatsTo(queued_, delta);
        hasQueued_ = true;
    }
    cv_.notify_all();
}

bool Online::changePassword(const std::string& oldPw, const std::string& newPw, std::string& err) {
    if (newPw.size() < 8) { err = tr("Online passwords must be at least 8 characters."); return false; }
    std::string user;
    OnlineServer server;
    {
        std::lock_guard<std::mutex> g(m_);
        user = username_;
        server = server_;
    }
    std::lock_guard<std::mutex> calls(callM_);
    // Check the current password by logging in with it.
    Reply check;
    if (call("POST", "/v2/account/authenticate/email?create=false&username=" + user, "{\"password\":" + jsonQuote(oldPw) + "}",
             false, check, err) != OK) {
        if (check.status == 401) err = tr("Current password is wrong.");
        return false;
    }
    // Linking the account's own email again with a new password changes the password.
    Reply r;
    return call("POST", "/v2/account/link/email", "{\"email\":" + jsonQuote(user + kEmailDomain) + ",\"password\":" + jsonQuote(newPw) + "}",
                true, r, err) == OK;
}

bool Online::remove(const std::string& password, std::string& err) {
    std::string user;
    {
        std::lock_guard<std::mutex> g(m_);
        user = username_;
    }
    {
        std::lock_guard<std::mutex> calls(callM_);
        Reply check;
        if (call("POST", "/v2/account/authenticate/email?create=false&username=" + user, "{\"password\":" + jsonQuote(password) + "}",
                 false, check, err) != OK) {
            if (check.status == 401) err = tr("Wrong password.");
            return false;
        }
        Reply r;
        if (call("DELETE", "/v2/account", "", true, r, err) != OK) return false;
    }
    {
        std::lock_guard<std::mutex> g(m_);
        queued_ = Stats();
        hasQueued_ = false;
    }
    logout();
    return true;
}

bool Online::report(const std::string& target, const std::string& reason, const std::deque<std::string>& chat, std::string& err) {
    if (!loggedIn()) return false;
    std::string lines = "[";
    for (auto& l : chat) lines += (lines.size() > 1 ? "," : "") + jsonQuote(l);
    lines += "]";
    std::string value = "{\"target\":" + jsonQuote(target) + ",\"reason\":" + jsonQuote(reason) + ",\"chat\":" + lines + "}";
    static unsigned counter = 0;
    std::string key = std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()) +
                      "-" + std::to_string(++counter);
    // permission_read 0: only the server (its admins) can read it; 1: the reporter can still change it
    std::string body = "{\"objects\":[{\"collection\":\"reports\",\"key\":" + jsonQuote(key) + ",\"value\":" + jsonQuote(value) +
                       ",\"permission_read\":0,\"permission_write\":1}]}";
    std::lock_guard<std::mutex> calls(callM_);
    Reply r;
    return call("PUT", "/v2/storage", body, true, r, err) == OK;
}

Online::Result Online::rpc(const std::string& id, const std::string& payload, std::string& out, std::string& err) {
    Reply r;
    Result res = call("POST", "/v2/rpc/" + id, jsonQuote(payload), true, r, err);
    if (res == OK) out = r.json["payload"].text();
    return res;
}

bool Online::readLinks(std::string& main, std::vector<std::string>& alts, Stats* wallet, std::string& err) {
    std::string out;
    main.clear(), alts.clear();
    if (rpc("links", "{}", out, err) != OK) return false;
    Json j;
    Json::parse(out, j);
    main = j["main"].text();
    for (auto& a : j["alts"].arr) alts.push_back(a.text());
    if (wallet && !main.empty()) *wallet = statsFrom(j["wallet"]);
    std::lock_guard<std::mutex> g(m_);
    main_ = main;
    return true;
}

bool Online::linkMain(const std::string& main, const std::string& password, std::string& err) {
    std::lock_guard<std::mutex> calls(callM_);
    std::string out;
    if (rpc("link_main", "{\"main\":" + jsonQuote(main) + ",\"password\":" + jsonQuote(password) + "}", out, err) != OK) return false;
    std::string m;
    std::vector<std::string> alts;
    readLinks(m, alts, nullptr, err);
    return true;
}

bool Online::unlink(const std::string& alt, std::string& err) {
    std::lock_guard<std::mutex> calls(callM_);
    std::string out;
    if (rpc("unlink", alt.empty() ? std::string("{}") : "{\"alt\":" + jsonQuote(alt) + "}", out, err) != OK) return false;
    std::string m;
    std::vector<std::string> alts;
    readLinks(m, alts, nullptr, err);
    return true;
}

bool Online::links(std::string& main, std::vector<std::string>& alts, std::string& err) {
    std::lock_guard<std::mutex> calls(callM_);
    return readLinks(main, alts, nullptr, err);
}

std::string Online::mainAccount() const {
    std::lock_guard<std::mutex> g(m_);
    return main_;
}

bool Online::sendCrashReport(const std::string& json, std::string& err) {
    if (!loggedIn()) return false;
    static unsigned counter = 0;
    std::string key = std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()) +
                      "-" + std::to_string(++counter);
    std::string body = "{\"objects\":[{\"collection\":\"crash_reports\",\"key\":" + jsonQuote(key) + ",\"value\":" + jsonQuote(json) +
                       ",\"permission_read\":0,\"permission_write\":1}]}";
    std::lock_guard<std::mutex> calls(callM_);
    Reply r;
    return call("PUT", "/v2/storage", body, true, r, err) == OK;
}

// ---------------------------------------------------------------------------
// The background sender
// ---------------------------------------------------------------------------
void Online::startWorker() {
#if defined(__EMSCRIPTEN__)
    return;  // the browser demo has no threads (and no online accounts)
#endif
    loadUnsent();
    {
        std::lock_guard<std::mutex> g(m_);
        stop_ = false;
    }
    worker_ = std::thread([this] { work(); });
}

void Online::stopWorker() {
    if (!worker_.joinable()) return;
    {
        std::lock_guard<std::mutex> g(m_);
        stop_ = true;
    }
    cv_.notify_all();
    worker_.join();
    keepUnsent();
}

void Online::work() {
    std::unique_lock<std::mutex> lock(m_);
    for (;;) {
        cv_.wait(lock, [this] { return stop_ || hasQueued_; });
        if (hasQueued_) {
            Stats delta = queued_;
            queued_ = Stats();
            hasQueued_ = false;
            lock.unlock();
            std::string err;
            bool sent;
            {
                std::lock_guard<std::mutex> calls(callM_);
                sent = sendStats(delta, err);
            }
            lock.lock();
            if (!sent) {  // put it back and try again a little later
                addStatsTo(queued_, delta);
                hasQueued_ = true;
                if (stop_) return;
                cv_.wait_for(lock, std::chrono::seconds(15), [this] { return stop_; });
                if (stop_) return;
            }
        } else if (stop_) {
            return;
        }
    }
}

// Unsent stats wait in online_unsent.txt: one line per account, "server<TAB>user<TAB>json".
void Online::keepUnsent() {
    std::string server, user, json;
    {
        std::lock_guard<std::mutex> g(m_);
        if (!hasQueued_ || username_.empty()) return;
        server = server_.label();
        user = username_;
        json = statsJson(queued_);
        queued_ = Stats();
        hasQueued_ = false;
    }
    makeDirs(dataDir());
    std::ofstream out(unsentPath(), std::ios::app);
    out << server << '\t' << user << '\t' << json << '\n';
}

void Online::loadUnsent() {
    std::string server, user;
    {
        std::lock_guard<std::mutex> g(m_);
        server = server_.label();
        user = username_;
    }
    std::ifstream in(unsentPath());
    if (!in) return;
    std::vector<std::string> others;
    Stats mine;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos) continue;
        if (line.compare(0, a, server) == 0 && line.compare(a + 1, b - a - 1, user) == 0) {
            Json j;
            if (Json::parse(line.substr(b + 1), j)) addStatsTo(mine, statsFrom(j));
        } else {
            others.push_back(line);
        }
    }
    in.close();
    if (statsEmpty(mine)) return;
    std::ofstream out(unsentPath(), std::ios::trunc);
    for (auto& l : others) out << l << '\n';
    out.close();
    queueStats(mine);
}
