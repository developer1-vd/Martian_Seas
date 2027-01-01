-- Martian Seas online accounts on Supabase (https://supabase.com).
--
-- Run this whole file once in your project's SQL editor (Dashboard -> SQL
-- Editor -> New query -> paste -> Run), then prices.sql. Running it again is
-- safe: it replaces the functions and keeps every account.
--
-- How it fits together
--   * Every table and function here starts with ms_, so nothing else in the
--     project is touched. Supabase Auth isn't used: the game's accounts are a
--     name and a password, kept here (the password as a bcrypt hash). Logging
--     in gives a random session token, kept only as a SHA-256 hash; it lasts
--     until the player logs out elsewhere by changing their password, or goes
--     unused for 90 days. Failed logins and sign-ups are limited per account
--     and per network address.
--   * The game calls only the public ms_* functions, with the project's
--     publishable key; players can't touch the tables (Row Level Security is
--     on with no policies). Every save is checked first:
--       - MarsCoin, MarsGems and counts can't grow faster than a very good
--         player manages (an allowance that refills with time, half an hour's
--         worth at most), and counts never go down.
--       - The daily reward is worked out here, from the server's clock.
--       - Everything newly owned must be paid for at the shop's price
--         (ms_private.prices, from prices.sql), and nobody spends more than
--         they have. What can't be paid for is taken back off.
--     An honest player never notices; a changed copy of the game just doesn't
--     keep its extra coins or free items.
--   * The owner (ms_private.config 'owner', developer1xd) has unlimited
--     MarsCoin and MarsGems in the game and isn't checked.
--   * Accounts are in public.ms_accounts, reports and crash reports in
--     public.ms_reports and public.ms_crash_reports: read them in the Table Editor.
--   * To ban someone (their sessions end at once):
--       update public.ms_accounts set banned = true where username = '<name in lower case>';

create extension if not exists pgcrypto with schema extensions;
create schema if not exists ms_private;
revoke all on schema ms_private from public, anon, authenticated;

-- ---------------------------------------------------------------------------
-- Tables
-- ---------------------------------------------------------------------------
create table if not exists ms_private.config (key text primary key, value text not null);
insert into ms_private.config values ('owner', 'developer1xd') on conflict (key) do nothing;

create table if not exists ms_private.prices (id text primary key, coins int not null, gems int not null);

create table if not exists public.ms_accounts (
  user_id       uuid primary key default gen_random_uuid(),
  username      text not null unique,          -- lower case: "Dev" and "dev" are one account
  display_name  text not null,                 -- as it was typed
  password_hash text not null default '',      -- bcrypt
  banned        boolean not null default false,
  stats         jsonb not null default '{}',
  version       bigint not null default 0,     -- goes up with every save
  main_id       uuid references public.ms_accounts (user_id) on delete set null,  -- a linked alt's main
  created_at    timestamptz not null default now()
);
-- (an earlier version of this file tied accounts to Supabase Auth's users)
alter table public.ms_accounts drop constraint if exists ms_accounts_user_id_fkey;
alter table public.ms_accounts alter column user_id set default gen_random_uuid();
alter table public.ms_accounts add column if not exists password_hash text not null default '';
alter table public.ms_accounts add column if not exists banned boolean not null default false;
create index if not exists ms_accounts_main on public.ms_accounts (main_id);

-- logged-in sessions: the SHA-256 of each token, never the token itself
create table if not exists ms_private.sessions (
  token_hash text primary key,
  user_id    uuid not null references public.ms_accounts (user_id) on delete cascade,
  created_at timestamptz not null default now(),
  used_at    timestamptz not null default now()
);
create index if not exists sessions_user on ms_private.sessions (user_id);

-- failed logins and sign-ups, for the limits (kept a day)
create table if not exists ms_private.attempts (
  kind text not null,     -- 'signup', 'fail' (a wrong password, by account) or 'failip' (by address)
  key  text not null,
  at   timestamptz not null default now()
);
create index if not exists attempts_key on ms_private.attempts (kind, key, at);

-- server-only: when each account last saved, and what it may still earn
create table if not exists ms_private.save_meta (
  user_id uuid primary key references public.ms_accounts (user_id) on delete cascade,
  at      bigint not null default 0,
  bank    jsonb
);

create table if not exists public.ms_reports (
  id bigint generated always as identity primary key,
  at timestamptz not null default now(),
  reporter text not null,
  target text not null,
  reason text not null,
  chat jsonb not null default '[]'
);
create table if not exists public.ms_crash_reports (
  id bigint generated always as identity primary key,
  at timestamptz not null default now(),
  username text not null,
  report jsonb not null
);
create table if not exists ms_private.cheat_log (
  id bigint generated always as identity primary key,
  at timestamptz not null default now(),
  username text not null,
  fixed text[] not null
);

alter table public.ms_accounts enable row level security;
alter table public.ms_reports enable row level security;
alter table public.ms_crash_reports enable row level security;
revoke all on public.ms_accounts, public.ms_reports, public.ms_crash_reports from anon, authenticated;

-- ---------------------------------------------------------------------------
-- Names, passwords, sessions and limits
-- ---------------------------------------------------------------------------
-- (an earlier version of this file made accounts from Supabase Auth sign-ups)
do $$ begin
  if to_regclass('auth.users') is not null then execute 'drop trigger if exists ms_on_new_user on auth.users'; end if;
end $$;
drop function if exists ms_private.on_new_user();

-- The caller's network address, as Supabase's gateway passes it on.
create or replace function ms_private.client_ip() returns text
language sql stable set search_path = '' as $$
  select coalesce(nullif(h ->> 'cf-connecting-ip', ''), nullif(trim(split_part(h ->> 'x-forwarded-for', ',', 1)), ''), 'unknown')
  from (select coalesce(nullif(current_setting('request.headers', true), ''), '{}')::json as h) x
$$;

create or replace function ms_private.attempts_since(p_kind text, p_key text, p_since interval) returns bigint
language sql stable security definer set search_path = '' as $$
  select count(*) from ms_private.attempts where kind = p_kind and key = p_key and at > now() - p_since
$$;

create or replace function ms_private.note_attempt(p_kind text, p_key text) returns void
language sql volatile security definer set search_path = '' as $$
  delete from ms_private.attempts where at < now() - interval '1 day';
  insert into ms_private.attempts (kind, key) values (p_kind, p_key);
$$;

-- Too many wrong passwords lately, for this account or from this address?
create or replace function ms_private.locked(p_user text) returns boolean
language sql stable security definer set search_path = '' as $$
  select ms_private.attempts_since('fail', p_user, interval '15 minutes') >= 10
      or ms_private.attempts_since('failip', ms_private.client_ip(), interval '15 minutes') >= 50
$$;

create or replace function ms_private.name_error(p_name text) returns text
language sql immutable set search_path = '' as $$
  select case
    when length(coalesce(p_name, '')) < 3 or length(p_name) > 12 then 'Name must be 3 to 12 characters.'
    when p_name !~ '^[A-Za-z0-9_-]+$' then 'Use only letters, numbers, _ and -.'
    when lower(p_name) in ('guest', 'player') then 'That name is reserved.'
    when lower(p_name) in ('test', 'demo') then 'test and demo are only for local test accounts. Pick another name.'
  end
$$;

create or replace function ms_private.password_ok(uid uuid, password text) returns boolean
language sql stable security definer set search_path = '' as $$
  select coalesce((select password_hash = extensions.crypt(password, password_hash)
                   from public.ms_accounts where user_id = uid and password_hash like '$2%'), false)
$$;

-- A new session for an account: gives the token (shown to the player once).
create or replace function ms_private.new_session(uid uuid) returns text
language plpgsql volatile security definer set search_path = '' as $$
declare token text := encode(extensions.gen_random_bytes(32), 'hex');
begin
  insert into ms_private.sessions (token_hash, user_id) values (encode(extensions.digest(token, 'sha256'), 'hex'), uid);
  delete from ms_private.sessions where user_id = uid and token_hash in (
    select token_hash from ms_private.sessions where user_id = uid order by used_at desc offset 20);  -- 20 computers at most
  return token;
end $$;

-- The account a session token belongs to (else: the session has ended).
create or replace function ms_private.me(p_token text) returns public.ms_accounts
language plpgsql volatile security definer set search_path = '' as $$
declare p public.ms_accounts; s ms_private.sessions;
begin
  select * into s from ms_private.sessions where token_hash = encode(extensions.digest(coalesce(p_token, ''), 'sha256'), 'hex');
  if found and s.used_at < now() - interval '90 days' then
    delete from ms_private.sessions where token_hash = s.token_hash;
    s := null;
  end if;
  if s.user_id is not null then select * into p from public.ms_accounts where user_id = s.user_id; end if;
  if p.user_id is null or p.banned then
    raise exception using message = case when p.banned then 'This account is banned from the online server.'
                                         else 'Your online session has ended. Log in again.' end, errcode = '28000';
  end if;
  if s.used_at < now() - interval '1 hour' then update ms_private.sessions set used_at = now() where token_hash = s.token_hash; end if;
  return p;
end $$;

-- ---------------------------------------------------------------------------
-- The checks (the same rules the game's own numbers follow)
-- ---------------------------------------------------------------------------
-- A whole number from a JSON field, or d if it isn't a number.
create or replace function ms_private.num(j jsonb, f text, d bigint default 0) returns bigint
language sql immutable set search_path = '' as $$
  select case when jsonb_typeof(j -> f) = 'number' then floor((j ->> f)::numeric)::bigint else d end
$$;

-- The distinct strings of a JSON list, sorted.
create or replace function ms_private.set_of(j jsonb) returns text[]
language sql immutable set search_path = '' as $$
  select coalesce(array_agg(distinct v order by v), '{}') from (
    select (x #>> '{}') collate "C" as v
    from jsonb_array_elements(case when jsonb_typeof(j) = 'array' then j else '[]' end) as e(x)
    where jsonb_typeof(x) = 'string') s
$$;

create or replace function ms_private.sorted(a text[]) returns jsonb
language sql immutable set search_path = '' as $$
  select coalesce(jsonb_agg(v order by v collate "C"), '[]') from (select distinct unnest(a) as v) s
$$;

-- What an item costs in MarsCoin, and whether it can be rented for a MarsGem a day.
create or replace function ms_private.cost_of(id text, out coins int, out gems int)
language plpgsql stable set search_path = '' as $$
begin
  select p.coins, p.gems into coins, gems from ms_private.prices p where p.id = cost_of.id;
  if found then return; end if;
  if left(id, 15) = 'addon:workshop:' then coins := 200; gems := 0;
  elsif left(id, 6) = 'addon:' then coins := 50; gems := 0;
  end if;  -- else both null: not a real item
end $$;

-- The allowances (per second, at most): see RATES in the game's old server notes.
create or replace function ms_private.refill(bank jsonb, elapsed bigint) returns jsonb
language plpgsql immutable set search_path = '' as $$
declare
  rates constant jsonb := '{"coins":[2,3600],"gems":[0.000833333333333333,2],"kills":[0.5,900],"matches":[0.0166666666666667,30],"play":[1,1800]}';
  k text; r jsonb; have float8; out jsonb := coalesce(bank, '{}');
begin
  if jsonb_typeof(out) <> 'object' then out := '{}'; end if;
  for k, r in select * from jsonb_each(rates) loop
    if jsonb_typeof(out -> k) = 'number' then have := (out ->> k)::float8; else have := (r ->> 1)::float8; end if;
    out := out || jsonb_build_object(k, least((r ->> 1)::float8, have + (r ->> 0)::float8 * greatest(0, elapsed)));
  end loop;
  return out;
end $$;

-- The daily reward, worked out the same way as the game (dailyReward in app.cpp).
create or replace function ms_private.daily(old jsonb, today bigint) returns jsonb
language plpgsql immutable set search_path = '' as $$
declare
  last bigint := ms_private.num(old, 'daily_day', -1);
  streak bigint := ms_private.num(old, 'daily_streak', -1);
  shields bigint := ms_private.num(old, 'shields', -1);
  missed bigint;
begin
  if shields < 0 then shields := 3; end if;
  if last >= today then return null; end if;
  if last < 0 or streak <= 0 then
    streak := 1;
  else
    missed := today - last - 1;
    if missed <= 0 then streak := streak + 1;
    elsif shields >= missed then shields := shields - missed; streak := streak + 1;
    else streak := 1;
    end if;
  end if;
  return jsonb_build_object('day', today, 'streak', streak, 'shields', shields,
                            'coins', 25 + 5 * least(streak - 1, 10), 'gems', case when streak % 7 = 0 then 1 else 0 end);
end $$;

-- One count: never down, and no faster than its allowance (plus extra).
create or replace function ms_private.grow(old jsonb, new jsonb, field text, allowance text, extra bigint,
                                           inout bank jsonb, inout fixed text[], inout outv jsonb, out delta bigint)
language plpgsql immutable set search_path = '' as $$
declare
  o bigint := ms_private.num(old, field);
  n bigint := ms_private.num(new, field);
  can bigint;
begin
  if n < o then n := o; fixed := fixed || (field || ' went down'); end if;
  if allowance is not null then
    can := floor((bank ->> allowance)::float8)::bigint + extra;
    if n - o > can then n := o + can; fixed := fixed || (field || ' too fast'); end if;
    bank := bank || jsonb_build_object(allowance, (bank ->> allowance)::float8 - greatest(0, n - o - extra));
  end if;
  outv := outv || jsonb_build_object(field, n);
  delta := n - o;
end $$;

-- Short strings without spaces, at most `most` of them (gun looks, Animator clips).
create or replace function ms_private.keep_list(list jsonb, oldlist jsonb, most int, longest int) returns jsonb
language sql immutable set search_path = '' as $$
  select case when jsonb_typeof(list) <> 'array' or list is null then oldlist else (
    select coalesce(jsonb_agg(x order by i), '[]') from (
      select x, i from jsonb_array_elements(list) with ordinality as e(x, i)
      where jsonb_typeof(x) = 'string' and octet_length(x #>> '{}') <= longest and (x #>> '{}') !~ '[ \t\n\r\f\v]'
      order by i limit most) k)
  end
$$;

-- old: what is saved; new: what the game wants saved; bank: the refilled
-- allowances; t: now (seconds). Gives what to save, the bank after this save,
-- and what was changed.
create or replace function ms_private.check_save(old jsonb, new jsonb, inout bank jsonb, t bigint,
                                                 out value jsonb, out fixed text[])
language plpgsql stable set search_path = '' as $$
declare
  outv jsonb := new;
  played bigint; o bigint; n bigint; d jsonb; today bigint := t / 86400;
  shields_now bigint; f text; s text[]; added int; v text;
  coins bigint; gems bigint;
  owned text[] := ms_private.set_of(old -> 'owned');
  spent0 bigint := ms_private.num(old, 'spent');
  gspent0 bigint := ms_private.num(old, 'gems_spent');
  want_spent bigint; need bigint; spent bigint; gspent bigint;
  buy_ids text[] := '{}'; buy_costs int[] := '{}';
  shields bigint; bought_shields bigint;
  rentals text[] := ms_private.set_of(old -> 'rentals');
  new_rent text[] := '{}'; r text; m text[]; c record; e bigint;
  old_emotes constant jsonb := '{"emote_serious":200,"emote_happy":150,"emote_mad":150,"emote_sus":250,"emote_gg":200,"emote_cool":300,"emote_goofy":250,"emote_point":150,"emote_goodgame":200,"emote_victory":400,"emote_loss":300,"emote_sleep":250,"emote_wave":150,"emote_handup":200,"emote_omg":350,"emote_tspin":500,"emote_giggle":250,"emote_shock":200}';
  back bigint;
begin
  fixed := '{}';
  select g.bank, g.fixed, g.outv into bank, fixed, outv from ms_private.grow(old, new, 'kills', 'kills', 0, bank, fixed, outv) g;
  select g.bank, g.fixed, g.outv into bank, fixed, outv from ms_private.grow(old, new, 'deaths', null, 0, bank, fixed, outv) g;
  select g.bank, g.fixed, g.outv, g.delta into bank, fixed, outv, played from ms_private.grow(old, new, 'matches', 'matches', 0, bank, fixed, outv) g;
  o := ms_private.num(old, 'wins'); n := ms_private.num(new, 'wins');
  outv := outv || jsonb_build_object('wins', greatest(o, least(n, o + played)));
  if n > (outv ->> 'wins')::bigint then fixed := fixed || 'wins too fast'::text; end if;
  select g.bank, g.fixed, g.outv into bank, fixed, outv from ms_private.grow(old, new, 'play_seconds', 'play', 0, bank, fixed, outv) g;
  foreach f in array array['landmarks', 'planets'] loop
    s := ms_private.set_of(old -> f); added := 0;
    foreach v in array ms_private.set_of(new -> f) loop
      if not v = any(s) and added < 50 then s := s || v; added := added + 1; end if;
    end loop;
    outv := outv || jsonb_build_object(f, ms_private.sorted(s));
  end loop;

  -- the daily reward: the server's own
  if ms_private.num(new, 'daily_day', -1) <> ms_private.num(old, 'daily_day', -1) then d := ms_private.daily(old, today); end if;
  shields_now := ms_private.num(old, 'shields', -1);
  if shields_now < 0 then shields_now := 3; end if;
  if d is not null then
    outv := outv || jsonb_build_object('daily_day', d -> 'day', 'daily_streak', d -> 'streak');
    shields_now := (d ->> 'shields')::bigint;
  else
    outv := outv || jsonb_build_object('daily_day', coalesce(old -> 'daily_day', '-1'), 'daily_streak', coalesce(old -> 'daily_streak', '-1'));
  end if;

  -- MarsCoin and MarsGems earned (the daily reward on top)
  select g.bank, g.fixed, g.outv into bank, fixed, outv
    from ms_private.grow(old, new, 'coins', 'coins', coalesce((d ->> 'coins')::bigint, 0), bank, fixed, outv) g;
  select g.bank, g.fixed, g.outv into bank, fixed, outv
    from ms_private.grow(old, new, 'gems', 'gems', coalesce((d ->> 'gems')::bigint, 0), bank, fixed, outv) g;
  coins := (outv ->> 'coins')::bigint; gems := (outv ->> 'gems')::bigint;

  -- the old shop emotes are paid back once, when the game adds the mark
  if 'refund:emotes' = any(ms_private.set_of(new -> 'owned')) and not 'refund:emotes' = any(owned) then
    select coalesce(sum((old_emotes ->> x)::bigint), 0) into back from unnest(owned) x where old_emotes ? x;
    spent0 := greatest(0, spent0 - back);
    owned := owned || 'refund:emotes'::text;
  end if;

  -- what was bought: each new item at its price, shields at 50 (3 at most)
  want_spent := greatest(spent0, ms_private.num(new, 'spent'));
  for v in select x from unnest(ms_private.set_of(new -> 'owned')) x where not x = any(owned) loop
    select * into c from ms_private.cost_of(v);
    if c.coins is null or c.coins <= 0 then fixed := fixed || ('can''t buy ' || v);
    else buy_ids := buy_ids || v; buy_costs := buy_costs || c.coins; end if;
  end loop;
  select coalesce(array_agg(i order by cst, i collate "C"), '{}'), coalesce(array_agg(cst order by cst, i collate "C"), '{}')
    into buy_ids, buy_costs from unnest(buy_ids, buy_costs) as u(i, cst);
  shields := ms_private.num(new, 'shields', -1);
  if shields < 0 then shields := shields_now; end if;
  if shields > 3 then shields := 3; end if;
  bought_shields := greatest(0, shields - shields_now);
  if shields < shields_now then shields_now := shields; end if;
  need := bought_shields * 50 + coalesce((select sum(x) from unnest(buy_costs) x), 0);
  spent := greatest(want_spent, spent0 + need);
  -- cheapest first: drop the dearest until it adds up
  while coins - spent < 0 and (cardinality(buy_ids) > 0 or bought_shields > 0) loop
    if bought_shields > 0 then
      bought_shields := bought_shields - 1; need := need - 50;
    else
      need := need - buy_costs[cardinality(buy_costs)];
      fixed := fixed || ('couldn''t afford ' || buy_ids[cardinality(buy_ids)]);
      buy_ids := buy_ids[1:cardinality(buy_ids) - 1]; buy_costs := buy_costs[1:cardinality(buy_costs) - 1];
    end if;
    spent := spent0 + need;
  end loop;
  if coins - spent < 0 then spent := greatest(spent0, coins); end if;
  owned := owned || buy_ids;
  outv := outv || jsonb_build_object('owned', ms_private.sorted(owned), 'spent', spent);

  -- the body they made: one short recipe
  if jsonb_typeof(new -> 'body') = 'string' and octet_length(new ->> 'body') <= 260 then outv := outv || jsonb_build_object('body', new -> 'body');
  else outv := outv || jsonb_build_object('body', old -> 'body'); end if;
  -- the emotes they made: eight short recipes at most
  if jsonb_typeof(new -> 'emotes') = 'array' then
    outv := outv || jsonb_build_object('emotes', (
      select coalesce(jsonb_agg(case when jsonb_typeof(x) = 'string' and octet_length(x #>> '{}') <= 600 then x else '"-"' end order by i), '[]')
      from jsonb_array_elements(new -> 'emotes') with ordinality as e(x, i) where i <= 8));
  else
    outv := outv || jsonb_build_object('emotes', old -> 'emotes');
  end if;
  outv := outv || jsonb_build_object('shields', shields_now + bought_shields);

  outv := outv || jsonb_build_object('guns', ms_private.keep_list(new -> 'guns', old -> 'guns', 16, 600),
                                     'anims', ms_private.keep_list(new -> 'anims', old -> 'anims', 24, 5000));

  -- one-day rentals: a MarsGem each
  gspent := greatest(gspent0, ms_private.num(new, 'gems_spent'));
  for r in select x from unnest(ms_private.set_of(new -> 'rentals')) x where not x = any(rentals) loop
    m := regexp_match(r, '^(.*)@([0-9]+)$');
    select * into c from ms_private.cost_of(coalesce(m[1], ''));
    if m is not null and c.gems is not null and c.gems > 0 then
      e := least(m[2]::numeric, t + 86400 + 300)::bigint;
      new_rent := new_rent || (m[1] || '@' || e);
    else
      fixed := fixed || ('can''t rent ' || r);
    end if;
  end loop;
  gspent := greatest(gspent, gspent0 + cardinality(new_rent));
  while gems - gspent < 0 and cardinality(new_rent) > 0 loop
    new_rent := new_rent[1:cardinality(new_rent) - 1];
    gspent := gspent0 + cardinality(new_rent);
    fixed := fixed || 'not enough MarsGems'::text;
  end loop;
  if gems - gspent < 0 then gspent := greatest(gspent0, gems); end if;
  rentals := rentals || new_rent;
  outv := outv || jsonb_build_object('rentals', ms_private.sorted(rentals), 'gems_spent', gspent);

  -- what you wear and carry must be yours (or rented now)
  foreach f in array array['skin', 'weapon', 'secondary', 'gunskin'] loop
    if jsonb_typeof(new -> f) = 'string' then
      v := new ->> f;
      if not (v in ('', '-') or v = any(owned) or exists (
                select 1 from unnest(rentals) x, regexp_match(x, '^(.*)@([0-9]+)$') mm
                where mm[1] = v and mm[2]::numeric > t)) then
        outv := outv || jsonb_build_object(f, coalesce(old -> f, '""'));
        fixed := fixed || (f || ' not owned');
      end if;
    end if;
  end loop;
  value := outv;
end $$;

-- ---------------------------------------------------------------------------
-- Linked alts: an alt shares its main's MarsCoin, MarsGems and items, which
-- live in the main's profile.
-- ---------------------------------------------------------------------------
create or replace function ms_private.add_shared_to_main(main uuid, old jsonb, new jsonb) returns void
language plpgsql security definer set search_path = '' as $$
declare m jsonb; f text;
begin
  select stats into m from public.ms_accounts where user_id = main for update;
  if m is null then return; end if;
  foreach f in array array['coins', 'spent', 'gems', 'gems_spent'] loop
    m := m || jsonb_build_object(f, ms_private.num(m, f) + greatest(0, ms_private.num(new, f) - ms_private.num(old, f)));
  end loop;
  foreach f in array array['owned', 'rentals'] loop
    m := m || jsonb_build_object(f, ms_private.sorted(ms_private.set_of(m -> f) || ms_private.set_of(new -> f)));
  end loop;
  update public.ms_accounts set stats = m, version = version + 1 where user_id = main;
end $$;

create or replace function ms_private.wallet(main uuid) returns jsonb
language sql stable security definer set search_path = '' as $$
  select jsonb_build_object('coins', ms_private.num(stats, 'coins'), 'spent', ms_private.num(stats, 'spent'),
                            'gems', ms_private.num(stats, 'gems'), 'gems_spent', ms_private.num(stats, 'gems_spent'),
                            'owned', ms_private.sorted(ms_private.set_of(stats -> 'owned')),
                            'rentals', ms_private.sorted(ms_private.set_of(stats -> 'rentals')))
  from public.ms_accounts where user_id = main
$$;

drop function if exists ms_private.me();

-- ---------------------------------------------------------------------------
-- What the game calls (POST /rest/v1/rpc/<name>). Failures that must still be
-- counted (a wrong password) come back as {error}, since raising an error
-- would undo the count; the rest raise.
-- ---------------------------------------------------------------------------
-- (the earlier versions, without session tokens)
drop function if exists public.ms_account();
drop function if exists public.ms_get_stats();
drop function if exists public.ms_save_stats(jsonb, bigint);
drop function if exists public.ms_link_main(text, text);
drop function if exists public.ms_unlink(text);
drop function if exists public.ms_report(text, text, jsonb);
drop function if exists public.ms_crash_report(jsonb);
drop function if exists public.ms_delete_account(text);

-- A new account: {token, username, display_name} or {error}.
create or replace function public.ms_signup(p_name text, p_password text) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare e text := ms_private.name_error(p_name); ip text := ms_private.client_ip(); uid uuid;
begin
  if e is not null then return jsonb_build_object('error', e); end if;
  if length(coalesce(p_password, '')) < 8 or length(p_password) > 200 then
    return jsonb_build_object('error', 'Online passwords must be at least 8 characters.');
  end if;
  if ms_private.attempts_since('signup', ip, interval '1 hour') >= 10 then
    return jsonb_build_object('error', 'Too many tries: wait a minute and try again.');
  end if;
  insert into public.ms_accounts (username, display_name, password_hash)
  values (lower(p_name), p_name, extensions.crypt(p_password, extensions.gen_salt('bf', 10)))
  on conflict (username) do nothing
  returning user_id into uid;
  if uid is null then return jsonb_build_object('error', 'That name is taken.'); end if;
  perform ms_private.note_attempt('signup', ip);
  return jsonb_build_object('token', ms_private.new_session(uid), 'username', lower(p_name), 'display_name', p_name);
end $$;

-- Logging in: {token, username, display_name} or {error}.
create or replace function public.ms_login(p_name text, p_password text) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare p public.ms_accounts; low text := lower(coalesce(p_name, ''));
begin
  if ms_private.locked(low) then return jsonb_build_object('error', 'Too many tries: wait a minute and try again.'); end if;
  select * into p from public.ms_accounts where username = low;
  if p.user_id is null or not ms_private.password_ok(p.user_id, coalesce(p_password, '')) then
    perform ms_private.note_attempt('fail', low);
    perform ms_private.note_attempt('failip', ms_private.client_ip());
    return jsonb_build_object('error', 'Wrong name or password.');  -- the same either way
  end if;
  if p.banned then return jsonb_build_object('error', 'This account is banned from the online server.'); end if;
  return jsonb_build_object('token', ms_private.new_session(p.user_id), 'username', p.username, 'display_name', p.display_name);
end $$;

create or replace function public.ms_logout(p_token text) returns jsonb
language sql volatile security definer set search_path = '' as $$
  delete from ms_private.sessions where token_hash = encode(extensions.digest(coalesce(p_token, ''), 'sha256'), 'hex');
  select '{}'::jsonb;
$$;

-- Checks the password (counting a wrong one) for the account behind a session.
create or replace function ms_private.check_password(p public.ms_accounts, p_password text) returns boolean
language plpgsql volatile security definer set search_path = '' as $$
begin
  if ms_private.locked(p.username) then return false; end if;
  if ms_private.password_ok(p.user_id, coalesce(p_password, '')) then return true; end if;
  perform ms_private.note_attempt('fail', p.username);
  perform ms_private.note_attempt('failip', ms_private.client_ip());
  return false;
end $$;

-- A new password; every other session (other computers) ends. {} or {error}.
create or replace function public.ms_change_password(p_token text, p_old text, p_new text) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare p public.ms_accounts := ms_private.me(p_token);
begin
  if not ms_private.check_password(p, p_old) then
    return jsonb_build_object('error', case when ms_private.locked(p.username) then 'Too many tries: wait a minute and try again.'
                                            else 'Current password is wrong.' end);
  end if;
  if length(coalesce(p_new, '')) < 8 or length(p_new) > 200 then
    return jsonb_build_object('error', 'Online passwords must be at least 8 characters.');
  end if;
  if p_new = p_old then return jsonb_build_object('error', 'That is the password you have now.'); end if;
  update public.ms_accounts set password_hash = extensions.crypt(p_new, extensions.gen_salt('bf', 10)) where user_id = p.user_id;
  delete from ms_private.sessions
   where user_id = p.user_id and token_hash <> encode(extensions.digest(p_token, 'sha256'), 'hex');
  return '{}';
end $$;

-- {id, username, display_name, main, alts, wallet (for an alt)}
create or replace function public.ms_account(p_token text) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare p public.ms_accounts := ms_private.me(p_token); main text;
begin
  select username into main from public.ms_accounts where user_id = p.main_id;
  return jsonb_build_object('id', p.user_id, 'username', p.username, 'display_name', p.display_name, 'main', main,
    'alts', (select coalesce(jsonb_agg(username order by username), '[]') from public.ms_accounts where main_id = p.user_id),
    'wallet', case when p.main_id is null then null else ms_private.wallet(p.main_id) end);
end $$;

-- {value, version, main, wallet}: the account's stats (an alt's wallet is its main's)
create or replace function public.ms_get_stats(p_token text) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare p public.ms_accounts := ms_private.me(p_token); main text;
begin
  select username into main from public.ms_accounts where user_id = p.main_id;
  return jsonb_build_object('value', p.stats, 'version', p.version, 'main', main,
                            'wallet', case when p.main_id is null then null else ms_private.wallet(p.main_id) end);
end $$;

-- Saves the stats if nobody saved since `version` (else {conflict: true}: read
-- again and retry). Everything is checked first; gives {version}.
create or replace function public.ms_save_stats(p_token text, p_value jsonb, p_version bigint) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare
  p public.ms_accounts := ms_private.me(p_token);
  t bigint := floor(extract(epoch from now()))::bigint;
  owner text := (select lower(value) from ms_private.config where key = 'owner');
  is_owner boolean;
  old jsonb; meta ms_private.save_meta; bank jsonb; value jsonb := p_value; fixed text[] := '{}'; f text;
  shared jsonb;
begin
  select * into p from public.ms_accounts where user_id = p.user_id for update;
  if p.version <> p_version then return jsonb_build_object('conflict', true); end if;
  if jsonb_typeof(p_value) <> 'object' or octet_length(p_value::text) > 400000 then raise exception 'Those stats are not right.'; end if;
  is_owner := p.username = owner;
  if not is_owner or p.main_id is not null then
    old := p.stats;
    if p.main_id is not null then  -- a linked alt: its MarsCoin, MarsGems and items are its main's
      shared := ms_private.wallet(p.main_id);
      foreach f in array array['coins', 'spent', 'gems', 'gems_spent', 'owned', 'rentals'] loop
        old := old || jsonb_build_object(f, shared -> f);
      end loop;
    end if;
    select * into meta from ms_private.save_meta where user_id = p.user_id;
    bank := ms_private.refill(meta.bank, case when coalesce(meta.at, 0) > 0 then t - meta.at else 0 end);
    if not is_owner then
      select c.bank, c.value, c.fixed into bank, value, fixed from ms_private.check_save(old, p_value, bank, t) c;
    end if;
    if p.main_id is not null then perform ms_private.add_shared_to_main(p.main_id, old, value); end if;
    if cardinality(fixed) > 0 then insert into ms_private.cheat_log (username, fixed) values (p.username, fixed); end if;
  end if;
  insert into ms_private.save_meta (user_id, at, bank) values (p.user_id, t, bank)
    on conflict (user_id) do update set at = excluded.at, bank = excluded.bank;
  update public.ms_accounts set stats = jsonb_strip_nulls(value), version = version + 1 where user_id = p.user_id;
  return jsonb_build_object('version', p.version + 1);
end $$;

-- The caller becomes an alt of p_main (its password proves it's yours). {main} or {error}.
create or replace function public.ms_link_main(p_token text, p_main text, p_password text) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare
  me public.ms_accounts := ms_private.me(p_token);
  m public.ms_accounts;
  bal bigint; gbal bigint;
begin
  select * into m from public.ms_accounts where username = lower(coalesce(p_main, ''));
  if ms_private.locked(lower(coalesce(p_main, ''))) then return jsonb_build_object('error', 'Too many tries: wait a minute and try again.'); end if;
  if m.user_id is null or not ms_private.check_password(m, p_password) then
    if m.user_id is null then perform ms_private.note_attempt('failip', ms_private.client_ip()); end if;
    return jsonb_build_object('error', 'Wrong name or password for the main account.');
  end if;
  if m.user_id = me.user_id then return jsonb_build_object('error', 'An account can''t be its own alt.'); end if;
  if m.main_id is not null then return jsonb_build_object('error', 'That account is an alt itself.'); end if;
  if me.main_id is not null then return jsonb_build_object('error', 'This account is already an alt.'); end if;
  if exists (select 1 from public.ms_accounts where main_id = me.user_id) then
    return jsonb_build_object('error', 'This account has alts of its own, so it can''t be an alt.');
  end if;
  if (select count(*) from public.ms_accounts where main_id = m.user_id) >= 10 then
    return jsonb_build_object('error', 'That account has 10 alts already.');
  end if;
  -- what the alt has moves to the main; the alt keeps its own stats
  bal := greatest(0, ms_private.num(me.stats, 'coins') - ms_private.num(me.stats, 'spent'));
  gbal := greatest(0, ms_private.num(me.stats, 'gems') - ms_private.num(me.stats, 'gems_spent'));
  perform ms_private.add_shared_to_main(m.user_id, '{}',
    jsonb_build_object('coins', bal, 'gems', gbal, 'owned', me.stats -> 'owned', 'rentals', me.stats -> 'rentals'));
  update public.ms_accounts
     set stats = stats || jsonb_build_object('spent', ms_private.num(stats, 'coins'), 'gems_spent', ms_private.num(stats, 'gems')),
         version = version + 1, main_id = m.user_id
   where user_id = me.user_id;
  return jsonb_build_object('main', m.username);
end $$;

-- An alt leaves its main (p_alt empty), or a main lets an alt go. The shared
-- things stay with the main.
create or replace function public.ms_unlink(p_token text, p_alt text default '') returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare me public.ms_accounts := ms_private.me(p_token);
begin
  if coalesce(p_alt, '') <> '' then
    update public.ms_accounts set main_id = null where main_id = me.user_id and username = lower(p_alt);
    if not found then raise exception 'That account is not one of your alts.'; end if;
  else
    if me.main_id is null then raise exception 'This account is not an alt.'; end if;
    update public.ms_accounts set main_id = null where user_id = me.user_id;
  end if;
  return '{}';
end $$;

create or replace function public.ms_report(p_token text, p_target text, p_reason text, p_chat jsonb) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare me public.ms_accounts := ms_private.me(p_token);
begin
  if (select count(*) from public.ms_reports where reporter = me.username and at > now() - interval '1 hour') >= 30 then
    raise exception 'Too many reports: try again later.';
  end if;
  insert into public.ms_reports (reporter, target, reason, chat)
  values (me.username, left(coalesce(p_target, ''), 64), left(coalesce(p_reason, ''), 500),
          case when jsonb_typeof(p_chat) = 'array' and octet_length(p_chat::text) < 20000 then p_chat else '[]' end);
  return '{}';
end $$;

create or replace function public.ms_crash_report(p_token text, p_report jsonb) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare me public.ms_accounts := ms_private.me(p_token);
begin
  if (select count(*) from public.ms_crash_reports where username = me.username and at > now() - interval '1 hour') >= 20 then
    return '{}';
  end if;
  if octet_length(coalesce(p_report, '{}')::text) > 100000 then raise exception 'That crash report is too big.'; end if;
  insert into public.ms_crash_reports (username, report) values (me.username, coalesce(p_report, '{}'));
  return '{}';
end $$;

-- Deletes the caller's account and everything it has, once the password is right. {} or {error}.
create or replace function public.ms_delete_account(p_token text, p_password text) returns jsonb
language plpgsql volatile security definer set search_path = '' as $$
declare me public.ms_accounts := ms_private.me(p_token);
begin
  if not ms_private.check_password(me, p_password) then
    return jsonb_build_object('error', case when ms_private.locked(me.username) then 'Too many tries: wait a minute and try again.'
                                            else 'Wrong password.' end);
  end if;
  delete from public.ms_accounts where user_id = me.user_id;
  return '{}';
end $$;

-- Only the game's functions can be called; nothing else is reachable.
revoke all on all functions in schema ms_private from public, anon, authenticated;
do $$
declare f text;
begin
  foreach f in array array['ms_signup(text, text)', 'ms_login(text, text)', 'ms_logout(text)', 'ms_change_password(text, text, text)',
                           'ms_account(text)', 'ms_get_stats(text)', 'ms_save_stats(text, jsonb, bigint)',
                           'ms_link_main(text, text, text)', 'ms_unlink(text, text)', 'ms_report(text, text, text, jsonb)',
                           'ms_crash_report(text, jsonb)', 'ms_delete_account(text, text)'] loop
    execute format('revoke all on function public.%s from public', f);
    execute format('grant execute on function public.%s to anon, authenticated', f);
  end loop;
end $$;
