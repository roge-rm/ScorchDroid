# patches/scorched3d

Android-portability patches applied to the pinned `third_party/scorched3d`
submodule checkout by `scripts/apply_patches.sh` (invoked automatically from
the CMake configure step). Applied in filename order onto the exact pinned
commit - never edit the submodule checkout directly; add a new numbered
patch instead (see the porting plan for why: this keeps "upstream commit +
these patches" as a clean, reproducible GPLv2+ corresponding-source story).

Patches fall into three kinds, and it is worth knowing which you are adding:

- **Portability** (0001-0005): make upstream code compile and run without
  SDL, without a desktop toolchain, and without a desktop process lifecycle.
- **Correctness** (0007, 0028-0030): real upstream bugs, 0007 one this
  port is the first configuration to hit, 0028-0030 hostile network
  input.
- **Hooks and visibility** (0006, 0008-0010): upstream guards
  presentation-layer work behind `#ifndef S3D_SERVER`, and this port is a
  build that *is* `S3D_SERVER` but still has a renderer and a speaker. Each
  of these adds an `#else` branch (or widens visibility) so app-owned code
  under `app/src/main/cpp/porting/` can react. They add no game logic.

The general rule for a new hook patch: keep it to the smallest possible
`#else` next to an existing `#ifndef S3D_SERVER` split, and put the actual
work in a new file under `porting/` rather than in the submodule.

## Portability

- `0001-android-libcxx-portability-fixes.patch` - libc++ vs. legacy-GCC
  differences (`fixed.hpp`'s SDL-only `Sint64` typedef, `LangString`'s
  `basic_string<unsigned int>` needing an explicit `char_traits`
  specialisation under libc++).
- `0002-android-common-common-module.patch` - `src/common/common` compiling
  for Android (`S3D_SERVER=1`, SDL mutex/timer/byte-order calls replaced).
- `0003-android-lang-and-net-modules.patch` - `src/common/lang` and
  `src/common/net`; the latter's real socket/thread portability work is
  mostly in `app/src/main/cpp/porting/SDL_{net,thread}_compat.*` instead of
  this patch, since `NetBuffer.hpp` transitively supplies those compat
  headers to the whole module (see that patch's commit message).
- `0004-android-engine-module.patch` - `src/common/engine`: `SDL/SDL.h`
  swapped for the `SDL_GetTicks()` compat shim in `GameState.cpp` and
  `Simulator.cpp`, plus a forward declaration of `SDL_Event` in
  `Keyboard.hpp`. `Keyboard.cpp` is deliberately *not* compiled (it is a
  live SDL_Event-polling input tracker, which needs real Android touch
  design work rather than a portability fix - see `porting/Keyboard_stub.cpp`),
  but engine code still references the class, so only the header needed
  fixing.
- `0005-android-image-module-and-m2-fixes.patch` - `src/common/image`
  (`Image::writeToFile`'s SDL BMP writer replaced with a minimal 24bpp one
  matching `ImageBitmapFactory`'s reader) plus, importantly,
  `DefinesAssert.cpp`: `dialogAssert`/`dialogExit` called `exit(64)`, which
  is fine for a desktop binary and catastrophic in an Android process - it
  runs atexit handlers and static destructors while ART-owned threads are
  still live, surfacing as a confusing "destroyed mutex" crash on an
  unrelated thread. Now `abort()`, and errors go to logcat since `printf`
  output does not. **Consequence worth remembering: upstream "load or die"
  helpers abort rather than return null in this port.**

## Correctness

- `0007-android-client-tankaddsimaction-servermode-guard.patch` -
  `TankAddSimAction::invokeAction()`'s admin-ban block calls
  `ScorchedServer::instance()` whenever `S3D_SERVER` is defined, without the
  `context.getServerMode()` guard the logging block directly above it has.
  Upstream never hits this because a real client is never compiled with
  `S3D_SERVER`; this port is the first configuration where "`S3D_SERVER` is
  defined" and "I am the authoritative server" are different questions (see
  `porting/ClientContext.*`). Manifested as an intermittent segfault.
- `0028-harden-network-message-parsing.patch` - malformed messages from a
  server or a client fail the read and drop the connection, where upstream
  read past the end of a buffer, allocated whatever size the sender named,
  cast any registered class to a SimAction, or aborted on an unknown
  landscape, accessory, tank type or tank id. Well-formed messages read
  exactly as before, so play with desktop 44.3 is unchanged. Covered by
  host-tests' `testMalformedMessages`.
- `0029-admin-login-needs-password.patch` - a login from 127.0.0.1 no
  longer gets full admin without a password, since the browser relay on a
  dedicated server connects from there, and failed local logins count
  towards the kick. Nothing in the port used the shortcut.
- `0030-mod-files-and-admin-retries.patch` - importing a mod fails on a
  short or corrupt buffer, and mod file and mod names from the network
  can't leave the mod folder (no absolute path, backslash, drive or ".."),
  ready for when mod download is turned on. Failed admin logins are also
  counted per IP address, so after 3 an address waits 60 seconds even if it
  reconnects; browser players share 127.0.0.1 and so share the wait.
  Covered by host-tests' `testModFilesAndAdminRetries`.

## Hooks and visibility

- `0006-android-audio-event-hook.patch` - `SoundAction` and `Explosion` are
  entirely client-only upstream, so nothing plays sounds in an
  `S3D_SERVER` build. Both now also push to `porting/SoundEventQueue.*`, so
  an Android audio layer can react. Note `Explosion` is the path that
  actually fires on nearly every hit; `SoundAction` looks like the
  sound-trigger class by name and almost never runs.
- `0008-android-serverloadlevel-expose-setloaded.patch` - makes
  `ServerLoadLevel::setLoaded` public. ScorchDroid's local human player is
  added directly via `TankAddSimAction` rather than by a network connect, so
  it has a non-zero destination id that no `ComsLevelLoadedMessage` will
  ever answer for - without this it is stuck in `TankState::sLoading`
  forever from the second round onwards. Real network destinations still go
  through the full message round-trip and never touch this.
- `0009-android-actioncontroller-expose-shot-positions.patch` - widens
  `ActionController::getShotAndExplosionPositions()` to also report the
  firing player id, the shot velocity, and the weapon's accessory id, all of
  which were already public on the underlying objects. The renderer needs
  them to pick the right projectile mesh (weapon model first, tank
  `projectilemodel` as fallback - that is upstream's precedence) and to
  orient it along its flight path.
- `0010-android-terrain-deform-event-hook.patch` - terrain destruction is
  simulated under `S3D_SERVER`, but the "the ground changed shape, redraw
  it" notification (`Landscape::recalculateLandscape()` +
  `VisibilityPatchGrid::recalculateLandscapeErrors`) is client-only, so
  nothing tells a renderer a crater appeared. Both `deformLandscape()` and
  `flattenArea()` now report to `porting/DeformEventQueue.*`. Two call
  sites, not one: flattening is terrain destruction too - it is how tanks
  bed into the ground at round start and after moving, falling or
  teleporting.
- `0011-android-weapon-effect-event-hook.patch` - the five weapon effects
  whose Actions simulate correctly here but whose drawing half is
  client-only: Explosion, Napalm, Laser, Lightning, ShieldHit. Each pushes
  one record to `porting/EffectEventQueue.*` carrying type, position, end
  position, size and colour; the renderer owns the look entirely.
- `0012-android-ranging-tracer-hook.patch` - `RenderTracer`'s ranging marks,
  left by the two Tracer weapons, recorded in `porting/TracerStore.*`.
- `0013-android-target-model-hook.patch` - `TargetDefinition::createTarget`
  works out a non-tank target's model, scale, brightness and rotation and
  hands all four straight to a client renderer this build compiles out, so
  they were computed and discarded. They are recorded in
  `porting/TargetModelStore.*` instead, keyed by player id.
- `0014-android-skyflash-teleport-hooks.patch` - SkyFlash (`Sky::flashSky()`)
  and Teleport (a `TeleportRenderer` sprite), both client-only objects that
  do not exist here, raised as events instead. Teleport raises two, at the
  tank's old and new positions.
- `0015-android-landscape-smoke-hooks.patch` - upstream's lingering smoke
  (`Landscape::getSmoke().addSmoke()`), raised from three client-only sites
  with three different gates, all of which are preserved: a gun's muzzle
  flash (WeaponMuzzle only), a napalm fire (rate-limited, skipped on
  `<nosmoke>`), and a tank driving (tanks only, and only when the tank
  model sets `<movementsmoke>`).
- `0016-android-remaining-visual-events.patch` - the last five effects
  upstream draws and this port did not: the mushroom cloud, thrown debris,
  the arena wall flash, the speech bubble over a tank that speaks, and the
  floating damage number over a target that is hurt. Two traps documented
  in the patch itself and worth knowing before writing another hook:
  upstream's `!getServerMode()` guards exist to stop a *hosting client*
  doing presentation twice and switch it off entirely on this port, and
  `TargetLife::getFloatPosition()` is a mirror only maintained when
  `!serverMode_`, so it reads (0,0,0) here.
- `0017-android-between-rounds-scoreboard.patch` - `ShowScoreAction` holds
  the game at the end of every round (`RoundScoreTime`) and of the match
  (`ScoreTime`); upstream's client half of it raises the score table, so
  without this the port sat through the pause showing nothing.
- `0018-android-remaining-sound-hooks.patch` - the eight sound sites that
  stayed silent after 0006: the shot being fired (`PlayMovesSimAction`),
  shield hits, shield/parachute/battery activation (`TankDefenseSimAction`),
  the tank driving, teleports, lightning and napalm (`WeaponNapalm`). The
  files 0011/0014/0015 already own carry their hooks there instead. Each
  mirrors upstream's own gate and reads the same accessory field, so mod
  sounds come through; the drive is one-shot where upstream loops.
- `0019-android-explosion-splash-flag.patch` - the explosion event carries
  the weapon's `<createsplash>` flag in its `value` field, so the renderer
  can spray and play the splash sound for a blast under the water as
  `Water::explosion` does. One field, no logic.
- `0020-android-effect-texture-sets.patch` - the explosion, mushroom and
  napalm events carry the weapon's texture set name, animate flag, life
  range, luminance, wind flag and explosion type/axis, so the renderer can
  draw upstream's textured particles. Fields only.
- `0021-android-bitmap-rows-bottom-up.patch` - the port's BMP loader
  (0005) turned rows over on the way in, so every `.bmp` texture was
  upside down against the JPEG and PNG loaders and upstream's SDL path;
  tank and ship skins sampled the wrong half of their image. Rows now
  land bottom-up like the rest.
- `0022-android-weaponanimation-hook.patch` - `WeaponAnimation` builds a
  `MetaActionRenderer` by name and hands it to a client-only `SpriteAction`;
  the last visual in `src/common` raised through such a path, found by the
  src/client parity review.
- `0023-android-channel-messages.patch` - `ChannelManager::showText`'s
  `S3D_SERVER` branch only writes to the Logger, so kills, joins and round
  notices were never seen on a build that is `S3D_SERVER` and still has a
  screen.
- `0024-android-plan-lines-host-copy.patch` - one call in
  `ServerLinesHandler` so the hosting player gets their own copy of a plan
  line a client drew. A desktop host is a separate process with no map of
  its own; here it is a player. It cannot be a second registered handler,
  because `ComsMessageHandler` keeps one per message id and registering
  would replace the relay.
- `0025-android-explosion-camera-shake.patch` - carries a weapon's
  `<explosionshake>` on the explosion event, where upstream ends the same
  client body by calling MainCamera's `addShake`. Its own field, since
  explosions already spend `value` on 0019's splash flag.
- `0026-android-beam-event-fields.patch` - the laser and lightning events
  carry the laser's `<color>` and `<ringradius>` and both weapons'
  `<totaltime>`, and lightning's colour becomes the white its client body
  draws. The port used to draw both as plain lines and made the colours up;
  V4 draws them as upstream does and needs the real values. Fields only.
- `0027-android-laser-ring-texture-set.patch` - the laser event carries its
  `<ringtextureset>` in the `texture` field the explosion events already use,
  so the renderer can resolve it to a layer of the particle atlas and draw
  V4's rings from the real set.
