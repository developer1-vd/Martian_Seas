# Changes

Players need the same version to play together: a game from another version
says so when you try to join.

## v1.4.0

The graphics overhaul: a new sky, materials, terrain, water, weather, moving
lights, smoother edges and better characters, plus a tutorial for new players.

- **Tutorial.** New players get a practice match on Mars with just them (no
  bots) and a card that walks through the controls one at a time: looking,
  walking, jumping, the jetpack, shooting, the pistol, melee, grenades, the
  camera and the big map. Each step ticks off when you do it. At the end, play
  Free For All against the bots or go back to the menu. It's offered the first
  time the game starts and is always on the start screen (Tutorial).
- Staff accounts: developer, tester and admin (online accounts) can turn on
  dev mode, as the owner can.
- **Sky and light (OpenGL and web).** The sky is worked out from how sunlight
  scatters through each world's air: on Mars a butterscotch day and a blue glow
  round the setting sun. Sky, reflections, fill light, distant haze and the
  sun's colour all come from it. A second, sharp shadow map close to you, the
  wide one reaching further, and exposure that adjusts to the scene. Vulkan gets
  the new sky colours.
- **Materials (OpenGL and web).** Sand, ice, rock, cliffs and metal get maps for
  surface height, roughness and metalness: painted colony panels worn at the
  edges, glassy clean ice, layered cliffs. The ground no longer repeats every
  few metres; it has sand grains and scattered pebbles close up, gravel
  patches, bedrock on slopes and high ground, dust in hollows and frost on the
  heights, in each world's own colours.
- **Terrain and buildings (OpenGL and web; looks only, collision unchanged).**
  Boulders are broken rock with flat fracture faces. Cliffs and the map's edge
  show rock strata stepping out in ledges. Loose rocks of many sizes lie over
  the ground, which is twice as finely shaped in and around the play area.
  Colony walls and towers have a capping lip, a plinth, red dust kicked up
  against their feet and streaks down their faces. Blasts leave soot that fades
  over a minute and a half.
- **Water (OpenGL and web).** Seas have wave trains crossing under the wind
  with fine ripples drifting over them and a sharp sun glitter. You see the
  sea floor through the water, bent by the waves, fading into deep blue-green
  with depth, with sunlight dancing on the shallows. Foam laps at the shore
  and rides the highest crests; the thin edge is wet, darker sand. Polished
  ice shows cracks and trapped bubbles deep inside it.
- **Sky and weather (OpenGL and web; looks only).** Thin high clouds streak
  across the sky of worlds with air, lit by the sun, and their shadows sweep
  over the ground. In Explore, about one day in three a dust storm blows up on
  Mars and the dusty rocky worlds: rusty haze closes in, the sun dims and
  sheets of dust stream past; matches stay clear. The colony's windows glow
  brighter at dusk, at night and in storms, and nights stay properly dark.
- **Lights and effects (OpenGL and web; looks only).** Up to 32 moving lights:
  muzzle flashes, shots and beams landing, blasts and meteor strikes and
  jetpack flames light up the walls, ground and people around them, and after
  dark the colony's windows throw warm light outside. Shots that land throw
  sparks and dust and leave marks on walls and the ground that fade after half
  a minute. Blasts burst into fire and sparks, then smoke keeps curling up.
- **Smoother edges and motion blur (OpenGL and web; looks only).** Edges are
  now smoothed over several frames (temporal anti-aliasing) instead of by
  drawing the scene at twice the width and height, so the game draws a half
  to a quarter as many pixels for the same smoothness. Turning and moving
  the view adds a short motion blur; the gun in your hands stays sharp.
- **Characters (looks only).** Each foot finds the ground under it, so
  people stand properly on slopes, bumps and step edges; stopping finishes
  the step instead of sliding the feet together; suits shade like cloth, with
  soft light round the folds and a velvety sheen at the edges; and the gun in
  your hands lags a touch behind when you turn, then catches up.
- **Pause menu.** Pausing a match on foot keeps the game in view behind the
  menu, softly blurred and darkened, easing in as the menu opens (in
  multiplayer it stays live). Motion blur has its own switch in the pause
  menu and in Settings, and the Graphics option now just says Ultra.
- **Graphics levels.** There's a new Low level for slower computers, and High
  is now really between Standard and Ultra (since the smoother edges came in
  it drew the same as Standard). Auto quality steps down a level at a time,
  to Low, before it turns effects off. The browser demo runs at Standard or
  below. Motion blur costs nothing while the view is still.
- Fix: the fullscreen button (and F11 and the menus' Fullscreen) did nothing on
  many desktops, Wayland and GNOME-style panels among them. The game now uses
  the system's own fullscreen at the screen's resolution, and alt-tab leaves it
  without minimizing.
- For testing: `MARTIAN_SEAS_START=tutorial` (with `MARTIAN_SEAS_TUTSTEP=n` to
  start at a step); `MARTIAN_SEAS_QUALITY=0.75|1|1.5|2` fixes the graphics level;
  `MARTIAN_SEAS_PAUSE=seconds` opens the pause menu by itself;
  `MARTIAN_SEAS_TAA=0` and `MARTIAN_SEAS_MOTIONBLUR=0` turn those
  off; `MARTIAN_SEAS_FXTEST=1` fires shots and a blast in front of you
  every few seconds; `MARTIAN_SEAS_STORM=0..1` forces a dust storm;
  `MARTIAN_SEAS_FULLSCREEN=1` starts in fullscreen;
  `MARTIAN_SEAS_BENCH=seconds` prints frame times;
  `MARTIAN_SEAS_LOOK=turn,tilt` (degrees) sets the first view.

## v1.3.1

- The game draws its own window bar: drag it to move the window, double-click
  to maximize, and fullscreen, minimize, maximize and close buttons. The edges
  still resize the window. It hides in fullscreen and while the mouse is
  captured in a match. Settings -> Window bar switches back to the system's.

## v1.3.0

- **Online accounts move to Supabase.** The account server is now a Supabase project (its free plan is enough) instead of a self-hosted Nakama server: `server/supabase/schema.sql` sets it up in the project's SQL editor (every table and function starts with `ms_`, so nothing else in the project is touched), with the same checks on every save as before (earning allowances, the server's daily reward, paying for every item, no spending what you don't have), linked alts, reports and crash reports. Players can't write to the tables at all; every change goes through a checked database function. Accounts are a name and a password kept by the database (bcrypt), with session tokens kept only as hashes, a lockout after ten wrong passwords and a limit on sign-ups per address; Supabase Auth isn't used, so none of its settings matter. Nakama, its Lua modules and the Caddy HTTPS setup are gone.
- The game comes set up for the official online accounts: a new player can make an online account straight away, with nothing to type in Settings. An online server set in an older version (Nakama) switches to the official accounts, keeping its address for the match servers; typing `official` in Settings -> Online server goes back to them.
- Settings -> Online server asks for the project's URL and its publishable key, and separately for the machine running the official match servers (which used to have to be the Nakama machine). 
- Web requests are HTTP/1.1 (Supabase, behind Cloudflare, refuses 1.0), and chunked replies are read.
- Text boxes take Ctrl+V (Cmd+V on a Mac) to paste.
- `server/supabase/tests/run.sh` tests the accounts end to end with the game's own client code against Supabase's database API in Docker; `client_test.cpp` can also run against a real project.
- The website and 404 page restyled to match the new home screen: Anton headlines, Fira Sans Extra Condensed text (served as small web fonts), bone, rust and black, hard edges and numbered sections ruled like the menu columns. The 404 page has the in-game hazard stripes.

**For server hosts.** Make a Supabase project and follow "Online accounts" in README.md (run schema.sql and prices.sql). Accounts on an old Nakama server don't move over by themselves: players can export them to a file first (Account -> Export to a file) and add the stats to a new online account. `docker compose up -d` in `server/` now starts only the match servers.

## v1.2.0

- A tamper check: the game's code is fingerprinted at every build, and only versions the owner signed (Ed25519) run normally. A changed copy (the BLACKHOLE switch doesn't count) shows a HACKED COPY screen; only the owner, or an online developer, tester or admin account, can turn on dev mode, and even then it plays bot matches only, with nothing saved. GitHub Actions signs each push with the owner's key. See cpp/protected/README.md.
- A new home screen: a poster-style MARTIAN SEAS in Anton, and the menu as four columns of big condensed words (Fira Sans Extra Condensed) with a hard-edged bar that slides to your pick; left and right change column. Bone white, rust and black instead of glass panels. Russian falls back to Fira, which has Cyrillic.
- A new website and 404 page: a golden-hour Mars hero, glass panels in the game's gold and blue, a section for each new feature with pictures straight out of the game, a gallery, download cards, and keyboard and controller tables. The 404 page is a frosted "Signal lost" card with a radar sweep, a drifting astronaut, and Enter/H/Esc shortcuts.
- Photo mode: F2 hides the whole HUD for clean screenshots.
**A better UI.** Every menu is now a frosted glass panel: the highlight
glides to the row you pick, settings show their value in a chip on the
right, long lists scroll smoothly instead of shrinking their text, and a
description of the row picked sits under the list. Screens slide and fade
in, the start screen's tiles are rounded and lift and glow when picked,
text boxes have a proper caret and a length count, waiting shows a
spinner, and the hints at the bottom are keycaps (or the controller's
buttons when you play with one).

**Kitbashing in the middle of a match.** Knocked-out players often drop a
gun part off their gun (a glowing blue part on the ground). Walk over it
and it goes in your bag (four at most). Press K, then 1-4 to snap a part
onto the gun in your hands there and then: everyone sees the new look.
Press 5 instead to spend a part on a barricade in front of you: real cover
that stops people and shots, three at a time, for a minute, until a blast
knocks it down. Bots kitbash too.

**Custom modes.** A new Custom modes tile on the start screen. The Mode
maker builds a mode from rules: what it is based on (teams, lives, Gun
Game, King of the Hill or free for all), the score to win, lives, the time
limit, gravity, damage, weapons (crates, one gun for everyone, Bob Gun
only, or fists and grenades), grenades, health coming back, time paradoxes
and the doomsday rocket. Modes are named and saved on this computer; play
one against bots or host it, and everyone who joins plays by its rules.

**Guns of their own.** Gun maker > Its own gun makes a real gun from no
built-in gun: set damage, shots a second, pellets, spread, range, blast,
whether it is a beam or pierces, and ammo. It may be as strong as the
strongest gun in the shop and no stronger: every machine in a game works
the numbers out the same way and softens anything past that limit, so a
doctored recipe gains nothing. The screen shows what it really does
(damage a second, time to take down a full health bar).

**The Vivid look.** A new colour style, on by default: rich, sun-drenched
colour with punchy contrast, teal shadows and golden highlights, hot air
shimmering over the distance, sun streaks from bright lights, crisper detail
and a lighter vignette. Settings > Colour style switches back to Classic.

**Controllers.** Xbox and PlayStation controllers work everywhere: in games
(the usual shooter layout) and in every menu, the shop and the makers. Button
names follow your controller, and Settings > Controller shows the layout.
The web version plays with a controller in the Xbox's Edge browser.

**Golden hour.** In Explore, after sunrise and before sunset the light turns
deep gold, shadows stretch long and the horizon glows; the clock says when.

**Kitbashing everywhere.** The Gun, Body and Emote makers and the Animator
can take pieces of your other work: kit parts and pieces of models in the Gun
and Body makers, parts, colours, sounds, animations and particles of other gun
looks, poses, faces and timing of other emotes, and poses and keys of other
animations (Kit, Shift+K, in the Animator).

**The Particle maker.** Gun looks get particles: a muzzle flash, a trail, a
hit and an effect while held, each with its own shape, colours, speed,
spread, size, life, gravity and glow, and ten presets to start from. A live
firing range shows them as you change them, and everyone in your games sees
them.

**Linked alt accounts.** Link an alt to your main account (Account > Linked
accounts) and they share MarsCoin, MarsGems and items; the online server checks
it. Online servers need the new `server/modules`.

**A 404 page** for the website: lost on Mars, with the way back.

**Crash reports.** After a crash the game starts again and opens a report
window to say what happened and send it; the owner gets "Sorry Boss!". The
game now calls its owner Boss.

**The Model editor.** A Blender-style modeller in the game for player
bodies and gun looks: object and edit mode, move, turn and size with gizmos
or G, R and S, extrude, inset, bevel, loop cut, knife, merge, fill,
subdivide, smooth, mirror, separate and join, undo and redo. A Kit of
ready-made parts and pieces of your other models to kitbash with. Opens from
the Body and Gun makers and the shop's new Models tab; exports .glb for
Blender.

**Custom guns: the Gun maker.** The shop's new Gun looks tab: dress any gun
in a kit of parts (body, barrel, stock, grip, sight, magazine, muzzle and an
extra) in your own colours, or import your own .glb or .obj model, pick its
shot sound and pitch, and give it Fire, Equip, Reload and Inspect animations
(press I in a game to inspect). Looks only: it shoots like the gun it dresses.
Everyone in your games sees and hears them. Up to 16 looks.

**The Animator.** A Blender-style keyframe editor for emotes, walk cycles and
gun animations: pick joints and drag rotate rings and move arrows in 3D, orbit
and zoom, a dope sheet to scrub, copy, paste and drag keys, a graph editor with
per-key easing (constant, linear, smooth, ease in/out, overshoot, bounce,
elastic), onion skin, and undo and redo. Clips travel to other players like
imported models.

**Gun sounds.** Every shot now makes a sound, quieter far away, set in
Settings > Sound, chat and voice.

**Test mode.** A local account named test or demo has everything with
unlimited MarsCoin and a daily reward every time, and stays on your computer:
the online server refuses those names.

**Custom player models.** The shop's new Body tab: change your height, build,
head, arm and leg length and helmet, add horns, antennae, ears, wings, a tail,
a backpack or a halo, or import your own model from Blender or 3ds Max (.glb
or .obj). Named pieces (head, arm_l, leg_r...) move with the walk and emotes.
Everyone in your games sees it: the host passes models on to anyone who
doesn't have them. Only looks change; hitboxes stay the same.

**Custom walks.** The Body maker's Walk page: choose a walk (swagger, robot,
bouncy, sneaky, march, waddle, zombie, stroll) or make your own with sliders
for stride, step speed, bounce, arm swing, hip sway, lean, knee lift, crouch
and stance. Everyone in your games sees how you walk. The emote and body
previews now turn with Q and E.

**Make your own emotes.** The shop's emotes are gone: the Emotes tab now opens
an Emote maker with eight slots. Pose the body (up to four poses it moves
through in a loop), add a spin and dancing feet, draw a face dot by dot on the
visor (two if you like, for blinking), and write what it says over your head.
Everyone in your games sees them. What you spent on the old emotes is paid
back.

**Time paradoxes.** Now and then during a match time goes wrong: everyone
is rewound 5 seconds, time runs slow or fast, time stops for everyone but one
person, echoes of everyone's past walk around, or the ancient seas of Mars come
back and flood the low ground. Settings > Time paradoxes sets how often.

**Official servers.** A match server with no window (`martian_seas_server`)
runs one mode around the clock with bots in the empty places, and the online
server's Docker setup starts four of them. Join a game lists them, with the
map and how many people are on. README.md explains how to run it all free on
Oracle Cloud.

**Safer MarsCoin.** The online server checks every save: earnings can't come
faster than a very good player's, the daily reward is the server's, and items
must be paid for. Cheated MarsCoin and free items aren't kept.

**Anti-cheat.** The host now removes players who use an aimbot or flood the
game with messages, tells everyone, and files a report for the moderators.

**Fixes.** The shop no longer crashes when you click the Emotes or Maps tab.

**For server hosts.** Update the online server's module (`server/modules`) and
rebuild the match servers along with this release: the emote refund, the
saved emotes, bodies, gun looks and animations, and the test-name block need
the new checks, and players on 1.1.0 can't join
1.2.0 games.
Quick mouse clicks are no longer missed when the game runs slowly. In the
browser, turning with the mouse uses all of your mouse movement, so it is no
longer slow and uneven.

## v1.1.0

**New mode: Survival.** The whole server against 14 waves of worlds falling on
Mars: Deimos, Phobos, Ceres, Io, Europa, Mercury, Ganymede, Titan, Venus, the
Moon and, last of all, Earth, with meteor storms from Alpha Centauri, Sirius and
Betelgeuse in between. Pumpjacks fill with oil; collect it and press U to
upgrade your weapons (9 levels, each costing more oil).

**Workshop and add-ons.** A new shop tab where you make your own guns (from a
gun you own, trading power for speed and aim for ammo), suits and weapon skins.
Add-on packs, a folder with an `addon.json`, add more of them to the shop; an
example pack comes with the game. Your custom items show up for everyone in
multiplayer games, even players without the pack.

**Civilization maps.** Four places people have built, sold in the shop's Maps
tab: New Ares City (towers with lit windows, streets and a central square),
Olympus Spaceport, Hellas Dome Colony and Old Jezero Town.

**Emotes.** 19 emotes with faces on the visor, from Happy and Mad to YOU ARE
SUSSY, a T-pose spin and the NO WAY OH MY GOD guy. Hold H for the wheel; every
emote but the starter one is in the shop.

**More maps in the shop.** Arsia Mons, Medusae Fossae, Elysium Planitia, Hebes
Chasma, Argyre Basin and the South Polar Cap.

**Nine new guns, as early access** (a MarsGem a day): Deimos Burst Rifle, Cryo
Beam, Arc Thrower, Hellas Minigun, Valles Sniper, Olympus Rocket Launcher,
Graviton Mortar, Spark Pistol and Tharsis Hand Cannon.

**Spawn and knockout animations.** You beam down and land with a bounce; a
knockout jolts, twists and melts away into glowing motes.

**Looks.** The Martian Mono font, rounder walls and models, and a shop grid that
scrolls.

**Fixes.** Survival ends as soon as the Mars bar is empty, also when meteor rocks
empty it.

## v1.0.1

Star systems to warp to in Explore Space, a new daily reward screen, and a
version number.

## v1.0.0

The first release.
