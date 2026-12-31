-- Martian Seas: the online server checks every change to a player's account.
--
-- The game keeps an account's stats, MarsCoin, MarsGems and what it owns in one
-- storage object, stats/profile, which the game reads, adds to and writes back.
-- A changed copy of the game could write anything there, so before Nakama
-- saves it this compares the new value with the one saved and fixes what isn't
-- allowed:
--   * MarsCoin and MarsGems earned can't go faster than a very good player
--     earns them (counted from the last save, at most half an hour's worth).
--   * The daily reward is worked out here, from the server's clock.
--   * Everything newly owned must be paid for at the shop's price (prices.lua),
--     a one-day item with a MarsGem, and nobody can spend more than they have.
--     What can't be paid for is taken back off the list.
--   * Counts (knockouts, matches, wins, time played) only go up, and not faster
--     than a match allows.
-- Saving still works for honest players exactly as before; a cheater's extra
-- coins or free items simply aren't kept. Deleting the object is refused, so
-- nobody can start over to get round the limits.
--
-- The owner's account (runtime env "owner", "developer1xd" if not set) has
-- unlimited MarsCoin and MarsGems in the game and is not checked.

local nk = require("nakama")
local prices = require("prices")

local COLLECTION, KEY = "stats", "profile"
local META = "stats_meta"            -- server-only: when the account last saved
-- What can be earned is an allowance that builds up with time (on the server's
-- clock) up to a limit, and is used up by what a save adds. Saving more often
-- gains nothing. Rates are well above what a very good player manages.
--               per second    at most (about half an hour's worth)
local RATES = {
  coins   = {2,            3600},
  gems    = {1 / 1200,     2},
  kills   = {0.5,          900},
  matches = {1 / 60,       30},
  play    = {1,            1800},
}
local SHIELD_PRICE, MAX_SHIELDS = 50, 3
local WORKSHOP_MIN, ADDON_MIN = 200, 50   -- the least a Workshop item or an add-on pack item costs
local DAY = 86400

-- The emotes the shop used to sell (players make their own now): what was
-- spent on them is paid back once, when the game adds this mark to "owned".
-- (Keep in step with kOldEmotes in cpp/emotes.hpp.)
local REFUND_MARK = "refund:emotes"
local OLD_EMOTES = {
  emote_serious = 200, emote_happy = 150, emote_mad = 150, emote_sus = 250, emote_gg = 200,
  emote_cool = 300, emote_goofy = 250, emote_point = 150, emote_goodgame = 200, emote_victory = 400,
  emote_loss = 300, emote_sleep = 250, emote_wave = 150, emote_handup = 200, emote_omg = 350,
  emote_tspin = 500, emote_giggle = 250, emote_shock = 200,
}

local function owner_name(context)
  local env = context and context.env or {}
  return string.lower(env["owner"] or "developer1xd")
end

local function now() return math.floor(nk.time() / 1000) end

local function num(v, default)
  if type(v) == "number" then return math.floor(v) end
  return default or 0
end

local function set_of(list)
  local s = {}
  if type(list) == "table" then
    for _, v in ipairs(list) do if type(v) == "string" then s[v] = true end end
  end
  return s
end

local function list_of(set)
  local l = {}
  for k in pairs(set) do l[#l + 1] = k end
  table.sort(l)
  return l
end

-- The daily reward, worked out the same way as the game does (dailyReward in app.cpp).
local function daily(old, today)
  local last, streak = num(old.daily_day, -1), num(old.daily_streak, -1)
  local shields = num(old.shields, -1)
  if shields < 0 then shields = MAX_SHIELDS end
  if last >= today then return nil end
  if last < 0 or streak <= 0 then
    streak = 1
  else
    local missed = today - last - 1
    if missed <= 0 then streak = streak + 1
    elseif shields >= missed then shields = shields - missed; streak = streak + 1
    else streak = 1 end
  end
  return {
    day = today, streak = streak, shields = shields,
    coins = 25 + 5 * math.min(streak - 1, 10),
    gems = (streak % 7 == 0) and 1 or 0,
  }
end

-- What an item costs: MarsCoin, and MarsGems for a day (nil: not a real item).
local function cost_of(id)
  local p = prices[id]
  if p then return p.coins, p.gems end
  if string.sub(id, 1, 15) == "addon:workshop:" then return WORKSHOP_MIN, 0 end
  if string.sub(id, 1, 6) == "addon:" then return ADDON_MIN, 0 end
  return nil
end

-- Tops up the allowances for the seconds since the last save (a new account
-- starts with them full).
local function refill(bank, elapsed)
  bank = bank or {}
  for name, r in pairs(RATES) do
    local have = bank[name]
    if type(have) ~= "number" then have = r[2] end
    bank[name] = math.min(r[2], have + r[1] * math.max(0, elapsed))
  end
  return bank
end

-- old: what is saved (a table, maybe empty); new: what the game wants saved;
-- bank: the allowances (refilled; what this save uses is taken off); t: now.
-- Returns the value to save and a list of what was changed (for the log).
local function check(old, new, bank, t)
  local fixed = {}
  local out = {}
  for k, v in pairs(new) do out[k] = v end

  -- counts only go up, and no faster than the allowance
  local function grow(field, allowance, extra)
    local o, n = num(old[field]), num(new[field])
    if n < o then n = o; fixed[#fixed + 1] = field .. " went down" end
    if allowance then
      local can = math.floor(bank[allowance]) + (extra or 0)
      if n - o > can then n = o + can; fixed[#fixed + 1] = field .. " too fast" end
      bank[allowance] = bank[allowance] - math.max(0, n - o - (extra or 0))
    end
    out[field] = n
    return n - o
  end
  grow("kills", "kills")
  grow("deaths")
  local played = grow("matches", "matches")
  local o, n = num(old.wins), num(new.wins)
  out.wins = math.max(o, math.min(n, o + played))
  if n > out.wins then fixed[#fixed + 1] = "wins too fast" end
  grow("play_seconds", "play")
  for _, f in ipairs({"landmarks", "planets"}) do
    local s = set_of(old[f])
    local added = 0
    for v in pairs(set_of(new[f])) do
      if not s[v] and added < 50 then s[v] = true; added = added + 1 end
    end
    out[f] = list_of(s)
  end

  -- the daily reward: the server's own
  local today = math.floor(t / DAY)
  local d = nil
  if num(new.daily_day, -1) ~= num(old.daily_day, -1) then d = daily(old, today) end
  local shields_now = num(old.shields, -1)
  if shields_now < 0 then shields_now = MAX_SHIELDS end
  if d then
    out.daily_day, out.daily_streak = d.day, d.streak
    shields_now = d.shields
  else
    out.daily_day, out.daily_streak = old.daily_day, old.daily_streak
    if out.daily_day == nil then out.daily_day = -1 end
    if out.daily_streak == nil then out.daily_streak = -1 end
  end

  -- MarsCoin and MarsGems earned
  local coins0, gems0 = num(old.coins), num(old.gems)
  grow("coins", "coins", d and d.coins or 0)  -- the daily reward on top
  grow("gems", "gems", d and d.gems or 0)
  local coins, gems = out.coins, out.gems

  -- what was bought: each new item at its price, shields at 50, one-day items a MarsGem each
  local owned = set_of(old.owned)
  local spent0, gspent0 = num(old.spent), num(old.gems_spent)
  if set_of(new.owned)[REFUND_MARK] and not owned[REFUND_MARK] then
    local back = 0
    for id in pairs(owned) do back = back + (OLD_EMOTES[id] or 0) end
    spent0 = math.max(0, spent0 - back)
    owned[REFUND_MARK] = true
  end
  local want_spent = math.max(spent0, num(new.spent))
  local need = 0
  local buys = {}
  for id in pairs(set_of(new.owned)) do
    if not owned[id] then
      local c = cost_of(id)
      if c == nil or c <= 0 then
        fixed[#fixed + 1] = "can't buy " .. id
      else
        buys[#buys + 1] = {id = id, coins = c}
      end
    end
  end
  table.sort(buys, function(a, b) return a.coins < b.coins end)
  local shields = num(new.shields, -1)
  if shields < 0 then shields = shields_now end
  if shields > MAX_SHIELDS then shields = MAX_SHIELDS end
  local bought_shields = math.max(0, shields - shields_now)
  if shields < shields_now then shields_now = shields end  -- (never more than were there)
  need = bought_shields * SHIELD_PRICE
  for _, b in ipairs(buys) do need = need + b.coins end
  -- the cheapest first: drop the dearest until it adds up
  local spent = math.max(want_spent, spent0 + need)
  while coins - spent < 0 and (#buys > 0 or bought_shields > 0) do
    if bought_shields > 0 then
      bought_shields = bought_shields - 1; need = need - SHIELD_PRICE
    else
      local b = table.remove(buys)
      need = need - b.coins
      fixed[#fixed + 1] = "couldn't afford " .. b.id
    end
    spent = spent0 + need
  end
  if coins - spent < 0 then spent = math.max(spent0, coins) end
  for _, b in ipairs(buys) do owned[b.id] = true end
  out.owned = list_of(owned)
  out.spent = spent

  -- the body they made: one short recipe
  if type(new.body) == "string" and #new.body <= 260 then out.body = new.body else out.body = old.body end

  -- the emotes they made: eight short recipes at most
  if type(new.emotes) == "table" then
    local e = {}
    for i, r in ipairs(new.emotes) do
      if i > 8 then break end
      e[i] = (type(r) == "string" and #r <= 600) and r or "-"
    end
    out.emotes = e
  else
    out.emotes = old.emotes
  end
  out.shields = shields_now + bought_shields

  -- gun looks and Animator clips: short text, a limited number
  local function keep_list(list, oldlist, most, longest)
    if type(list) ~= "table" then return oldlist end
    local kept = {}
    for _, r in ipairs(list) do
      if #kept >= most then break end
      if type(r) == "string" and #r <= longest and not r:find("%s") then kept[#kept + 1] = r end
    end
    return kept
  end
  out.guns = keep_list(new.guns, old.guns, 16, 600)
  out.anims = keep_list(new.anims, old.anims, 24, 5000)

  local rentals = set_of(old.rentals)
  local gspent = math.max(gspent0, num(new.gems_spent))
  local new_rent = {}
  for r in pairs(set_of(new.rentals)) do
    if not rentals[r] then
      local id, ends = string.match(r, "^(.*)@(%d+)$")
      local _, g = cost_of(id or "")
      if id and g and g > 0 then
        local e = math.min(tonumber(ends) or 0, t + DAY + 300)
        new_rent[#new_rent + 1] = id .. "@" .. e
      else
        fixed[#fixed + 1] = "can't rent " .. r
      end
    end
  end
  gspent = math.max(gspent, gspent0 + #new_rent)
  while gems - gspent < 0 and #new_rent > 0 do
    table.remove(new_rent)
    gspent = gspent0 + #new_rent
    fixed[#fixed + 1] = "not enough MarsGems"
  end
  if gems - gspent < 0 then gspent = math.max(gspent0, gems) end
  for _, r in ipairs(new_rent) do rentals[r] = true end
  out.rentals = list_of(rentals)
  out.gems_spent = gspent

  -- what you wear and carry must be yours (or rented now)
  local function has(id)
    if id == nil or id == "" or id == "-" then return true end
    if owned[id] then return true end
    for r in pairs(rentals) do
      local rid, ends = string.match(r, "^(.*)@(%d+)$")
      if rid == id and (tonumber(ends) or 0) > t then return true end
    end
    return false
  end
  for _, f in ipairs({"skin", "weapon", "secondary", "gunskin"}) do
    if type(new[f]) == "string" and not has(new[f]) then
      out[f] = old[f] or ""
      fixed[#fixed + 1] = f .. " not owned"
    end
  end
  return out, fixed
end

-- Linked alts: an alt account shares its main's MarsCoin, MarsGems and items.
-- links/main on the alt names its main, links/alts on the main lists its alts;
-- only the server writes them. The shared things live in the main's profile.
local LINKS = "links"
local EMAIL_DOMAIN = "@players.martianseas.invalid"   -- as the game makes them (online.cpp)
local SHARED_NUM = {"coins", "spent", "gems", "gems_spent"}
local SHARED_SET = {"owned", "rentals"}

local function read_obj(collection, key, uid)
  local r = nk.storage_read({{collection = collection, key = key, user_id = uid}})
  if r[1] then return r[1].value or {}, r[1].version end
  return nil, nil
end

local function main_of(uid)
  local v = read_obj(LINKS, "main", uid)
  if v and type(v.id) == "string" and v.id ~= "" then return v end
  return nil
end

local function alts_of(uid)
  local v = read_obj(LINKS, "alts", uid)
  if v and type(v.alts) == "table" then return v.alts end
  return {}
end

local function write_links(uid, key, value)
  nk.storage_write({{collection = LINKS, key = key, user_id = uid, value = value, permission_read = 1, permission_write = 0}})
end

-- Adds what changed in the shared fields (old -> new) to the main's profile.
local function add_shared_to_main(main_id, old, new)
  for _ = 1, 5 do
    local m, version = read_obj(COLLECTION, KEY, main_id)
    m = m or {}
    for _, f in ipairs(SHARED_NUM) do
      m[f] = num(m[f]) + math.max(0, num(new[f]) - num(old[f]))
    end
    for _, f in ipairs(SHARED_SET) do
      local s = set_of(m[f])
      for v in pairs(set_of(new[f])) do s[v] = true end
      m[f] = list_of(s)
    end
    local ok = pcall(nk.storage_write, {{collection = COLLECTION, key = KEY, user_id = main_id, value = m,
                                         version = version or "*", permission_read = 1, permission_write = 1}})
    if ok then return true end
  end
  nk.logger_warn("linked alt: could not save to the main " .. main_id)
  return false
end

-- link_main {main, password}: the caller becomes an alt of main.
local function rpc_link_main(context, payload)
  local ok, p = pcall(nk.json_decode, payload or "")
  if not ok or type(p) ~= "table" or type(p.main) ~= "string" or type(p.password) ~= "string" then
    error({"main and password needed", 3})
  end
  local me = context.user_id
  local good, main_id, main_name = pcall(nk.authenticate_email, string.lower(p.main) .. EMAIL_DOMAIN, p.password, nil, false)
  if not good or not main_id then error({"wrong name or password for the main account", 16}) end
  if main_id == me then error({"an account can't be its own alt", 3}) end
  if main_of(main_id) then error({"that account is an alt itself", 9}) end
  if main_of(me) then error({"this account is already an alt", 9}) end
  if #alts_of(me) > 0 then error({"this account has alts of its own", 9}) end
  local alts = alts_of(main_id)
  if #alts >= 10 then error({"that account has 10 alts already", 9}) end
  -- what the alt has moves to the main; the alt keeps its own stats
  local mine = read_obj(COLLECTION, KEY, me) or {}
  local bal = math.max(0, num(mine.coins) - num(mine.spent))
  local gbal = math.max(0, num(mine.gems) - num(mine.gems_spent))
  add_shared_to_main(main_id, {coins = 0, gems = 0, spent = 0, gems_spent = 0},
                     {coins = bal, gems = gbal, spent = 0, gems_spent = 0, owned = mine.owned, rentals = mine.rentals})
  mine.spent, mine.gems_spent = num(mine.coins), num(mine.gems)
  nk.storage_write({{collection = COLLECTION, key = KEY, user_id = me, value = mine, permission_read = 1, permission_write = 1}})
  alts[#alts + 1] = {id = me, name = context.username}
  write_links(main_id, "alts", {alts = alts})
  write_links(me, "main", {id = main_id, name = main_name})
  return nk.json_encode({main = main_name})
end

local function drop_alt(main_id, alt_id)
  local kept = {}
  for _, a in ipairs(alts_of(main_id)) do if a.id ~= alt_id then kept[#kept + 1] = a end end
  write_links(main_id, "alts", {alts = kept})
  nk.storage_delete({{collection = LINKS, key = "main", user_id = alt_id}})
end

-- unlink {alt?}: an alt leaves its main, or a main lets an alt (by name) go.
-- The shared things stay with the main.
local function rpc_unlink(context, payload)
  local ok, p = pcall(nk.json_decode, payload or "{}")
  if not ok or type(p) ~= "table" then p = {} end
  local me = context.user_id
  if type(p.alt) == "string" and p.alt ~= "" then
    for _, a in ipairs(alts_of(me)) do
      if string.lower(a.name or "") == string.lower(p.alt) then drop_alt(me, a.id); return "{}" end
    end
    error({"not one of your alts", 5})
  end
  local m = main_of(me)
  if not m then error({"this account is not an alt", 9}) end
  drop_alt(m.id, me)
  return "{}"
end

-- links: {main = name or nil, alts = {names}, wallet = the main's shared things (for an alt)}
local function rpc_links(context, payload)
  local me = context.user_id
  local out = {alts = {}}
  for _, a in ipairs(alts_of(me)) do out.alts[#out.alts + 1] = a.name end
  local m = main_of(me)
  if m then
    out.main = m.name
    local w = read_obj(COLLECTION, KEY, m.id) or {}
    out.wallet = {}
    for _, f in ipairs(SHARED_NUM) do out.wallet[f] = num(w[f]) end
    for _, f in ipairs(SHARED_SET) do out.wallet[f] = list_of(set_of(w[f])) end
  end
  return nk.json_encode(out)
end

local function before_write(context, payload)
  if not context.user_id or context.user_id == "" then return payload end  -- the server itself
  local is_owner = string.lower(context.username or "") == owner_name(context)
  local t = now()
  local bank = nil
  for _, obj in ipairs(payload.objects or {}) do
    if obj.collection == META or obj.collection == LINKS then return nil end
    if obj.collection == COLLECTION and obj.key == KEY then
      local ok, new = pcall(nk.json_decode, obj.value or "")
      if not ok or type(new) ~= "table" then return nil end
      local link = main_of(context.user_id)
      if not is_owner or link then
        local saved = nk.storage_read({{collection = COLLECTION, key = KEY, user_id = context.user_id}})
        local old = (saved[1] and saved[1].value) or {}
        if link then  -- a linked alt: its MarsCoin, MarsGems and items are its main's
          local m = read_obj(COLLECTION, KEY, link.id) or {}
          for _, f in ipairs(SHARED_NUM) do old[f] = num(m[f]) end
          for _, f in ipairs(SHARED_SET) do old[f] = m[f] end
        end
        local meta = nk.storage_read({{collection = META, key = KEY, user_id = context.user_id}})
        local m = (meta[1] and meta[1].value) or {}
        local last = num(m.at, 0)
        bank = refill(m.bank, last > 0 and (t - last) or 0)
        local value, fixed
        if is_owner then value, fixed = new, {} else value, fixed = check(old, new, bank, t) end
        if link then add_shared_to_main(link.id, old, value) end
        if #fixed > 0 then
          nk.logger_warn(string.format("anti-cheat: %s: %s", context.username or context.user_id, table.concat(fixed, ", ")))
        end
        obj.value = nk.json_encode(value)
      end
      -- the time of this save; the next one may earn from here
      nk.storage_write({{collection = META, key = KEY, user_id = context.user_id, value = {at = t, bank = bank},
                         permission_read = 0, permission_write = 0}})
    end
  end
  return payload
end

local function before_delete(context, payload)
  if not context.user_id or context.user_id == "" then return payload end
  for _, id in ipairs(payload.object_ids or {}) do
    if id.collection == COLLECTION or id.collection == META or id.collection == LINKS then return nil end
  end
  return payload
end

-- "test" and "demo" are local test-mode accounts in the game (everything free):
-- no online account may take those names.
local function before_auth(context, payload)
  if payload and payload.create then
    local name = string.lower(payload.username or "")
    if name == "test" or name == "demo" then
      error({"test and demo are only for local test accounts", 3})  -- 3: invalid argument
    end
  end
  return payload
end

nk.register_req_before(before_auth, "AuthenticateEmail")
nk.register_req_before(before_write, "WriteStorageObjects")
nk.register_req_before(before_delete, "DeleteStorageObjects")
nk.register_rpc(rpc_link_main, "link_main")
nk.register_rpc(rpc_unlink, "unlink")
nk.register_rpc(rpc_links, "links")

-- for tests (server/test_checks.lua runs check() without a server)
return {check = check, daily = daily, refill = refill}
