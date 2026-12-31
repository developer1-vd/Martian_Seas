#!/usr/bin/env bash
# PROTECTED - part of the game's tamper check (see cpp/protected/README.md).
#
# Signs the fingerprint of this code with the owner's key and adds it to
# cpp/protected/signatures.txt, so a build of exactly this code is genuine.
# The key comes from MARTIAN_SEAS_SIGNING_KEY (a GitHub Actions secret); without
# it nothing is signed.
set -euo pipefail
key="${MARTIAN_SEAS_SIGNING_KEY:-}"
root=$(cd "$(dirname "$0")/.." && pwd)
if command -v cygpath > /dev/null; then root=$(cygpath -m "$root"); fi  # Windows: a path cmake understands
fp=$(cmake -DSRC="$root" -DPRINT=1 -P "$root/cmake/fingerprint.cmake" | tr -d '\r\n')
list="$root/cpp/protected/signatures.txt"
if grep -q "^$fp " "$list" 2> /dev/null; then echo "Already signed: $fp"; exit 0; fi
if [ -z "$key" ]; then echo "No signing key: $fp is not signed, so this build counts as a modified copy."; exit 0; fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
printf '%s\n' "$key" > "$tmp/key.pem"
printf '%s' "$fp" > "$tmp/fp"
openssl pkeyutl -sign -rawin -inkey "$tmp/key.pem" -in "$tmp/fp" -out "$tmp/sig"
sig=$(od -An -tx1 -v "$tmp/sig" | tr -d ' \n\r')
printf '%s %s\n' "$fp" "$sig" >> "$list"
echo "Signed: $fp"
