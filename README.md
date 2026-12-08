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

## Guns

![The guns](guns_preview.png)

From weakest to strongest:

| # | Gun | How you get it | What it does |
| --- | --- | --- | --- |
| 1 | **Bob Gun** | Everyone starts with it | Weakest gun: slow, never runs out |
| 2 | **Dust Spitter** (laser) | Common crate | The worst laser: weak, short range beams |
| 3 | Dust Pistol | Common crate | A bit stronger |
| 4 | Sol Laser (laser) | Common crate | Quick, accurate orange beams |
| 5 | Regolith Rifle | Common crate | Fast automatic fire |
| 6 | Tharsis Scattergun | Crate | 7 pellets, deadly up close, short range |
| 7 | Canyon Cutter (laser) | Crate | A rapid green cutting beam that slices through everyone in a line, short range |
| 8 | Plasma Repeater | Uncommon crate | Very fast stream of plasma |
| 9 | Phobos Railgun | Rare crate | Nearly one-shot kills, beam goes through everyone in a line |
| 10 | Ion Lance (laser) | Rare crate | Heavy blue beam that pierces, faster than the railgun |
| 11 | **Laser Pulsar Gun** (laser) | Very rare crate | The best laser: 3 piercing laser pulses per shot |
| 12 | **Black Hole Gun** | Rarest crate (best you can find) | Makes a black hole where it lands that drags people in and crushes them |
| 13 | **Owner Gun** | Only the owner's account | Kills anything instantly, pierces and explodes, never runs out |

Weapon crates are spread around every battle map. They're striped in their
gun's colour, and the rare ones glow. When you take one, it comes back after a
while with a new random gun. Found guns have limited ammo; when one runs out
you switch to your next best. You lose found guns when you die. The number keys pick
from the guns you're carrying: **1** is your weakest, **2** the next, and so
on. **E** and **R** step to the next and previous gun. The bots grab crates too.

### Setting the owner

In `cpp/main.cpp`, put your account name in `OWNER_ACCOUNT`, then run `make`:

```cpp
static constexpr const char* OWNER_ACCOUNT = "YourName";
```

Log into that account and you start every life holding the Owner Gun. It's
empty by default, so nobody has it. In multiplayer the host's game decides who
gets the Owner Gun: you have it in games you host, not in games you join.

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
| 1-9, 0 | pick a gun you carry (1 = weakest) | |
| E / R | next / previous gun | |
| Tab | scoreboard | |
| Q / Esc | back to the menu | back to the menu |

Terminals that support the kitty keyboard protocol (kitty, WezTerm, foot,
Ghostty) report real key releases, so you can hold several keys at once.
Other terminals only repeat the last key you pressed.

## Multiplayer

One person picks **Multiplayer → Host a game**. The game shows the address and
port (default 47100) to share. Everyone else picks **Join a game** and types
those in. Players on another network need the host's port forwarded.
