# ScorchDroid

ScorchDroid is an Android port of [Scorched3D](https://www.scorched3d.co.uk/), the 3D artillery game based on Scorched Earth. It uses [bberberov/scorched3d](https://github.com/bberberov/scorched3d), with new menus and touch controls. It needs Android 8.0 or newer.

Aim with sliders, fire, buy weapons and try to knock the other tanks off the map. Play against bots, host a game for friends or join a desktop Scorched3D server running version 44.3. Phones can connect over Wi-Fi, a hotspot, Wi-Fi Direct or Bluetooth.

Let me know what works and what doesn't in #scorchdroid [on my discord](https://discord.gg/9Wun47jGC6), or open an issue here.

Enjoy!
Dan

<img src="docs/shot-menu.png" alt="The ScorchDroid main menu: the title over Single Player, Multiplayer, Settings and About" width="180" /> <img src="docs/shot-setup.png" alt="The New Game setup screen on its Players tab: tabs for Game, Players, Arms and World, Scorched3D's own sliders for the number of players, lives and teams, and the team-balance modes as a row of chips" width="180" /> <img src="docs/shot-settings.png" alt="The Settings screen on its Player tab: name, tank model, a grid of tank colours and a grid of avatars, with tabs for Player, Audio, Display and Controls" width="180" />

<img src="docs/shot-gameplay-1.png" alt="Mid-round on a palm-covered island under a pink dusk sky: the player's tank on the sand above the surf, its name plate, arrow and health bar over it, with the elevation and power sliders at either edge and the wide bar naming the loaded weapon" width="180" /> <img src="docs/shot-gameplay-2.png" alt="A headland dropping to a calm sea with ships on it, under a pale lilac sky, the player's tank on the ridge with its plate above it" width="180" /> <img src="docs/shot-gameplay-3.png" alt="A shot in flight: the shell's smoke and flame trail arcing away from the tank out over the water" width="180" />

## Features

- Scorched3D's engine, with its weapons, defences, terrain damage, wind, parachutes, tank movement and bots.
- Landscapes, waves, reflections, shadows, clouds, stars, fog, trees, rain and snow, drawn with a new renderer using the original models and textures.
- Scorched3D's sound, music and weapon effects, including the turn countdown and turret servo.
- Touch controls: drag to move the camera, pinch to zoom, tap to aim, plus sliders for angle,
  elevation and power. One big bar fires your shot (tap) and picks your weapon (hold), and it turns
  red once your shot is in.
- Seven camera views, including one that follows your shot.
- Multiplayer over Wi-Fi, a hotspot, Wi-Fi Direct or Bluetooth, and games are found automatically.
  Wi-Fi Direct and Bluetooth don't need a router or internet, so two phones side by side can play
  anywhere. Single player games don't broadcast anything.
- Browse Servers lists public servers on the internet with their map, round, players and ping, and
  joins with a tap. Servers with a password ask for it when you join.
- Join desktop Scorched3D servers by entering their address under Join Game. Both sides need version 44.3, network version "ew". The host tests check compatibility.
- In-game chat and a live score table with avatars, tank colours and team totals.
- Admin controls for the host: kick, ban, mute, slap, take money, kill, start a new game or clear
  the map.
- A dedicated server you can run on a spare machine with `docker compose up`, with a web page
  to manage its settings, players, chat and log. Phones on the same network find it on their own.
  See [dedicated-server/README.md](dedicated-server/README.md).
- The full shop with weapons and defences, plus giving money to other players.
- Save a game you're hosting and load it later, solo or with other people.
- Skip all your turns if you need to walk away, with a five second countdown each turn so you can
  change your mind.
- Hold a tank's name to see its life, shield, lives, score, skill and rank.
- A tutorial on a real practice game, and Quick Game with ready-made games (target practice, easy,
  normal and hard) for the base game and any installed mods.
- A setup screen for new games with all of Scorched3D's options: rounds, turns, lives, teams,
  bots, money, weapons, gravity, walls, wind, maps and more.
- Mod support, including the Apocalypse mod which comes bundled.
- Settings for your name, tank, colour and avatar, sound and music, graphics, and controls
  (including left-hand mode).
- Portrait and landscape, and you can switch mid-game.

## Installing

The easiest way to install ScorchDroid and keep it up to date is through my F-Droid repo:

[https://hunke.ws/fdroid/repo](https://hunke.ws/fdroid/repo?fingerprint=80438B253C257BCCE05CDCB9E3AC9B6174C2250659962B14FCBE7F32FD42D53E)

Then search for ScorchDroid in F-Droid. When a new version comes out, F-Droid will offer it as an update.

You can also download the APK from the [Releases](https://github.com/roge-rm/ScorchDroid/releases)
page and sideload it.

## Playing in a browser

You can play it in a browser too, at [play.hunke.ws/scorchdroid](https://play.hunke.ws/scorchdroid/).
It's the same game with the same menus. Play solo against bots, or join a server where browser
players and phone players end up in the same game. Browse Servers lists the public ones.

It has Scorched3D's keyboard controls too, and so does the app if your phone has a keyboard. These are
the keys it starts with, and you can change any of them in Settings, under Controls:

| Key | What it does |
|---|---|
| Left / Right | Turn |
| Up / Down | Raise / lower the barrel |
| `+` / `-`, Page Up / Page Down | Power |
| Hold Shift / Ctrl / both | Aim slower / faster / much slower |
| Space or `f` | Fire |
| Tab / Shift+Tab | Next / previous weapon |
| `u` | Back to your last shot's aim |
| `a` | Aim where the mouse is |
| `d` / `p` / `b` | Shield / parachutes / battery |
| `1` `2` `3` `4` `9`, `c` | Camera views, camera menu |
| Number pad 4 6 8 2, 9 3 | Move the camera, zoom |
| `t` or Enter / `y` | Chat / team chat |
| `s` | Scores |
| `o` | More actions |
| F1 to F4 | Game speed (host only) |
| Esc | Leave the game |

A dedicated server (see below) has the game on its own web page too, at `/play/`, so on the same
network that's `http://<server>:8080/play/`. That's the one to use for a server on your own
network, since the page above is https and can only join servers that are too.

It needs a recent browser with WebGL 2 and WebAssembly GC (Chrome or Edge 119, Firefox 120, or
Safari 18.2, or anything newer). The first load is about 37MB, most of it the game data, and the Apocalypse mod is another 8MB the first time you play it. Settings
are kept in the browser, and so are saved games. A browser can join a game but can't host one.

## Dedicated server

Run a server with a browser admin page for settings, players, chat and logs. ScorchDroid, desktop Scorched3D 44.3 and browser players can join. Phones on the same network find it automatically.

See [dedicated-server/README.md](dedicated-server/README.md) for setup, mods, updates and backups, and [docs/dedicated-server.md](docs/dedicated-server.md) for the control protocol and build details.

To put your server in everyone's Browse Servers list, set `PUBLIC_LISTING=1` in `.env`. It needs a public IP, and the game port and the web port have to be reachable from the internet, so `WEB_BIND=127.0.0.1` or a connection behind CGNAT won't get listed.

## Requirements

- Android Studio (recent stable) with the NDK, or Gradle with a JDK set up.
- minSdk 26 / targetSdk 37, `arm64-v8a` and `x86_64`.
- For the browser build, [Emscripten](https://emscripten.org) 6.0.10 in `~/.local/share/emsdk` (or
  wherever `EMSDK` says).
- The submodules, since the upstream source and its dependencies aren't copied into this repo:

```
git clone --recurse-submodules https://github.com/roge-rm/ScorchDroid.git
```

## Building and testing

```
./gradlew installDebug                          # build and install the debug APK
./gradlew assembleRelease                       # build the release APK
./gradlew :webApp:wasmJsBrowserDistribution     # the browser game, in web/app/build/dist/wasmJs/productionExecutable/
```

Upstream's `data/` folder (weapons, maps, models, language files) gets bundled from the submodule
at build time and extracted to the phone's storage on first run, since upstream reads its files
with plain `fopen()`.

Run the game logic tests on the computer:

```
cd host-tests/build && cmake .. && make && ./host_tests
```

That builds the same engine code natively and runs over 400 checks against it, including a full
client joining a host, once over TCP and once over the same socket bridge Bluetooth uses. It only
takes a few seconds.

The dedicated server can be built on its own too:

```bash
cmake -S dedicated-server -B build/server -DCMAKE_BUILD_TYPE=Release
cmake --build build/server -j
./build/server/dedicated_server --help
```

Or as the two containers, which is how it's meant to be run: `cp .env.example .env`, set
`ADMIN_PASSWORD`, then `docker compose up --build`.

## Architecture

- `third_party/scorched3d/` - upstream, as a submodule pinned to a specific commit. Apply changes through the patches below.
- `patches/scorched3d/` - the twenty-three patches applied to upstream on every build, and the
  record of every change made to it. Most of them just add small hooks so the port can do its own
  drawing and sound. None of them change how the game plays.
- `app/src/main/cpp/porting/` - the Android side of those hooks, some compatibility shims (SDL
  sockets and threads), and the parts of upstream's client that had to be rewritten: the landscape
  texture generator, the sky, and `ClientContext`, which replaces `ScorchedClient`.
- `app/src/main/cpp/jni/` - `engine_jni.cpp` (game state and controls) and `renderer_jni.cpp` (the
  whole GLES3 renderer).
- `shared/` - the game's UI and controller for the phone and the browser alike: the menus, setup,
  settings, the HUD and its dialogs (`GameHud`, `HudDialogs`), and `GameController`, which runs the
  game. `NativeBridge` and `GameRenderer` are the engine's calls, and `tools/gen_native_bridge.py`
  writes both halves of them from one list.
- `app/src/main/java/com/rm/scorchdroid/` - what only the phone has: the `GLSurfaceView` and touch
  handling (`MainActivity`), Wi-Fi Direct, Bluetooth and LAN discovery, sound, and extracting the
  game data on first run.
- `web/engine/` - the engine and renderer built with Emscripten for the browser, from the same
  `jni/` files against a stand-in `jni.h`, with a WebSocket where the phone has Bluetooth.
- `web/app/` - the browser app: the shared UI over that engine, with Web Audio for sound.
- `host-tests/` - a plain CMake project that builds the engine natively and runs the tests.
- `dedicated-server/` - the standalone Linux server, with its own CMake project, `main.cpp`, and
  `ControlServer.cpp`, which is how the web admin talks to it. It doesn't touch the game's network
  protocol.
- `cmake/ScorchedCommon.cmake` - the `scorched_common` library, shared by `host-tests/` and
  `dedicated-server/`.
- `web-admin/` - the server's web admin page, built with FastAPI, Jinja and htmx. It also serves the
  browser game and relays browsers to the server over a WebSocket.
- `docker/`, `docker-compose.yml` - the two images and how they run together.

The engine's fire angle runs counter-clockwise. Wind and sun use clockwise compass angles. Engine coordinates `(x, y, height)` map to world `(x, height, mapHeight - y)`.

## Discussion and support

Ask questions, report bugs or find players in #scorchdroid [on my discord](https://discord.gg/9Wun47jGC6).

## Attribution

- Scorched3D is Copyright (C) 2000-2011 Gavin Camp and contributors, from
  [scorched3d.co.uk](https://www.scorched3d.co.uk/). This port is built on the maintained fork at
  [bberberov/scorched3d](https://github.com/bberberov/scorched3d).
- The game's data files, models, textures and sounds are all from Scorched3D, unmodified.
- Ported to Android, with a new OpenGL ES 3 renderer and UI, by Dan Hunke.

## Licence

GNU General Public License v2 (or later), same as Scorched3D. See [LICENSE](LICENSE).

Disclaimer: I am not a great programmer and this was made using Claude Opus 5.0/5.5
