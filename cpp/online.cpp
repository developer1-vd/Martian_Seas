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

const char* kEmailDomain = "@players.martianseas.invalid";  // never mailed: .invalid is reserved

std::string lowerCase(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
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
    return "http://" + host + ":" + std::to_string(port);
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
    bool supabase = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "host") s.host = v;
        else if (k == "port") s.port = std::atoi(v.c_str());
        else if (k == "key") s.key = v;
        else if (k == "tls") s.tls = v == "1";
        else if (k == "match") s.matchHost = v;
        else if (k == "kind") supabase = v == "supabase";
    }
    if (!supabase) {  // an online.txt from before v1.3 (another kind of server): its accounts can't be reached any more
        if (s.matchHost.empty()) s.matchHost = s.host;  // but its match servers can
        s.host.clear();
    }
    if (s.port <= 0 || s.port > 65535) s.port = s.tls ? 443 : 54321;
    if (s.on() && !s.tls && !privateHost(s.host)) s.host.clear();  // never plain HTTP across the internet
    return s;
}

bool saveOnlineServer(const OnlineServer& s, std::string& err) {
    makeDirs(dataDir());
    std::ofstream out(settingsPath(), std::ios::trunc);
    if (!out) { err = trf("could not write {0}", {settingsPath()}); return false; }
    out << "# Martian Seas online accounts (Settings -> Online server): a Supabase project. Empty host: off.\n"
        << "kind=supabase\nhost=" << s.host << "\nport=" << s.port << "\nkey=" << s.key << "\ntls=" << (s.tls ? 1 : 0)
        << "\nmatch=" << s.matchHost << "\n";
    return bool(out);
}

bool checkOnlineServer(const OnlineServer& s, std::string& err) {
    HttpReply r;
    std::string netErr;
    if (!serverHttp(s, "GET", "/auth/v1/health", {"Accept: application/json", "apikey: " + s.key}, "", r, netErr)) {
        err = trf("Could not reach the online server {0}: {1}", {s.label(), netErr});
        return false;
    }
    if (r.status == 401 || r.status == 403) {
        err = tr("The project's key is wrong: use its publishable (anon) key.");
        return false;
    }
    if (r.status != 200) {
        err = trf("{0} answered, but it does not look like a Supabase project.", {s.label()});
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
    size_t slash = t.find('/');
    if (slash != std::string::npos) t.erase(slash);  // a pasted dashboard or API link: the host is enough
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
    if (scheme == 0 && t.find('.') == std::string::npos && t.size() == 20) {  // just the project's id
        t = lowerCase(t) + ".supabase.co";
        home = false;
    }
    bool tls = scheme == 2 || (scheme == 0 && !home);
    if (!tls && !home) {
        err = tr("A server outside your home network needs https:// (see the server's README).");
        return false;
    }
    out.host = lowerCase(t);
    out.tls = tls;
    out.port = port ? port : tls ? 443 : 54321;
    return true;
}

// ---------------------------------------------------------------------------
// Talking to the server
// ---------------------------------------------------------------------------
struct Online::Reply {
    int status = 0;
    Json json;
    // Supabase Auth says what went wrong in msg (or error_description), the database in message.
    std::string message() const {
        for (const char* k : {"msg", "message", "error_description", "error"})
            if (json[k].type == Json::String && !json[k].str.empty()) return json[k].str;
        return "HTTP " + std::to_string(status);
    }
    std::string code() const { return json["error_code"].text(json["code"].text()); }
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
        std::vector<std::string> headers = {"Content-Type: application/json", "Accept: application/json", "apikey: " + server.key};
        if (asUser) headers.push_back("Authorization: Bearer " + token);
        HttpReply http;
        std::string netErr;
        if (!serverHttp(server, method, path, headers, body, http, netErr)) {
            err = trf("Could not reach the online server {0}: {1}", {server.label(), netErr});
            return UNREACHABLE;
        }
        r.status = http.status;
        r.json = Json();
        Json::parse(http.body, r.json);
        if (asUser && r.status == 401 && attempt == 0 && refreshSession()) continue;  // the session ran out: renew it once
        if (r.status >= 200 && r.status < 300) return OK;
        if (r.status == 401 && (r.message().find("API key") != std::string::npos || r.message().find("apikey") != std::string::npos)) {
            err = tr("The project's key is wrong: check Settings -> Online server.");
            r.status = 0;  // not a wrong password
            return REFUSED;
        }
        if (r.status == 404 && path.compare(0, 13, "/rest/v1/rpc/") == 0) {
            err = tr("The project isn't set up for Martian Seas yet: run server/supabase/schema.sql in its SQL editor.");
            return REFUSED;
        }
        err = trf("The online server said: {0}", {r.message()});
        return REFUSED;
    }
    err = tr("Your online session has ended. Log in again.");
    return REFUSED;
}

void Online::takeSession(const Reply& r) {
    std::lock_guard<std::mutex> g(m_);
    token_ = r.json["access_token"].text();
    if (!r.json["refresh_token"].text().empty()) refresh_ = r.json["refresh_token"].text();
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
    if (!serverHttp(server, "POST", "/auth/v1/token?grant_type=refresh_token",
                    {"Content-Type: application/json", "apikey: " + server.key}, "{\"refresh_token\":" + jsonQuote(refresh) + "}", http, err))
        return false;
    if (reached) *reached = true;
    if (http.status != 200) return false;
    Reply r;
    if (!Json::parse(http.body, r.json) || r.json["access_token"].text().empty()) return false;
    takeSession(r);
    return true;
}

Online::Result Online::authenticate(const OnlineServer& server, const std::string& name, const std::string& password,
                                    bool create, std::string& err) {
    if (!validAccountName(name, err)) return REFUSED;
    if (create && isTestAccountName(name)) { err = tr("test and demo are only for local test accounts. Pick another name."); return REFUSED; }
    if (password.size() < 8) { err = tr("Online passwords must be at least 8 characters."); return REFUSED; }
    std::lock_guard<std::mutex> calls(callM_);
    std::string email = lowerCase(name) + kEmailDomain;
    {
        std::lock_guard<std::mutex> g(m_);
        server_ = server;
        token_.clear();
        refresh_.clear();
    }
    Reply r;
    Result res = create ? call("POST", "/auth/v1/signup",
                               "{\"email\":" + jsonQuote(email) + ",\"password\":" + jsonQuote(password) +
                                   ",\"data\":{\"username\":" + jsonQuote(name) + "}}",
                               false, r, err)
                        : call("POST", "/auth/v1/token?grant_type=password",
                               "{\"email\":" + jsonQuote(email) + ",\"password\":" + jsonQuote(password) + "}", false, r, err);
    if (res == UNREACHABLE) return res;
    if (res == REFUSED) {
        std::string code = r.code(), msg = lowerCase(r.message());
        if (r.status == 0) return REFUSED;  // the key
        if (code == "email_provider_disabled" || code == "signup_disabled" || msg.find("signups are disabled") != std::string::npos ||
            msg.find("logins are disabled") != std::string::npos) {
            err = tr("The project has email sign-in turned off: turn Email on, with Confirm email off (Authentication -> Sign In / Providers -> Email).");
            return REFUSED;
        }
        if (create && (code == "user_already_exists" || code == "email_exists" || msg.find("already registered") != std::string::npos))
            err = tr("That name is taken.");
        else if (create && (r.status == 500 || msg.find("database error") != std::string::npos))
            err = tr("That name is not allowed. Pick another.");  // the project's own name check (schema.sql)
        else if (code == "user_banned" || msg.find("banned") != std::string::npos)
            err = tr("This account is banned from the online server.");
        else if (!create && (code == "invalid_credentials" || r.status == 400))
            err = tr("Wrong name or password.");
        else if (code == "over_request_rate_limit" || code == "over_email_send_rate_limit" || r.status == 429)
            err = tr("Too many tries: wait a minute and try again.");
        return REFUSED;
    }
    if (r.json["access_token"].text().empty()) {  // the project wants the email confirmed, which can never happen
        err = tr("The project needs \"Confirm email\" turned off (Authentication -> Sign In / Providers -> Email).");
        return REFUSED;
    }
    takeSession(r);
    return loadAccount(err);
}

// The account's name and links (ms_account in schema.sql).
Online::Result Online::loadAccount(std::string& err) {
    Reply acct;
    Result res = rpc("ms_account", "{}", acct, err);
    if (res != OK) {
        std::lock_guard<std::mutex> g(m_);
        if (res == REFUSED) token_.clear();
        return res;
    }
    std::string m;
    std::vector<std::string> alts;
    takeLinks(acct, m, alts, nullptr);
    std::lock_guard<std::mutex> g(m_);
    username_ = acct.json["username"].text();
    display_ = acct.json["display_name"].text(username_);
    if (display_.empty()) display_ = username_;
    if (username_.empty()) {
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

Online::Result Online::rpc(const std::string& fn, const std::string& args, Reply& r, std::string& err) {
    return call("POST", "/rest/v1/rpc/" + fn, args, true, r, err);
}

// Checks the account's password without touching this session (a separate login).
bool Online::passwordOk(const std::string& password, int& status, std::string& err) {
    std::string user;
    {
        std::lock_guard<std::mutex> g(m_);
        user = username_;
    }
    Reply check;
    Result res = call("POST", "/auth/v1/token?grant_type=password",
                      "{\"email\":" + jsonQuote(user + kEmailDomain) + ",\"password\":" + jsonQuote(password) + "}", false, check, err);
    status = res == REFUSED && check.status == 400 ? 400 : 0;
    return res == OK;
}

// ---------------------------------------------------------------------------
// Stats
// ---------------------------------------------------------------------------
bool Online::readStats(Stats& out, long long& version, std::string& err) {
    Reply r;
    if (rpc("ms_get_stats", "{}", r, err) != OK) return false;
    out = statsFrom(r.json["value"]);
    version = (long long)r.json["version"].number();
    std::string m = r.json["main"].text();
    {
        std::lock_guard<std::mutex> g(m_);
        main_ = m;
    }
    if (!m.empty()) overlayShared(out, statsFrom(r.json["wallet"]));  // a linked alt: MarsCoin, MarsGems and items are the main's
    return true;
}

bool Online::sendStats(const Stats& delta, std::string& err) {
    // Read, add, then save only if nobody else saved in between (the version
    // check); another computer playing at the same time just means a retry.
    for (int attempt = 0; attempt < 5; ++attempt) {
        Stats now;
        long long version = 0;
        if (!readStats(now, version, err)) return false;
        addStatsTo(now, delta);
        Reply r;
        Result res = rpc("ms_save_stats", "{\"p_value\":" + statsJson(now) + ",\"p_version\":" + std::to_string(version) + "}", r, err);
        if (res != OK) return false;
        if (!r.json["conflict"].b) return true;
    }
    err = tr("The online server was too busy to save your stats.");
    return false;
}

bool Online::fetchStats(Stats& out, std::string& err) {
    long long version = 0;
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
    std::lock_guard<std::mutex> calls(callM_);
    int status = 0;
    if (!passwordOk(oldPw, status, err)) {
        if (status == 400) err = tr("Current password is wrong.");
        return false;
    }
    Reply r;
    if (call("PUT", "/auth/v1/user", "{\"password\":" + jsonQuote(newPw) + "}", true, r, err) == OK) return true;
    if (r.code() == "same_password") err = tr("That is the password you have now.");
    return false;
}

bool Online::remove(const std::string& password, std::string& err) {
    {
        std::lock_guard<std::mutex> calls(callM_);
        Reply r;
        if (rpc("ms_delete_account", "{\"p_password\":" + jsonQuote(password) + "}", r, err) != OK) {
            if (r.message() == "Wrong password.") err = tr("Wrong password.");
            return false;
        }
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
    std::lock_guard<std::mutex> calls(callM_);
    Reply r;
    return rpc("ms_report", "{\"p_target\":" + jsonQuote(target) + ",\"p_reason\":" + jsonQuote(reason) + ",\"p_chat\":" + lines + "}", r,
               err) == OK;
}

void Online::takeLinks(const Reply& account, std::string& main, std::vector<std::string>& alts, Stats* wallet) {
    main = account.json["main"].text();
    alts.clear();
    for (auto& a : account.json["alts"].arr) alts.push_back(a.text());
    if (wallet && !main.empty()) *wallet = statsFrom(account.json["wallet"]);
    std::lock_guard<std::mutex> g(m_);
    main_ = main;
}

bool Online::readLinks(std::string& main, std::vector<std::string>& alts, Stats* wallet, std::string& err) {
    Reply r;
    main.clear(), alts.clear();
    if (rpc("ms_account", "{}", r, err) != OK) return false;
    takeLinks(r, main, alts, wallet);
    return true;
}

bool Online::linkMain(const std::string& main, const std::string& password, std::string& err) {
    std::lock_guard<std::mutex> calls(callM_);
    Reply r;
    if (rpc("ms_link_main", "{\"p_main\":" + jsonQuote(main) + ",\"p_password\":" + jsonQuote(password) + "}", r, err) != OK) return false;
    std::string m;
    std::vector<std::string> alts;
    readLinks(m, alts, nullptr, err);
    return true;
}

bool Online::unlink(const std::string& alt, std::string& err) {
    std::lock_guard<std::mutex> calls(callM_);
    Reply r;
    if (rpc("ms_unlink", "{\"p_alt\":" + jsonQuote(alt) + "}", r, err) != OK) return false;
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
    Json check;
    if (!Json::parse(json, check) || check.type != Json::Object) return false;
    std::lock_guard<std::mutex> calls(callM_);
    Reply r;
    return rpc("ms_crash_report", "{\"p_report\":" + json + "}", r, err) == OK;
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
