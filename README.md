# Martian_Seas
Cool game taking place on Mars.

![Martian Seas screenshots](martian_seas_preview.png)

A 3D shooter on Mars, written in C++ with [raylib](https://www.raylib.com)
(OpenGL 3.3), with a second build that draws everything with **Vulkan 1.3**.
Astronauts, guns, rovers, SUVs and spaceships are all modelled
in code; Mars and the sky use the Mars texture and the nebula skybox in
`assets/textures`.

## Play in your browser

The **demo** runs in a web browser with WebGL 2 (Chrome, Edge, Firefox, Safari):
**https://developer1-vd.github.io/Martian_Seas/play.html**, from the game's site,
https://developer1-vd.github.io/Martian_Seas/. It has the single-player game:
battles against bots and exploring Mars and space, with accounts kept in the
browser. It works on phones and tablets with touch controls. Multiplayer, chat,
voice chat and online accounts are in the downloads.

## Download

Ready-made builds for **Windows**, **macOS** and **Linux** are on the
[Releases page](https://github.com/developer1-vd/martian_seas/releases).
Unzip and run the OpenGL 3.3 version (start with this one) or the Vulkan 1.3 version:

| | OpenGL 3.3 | Vulkan 1.3 |
|---|---|---|
| Windows | `martian_seas.exe` | `martian_seas_vk.exe` |
| macOS | *Martian Seas.app* | *Martian Seas (Vulkan).app* |
| Linux | `martian_seas` | `martian_seas_vk` |

On Windows and Linux keep the `assets` folder next to the programs; the macOS
apps carry their own. The downloads always start the game, whatever the flag
below says.

The programs are not code-signed, so Windows SmartScreen and macOS Gatekeeper ask
before the first run: on Windows choose *More info*, then *Run anyway*; on macOS
right-click the app and choose *Open*. The macOS Vulkan app carries its own Vulkan
loader and MoltenVK.

### The app icon

All three systems show the Martian Seas icon: Windows on the `.exe`, the window
and the taskbar; macOS in the Finder and the Dock; Linux on the window. On Linux,
run `./install-desktop-entry.sh` once in the unzipped folder to put both versions,
with the icon, in your applications menu (`--remove` takes them out again).
The icons are in `assets/icon/` and are drawn by `tools/make_icon.py`
(`python3 tools/make_icon.py` redraws them; it needs numpy and Pillow).

To publish a new release, set the version in `CMakeLists.txt` (`project(... VERSION x.y.z ...)`,
shown on the start screen; players need the same version to play together),
add a `## vx.y.z` section to `CHANGELOG.md` (the release page shows it), then
push a tag that starts with `v`:

```bash
git tag v1.4.0 && git push origin v1.4.0
```

`.github/workflows/release.yml` builds all three on every push; on a `v` tag it
also attaches the zips to a release.

## Build and run

You need CMake 3.16+, a C++17 compiler and an OpenGL 3.3 graphics driver.
raylib is downloaded automatically the first time (or install it and CMake
uses yours).

```bash
cmake -S . -B build
cmake --build build -j
./build/martian_seas
```

On macOS the build makes app bundles: `open build/martian_seas.app`.

On Linux you also need the usual X11/OpenGL development packages, for example
`sudo apt install libgl-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev`.
The build copies `assets/` next to the program; set `MARTIAN_SEAS_ASSETS` to
point somewhere else.

## The Vulkan version

The same build also makes `martian_seas_vk`, the game drawn with Vulkan 1.3
instead of OpenGL. It looks and plays the same: same menus, maps, shadows,
lighting, bloom and post-processing.

```bash
./build/martian_seas_vk
```

It is built when CMake finds the Vulkan headers, the loader and
`glslangValidator`, which all come with the [Vulkan SDK](https://vulkan.lunarg.com).
On Debian/Ubuntu: `sudo apt install libvulkan-dev glslang-tools`.
Turn it off with `-DMARTIAN_SEAS_VULKAN=OFF`. You need a GPU and driver with
Vulkan 1.3 (any recent NVIDIA, AMD or Intel driver; MoltenVK on macOS).

How it works:

- `cpp/vk/vkr.cpp` is the renderer core: device and swapchain, two frames in
  flight, textures with mipmaps made on the GPU, render targets, pipelines
  (dynamic rendering, synchronization2 and dynamic cull and depth state) and a
  batch for text, 2D shapes and billboards.
- `cpp/vk/raylib_vk.cpp` provides the raylib functions the game calls (window
  and input through GLFW, 2D drawing, fonts through stb_truetype, images
  through stb_image), so the game code is shared by both builds.
- `cpp/vk/gfx_vk.cpp` draws the lit scene: the same sun shadow map,
  supersampled HDR scene, bloom chain and filmic post pass as the OpenGL
  renderer in `cpp/gl/`.
- `cpp/vk/shaders/` holds the GLSL 450 shaders, compiled to SPIR-V when you build.

Set `MARTIAN_SEAS_VK_VALIDATION=1` to turn on the Vulkan validation layer
(if it is installed) and print what it finds.

## The flag

At the top of `cpp/main.cpp`:

```cpp
static constexpr bool BLACKHOLE = true;
```

- `true`: plays the animated black hole in the terminal and saves it as `blackhole.gif`
- `false`: starts **Martian Seas**

Change it and build again. Builds configured with `-DMARTIAN_SEAS_FORCE_GAME=ON`
(as the downloads are) start the game either way.

## Hacked copies (the tamper check)

Every build fingerprints the game's code, and only versions the owner has
signed run normally. Change the code (flipping `BLACKHOLE` doesn't count) and
the game opens on a **HACKED COPY** screen. Only the owner, or an online
account listed as a developer, tester or admin, can turn on **dev mode** from
there, and even then a changed copy plays **bot matches only**, with nothing
saved. GitHub Actions signs each push with the owner's key (the secret
`MARTIAN_SEAS_SIGNING_KEY`). How it works, and what it can't stop:
[cpp/protected/README.md](cpp/protected/README.md).

## Graphics

- **Sharp at any size.** The 3D scene is drawn at up to twice the window's
  resolution (4K for a 1080p window) and scaled down smoothly, so edges and
  textures stay crisp. The window can be resized or made fullscreen (F11) and
  everything, including the text and HUD, rebuilds itself for the new size.
- **Its own window bar.** The game draws its own title bar in place of the
  system's: drag it to move the window, double-click it to maximize, and use
  its fullscreen, minimize, maximize and close buttons. The window's edges
  still resize it. The bar hides in fullscreen and while the mouse is captured
  in a match. Settings -> Window bar switches back to the system's bar.
  Text uses real fonts drawn large and scaled down, never stretched pixels.
  The font is [Martian Mono](https://github.com/evilmartians/mono) by Evil
  Martians (SIL Open Font License, `assets/fonts/MartianMono-OFL.txt`), in a
  slightly narrow cut so menus fit. The home screen is set in
  [Anton](https://github.com/googlefonts/AntonFont) and
  [Fira Sans Extra Condensed](https://github.com/mozilla/Fira) (both SIL Open
  Font License, `assets/fonts/Anton-OFL.txt` and
  `assets/fonts/FiraSansExtraCondensed-OFL.txt`).
- **Quality settings:** Ultra (4K supersampled), High, Standard. With *Auto
  quality* on, the game steps down by itself if your computer can't keep up.
- Textures use mipmaps and 16x anisotropic filtering, so the ground stays
  sharp into the distance. Ground sand is 2048x2048; rock, cliff and metal
  are 1024x1024.
- **Lighting and shaders.** Physically based lighting in linear colour: glossy
  and metal surfaces reflect the sky (the gold visors mirror the horizon and
  sun), soft sun shadows from a 4096x4096 shadow map, sky light from above
  and red dust bounce light from below, contact shadows where things meet the
  ground, bump detail on sand, rock and cliffs, and height fog that glows
  toward the sun. The picture is rendered in HDR, then bloom (lights, flames,
  the sun), a filmic tone curve, a light colour grade, a light sharpening
  and a vignette are applied.
- **Ray-traced look, in real time.** Effects that march rays through the
  frame's depth buffer give much of what ray tracing gives, on any graphics
  card and in the browser:
  - *Reflections:* seas ripple in the wind and mirror the shore, the rocks,
    the bases and the people on them. Polished ice on ice worlds does the
    same, with the sky where a ray escapes the picture.
  - *Light shafts:* looking toward the sun, its light streams through the
    dusty air in rays, cut into beams by cliffs, walls and rocks.
  - *Ambient occlusion:* corners, creases and the ground under and around
    things get the soft darkening that bounced light leaves.

  - *Film look:* sunlit dust drifting through the air (thicker in storms and
    during the doomsday rocket), depth of field that keeps what you look at
    sharp and softens the far distance, lens flares from bright lights, a
    hint of lens fringing toward the corners, cool shadows and warm
    highlights, and fine film grain.

  These run in the OpenGL and Vulkan versions and the browser demo; *Auto
  quality* lowers the resolution first and turns them off only as a last resort.
- **Astronauts** are sculpted, not stacked from boxes: each body part is a
  smooth distance-field shape (torso, chest, shoulders and backpack with its
  oxygen tanks blended into one piece; tapered arms and legs with cloth folds
  and pleated knee and elbow joints; boots with toe caps and tread; gloves
  with jointed fingers; an EVA helmet with a big curved gold visor set into a
  raised rim, brow lamps, side comms pods and a camera) meshed at
  start-up into a dense, seamless surface with smooth normals and painted
  colours. Details on top: chest control module with screen and dials, hoses,
  rocket nozzles, team shoulder pads, wrist computer and a mirrored gold
  visor. Astronauts more than 16 m away use a lighter mesh.
- **High-poly models.** Every box part is bevelled, the astronaut's suit is
  padded and rounded with capsule-shaped arms and legs, and tyres have
  rounded sidewalls, hubs and tread. Cliffs and the border wall are finely
  divided and carved by 3D noise into crags and ledges. The ground has one
  vertex per metre with small ripples, boulders are detailed and chipped, and
  the moons and asteroids are dense, cratered meshes.
- **Mars** in space uses the real Mars map with a glowing atmosphere edge.
  **Phobos** and **Deimos** are lumpy cratered moons, and you can also see them
  crossing the sky from the surface.
- **Procedural planets:** every launch into space makes a new solar system with
  5-7 randomly generated worlds: gas giants with storms and rings, rocky,
  icy, lava and ocean planets, each with its own name.
- Kitbashing in a match: pick up parts knocked-out players drop, press K to
  snap them onto your gun on the spot, or put up a barricade (K then 5).
- Custom modes (start screen): make a mode from rules (teams, lives, score,
  time, gravity, damage, weapons, paradoxes), save it, play it or host it.
- Guns of their own (Gun maker > Its own gun): set every number yourself, kept
  fair: no stronger than the strongest gun in the shop, checked by every machine.
- The Vivid look (Settings > Colour style): rich sun-drenched colour, punchy
  contrast, heat shimmer in the distance and sun streaks. Classic is the old look.
- Day and night on Mars, blue Martian sunsets, a golden hour after sunrise and
  before sunset (long shadows and gold light), and stars and the nebula at night.

## Modes

The game opens on a start screen: the Martian Seas logo over a slow flight past
Mars, with every option on one screen. Pick any tile with the mouse or the arrow
keys. You play as a guest until you log in from the **Log in** tile.

| Menu | What it is |
| --- | --- |
| Singleplayer | You against 7 bots: Free For All, Team Deathmatch, Last Man Standing, Gun Game or King of the Hill |
| Multiplayer | Host or join a game over the network. Bots fill every empty slot and step aside when people join |
| Survival | Everyone together (you, your friends and the bots) against worlds crashing into Mars. Play it from its tile, or pick it when you host |
| Explore Mars | Find 8 landmarks on a big map while the sun rises and sets. At the lander, press U to launch into space |
| Explore Space | Fly your ship around Mars, Phobos, Deimos, the Sun, the generated planets... and a black hole far away. Fly into Mars, a moon or a planet to land on it. **J** opens the star map: warp to five other star systems |

**Free For All:** first to 15 kills wins. **Team Deathmatch:** team Ares vs.
team Olympus, first to 30. **Last Man Standing:** 3 lives each; the last one left
wins. **Gun Game:** every knockout moves you to the next of 14 guns (pistol
first, Black Hole Gun last); a knockout with the last one wins, and a melee
knockout moves your victim down one. **King of the Hill:** whoever stands
nearest the flag inside the gold ring scores; 45 seconds wins. Matches also
end after 5-6 minutes.

### Survival

Nobody fights anybody: the whole server is on one side, and the attacks come
out of the sky. There are 14 waves. Most are a moon or a planet falling toward
Mars: its health bar is under the compass, and you all shoot it until it bursts
before the countdown runs out. If it lands, it smashes into the edge of the
map, throws everyone about, and takes a bite out of the **Mars** bar (less if
you shot most of it away). Every few waves a meteor storm blows in from another
star system: big burning rocks rain down for 40-50 seconds. Shoot them in the
air; each one that lands hurts whoever is under it and chips at Mars.

| Wave | What comes | From |
| --- | --- | --- |
| 1 | Deimos | the moon of Mars |
| 2 | Phobos | the other moon of Mars |
| 3 | Meteor storm | Alpha Centauri |
| 4 | Ceres | the asteroid belt |
| 5 | Io | Jupiter |
| 6 | Europa | Jupiter |
| 7 | Meteor storm | Sirius |
| 8 | Mercury | the inner Solar System |
| 9 | Ganymede | Jupiter |
| 10 | Titan | Saturn |
| 11 | Meteor storm | Betelgeuse |
| 12 | Venus | the inner Solar System |
| 13 | The Moon | Earth |
| 14 | **EARTH** | the final boss |

Each world is bigger and tougher than the last (and tougher again for every
extra person on the server). Destroy Earth and Mars survives: everyone wins.
If the Mars bar reaches zero, Mars has fallen.

**Oil and upgrades.** Four pumpjacks nod away around the map (orange triangles
on the minimap), each filling its tank with oil; the glowing gauge on the tank
shows how full it is. Stand next to one to pump its oil into your suit. Press
**U** (or **Upgrade** on a touch screen) to spend it on your weapons: each level
adds 40% damage and fires a little faster, up to level 9, and every level costs
more oil than the last (25, 50, 90, 140, 200, 280, 380, 500). Guns never run
out of ammo in Survival: oil is what you need. Bots fetch oil and upgrade too.

## Where on Mars

Battles and Explore Mars can happen anywhere on the planet. After you pick a mode,
the game asks **Where on Mars?**:

| Site | The ground there |
| --- | --- |
| Jezero Crater | an old lake bed ringed by crater walls |
| Gale Crater | Mount Sharp rises in layered terraces |
| Valles Marineris | a winding canyon cuts across the arena |
| Olympus Mons | the whole map tilts down the volcano's flank |
| Hellas Planitia | a low basin of rolling dunes |
| Utopia Planitia | flat plains peppered with craters |
| Noctis Labyrinthus | a maze of collapsed valleys |
| North Polar Cap | layered ice and frozen dust, with mesas |
| Arsia Mons (shop, 400) | a caldera ringed by steep lava walls |
| Medusae Fossae (shop, 450) | wind-carved ridges and long dunes |
| Elysium Planitia (shop, 300) | smooth lava plains where InSight listened |
| Hebes Chasma (shop, 550) | a closed canyon with a mesa in the middle |
| Argyre Basin (shop, 600) | a frosty impact basin in the far south |
| South Polar Cap (shop, 700) | ice pits and frozen cliffs at the bottom of Mars |
| New Ares City (shop, 900) | civilization: a grid of streets, skyscrapers and towers with lit windows, habitats, parks and a flag in the central square |
| Olympus Spaceport (shop, 800) | civilization: landing pads, hangars, a control tower and fuel tanks |
| Hellas Dome Colony (shop, 750) | civilization: glass domes with farms inside, and a hub building |
| Old Jezero Town (shop, 650) | civilization: the first settlement, little houses and blocks of flats round a square with a monument |
| Anywhere | a random latitude and longitude; the same spot always gives the same kind of ground, and spots past 75° are icy |
| Another world... | Phobos, or a planet from beyond Mars (see below) |

The ground is real terrain, not just a picture. You walk up gentle slopes but not
cliffs (use the jetpack), hills and crater rims block shots and line of sight,
buildings are levelled into the slope, and the minimap shades the hills. When you
host a game, everyone who joins lands at the same place. Landing from space puts
you down where your ship touched the planet.

## Other worlds

Battles and exploring also work away from Mars. Pick **Another world...** at the
bottom of the **Where on Mars?** list, or fly into one in Explore Space.

| World | What it is like |
| --- | --- |
| Phobos | grey dust and craters under a black, starry sky, with Mars filling the sky. Gravity is a third of Mars's: you jump much higher |
| A rocky world | bare rock under a strange sky, in one of several colour schemes |
| A frozen world | ice plains and frozen ridges under a pale blue sky |
| A volcanic world | black basalt cut by glowing lava cracks, under an orange sky |
| A world of shallow seas | sandy shores, with water filling the low ground |

Every world other than Phobos is made up on the spot and gets a name such as
"Zorvax Prime". Each one has its own gravity, which the menu shows next to the
name: heavier worlds keep you closer to the ground. Gas giants have nothing to
stand on, so your ship bounces off them.

**Landing on planets in Explore Space.** The planets the game generates in each
solar system are real places. Fly into any rocky, frozen, volcanic or ocean
planet (or Phobos or Deimos) and you land where you touched it. Its name, look and
gravity match what you saw from orbit. Walk to the lander and press **U** to take
off again: you are back in the same solar system, next to the world you left,
and the places you already discovered stay discovered.

## The doomsday rocket

Now and then, a giant rocket lifts off on the horizon of Mars. Watch it climb,
start to wobble and tumble, then explode. The sky turns red, the ground shakes,
burning wreckage rains down and glowing cracks split the ground. Then Mars is
destroyed:

- **In a battle,** the match ends with nobody winning, and the next match starts
  on a new Mars.
- **In Explore Mars,** your lander's autopilot gets you off just in time. You
  watch from space as Mars breaks into slabs drifting apart round a fading
  molten glow. Mars stays destroyed for the rest of that trip. Choose
  **Explore Mars** or **Explore Space** on the start screen for a whole new one.
- **In Explore Space,** you may see the rocket climb out of Mars and blow it apart
  right in front of you.

Falling wreckage can knock you out in a battle (it counts for nobody). While
exploring, it only knocks you about. **Settings > Doomsday rocket** sets how
often it comes: **sometimes** (the default; about one battle in three), **often**,
or **never**. In multiplayer, the host's setting decides, and everyone sees the
same rocket.

## Time paradoxes

Every so often during a match, time goes wrong for a while. A label under the
score says which paradox is on and how long it has left. It's one of these, at
random:

| Paradox | What happens |
|---|---|
| **Rewind** | The picture winds back like a tape, and everyone on foot is pulled back to where they were 5 seconds ago, with the health they had then. Grenades in the air were never thrown. |
| **Slow time** | For 10 seconds everything runs at under half speed: people, bullets, grenades, the clock. |
| **Fast time** | For 10 seconds everything runs at 1.7 times the speed. |
| **Time stopped** | For 6 seconds everyone stands frozen except one person, picked at random. If it's you, go! Grenades hang in the air until time starts again. |
| **Echoes of the past** | For 15 seconds glowing copies of everyone walk the paths they took 6 seconds ago. They're harmless, but they can give away where someone went. |
| **The ancient seas** | The seas Mars had billions of years ago come back for 25 seconds and fill the low ground. Wading and swimming are slow, the water holds you up, and it softens a hard landing. |

**Settings > Time paradoxes** sets how often they come: **sometimes** (the
default; about every two minutes), **often**, or **never**. In multiplayer, the
host's setting decides and everyone has the same paradox; the official servers
use *sometimes*.

## Flying and vehicles

| | How it works |
| --- | --- |
| **Jump** | Space. Gravity on Mars is light, so jumps are floaty |
| **Jetpack** | Hold Space in the air. It climbs at a steady rate, brakes a fall hard, and lets you fly sideways faster than you can steer a jump. Fuel runs out and refills when you land |
| **Wingsuit** | Press G in the air and fly it like an elytra. Look down to dive: the fall turns into speed. Look up to climb: speed turns back into height, until you run out of it and sink. Turn to bend your flight path. Space fires the jetpack along your aim like a rocket. The view widens as you speed up. Flying into a wall or diving into the ground fast hurts; a shallow landing slides you along the sand |
| **Rover** | Fast and light. 2 seats: the driver steers, the passenger shoots |
| **SUV** | A pressurised truck. 4 seats, tough, and people inside can't be shot (shoot the SUV instead) |
| **Sky Skiff** | A hover flyer with 2 seats. W/S throttle, A/D turn, Space up, Ctrl down |

Walk up to a vehicle and press **F** to get in (drivers take the first seat),
**F** again to get out. You can get out of a Sky Skiff in mid-air and open your
wingsuit. Vehicles run people over, can be shot to pieces, and come back to
where they started a little later. Explore Mars has two of each.

## Animation

Every astronaut has a full rig: hips, knees, ankles, shoulders, elbows and head.
They walk and run with planted feet (the stride follows the ground actually
covered), swing their arms against their legs, lean into runs and turns, turn
their legs to strafe and run backwards when backpedalling. Both hands hold the
gun (two-bone IK), which kicks on every shot, drops while running and snaps up to
fire. Jumps tuck the knees, falls reach for the ground, landings squash, jetpacks
dangle the legs, hits make you flinch, and a killed astronaut topples over. This
works the same for bots and for other players in multiplayer.

## Cameras

Press **V** to switch between:

- **First person** - through your helmet, with your gun in view
- **Over the shoulder** - close behind and to the right
- **Chase** - further back; best for driving and flying
- **Orbit** - slowly circles you (great for looking at your astronaut)
- **Top down** - a view from high above

In Explore Space, **V** switches between **Cockpit**, **Chase** and **Orbit**.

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
on. **E** / **R** or the mouse wheel step to the next and previous gun. The bots grab crates too.

### Setting the owner

In `cpp/main.cpp`, put your account name in `OWNER_ACCOUNT`, then build again:

```cpp
static constexpr const char* OWNER_ACCOUNT = "YourName";
```

Log into that account and you start every life holding the Owner Gun. It is
set to `developer1xd`; the name is matched without regard to capitals. Set it
to `""` and nobody has it. In multiplayer the host's game decides who
gets the Owner Gun: you have it in games you host, not in games you join.


### Melee and grenades

- **Melee** (X or right click): a quick strike with your gun at whoever is
  right in front of you, for 55 damage and a knock-back. It also ends your
  spawn protection.
- **Grenades** (Z): everyone respawns with 2 and can carry 3; medkits
  give one back. A grenade arcs (thrown a little above where you aim),
  bounces off walls and the ground, blinks faster as its fuse runs down and
  goes off after 2.6 seconds, hurting enemies within about 3 m (and throwing
  them back) and damaging enemy vehicles and rover bots.
- Bots use both: they strike when you get too close and lob grenades from
  mid range.

### Emotes

You make your own emotes. Open the shop's **Emotes** tab: it has eight
slots, and picking one opens the **Emote maker**. It costs nothing.

- **Poses**: up to four. For each, slide the arms up and out, bend the
  elbows, open the hands, turn, nod and tilt the head, and lean, sway, twist,
  crouch or hop. The body moves smoothly from one pose to the next in a loop.
- **Beat** is how long each pose takes, **Length** how long the emote plays
  (1 to 10 seconds), **Spin** turns you round while it plays, and **Dancing
  feet** steps in time.
- **Draw the face**: click dots on a 15 by 9 grid to light them on your
  visor (drag to draw, right-click to rub out, **Mirror** copies the left half
  onto the right). Turn on **Second face** to draw another one that takes
  turns with the first, for blinking or talking. Pick the face's colour.
- **Says**: what floats over your head while it plays (up to 40 letters;
  rude words are blanked out).

The astronaut on the right plays it as you go (**Q** and **E** turn it). Save
it, and it is on your account.

In a game hold **H** for the emote wheel, point the mouse at one and let go,
or press its number (1 to 8) while holding H; on a touch screen, tap **Emote**
and then one. Everyone in the match sees your emotes exactly as you made them:
they are sent to the host when you join. You can walk during an emote;
shooting, melee, a grenade, the wingsuit or getting in a vehicle ends it.

The emotes the shop used to sell are gone. If you bought any, the MarsCoin you
spent on them are paid back once, the next time you log in (the online server
checks it).

### Your body and your own 3D models

The shop's **Body** tab opens the **Body maker**. It is free, and it changes
only how you look: everyone keeps the same hitbox, so a small body is no
harder to hit.

- **Shape**: height, build (shoulders and chest), head size, arm and leg
  length.
- **Helmet**: Round, Tall, Wide or Robot (a box head with a screen for a face).
- **Parts**: horns, antennae, ears, wings, a tail, a big backpack and a halo,
  each with its own colour and size.
- **Walk** (the second page, or Tab): pick a walk style (Normal, Swagger,
  Robot, Bouncy, Sneaky, March, Waddle, Zombie, Stroll) or make your own with
  sliders for stride, step speed, bounce, arm swing, hip sway, lean, knee lift,
  crouch and how far apart your feet are, plus arms out in front or behind
  your back, and jerky robot steps. Arm styles show while your hands are free:
  everyone holds a gun the same way.
- **Your own model**: made in Blender, 3ds Max or anything that exports
  **.glb** (glTF Binary) or **.obj**. Drag the file onto the game window, or
  pick **Import a model** and type where it is. It must be under 512 KB and
  60,000 triangles. Textures are not used: colours come from each material's
  base colour (.glb) or vertex colours. If it faces the wrong way, change
  **Model faces**. Importing is in the desktop game, not the browser demo
  (which still shows other players' models).

An imported model moves with your walk, your aim and your emotes when its
pieces are named in Blender's outliner (an object, or a parent it sits under):

| Name | Moves with |
| --- | --- |
| `head` | the head (emote faces light up on its front) |
| `body` (or `torso`, `chest`, `hips`) | the body |
| `arm_l`, `arm_r` | the upper arms |
| `forearm_l`, `forearm_r` (or `hand_l`...) | the forearms |
| `leg_l`, `leg_r` | the thighs |
| `shin_l`, `shin_r` | the shins |
| `foot_l`, `foot_r` | the feet |

`.L`/`.R`, `Left`/`Right` and `l_`/`r_` work too. Model it standing straight
with the arms down, facing Blender's front view (−Y). A model with no
such names is cut up by height and side on its own (head at the top, arms out
to the sides, legs at the bottom), which works well for simple figures.

Models are kept in the `models` folder of your data folder, named after their
contents. When you join a game the host gets your model, and passes it on to
everyone who doesn't have it yet. The official match servers do the same. A model only
lives on the computer you imported it on: on another computer you look like the
plain astronaut until you import it there too. Report anyone wearing
something nasty (Esc > Players > Report).

### Gun looks: the Gun maker

The shop's **Gun looks** tab opens the **Gun maker**. It is free, and it only
changes how a gun looks and sounds: a look shoots exactly like the gun it
dresses. You can keep 16 looks.

- **For**: the gun it dresses, or **Every gun** for any gun without a look of
  its own.
- **Parts**: the body (Boxy, Round, Sleek, Chunky, Retro), barrel (Single,
  Double, Triple, Wide, Coil, Rotary), stock, grip, sight (red dot, scope,
  laser, holo), magazine (box, drum, long, power cells), muzzle (brake,
  silencer, glow ring, flared) and an extra (blade, fins, spikes, antenna),
  with sliders for body and barrel length, size and glow, and three colours.
- **Your own model**: a **.glb** or **.obj** from Blender or 3ds Max, as for a
  body (drag it onto the window or pick **Import a model**). Model it with the
  muzzle toward Blender's front view (−Y) and the grip at the bottom (**Model
  faces** turns it if not); a piece named `mag` or `magazine` moves as the
  magazine in a reload.
- **Sound**: the gun's own, or Bang, Pew, Zap, Boom, Pop, Thump, Chirp, Crack
  or Silent, at any **Pitch**. Space fires in the preview so you can hear it.
- **Fire, Equip, Reload and Inspect animations**, made in the Animator (below).
  In a game, **I** inspects your gun.

Everyone in your games sees and hears your looks, and their animations travel
with them like an imported model does.

**Kitbash** in the Gun maker adds a kit part (a scope, a silencer, a drum
magazine...) or a piece of one of your models to the look's model, or takes
parts from your other gun looks: one part, the colours, the sizes, the model,
the sound, the animations, the particles, or everything but the name. The
Body maker's **Kitbash** adds horns, wings, a jetpack and the rest of the body
kit, or a piece of another model, and the Emote maker's takes a pose, the
face, its colour, the timing or the animation from your other emotes.

#### Particles: the Particle maker

**Particles** in the Gun maker opens the Particle maker, with a firing range
that shoots on its own (or with Space) so you see each change at once. A look
has four emitters:

- **Muzzle**: every shot, at the end of the barrel.
- **Trail**: along the shot, from the muzzle to where it lands.
- **Hit**: where the shot lands.
- **While held**: all the time, at the muzzle (a burning tip, a little steam).

Each one has a shape (spray, burst, ring, spiral, fountain, sparks, smoke or
confetti), how many, speed, spread, size, life, gravity (smoke rises with a
negative one), drag, a colour it starts in and one it fades to, and whether it
glows. Start from Fire, Plasma, Ice, Lightning, Toxic, Confetti, Smoke, Stars
or Void and change anything. Save the look to keep them: they travel with it,
so everyone in your games sees them.

### The Animator

The **Animator** is a small Blender-style editor for keyframe animation. It
opens from three places: an emote's **Animate** row (the clip plays instead of
the poses), the Body maker's Walk page (**Keyframe your walk**: the clip is one
stride, two steps, played at the speed you move) and a gun look's four
animation rows.

- **The viewport**: click a joint (the dots) to pick it. Drag its coloured
  **rings** to turn it and its **arrows** to move it; the value is keyed at the
  current frame. Right-drag (or middle-drag) orbits the camera, Shift+right-drag
  raises it, and the wheel zooms. Clicking a hand again opens or closes it.
- **The dope sheet**: every keyframe as a diamond, by joint and channel. Click
  the ruler to scrub, click a key to select it (Shift adds), drag keys to move
  them. **Space** plays, the arrow keys step a frame (Up/Down jump to the next or
  previous key), **I** keys the joint, **K** keys the whole pose, **X** deletes,
  **A** selects all, **Ctrl+C**/**Ctrl+V** copy and paste at the playhead.
- **The graph editor** (**Tab**): the selected joint's curves; drag a key to
  change its value or time.
- **Easing**: each key says how it goes on to the next: Constant, Linear,
  Smooth, Ease in, Ease out, Overshoot, Bounce or Elastic. **T** cycles it,
  right-click a key for the list.
- **Onion skin** (**O**) shows ghosts of the pose a few frames before (blue)
  and after (orange). **Ctrl+Z** undoes and **Ctrl+Y** (or Ctrl+Shift+Z) redoes.
- The top bar sets the length (0.2 to 10 seconds) and whether it loops.
- **Kit** (**Shift+K**) kitbashes from your other animations (emotes, your
  walk, gun looks' animations): put one's pose at a moment at the playhead,
  or paste all its keys, or only the selected joint's, from the playhead on.

The left panel lists the joints and the selected joint's values as sliders.
Clips are saved on your account (24 at most) and in the `models` folder.

### The Model editor

The **Model editor** is a small Blender-style modeller for player bodies and
gun looks. It opens from the Body maker's and the Gun maker's **Make a model**
row, and from the shop's **Models** tab, which lists every model you made:
Enter on one edits it, wears it, puts it on a gun look or exports it.

- **Object mode**: **Shift+A** adds a shape (cube, sphere, cylinder, cone,
  torus, plane, capsule, wedge). **Shift+K** opens the **Kit**: ready-made
  parts (barrels, scopes, stocks, magazines, blades; or horns, helmets,
  jetpacks, wings, capes) and any piece of the template or of your other
  models, to kitbash with. Click a piece to pick it (Shift adds), drag a box
  to pick many. **G** moves, **R** turns and **S** sizes it, then **X**, **Y**
  or **Z** holds to an axis and **Ctrl** snaps; or use the gizmo's arrows,
  rings and boxes. **Shift+D** duplicates, **X** deletes, **Ctrl+J** joins.
- **Edit mode** (**Tab**): **1**, **2**, **3** pick vertices, edges or
  faces. **E** extrudes, **I** insets, **Ctrl+B** bevels, **Ctrl+R** loop
  cuts, **K** is the knife (click points, then Enter), **M** merges, **F**
  fills, **P** separates, **L** picks what is linked, **Shift+N** fixes the
  normals; Subdivide and Smooth (Catmull-Clark) are on the tool row.
- The left panel names each piece: a body piece named for a joint (head,
  body, arm_l, forearm_r, leg_l, shin_r, foot_l...) moves with it; a gun piece
  named mag moves in a reload. **Mirror** makes the other side for you.
- **Alt+Z** is X-ray, **Ctrl+Z**/**Ctrl+Y** undo and redo, **Home** shows all,
  numpad **1**, **3**, **7** look from the front, side and top. The Astronaut
  button shows the real astronaut beside your model for size.
- **Export .glb** saves a file Blender opens with File > Import > glTF.

Models stay under 60000 triangles and 512 KB, and travel to other players
like imported models.

### Spawning and going down

You beam in: a column of light in your team colour, a drop from above,
a squash as you land and a ring of light on the ground. When you are
knocked out the hit jolts you back a step, you twist as you topple, and
after two seconds the body melts into motes of light.

### When it crashes

If the game crashes it starts again by itself and opens a report window: say
what you were doing and send it (Enter), or don't (Esc). It goes with the
game's version and where in the game it stopped, never your files. Signed in
online, it is sent straight away; otherwise it waits on your computer until
you next sign in online. The owner's game says "Sorry Boss!" instead, and
calls the owner Boss on the menu, the daily reward, name tags and the
scoreboard.

## Controllers, Xbox and PlayStation

Plug in (or pair by Bluetooth) an Xbox or PlayStation controller and play with
it: every menu, the shop and the makers work with it, and the game names the
buttons for the controller you have (A or Cross, LB or L1...). Settings >
Controller shows the layout:

| Button (Xbox / PlayStation) | Playing | Menus |
|---|---|---|
| Left stick | Move | Choose |
| Right stick | Look | |
| RT / R2 | Fire | |
| LT / L2 | Wingsuit | |
| A / Cross | Jump and jetpack | Pick |
| B / Circle | Down and brake | Back |
| X / Square | Get in and out | |
| Y / Triangle | Pistol | Next tab |
| LB / L1 | Grenade | Tab left |
| RB / R1 | Rover bot | Tab right |
| RS / R3 | Melee | |
| LS / L3 | Camera | |
| D-pad left / right | Previous / next gun | Choose |
| D-pad up | Inspect, or upgrade (Survival) | Choose |
| D-pad down (hold) | Emotes: aim with the right stick | Choose |
| View / Create (hold) | Scores | |
| Menu / Options | Pause | Back |

**On an Xbox:** open the web version in the Xbox's Microsoft Edge browser
and play it with the controller.

**Native console versions** (a game you install from the Xbox or PlayStation
store) need Microsoft's and Sony's own developer programmes: ID@Xbox for Xbox
and PlayStation Partners for PlayStation. They give approved developers the
console development kits, the closed SDKs and the certification process, and
none of that is public. The game is ready for a port: it runs on its own
renderer layer (OpenGL and Vulkan already), plays fully on a controller, and
reads well on a TV. A port would add a renderer for the console's graphics
API and the store's sign-in, and would go through each platform's
certification.

## Accounts

When the game starts you can **log in**, **create an account** or **play as a
guest**. With an online server set (below), you choose which kind of account:
**online** (the same account on every computer) or **on this computer**. An account keeps your stats between games: matches played and won,
kills, deaths, kill/death ratio, landmarks found on Mars, worlds visited in
space, and time played. See them under **Account → My stats**, where you can
also change your password, log out or delete the account. Guests play the same
game, but nothing is saved.

**Test mode.** A local account named **test** or **demo** is in test mode:
it owns everything, has unlimited MarsCoin and MarsGems, gets a daily reward
every time it logs in, and can use the Owner Gun in its own games. The menu
says TEST MODE. The online server won't make accounts with those names, and a
test account can't be moved to the cloud, so none of it leaves your computer.

Accounts are stored on your own computer in `~/.martian_seas/accounts.tsv` (`%APPDATA%\MartianSeas` on Windows)
(only you can read it). Passwords are never saved, only a salted and
stretched SHA-256 hash of them. Set `MARTIAN_SEAS_HOME` to keep accounts in a
different folder.

In multiplayer, your stats go to the account you're logged into on your own
computer. Accounts aren't shared between computers, so another player could
use the same name as you, unless you all use online accounts (below).

### Stay logged in

After you log in, the game asks **Stay logged in on this computer?** Say yes and
it logs you in by itself the next time it starts. It keeps no password: for an
account on this computer it keeps a code made from the password's hash (so
changing the password ends it), and for an online account the server's
session token (with the server in `server/` it lasts 30 days; after that
you type the password once more). Turn it off with Account → *Stay logged in*, or log
out. The saved login is `autologin.txt` in the accounts folder.

### Linked alt accounts

An alt account can be linked to your main one: **Account > Linked accounts >
Make this an alt of my main account**, then the main's name and password. The
alt's MarsCoin, MarsGems and items move to the main, and from then on both
spend and earn from the same wallet and own the same things. Each keeps its own
stats, what it wears, emotes, body and gun looks. A main can have up to 10
alts; an alt can't have alts of its own. **Unlink** (from either side) stops the
sharing; what was bought stays with the main. Local accounts link to local
ones, online accounts to online ones on the same server.

### Moving an account to the cloud

An account kept on this computer can move to the online server, so it works
on every computer: **Account -> Move to the cloud** (set **Settings -> Online
server** first). Make a new online account with the same name, or add it to
an online account you already have. Everything moves with it: stats,
discoveries, coins, and the suits and guns bought in the shop. Then keep the
copy on this computer as a backup (it is never added twice) or delete it.

### Moving an account to another computer

Account → **Export to a file** saves `MartianSeas-<name>.msacct` in your
Documents folder (the browser demo downloads it). On the other computer pick
**Log in → Import an account from a file**: the game lists `.msacct` files in
Documents, Downloads, Desktop and your home folder, or you can type a path.

- An account from this computer's file opens with **the same password**. Keep
  the file to yourself: it holds the password's salted hash.
- If the other computer already has an account with that name, you type its
  password too, and it keeps the larger of each stat and every discovery from
  both, so importing the same file twice changes nothing.
- An **online** account's file has only its stats (the account stays on the
  server). Import it as an account on a computer that can't reach the server
  (you pick a password for it there), or add it to an account on another
  server with Account → **Add stats from a file**. Each file is added to an
  online account only once.

### Online accounts

With online accounts, one account works on every computer: log in on Windows,
macOS or Linux and you have the same name and the same stats, and nobody else
can take your name. They're kept in a [Supabase](https://supabase.com) project
(its free plan is plenty); `server/supabase/` has everything it needs.

The game comes set up for the **official online accounts**, so players just
pick *Create an online account* at the start. The rest of this section is for
running your own: then everyone who should share accounts points their game at
your project. (Typing `official` under Settings → Online server goes back to
the official one; leaving it empty turns online accounts off.)

**Set up your own project** (once, about five minutes):

1. Make a project at [supabase.com](https://supabase.com/dashboard) (New
   project). Any region close to your players.
2. **SQL Editor** → New query: paste all of `server/supabase/schema.sql`, Run.
   Then the same with `server/supabase/prices.sql`. Running them again later
   (after an update) is safe: accounts are kept. Every table and function it
   makes starts with `ms_`, so the rest of the project is left alone.
3. **Project Settings → API Keys**: copy the **publishable** key (or the
   legacy `anon` key). It's meant to be public: it only lets players call the
   game's functions. Never give out the `secret` or `service_role` key.

The game doesn't use Supabase Auth (its email logins), so its settings don't
matter: accounts are a name and a password, checked by the database itself.
Passwords are kept as bcrypt hashes; logging in gives a random session token
(kept only as a hash) that lasts until it goes unused for 90 days or the
password changes. Ten wrong passwords in 15 minutes lock an account for a
while, and each network address can make 10 accounts an hour.

**Point the game at it**: Settings → Online server, paste the project URL
(`https://<project id>.supabase.co`, or just the project id), then the
publishable key (Ctrl+V pastes). The game checks that it can reach the
project before saving. From then on **Log in** and **Create account** use it.
Online passwords need at least 8 characters.

- **Your stats from before**: when you create an online account, the game
  offers to add the stats of a same-named account on this computer.
  Account → *Add stats from this computer* does the same later, once per
  computer account.
- **Account menu**: My stats, Change password, Log out, Delete account, Stay
  logged in and Export to a file all work on the online account, and *Add
  stats from a file* adds an exported account's stats to it. Deleting removes
  it and its stats for good.
- **When the project can't be reached**: logging in offers an account on this
  computer instead. Stats earned meanwhile are kept on this computer and sent
  the next time you log in.
- **The owner account**: create `developer1xd` online before anyone else, so
  nobody else can claim the name. Online names are not case sensitive:
  `Developer1xd` and `developer1xd` are the same account. To make a different
  name the owner, in the SQL editor:
  `update ms_private.config set value = 'newname' where key = 'owner';`
- **Admin**: the dashboard's **Table Editor** shows `ms_accounts` (every
  account and its stats), `ms_reports` and `ms_crash_reports`. To ban an
  account (it's logged out at once), tick its `banned` box there, or in the SQL
  editor: `update ms_accounts set banned = true where username = 'name';`.
  Deleting its row deletes the account. What the checks below took back is
  logged in `ms_private.cheat_log`.

A self-hosted Supabase on this computer or your home network (`localhost`,
`192.168.x.x`, `10.x.x.x`, `172.16-31.x.x`, Tailscale's `100.64-127.x.x`, or
a `.local` name) can be reached without encryption (`http://`, port 54321
unless given). Anything else must use **HTTPS**, so passwords never cross the
internet in the clear: the game refuses `http://` for it. A server with a
certificate from your own certificate authority works too: start the game
with `MARTIAN_SEAS_CA_FILE` set to that authority's certificate (PEM).

### Official match servers

`server/` runs **match servers**: `martian_seas_server`, the game with no
window, hosting one mode around the clock with bots in the empty places. Nobody
plays on the machine, so nobody can cheat as the host, and anti-cheat covers
everyone. On any computer that stays on (one at home, or a small cloud server)
with [Docker](https://docs.docker.com/get-docker/):

```bash
cd server
docker compose up -d
```

That starts four (the first start builds them from the source, a few
minutes), and they start again with Docker:

| Port  | Mode            |
|-------|-----------------|
| 47100 | Free For All    |
| 47101 | Team Deathmatch |
| 47102 | Survival        |
| 47103 | Gun Game        |

Players type that machine's address (an IP or a name, like
`play.example.com`) under **Settings → Online server → Official match
servers**, and then see them under **Join a game**, with the map and how many
people are on, above *Enter an address*. At home, forward ports 47100-47103 in
your router.

- **Logs**: `docker compose logs match-ffa` (joins, leaves, reports, removals).
- **Reports and anti-cheat removals**: `docker compose exec match-ffa cat /data/reports.txt`.
- **Bans** (all four servers share one list, read at every join):
  `docker compose exec match-ffa sh -c 'echo name:somename >> /data/bans.txt'`, or
  `ip:<address>`.
- **After a new version of the game**: `git pull`, then
  `docker compose up -d --build`. Players need the same version as the servers.
- On a computer without Docker: `cmake -B build -DMARTIAN_SEAS_SERVER_ONLY=ON`,
  `cmake --build build`, then `build/martian_seas_server --mode ffa --port 47100`
  (`--help` lists the options). It needs only a C++ compiler and CMake.

### What the online server checks

A changed copy of the game could save any MarsCoin or items to its account, so
players can't write to the database at all: every save goes through a
database function (`ms_save_stats` in `server/supabase/schema.sql`) that keeps
only what is allowed:

- **Earning**: MarsCoin, MarsGems, knockouts, matches and time played come out
  of allowances that fill up with time on the server's clock: 2 MarsCoin a
  second, up to half an hour's worth, far more than a very good player earns.
  Saving more often doesn't add anything.
- **The daily reward** is worked out by the server, from its own clock.
- **Buying**: every new item is paid for at the shop's price, a one-day item
  with a MarsGem (for one day), and nobody spends more than they have. What
  can't be paid for isn't kept. You can't wear or carry what you don't own.
- Stats can't be deleted to start over. The owner's account isn't limited.

Honest players don't notice. Two things are capped: a local account moved to
the cloud, and stats kept on a computer while the project was unreachable,
both bring at most half an hour's worth of earnings.

After changing a price or adding an item in `cpp/shop.hpp`, make a new price
list and run it in the SQL editor:

```bash
g++ -std=c++17 -Icpp tools/export_prices.cpp -o /tmp/export_prices && /tmp/export_prices --sql > server/supabase/prices.sql
```

`server/supabase/tests/run.sh` tests the whole thing (sign up, saves, the
checks, alts, reports, deleting, the login limits) with the game's own client
code, against Supabase's database API running in Docker.

### Free on Oracle Cloud

Oracle's **Always Free** tier includes an ARM server with up to 4 cores and
24 GB of memory, enough for all four match servers, at no cost. (Accounts stay
on Supabase; this is only for the matches.)

1. **Sign up** at [cloud.oracle.com](https://cloud.oracle.com) (Start for
   free). It asks for a card to check you're a person; Always Free resources
   aren't charged. Pick your **home region** close to your players (for
   example US West (San Jose) or US West (Phoenix)): it can't be changed later,
   and the free ARM servers are only in your home region.
2. **Make the server**: Compute → Instances → Create instance.
   - Image: **Canonical Ubuntu 24.04**.
   - Shape: Change shape → Ampere → **VM.Standard.A1.Flex**, 2 OCPUs and 12 GB
     of memory (up to 4 and 24 stay free).
   - Networking: keep "Assign a public IPv4 address".
   - SSH keys: *Generate a key pair for me* and **save the private key**.
   - Create. If it says *Out of capacity*, try another availability domain, or
     try again later: free ARM servers are popular.
3. **Open the ports** in Oracle's firewall: on the instance's page, click its
   subnet → the *Default Security List* → Add Ingress Rules, source
   `0.0.0.0/0`, TCP, destination ports `47100-47103`.
4. **Log in** with the key (its public IP is on the instance's page):

   ```bash
   ssh -i path/to/the-private.key ubuntu@<public IP>
   ```

5. **Open the same ports on the server itself** (Oracle's Ubuntu blocks all
   but SSH), and keep the rule after restarts:

   ```bash
   sudo iptables -I INPUT 5 -p tcp -m multiport --dports 47100:47103 -j ACCEPT && sudo netfilter-persistent save
   ```

6. **Install Docker and Git**, then log out and back in:

   ```bash
   curl -fsSL https://get.docker.com | sudo sh && sudo usermod -aG docker ubuntu && sudo apt-get install -y git
   ```

7. **Start the match servers** (the first start takes several minutes while
   it builds them):

   ```bash
   git clone https://github.com/developer1-vd/Martian_Seas.git && cd Martian_Seas/server && docker compose up -d --build
   ```

8. **In the game**: Settings → Online server → Official match servers → the
   server's public IP (or a name pointing at it, like a free
   [DuckDNS](https://www.duckdns.org) one). Join a game now lists them.

Good to know: Oracle may reclaim an Always Free server that sits nearly idle
for a week. Upgrading the account to *Pay As You Go* (Billing → Upgrade) stops
that and still costs nothing while you stay within the Always Free limits;
setting a budget alert of $1 tells you if anything ever would cost money.

## Other star systems

In Explore Space, **J** (or the touch **Stars** button) opens the star map.
Besides Sol, every trip has five other systems, each with its own planets,
asteroid belt and sky colour, and its own kind of star:

- a **red dwarf**, small and orange, with planets that run cold
- a **blue giant**, huge and blazing, under a blue sky
- a **binary**: two suns circling each other
- a **white dwarf** inside the glowing shell of gas it blew off
- a **neutron star** spinning fast and sweeping two beams round the system

Pick one and the warp drive takes you there. You can land on their rocky
worlds just as in Sol, and what you discover stays discovered.

## The shop, MarsCoin and MarsGems

**Shop** on the start screen sells suits, starting guns, pistols and weapon
skins for **MarsCoin**, which you earn by playing (no real money):

| How | MarsCoin |
| --- | --- |
| Daily reward | 25, +5 a day of streak (up to 75) |
| A knockout | 10 (15 with the Bob Gun) |
| A streak of 5, 10, 15... | 25 each |
| A match / a win | 15 / 50 more |
| A landmark or world discovered | 20 |
| A minute played | 1 |

**MarsGems** are rarer: every 7th day of the daily streak, a 10-knockout
streak, and 5 knockouts in a row with the Bob Gun. A MarsGem lets you own an
**unreleased** or **owner-only** item for one day (Solar Flare, Quantum
Prototype and Founder suits, the Black Hole Gun and Owner Gun to start with,
Nebula Swirl and Owner Gold skins).

The **daily reward** comes the first time you start the game each day. Miss
a day and a **streak shield** saves the streak; you hold up to 3, and more
cost 50 MarsCoin each (shop: Extras). The owner's account (`OWNER_ACCOUNT`)
has unlimited MarsCoin and MarsGems; **Account -> Account settings** turns
that off to play with normal balances.

Everything is part of your account, so it is saved where the account is: on
this computer, or on the online server (the account's row in the Supabase project's
`ms_accounts` table). Guests earn nothing, since nothing of theirs
is kept.

- **Suits**: eight colours and finishes, and eight designs with pieces of
  their own and a second colour and visor: racing stripes and a helmet fin
  (Canyon Racer, Valles Scout), armour plates and cheek guards (Ares Trooper,
  Crimson Guard), a big tank and collar (Hellas Hauler, Polar Heavy), and a
  cape, crest and gold epaulettes (Commander, Void Walker). Others see your
  suit in multiplayer, and bots wear them too.
- **Weapons**: the gun you start each life with. **Pistols**: a secondary
  you also start with; **Q** swaps to your best pistol and back. Pistols
  (Rover Sidearm, Dust Devil, Olympus Revolver, Flare Pistol) also turn up in
  crates. **Weapon skins** recolour every gun you hold.
- **Emotes**: you make your own, free (see Emotes below).
- **Maps** (300-700 MarsCoin): Arsia Mons, Medusae Fossae, Elysium
  Planitia, Hebes Chasma, Argyre Basin and South Polar Cap. **Civilization
  maps** (650-900): New Ares City, Olympus Spaceport, Hellas Dome Colony and Old
  Jezero Town, cities and settlements with streets, tall buildings you take
  cover behind, street lamps that glow at night, landing pads and domes. Bought
  once; they then show under "Where on Mars?" (until then they are marked [Shop]).
  Every mode plays on them, Survival and Explore Mars included.
- **Early access** guns: seven new main guns (Deimos Burst Rifle, Cryo Beam,
  Arc Thrower, Hellas Minigun, Valles Sniper, Olympus Rocket Launcher,
  Graviton Mortar) and two pistols (Spark Pistol, Tharsis Hand Cannon). Until
  they are released they cost 1 MarsGem a day, are not in weapon crates and
  are not in Gun Game.
- **Parts** (free): switch parts of your suit off and on: the gold visor,
  thrusters, chest gear, shoulder pads, antenna, helmet lamps, trim, badges
  and a design's own pieces.

The online server stores what the game sends, so a player who changes the
game could give themselves MarsCoin. Shop items only change looks and the
starting guns.

## The Workshop and add-ons

**The Workshop** is the last tab of the shop. Make your own:

| Maker | Cost | What you choose |
| --- | --- | --- |
| Make a gun | 250 MarsCoin | a name; the gun it is made from (the Bob Gun or any gun you own); **Power**, from fast and light to slow and heavy; **Aim**, from wide with more ammo to tight and long-reaching with less; its colour |
| Make a suit | 400 MarsCoin | a name; the design (plain, armor, scout, heavy, commander); its colour, a second colour, the visor colour and how shiny it is |
| Make a weapon skin | 200 MarsCoin | a name; two colours and a glow, worn by every gun you hold |

A custom gun keeps the damage per second of the gun it is made from: the maker
shows its numbers next to the original's. So nothing you make beats what the
shop sells, it just plays differently. What you make is yours straight away
and you have it on; it shows up in its own tab (Suits, Weapons, Pistols,
Weapon skins) marked WORKSHOP. Press **Delete** on it in the Workshop tab to
throw it away.

**Add-on packs** add more of these to the shop. A pack is a folder with an
`addon.json` in it. Put it in the `addons` folder next to your accounts (on
Windows `%APPDATA%\MartianSeas\addons`, elsewhere `~/.martian_seas/addons`;
the Workshop tab shows the exact path), or in an `addons` folder next to the
game. Then pick **Add-on packs** in the Workshop tab to load it (or restart).
Its items show in their tabs, marked ADD-ON with the pack's name, and are
bought with MarsCoin like anything else. The game comes with one example,
`assets/addons/neon-pack`:

```json
{
  "name": "Neon Pack",
  "author": "Martian Seas",
  "items": [
    {"type": "gun", "id": "zapper", "name": "Neon Zapper", "base": "Sol Laser",
     "power": -0.6, "focus": 0.2, "color": "#40ff90", "price": 400},
    {"type": "pistol", "id": "popper", "name": "Neon Popper", "base": "Rover Sidearm",
     "power": -0.4, "focus": -0.5, "color": "Pink", "price": 200},
    {"type": "suit", "id": "synthwave", "name": "Synthwave", "design": "scout",
     "color": "#2a1840", "second": "#ff40c0", "visor": "#40e0ff", "shine": 0.8, "price": 600},
    {"type": "skin", "id": "laserglow", "name": "Laser Glow",
     "color": "#18141f", "second": "#40ff90", "glow": 0.9, "price": 300}
  ]
}
```

| Field | For | Meaning |
| --- | --- | --- |
| `type` | all | `gun`, `pistol`, `suit` or `skin` |
| `id` | all | letters, digits, `-` and `_`; never change it, or owners lose the item |
| `name` | all | up to 32 letters; names with blocked words are replaced |
| `price` | all | MarsCoin, at least 100; a gun never costs less than the gun it is made from |
| `base` | gun, pistol | the gun it is made from, by name: the Bob Gun or one sold for MarsCoin (a pistol base makes a pistol) |
| `power`, `focus` | gun, pistol | -1 to 1, as Power and Aim in the Workshop |
| `design` | suit | `plain`, `armor`, `scout`, `heavy` or `commander` |
| `color`, `second`, `visor` | suit, skin | `#rrggbb`, `[r, g, b]` or a Workshop colour name such as `Mars red` |
| `shine`, `glow` | suit, skin | 0 to 1 |

The folder's name is the pack's name in the shop (letters, digits, `-` and
`_`). Problems in a pack are written to the game's log and counted on the
Add-on packs card. The Workshop saves your own items as a pack too, in
`addons/workshop`: copy that folder to a friend (renamed, say `my-stuff`, so
it doesn't mix with their own Workshop) and they can buy your designs.

**In multiplayer** your custom suit, skin and gun travel with you: the host
and everyone else see them even without the pack, and the host balances the
gun again by the same rule. You bring one custom gun into a game: your main
gun if it is custom, otherwise your pistol.

## In a fight

- Health comes back by itself: +1 every 5 seconds.
- Whoever goes down drops a **health kit** (+35) and an **ammo reload**
  (fills every gun to at least a crate's worth, or a grenade) for 25 seconds,
  with a burst of venting oxygen, sparks and bits of suit.
- The **ammo bar** above your guns shows what is left in the one you hold.
- Knockout streaks show on the HUD and in the feed.

## Languages

Martian Seas speaks **English, Español, Français, Deutsch, Português and Русский**.
Pick one with the **Language** tile on the start screen, or under Settings or the
Esc menu; each language is listed in its own name. The first time, the game
uses your computer's language if it is one of these. The choice is saved in
`language.txt` next to the accounts file.

Translations live in `cpp/i18n.cpp`, one row per sentence, keyed by the English.
To add a language, add it to `Lang` in `cpp/i18n.hpp`, give it a name and code
in `cpp/i18n.cpp`, and add a column to every row (an empty string falls back to
English). The fonts include Latin, Latin Extended-A and Cyrillic; other scripts
need a font that has them. In multiplayer, match messages (kills, joins, the
winner) come from the host, in the host's language.

## Rover bots

Press **B** to drop a rover bot in from orbit: a small six-wheeled robot that
follows you and turns its laser turret on your enemies, people and their rover
bots alike. You can have two out at once, and a new one is ready 20 seconds
after the last. Their kills count as yours. They have 70 HP, so enemies can shoot them
down (bots will, when nobody better is in sight); the status light goes from
green to yellow to blinking red as they wear out. If one gets stuck or left far
behind, it drops back in beside you. In Explore Mars they just keep you company.

## Controls

| Key | On foot | Driving | In space |
| --- | --- | --- | --- |
| Mouse | look and aim | look and aim | steer |
| Left click | fire | fire (passengers) | |
| W / S | forward / back | throttle / brake | thrust |
| A / D | step sideways | steer | turn |
| Space | jump, hold for jetpack | Sky Skiff: up | brake |
| Ctrl or C | | handbrake / Sky Skiff: down | |
| Shift | | | boost |
| Alt | | | drift (no flight assist) |
| G | wingsuit | | |
| F | get in a vehicle | get out | |
| B | deploy a rover bot | deploy a rover bot | |
| X or right click | melee: strike with your gun | | |
| Z | throw a grenade | | |
| Q | swap to your pistol and back | | |
| H (hold) | emote wheel | | |
| I | inspect your gun (a gun look's Inspect animation) | | |
| K | kitbash: then 1-4 snap a picked-up part onto your gun, 5 put up a barricade | | |
| U | Survival: upgrade your weapons with oil | | |
| 1-9, 0, wheel, E, R | pick a gun | | |
| V | camera | camera | camera |
| F2 | photo mode: hide the HUD | | |
| Tab | scoreboard | scoreboard | |
| M | full map | full map | |
| U | launch at the lander (Explore Mars) | | |
| Ctrl+T | chat (multiplayer) | chat | |
| Q (hold) | talk (multiplayer voice chat) | talk | |
| Esc | menu (settings, players, leave) | menu | menu |
| F11 / F1 | fullscreen / FPS counter | | |

Click the window to grab the mouse again after leaving the menu.

The screen shows no key hints: this table is the reference. The HUD has a
compass across the top (with a gold marker toward the next landmark in Explore
Mars), the minimap and match info at the top right, health, shield and jetpack
at the bottom left, and your guns at the bottom right.

### Touch screens

On a phone, tablet or touch-screen laptop the game shows touch controls: drag
on the left side of the screen to move (a joystick appears under your thumb),
drag anywhere else to look around, and tap the buttons for Fire, Jump (hold for
the jetpack), Glide, Drive, Rover, Gun, Down (in a vehicle) and Launch (at the
lander). The small buttons on the right open the Menu, change the camera, show
the scores, open the chat and hold to talk. In space the stick flies the ship and
the big buttons are Boost and Brake. Typing (account names, chat) uses an
on-screen keyboard. **Settings → Touch controls** picks Auto (in the browser
demo: shown once you touch the screen), On (use this on a touch-screen PC) or Off.

## Multiplayer

One person picks **Multiplayer → Host a game**. The game shows the address and
port (default 47100) to share. Everyone else picks **Join a game** and types
those in. Players on another network need the host's port forwarded.
Everyone needs the same version of the game.

## Chat and voice chat

In a multiplayer game press **Ctrl+T** (or pick **Chat** in the Esc menu, or tap
the Chat button on a touch screen) to type a message and Enter to send it; Esc
cancels. Hold **Q** to talk: voice chat sends your microphone to the
other players while Q is down, and shows who is talking. Turn either off, change
the voice volume or see who you muted in **Settings → Sound, chat and voice** (also in
the Esc menu during a game), which also sets how loud gun shots are. The first time, macOS asks to let the game use the
microphone.

Voice is sent through the host at 16 kHz (about 11 KB/s per talking player), so
it works wherever multiplayer works, with no extra ports.

## Keeping it friendly

- **Auto-censor**: swear words and slurs in chat are replaced with `*` in
  English, Spanish, French, German, Portuguese and Russian, including spaced
  out, accented, l33t and stretched spellings, without catching ordinary words
  like *Scunthorpe*, *assassin* or *class*. Links in chat are removed. Player
  names that are not allowed become *Player* in multiplayer, and accounts can't
  be made with them. Add your own words, one per line, to `blocked_words.txt`
  in the accounts folder.
- **Limits**: at most 5 chat messages in 10 seconds, and not the same message
  twice in a row.
- **Players menu** (Esc → Players): **mute** anyone for yourself (chat and
  voice, remembered between games) or **report** them (cheating, abusive chat,
  abusive voice, offensive name, spam). Reports are saved with the recent chat
  in `reports.txt` in the accounts folder, sent to the host, and, with an online
  account, stored on the online server for its admins.
- **The host** can also **mute for everyone**, **kick** and **ban**. A ban
  covers the player's name and their network address in all games you host;
  lift it in **Settings → Chat and voice → Banned players**.
- The project's admin can ban an online account (the `banned` box in the
  `ms_accounts` table); the game then tells the player the account is banned.

## Anti-cheat

The host's copy of the game runs the match: other players only send what they
press and where they aim, and the host works out movement, shots, damage and
ammo. So speed hacks, teleporting, extra damage, faster firing and endless ammo
don't work against a normal host. On top of that the host watches for:

- **Aimbots**: a sudden big turn (over 20 degrees at once) that lands a shot
  within 4 cm of the middle of someone more than 4 m away. People manage that
  now and then; doing it again and again, about four times a minute, gets the
  player removed.
- **Flooding**: a normal copy sends one input a frame and 25 voice packets a
  second. Far more than that is thrown away, and someone who keeps it up is
  removed. A connection that sends a huge amount of data, or stops reading what
  the host sends, is dropped.

Anyone removed sees *Anti-cheat removed you from the game*, everyone else sees
a notice, and a report goes to `reports.txt` (and, with an online account, to
the online server for its admins), like a report from a player.

What it can't stop: a host who changes their own copy of the game, and coins or
purchases changed in a modified copy, which would need checks on the online
server.

## The website and the browser demo

`web/site` is the game's website and `web/shell.html` the page around the demo.
`.github/workflows/pages.yml` builds the demo with Emscripten and publishes the
site to the `gh-pages` branch for every `v*` tag and every push to `main`
(and when run by hand from the Actions tab).

The site is served from the root of this branch for now: `index.html`,
`play.html`, `martian_seas.js/.wasm/.data`, `icon.png` and `.nojekyll` are
copies of what that workflow put on `gh-pages`. After changing the game, copy
the new ones over:

```bash
git fetch origin gh-pages
for f in .nojekyll index.html play.html martian_seas.js martian_seas.wasm martian_seas.data icon.png; do git show origin/gh-pages:$f > $f; done
```

Or serve `gh-pages` directly and skip the copies: **Settings → Pages → Build
and deployment → Source: Deploy from a branch**, branch `gh-pages`, folder
`/ (root)`.

To build the demo yourself with the [Emscripten SDK](https://emscripten.org):

```bash
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web --target martian_seas
```

then serve `build-web` (for example `python3 -m http.server -d build-web`) and
open `martian_seas.html`.
