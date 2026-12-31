#!/usr/bin/env bash
# Tests server/supabase/schema.sql with the game's own client code (cpp/online.cpp):
# Supabase's login service (GoTrue) and database API (PostgREST) run in Docker
# on a fresh Postgres, behind a small stand-in for Supabase's gateway, then
# client_test.cpp signs up, saves, cheats, links alts, reports and deletes.
#   server/supabase/tests/run.sh [build dir]
# Needs Docker, psql, python3, g++ and a configured build (cmake -B build), for mbedtls.
set -euo pipefail
cd "$(dirname "$0")/../../.."
BUILD=${1:-build}
T=$(mktemp -d)
NET=ms-sb-test
SECRET=super-secret-jwt-token-with-at-least-32-characters
cleanup() {
    docker rm -f ms-sb-pg ms-sb-auth ms-sb-rest >/dev/null 2>&1 || true
    docker network rm $NET >/dev/null 2>&1 || true
    [ -n "${GW:-}" ] && kill "$GW" 2>/dev/null || true
    rm -rf "$T"
}
trap cleanup EXIT
cleanup; T=$(mktemp -d)

MBED_INC=$(find "$BUILD" -path "*mbedtls-src/include" -type d | head -1)
MBED_LIB=$(find "$BUILD" -name libmbedtls.a -printf "%h\n" | head -1)
[ -n "$MBED_INC" ] && [ -n "$MBED_LIB" ] || { echo "configure and build $BUILD first (cmake -B $BUILD && cmake --build $BUILD)"; exit 1; }
g++ -std=c++17 -O1 -DMARTIAN_SEAS_VERSION=\"test\" -Icpp -I"$MBED_INC" server/supabase/tests/client_test.cpp \
    cpp/online.cpp cpp/accounts.cpp cpp/i18n.cpp cpp/json.cpp cpp/net.cpp cpp/censor.cpp cpp/tls.cpp \
    -L"$MBED_LIB" -lmbedtls -lmbedx509 -lmbedcrypto -lpthread -o "$T/client_test"

docker network create $NET >/dev/null
docker run -d --name ms-sb-pg --network $NET -e POSTGRES_PASSWORD=pw -p 127.0.0.1:55432:5432 postgres:16 >/dev/null
export PGPASSWORD=pw
P="psql -h 127.0.0.1 -p 55432 -U postgres -v ON_ERROR_STOP=1 -q"
for _ in $(seq 60); do $P -c "select 1" >/dev/null 2>&1 && break; sleep 1; done
# what a Supabase project has before anything of ours
$P <<'SQL'
create schema extensions; create extension pgcrypto with schema extensions;
create role anon nologin; create role authenticated nologin; create role service_role nologin bypassrls;
create role authenticator login password 'pw' noinherit; grant anon, authenticated, service_role to authenticator;
create role supabase_auth_admin login password 'pw' createrole; create schema auth authorization supabase_auth_admin;
grant usage on schema auth, public, extensions to anon, authenticated, service_role;
grant create on database postgres to supabase_auth_admin;
alter role supabase_auth_admin set search_path = auth;
SQL
docker run -d --name ms-sb-auth --network $NET -p 127.0.0.1:9999:9999 \
    -e GOTRUE_API_HOST=0.0.0.0 -e PORT=9999 -e API_EXTERNAL_URL=http://localhost:54321 -e GOTRUE_SITE_URL=http://localhost \
    -e GOTRUE_DB_DRIVER=postgres -e "GOTRUE_DB_DATABASE_URL=postgres://supabase_auth_admin:pw@ms-sb-pg:5432/postgres?search_path=auth" \
    -e GOTRUE_JWT_SECRET=$SECRET -e GOTRUE_JWT_EXP=3600 -e GOTRUE_JWT_AUD=authenticated -e GOTRUE_JWT_DEFAULT_GROUP_NAME=authenticated \
    -e GOTRUE_EXTERNAL_EMAIL_ENABLED=true -e GOTRUE_MAILER_AUTOCONFIRM=true -e GOTRUE_DISABLE_SIGNUP=false \
    supabase/gotrue:v2.177.0 >/dev/null
for _ in $(seq 60); do curl -s 127.0.0.1:9999/health | grep -q version && break; sleep 1; done
# a project that already has a table of its own called profiles (Supabase's
# starter templates make one): schema.sql must leave it alone
$P <<'SQL'
create table public.profiles (id uuid primary key references auth.users on delete cascade, updated_at timestamptz,
  username text unique, full_name text, avatar_url text, website text);
SQL
$P -f server/supabase/schema.sql 2>&1 | grep -v NOTICE || true
$P -f server/supabase/schema.sql 2>&1 | grep -v NOTICE || true   # running it twice must be fine
$P -f server/supabase/prices.sql
docker run -d --name ms-sb-rest --network $NET -p 127.0.0.1:3000:3000 -e PGRST_DB_URI=postgres://authenticator:pw@ms-sb-pg:5432/postgres \
    -e PGRST_DB_SCHEMAS=public -e PGRST_DB_ANON_ROLE=anon -e PGRST_JWT_SECRET=$SECRET postgrest/postgrest:v12.2.12 >/dev/null
python3 server/supabase/tests/gateway.py & GW=$!
for _ in $(seq 30); do curl -s 127.0.0.1:3000/ >/dev/null 2>&1 && curl -s 127.0.0.1:54321/ >/dev/null 2>&1 && break; sleep 1; done

mkdir -p "$T/home"
HOME="$T/home" XDG_DATA_HOME="$T/home" "$T/client_test" "$RANDOM"
[ "$($P -At -c "select count(*) from public.profiles")" = 0 ] && echo "PASS the project's own profiles table untouched"
