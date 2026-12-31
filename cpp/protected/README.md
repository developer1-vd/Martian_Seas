# Protected: the tamper check

**Do not change anything in this folder, `cmake/fingerprint.cmake`,
`tools/sign-build.sh` or `.github/workflows/sign.yml` unless the owner asks for
it.** `.github/CODEOWNERS` makes the owner review every change to them.

## What it does

- At every build, `cmake/fingerprint.cmake` hashes all of the game's code
  (`cpp/`, `CMakeLists.txt`) into a **fingerprint**. Not counted: the
  `BLACKHOLE` switch in `cpp/main.cpp`, the black hole itself
  (`cpp/blackhole.*`), the vendored Vulkan headers, and `signatures.txt`.
- `signatures.txt` holds the owner's **Ed25519 signatures** of the
  fingerprints of genuine versions. The game is built with the one that fits
  its code, if there is one.
- At start, `integrity.cpp` checks that signature with the owner's public key
  (with [TweetNaCl](https://tweetnacl.cr.yp.to/), public domain). If the code
  was changed, the fingerprint is different, no signature fits, and the game
  shows **HACKED COPY**.
- From there, only the **owner** or an online account listed in
  `integrity.cpp` as a **developer, tester or admin** can turn on **dev mode**.
  Local accounts don't count, because anyone can make one with any name. Even
  in dev mode a modified copy plays **bot matches only**: no hosting, joining,
  exploring, shop or daily reward, and nothing is saved.

## Signing

The private key is the GitHub Actions secret `MARTIAN_SEAS_SIGNING_KEY`
(Settings -> Secrets and variables -> Actions). On every push,
`.github/workflows/sign.yml` signs the new code's fingerprint and commits it
to `signatures.txt`, so the code in the repository always runs as genuine. The
release and Pages builds also sign themselves before building. Without the
secret nothing new gets signed, and any code changed since the last signature
counts as modified.

To sign by hand (the key in a file):

    MARTIAN_SEAS_SIGNING_KEY="$(cat key.pem)" tools/sign-build.sh

To see the screen in a genuine build: `MARTIAN_SEAS_PRETEND_MODIFIED=1`.

## What it can't do

The code is open source. Someone who rebuilds the game can delete the check
or put in a key of their own. It stops casual changes, and modified copies
can't earn or save anything. The real protection for coins, purchases and
accounts is the server-side checks.
