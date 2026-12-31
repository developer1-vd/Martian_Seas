# Tests the online server's account checks (modules/martian_seas.lua) against a
# running test server: docker compose up -d, then python3 tests/check_accounts.py
# It makes test accounts (honest..., cheater..., daily..., renter...).
import json, urllib.request, base64, time, sys
B = "http://127.0.0.1:7350"
def req(method, path, body=None, token=None, basic=False):
    h = {"Content-Type": "application/json"}
    if basic: h["Authorization"] = "Basic " + base64.b64encode(b"defaultkey:").decode()
    elif token: h["Authorization"] = "Bearer " + token
    r = urllib.request.Request(B + path, data=None if body is None else json.dumps(body).encode(), headers=h, method=method)
    try:
        with urllib.request.urlopen(r) as f: return f.status, json.loads(f.read() or b"{}")
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b"{}")
def login(name):
    st, j = req("POST", f"/v2/account/authenticate/email?create=true&username={name}", {"email": name + "@test.invalid", "password": "password123"}, basic=True)
    assert st == 200, (st, j)
    tok = j["token"]; st, a = req("GET", "/v2/account", token=tok)
    return tok, a["user"]["id"]
def read(tok, uid):
    st, j = req("POST", "/v2/storage", {"object_ids": [{"collection": "stats", "key": "profile", "user_id": uid}]}, token=tok)
    objs = j.get("objects", [])
    return (json.loads(objs[0]["value"]), objs[0]["version"]) if objs else ({}, "*")
def save(tok, uid, change):
    v, ver = read(tok, uid)
    for k, x in change.items():
        if isinstance(x, list) and k not in ("emotes", "guns", "anims"): v[k] = sorted(set(v.get(k, [])) | set(x))
        elif isinstance(x, list): v[k] = x
        elif isinstance(x, (int, float)) and k not in ("shields", "daily_day", "daily_streak"): v[k] = v.get(k, 0) + x
        else: v[k] = x
    st, j = req("PUT", "/v2/storage", {"objects": [{"collection": "stats", "key": "profile", "value": json.dumps(v), "version": ver, "permission_read": 1, "permission_write": 1}]}, token=tok)
    return st, read(tok, uid)[0]
results = []
def check(name, ok, detail=""):
    results.append(ok); print(("PASS " if ok else "FAIL ") + name + ("  (" + detail + ")" if detail else ""))
run = str(int(time.time()))[-6:]
tok, uid = login("honest" + run)
st, v = save(tok, uid, {"coins": 250, "kills": 3, "matches": 1, "play_seconds": 300})
check("honest player keeps what they earned", st == 200 and v["coins"] == 250 and v["kills"] == 3, f"coins {v.get('coins')}")
st, v = save(tok, uid, {"spent": 120, "owned": ["suit_dune"], "skin": "suit_dune"})
check("buying a suit they can afford works", "suit_dune" in v["owned"] and v["spent"] == 120 and v["skin"] == "suit_dune")
tok2, uid2 = login("cheater" + run)
st, v = save(tok2, uid2, {"coins": 1000000})
check("a million MarsCoin is cut to the earning limit", v["coins"] <= 3600, f"kept {v['coins']}")
st, v = save(tok2, uid2, {"coins": 1000000})
check("right away again: nothing more", v["coins"] <= 3600 + 5, f"kept {v['coins']}")
for i in range(20): save(tok2, uid2, {"coins": 100, "gems": 1})
v, _ = read(tok2, uid2)
check("twenty quick saves gain (almost) nothing", v["coins"] <= 3600 + 5 and v.get("gems", 0) <= 2, f"coins {v['coins']} gems {v.get('gems')}")
st, v = save(tok2, uid2, {"owned": ["suit_phobos", "gun_burst", "suit_fake", "map_newares"], "weapon": "gun_burst"})
c = v.get("coins", 0)
check("free items are paid for out of their balance", v["spent"] >= 600 and v["coins"] - v["spent"] >= 0, f"spent {v['spent']} of {c}")
check("an early-access gun can't be bought with MarsCoin", "gun_burst" not in v["owned"] and v.get("weapon", "") != "gun_burst")
check("a made-up item isn't kept", "suit_fake" not in v["owned"])
st, v = save(tok2, uid2, {"owned": ["suit_founder", "suit_flare", "gun_owner"]})
check("owner-only and unreleased items aren't kept", not any(x in v["owned"] for x in ("suit_founder", "suit_flare", "gun_owner")))
tok5, uid5 = login("renter" + run)
st, v = save(tok5, uid5, {"rentals": ["suit_flare@" + str(int(time.time()) + 999999)], "skin": "suit_flare"})
check("a one-day item without a MarsGem isn't kept", not v.get("rentals") and v.get("skin") != "suit_flare", str(v.get("rentals")))
st, v = save(tok2, uid2, {"rentals": ["suit_flare@" + str(int(time.time()) + 999999)], "gems_spent": 1, "skin": "suit_flare"})
ends = int(v["rentals"][0].split("@")[1]) if v.get("rentals") else 0
check("with a MarsGem it's rented, for one day only", v.get("skin") == "suit_flare" and ends <= time.time() + 86400 + 300, f"{v.get('rentals')}")
st, v = save(tok2, uid2, {"kills": 100000, "wins": 5000})
check("100000 knockouts at once are cut down", v["kills"] < 1000 and v["wins"] < 100, f"kills {v['kills']} wins {v['wins']}")
st, j = req("DELETE", "/v2/storage?object_ids.collection=stats&object_ids.key=profile", token=tok2)
st2, j2 = req("PUT", "/v2/storage/stats", {"object_ids": [{"collection": "stats", "key": "profile"}]}, token=tok2)
v, _ = read(tok2, uid2)
check("deleting the account's stats to start over is refused", bool(v), f"status {st}/{st2}")
st, j = req("PUT", "/v2/storage", {"objects": [{"collection": "stats_meta", "key": "profile", "value": json.dumps({"at": 0})}]}, token=tok2)
check("writing the server's own record is refused", st != 200, f"status {st}")
tok3, uid3 = login("daily" + run)
today = int(time.time()) // 86400
st, v = save(tok3, uid3, {"daily_day": today, "daily_streak": 500, "coins": 25, "gems": 9})
check("the daily reward uses the server's streak, not the player's", v["daily_day"] == today and v["daily_streak"] == 1 and v["gems"] <= 2 and v["coins"] == 25, f"streak {v['daily_streak']} gems {v['gems']}")
tok4, uid4 = login("developer1xd")
st, v = save(tok4, uid4, {"coins": 1000000, "owned": ["suit_founder"]})
check("the owner's account is not limited", v["coins"] >= 1000000 and "suit_founder" in v["owned"])
tok5, uid5 = login("refund" + run)
st, v = save(tok5, uid5, {"coins": 250, "matches": 1, "play_seconds": 300})
st, v = save(tok5, uid5, {"owned": ["emote_happy"]})
check("the old shop emotes can't be bought any more", "emote_happy" not in v.get("owned", []) and v.get("spent", 0) == 0, f"{v.get('owned')}")
st, v = save(tok5, uid5, {"owned": ["refund:emotes"], "spent": -500})
check("the emote refund pays back only what was spent on emotes", "refund:emotes" in v["owned"] and v.get("spent", 0) == 0, f"spent {v.get('spent')}")
st, v = save(tok5, uid5, {"emotes": ["e,x", "-"] + ["y" * 2000] + ["-"] * 9})
check("at most eight emotes, none too long", len(v.get("emotes", [])) == 8 and v["emotes"][2] == "-" and v["emotes"][0] == "e,x", f"{len(v.get('emotes', []))}")
st, v = save(tok5, uid5, {"body": "b,100,100,100,100,100,0," + "0" * 70 + ",-,0"})
check("a custom body is kept", v.get("body", "").startswith("b,100"), str(v.get("body"))[:20])
st, v = save(tok5, uid5, {"body": "b" * 5000})
check("a huge body is refused", v.get("body", "").startswith("b,100"), str(len(v.get("body", ""))))
look = "G,-1,Red%20Comet,0204030104020302648c645abe28321e1e285adcff,-,0,3,130,-,-,-,-"
clip = "C1,2,160,0,27:00080040098a220248a250308002"
st, v = save(tok5, uid5, {"guns": [look, look + "x"], "anims": [clip]})
check("gun looks and Animator clips are kept", v.get("guns") == [look, look + "x"] and v.get("anims") == [clip], f"{v.get('guns')}")
st, v = save(tok5, uid5, {"guns": [look] * 30 + ["g" * 500, "a b"], "anims": ["c" * 6000]})
check("at most 16 gun looks, none too long or with spaces", len(v.get("guns", [])) == 16 and all(len(g) <= 400 and " " not in g for g in v["guns"]),
      f"{len(v.get('guns', []))}")
check("an Animator clip over 5000 characters is dropped", not v.get("anims"), repr(v.get("anims")))
for name in ("test", "Demo"):
    st, j = req("POST", f"/v2/account/authenticate/email?create=true&username={name.lower()}", {"email": name.lower() + run + "@test.invalid", "password": "password123"}, basic=True)
    check(f"nobody can make an online account called {name}", st >= 400, f"status {st}")
# linked alts share MarsCoin, MarsGems and items, kept on the main
def login_game(name):  # as the game makes accounts, so link_main can check the password
    st, j = req("POST", f"/v2/account/authenticate/email?create=true&username={name}", {"email": name + "@players.martianseas.invalid", "password": "password123"}, basic=True)
    assert st == 200, (st, j)
    tok = j["token"]; st, a = req("GET", "/v2/account", token=tok)
    return tok, a["user"]["id"]
def rpc(tok, id, payload):
    st, j = req("POST", f"/v2/rpc/{id}", json.dumps(payload), token=tok)
    return st, json.loads(j.get("payload") or "{}") if st == 200 else j
tm, um = login_game("main" + run)
ta, ua = login_game("alt" + run)
tx, ux = login_game("other" + run)
save(tm, um, {"coins": 100})
save(ta, ua, {"coins": 60, "kills": 3})
st, j = rpc(ta, "link_main", {"main": "main" + run, "password": "wrong-password"})
check("linking needs the main's password", st >= 400, f"status {st}")
st, j = rpc(ta, "link_main", {"main": "main" + run, "password": "password123"})
check("an alt links to its main", st == 200 and j.get("main") == "main" + run, f"{st} {j}")
vm, _ = read(tm, um)
check("the alt's MarsCoin move to the main", vm.get("coins", 0) - vm.get("spent", 0) == 160, f"{vm.get('coins')} {vm.get('spent')}")
st, j = rpc(ta, "links", {})
check("the alt sees the main's wallet", j.get("main") == "main" + run and j["wallet"]["coins"] - j["wallet"]["spent"] == 160, str(j)[:120])
# the alt earns, as the game saves it: read its own object with the main's wallet on top, add, write
v, ver = read(ta, ua)
for f in ("coins", "spent", "gems", "gems_spent"): v[f] = j["wallet"][f]
v["owned"], v["rentals"] = j["wallet"]["owned"], j["wallet"]["rentals"]
v["coins"] += 40; v["kills"] = v.get("kills", 0) + 2
st, r = req("PUT", "/v2/storage", {"objects": [{"collection": "stats", "key": "profile", "value": json.dumps(v), "version": ver, "permission_read": 1, "permission_write": 1}]}, token=ta)
vm, _ = read(tm, um); va, _ = read(ta, ua)
check("what an alt earns goes to the main", vm.get("coins", 0) - vm.get("spent", 0) == 200, f"{vm.get('coins')} {vm.get('spent')}")
check("an alt keeps its own knockouts", va.get("kills") == 5 and vm.get("kills", 0) == 0, f"{va.get('kills')} {vm.get('kills')}")
st, j = rpc(tx, "link_main", {"main": "alt" + run, "password": "password123"})
check("an alt can't be a main", st >= 400, f"status {st}")
st, j = rpc(tm, "link_main", {"main": "other" + run, "password": "password123"})
check("a main can't become an alt", st >= 400, f"status {st}")
st, r = req("PUT", "/v2/storage", {"objects": [{"collection": "links", "key": "main", "value": json.dumps({"id": um, "name": "x"}), "permission_read": 1, "permission_write": 1}]}, token=tx)
check("players can't write links themselves", st >= 400, f"status {st}")
st, j = rpc(tm, "links", {})
check("the main lists its alt", j.get("alts") == ["alt" + run], str(j))
st, j = rpc(tm, "unlink", {"alt": "alt" + run})
st2, j2 = rpc(ta, "links", {})
check("a main can unlink an alt", st == 200 and not j2.get("main"), f"{st} {j2}")
print(f"{sum(results)}/{len(results)} passed")
