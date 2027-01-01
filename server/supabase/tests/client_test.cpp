// Drives the game's Online class against a local Supabase stand-in (PostgREST),
// or a real project: MS_TEST_URL=https://<id>.supabase.co MS_TEST_KEY=<publishable key>.
// It makes two accounts (PilotNNNNN, AltNNNNN), one report and one crash report,
// and deletes both accounts at the end.
#include <cstdio>
#include <cstdlib>
#include <thread>
#include "online.hpp"
static int fails = 0;
static void check(const char* what, bool ok, const std::string& detail = "") {
    std::printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", what, ok || detail.empty() ? "" : "  -- ", ok ? "" : detail.c_str());
    if (!ok) ++fails;
}
int main(int argc, char** argv) {
    std::string run = argc > 1 ? argv[1] : "1";
    OnlineServer s;
    std::string err;
    check("parse local address", parseServerAddress("http://127.0.0.1:54321", s, err) && !s.tls && s.port == 54321, err);
    OnlineServer t;
    check("parse project id", parseServerAddress("abcdefghijklmnopqrst", t, err) && t.host == "abcdefghijklmnopqrst.supabase.co" && t.tls);
    check("parse pasted link", parseServerAddress("https://Abcd.supabase.co/rest/v1/", t, err) && t.host == "abcd.supabase.co" && t.port == 443);
    check("plain http to the internet refused", !parseServerAddress("http://abcd.supabase.co", t, err), err);
    s.key = "wrong";
    check("wrong key noticed", !checkOnlineServer(s, err), err);
    s.key = "sb_publishable_TESTKEY123";
    if (const char* url = std::getenv("MS_TEST_URL")) {  // a real project (its own key in MS_TEST_KEY)
        check("parse the project's URL", parseServerAddress(url, s, err), err);
        s.key = std::getenv("MS_TEST_KEY") ? std::getenv("MS_TEST_KEY") : "";
    }
    check("server check", checkOnlineServer(s, err), err);

    Online a;
    std::string name = "Pilot" + run, alt = "Alt" + run;
    check("create account", a.create(s, name, "password123", err) == Online::OK, err);
    check("name as typed", a.displayName() == name && a.username() == std::string("pilot") + run, a.displayName() + " / " + a.username());
    Online dup;
    check("same name, other case: taken", dup.create(s, "PILOT" + run, "password123", err) == Online::REFUSED && err == "That name is taken.", err);
    check("reserved name refused", dup.create(s, "guest", "password123", err) == Online::REFUSED, err);
    check("wrong password", dup.login(s, name, "nope12345", err) == Online::REFUSED && err == "Wrong name or password.", err);

    Stats earn;
    earn.coins = 300; earn.kills = 4; earn.matches = 1; earn.playSeconds = 400;
    a.queueStats(earn);
    std::this_thread::sleep_for(std::chrono::seconds(2));
    Stats got;
    check("stats saved by the background sender", a.fetchStats(got, err) && got.coins == 300 && got.kills == 4, std::to_string(got.coins) + " " + err);
    Stats buy;
    buy.spent = 120; buy.owned.insert("suit_dune"); buy.skin = "suit_dune";
    a.queueStats(buy);
    Stats cheat;
    cheat.coins = 5000000; cheat.owned.insert("suit_chrome");
    a.queueStats(cheat);
    std::this_thread::sleep_for(std::chrono::seconds(2));
    a.fetchStats(got, err);
    check("bought suit kept", got.owned.count("suit_dune") && got.skin == "suit_dune", err);
    check("cheated coins capped", got.coins < 10000, std::to_string(got.coins));

    std::string refresh = a.refreshToken();
    Online b;
    check("stay logged in (resume)", b.resume(s, refresh, err) == Online::OK && b.displayName() == name, err);
    b.logout();
    check("log in on another computer", b.login(s, name, "password123", err) == Online::OK, err);
    check("change password: wrong old one", !b.changePassword("nope12345", "newpass1234", err) && err == "Current password is wrong.", err);
    check("change password", b.changePassword("password123", "newpass1234", err), err);
    Stats none;
    check("the other computer's session ended", !a.fetchStats(none, err) && err == "Your online session has ended. Log in again.", err);
    b.logout();
    check("old password refused", b.login(s, name, "password123", err) == Online::REFUSED, err);
    check("log in with the new password", b.login(s, name, "newpass1234", err) == Online::OK, err);
    Online z;
    std::string nobody = "Nobody" + run;
    for (int i = 0; i < 10; ++i) z.login(s, nobody, "guess" + std::to_string(i) + "xyz", err);
    check("wrong passwords: locked for a while", z.login(s, nobody, "anything123", err) == Online::REFUSED &&
                                                     err == "Too many tries: wait a minute and try again.", err);

    Online c;
    check("create alt", c.create(s, alt, "altpass1234", err) == Online::OK, err);
    check("link: wrong main password", !c.linkMain(name, "bad", err), err);
    check("link alt to main", c.linkMain(name, "newpass1234", err) && c.mainAccount() == std::string("pilot") + run, err);
    Stats w;
    c.fetchStats(w, err);
    check("alt sees the main's wallet", w.owned.count("suit_dune") == 1, std::to_string(w.coins));
    std::string m; std::vector<std::string> alts;
    check("main lists its alt", b.links(m, alts, err) && alts.size() == 1, err);
    check("main lets the alt go", b.unlink(alt, err), err);
    check("report", b.report("Baddie", "spam", {"hi", "bye"}, err), err);
    check("crash report", b.sendCrashReport("{\"what\":\"test\"}", err), err);
    check("delete: wrong password", !c.remove("nope12345", err) && err == "Wrong password.", err);
    check("delete alt", c.remove("altpass1234", err) && !c.loggedIn(), err);
    check("deleted account can't log in", c.login(s, alt, "altpass1234", err) == Online::REFUSED, err);
    check("delete the main too (cleaning up)", b.remove("newpass1234", err), err);
    Online gone;
    check("stay logged in after deleting: refused", gone.resume(s, refresh, err) == Online::REFUSED, err);
    a.logout();
    std::printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
