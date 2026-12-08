# Martian_Seas
Cool game taking place on Mars.

![Martian Seas screenshots](martian_seas_preview.png)

A 3D shooter drawn in full colour right in your terminal, written in C++ with
no extra libraries.

## Build and run

```bash
cd cpp
make
./martian_seas
```

Use a terminal with 24-bit colour (most modern ones). A bigger window gives a
sharper picture.

## The flag

At the top of `cpp/main.cpp`:

```cpp
static constexpr bool BLACKHOLE = true;
```

- `true`: plays the animated black hole and saves it as `blackhole.gif`
- `false`: starts **Martian Seas**

Change it and run `make` again.

## Modes

| Menu | What it is |
| --- | --- |
| Singleplayer | You against 7 bots: Free For All, Team Deathmatch or Last Man Standing |
| Multiplayer | Host or join a game over the network. Bots fill every empty slot and step aside when people join |
| Explore Mars | Walk the surface, find 8 landmarks, watch day turn to night. At the lander, press U to launch into space |
| Explore Space | Fly around Mars, Phobos, Deimos, Earth, Jupiter, the Sun... and something strange far away. Fly into Mars to land |

**Free For All:** first to 15 kills wins. **Team Deathmatch:** team Ares vs.
team Olympus, first to 30. **Last Man Standing:** 3 lives each; the last one left
wins. Matches also end after 5-6 minutes.

## Accounts

When the game starts you can **log in**, **create an account** or **play as a
guest**. An account keeps your stats between games: matches played and won,
kills, deaths, kill/death ratio, landmarks found on Mars, worlds visited in
space, and time played. See them under **Account → My stats**, where you can
also change your password, log out or delete the account. Guests play the same
game, but nothing is saved.

Accounts are stored on your own computer in `~/.martian_seas/accounts.tsv`
(only you can read it). Passwords are never saved, only a salted and
stretched SHA-256 hash of them. Set `MARTIAN_SEAS_HOME` to keep accounts in a
different folder.

In multiplayer, your stats go to the account you're logged into on your own
computer. Accounts aren't shared between computers, so another player could
use the same name as you.

## Controls

| Key | On foot | In space |
| --- | --- | --- |
| W / S | forward / back | thrust forward / back |
| A / D | step sideways | turn |
| ← → (or J / L) | turn | turn |
| ↑ ↓ | forward / back | nose up / down |
| Space | fire | brake |
| Tab | scoreboard | |
| Q / Esc | back to the menu | back to the menu |

Terminals that support the kitty keyboard protocol (kitty, WezTerm, foot,
Ghostty) report real key releases, so you can hold several keys at once.
Other terminals only repeat the last key you pressed.

## Multiplayer

One person picks **Multiplayer → Host a game**. The game shows the address and
port (default 47100) to share. Everyone else picks **Join a game** and types
those in. Players on another network need the host's port forwarded.
