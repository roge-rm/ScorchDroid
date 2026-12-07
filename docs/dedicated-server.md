# Dedicated server internals

See [the server README](../dedicated-server/README.md) for installation, networking, settings, mods, updates and backups.

## Build and containers

`dedicated-server/` builds Scorched3D's `src/common` and `src/server` with the port's compatibility code. The Android app uses the same source list, and game connections use the Scorched3D 44.3 protocol.

The `server` container keeps settings, bans and saved games in the `config` volume. The `web` container runs the FastAPI admin page and talks to the server through a Unix socket in the `control` volume. The game continues if the web container stops.

Host networking lets `LanDiscovery.kt` find the `_scorchdroid._tcp.` service announced by the web container. Bridge networking disables discovery, so players enter the address. The upstream master-server announcement (`ServerBrowserInfo`) is not compiled into this port.

## Settings

The server reports every `OptionsGame` option with its description, type, range, allowed values and default. The admin page builds controls from that list, and upstream validates changes.

Game, Players, Arms and World use the phone's setup groups and advanced settings. Server contains the remaining options, including bans, logs, publishing addresses, sync checks and the message of the day. Retired options remain visible and marked, so old configs can still be understood.

Save applies next round writes the config and updates the running server without disconnecting players. Save and restart now writes it and restarts, disconnecting everyone.

A mod change requires a restart. The setup layer replaces bots the new mod doesn't define, so a slot cannot wait for a missing bot such as Moron in Apocalypse.

## Control channel

The admin page connects over a Unix domain socket protected by file permissions. It carries admin commands separately from the game's network protocol and adds no messages to `common/coms`.

Requests are one line of tab separated fields. Replies are one line of JSON. The server needs no JSON parser.

| Command | What it does |
|---|---|
| `ping` | Game and protocol version. |
| `status` | State, round, map, mod, ports, and every tank with its score, money, life and ping. |
| `log <afterSeq> [limit]` | Log lines after a sequence number. The server keeps the last 2000. |
| `chat <afterId>` | Recent channel text, from upstream's own `getLastMessages()`. |
| `say <channel> <text>` | Speak into the game as the server. |
| `admin <verb> [player] [reason]` | `kick`, `ban`, `flag`, `mute`, `unmute`, `permmute`, `unpermmute`, `slap`, `poor`, `kill`, `changename`, `addbot`, `newgame`, `killall`, `stopwhenempty`, `setlogging`. |
| `options` | Every option with its type, range, values, default and description. |
| `options.set <name> <value>` | Staged, validated by upstream. |
| `options.save` / `options.reset` | Write the config file / reload it from disk. |
| `apply` | Push the staged options into the running server; takes effect next round. |
| `mods` / `setmod`, `landscapes` / `setlandscapes`, `bots` / `setbots`, `presets` / `loadpreset` | The same choices the phone's setup screen offers. |
| `restart` / `shutdown` | Restart in place, or exit and let the restart policy decide. |

`admin` calls `ServerAdminCommon`. The options commands use `ScorchDroidSetup`, as the phone's setup screen does. The web admin uses upstream's local account, which has every permission.

`host-tests` checks these commands in `testControlChannel()`, including a socket round trip. See `host-tests/main.cpp`.

## Player actions

The Dashboard refreshes state, players, logs and chat in place. Actions against players who have left are refused by `ServerAdminCommon` and shown as failures.

Add a bot is refused while `RemoveBotsAtPlayers` is enabled. `ServerStateEnoughPlayers` counts humans and bots together and removes extra bots, so the operator must raise the player count.

## Access

The admin page uses a password, signed session cookie and CSRF token on each form. It will not start without `ADMIN_PASSWORD`. It can change every setting and manage players.

Use an HTTPS proxy with `HTTPS=1`, or bind it to `127.0.0.1` and use an SSH tunnel. Set `ServerPassword` in game settings to restrict who can join. Players are asked for it when they join.

## Public server list

With `PUBLIC_LISTING=1` the web container posts the server's name, map, players, slots, ports, protocol version and game stats (state, round, turn, bots, uptime, whether it has a password, and the tanks with their scores) to the directory (`DIRECTORY_URL`, default `https://play.hunke.ws/scorchdroid/servers`) every 30 seconds. The code is `web-admin/app/listing.py`, and the directory is `server-directory/`.

The directory answers the first post with a code. It then fetches the code from `http://<your ip>:<web port>/.well-known/scorchdroid-check` (open, no login) and connects to the game port, and lists the server if both work. So the server needs a public IP, and both ports have to be reachable from the internet. A connection behind CGNAT can't be listed. `WEB_BIND=127.0.0.1` won't get listed. If a router or reverse proxy maps different ports, set `PUBLIC_GAME_PORT` and `PUBLIC_WEB_PORT`. The bridge compose file already sends the mapped ports.

The dashboard shows `Public list: off`, `waiting for check`, `listed` or `failed: <reason>`. A server that stays in waiting for about two minutes is shown as failed. The map is sent as `unknown` when the server has none yet. `v` is the protocol version as text (`"ew"`).
