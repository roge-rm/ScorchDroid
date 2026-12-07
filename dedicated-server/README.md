# ScorchDroid dedicated server

Run a Scorched3D server with a browser admin page. ScorchDroid, desktop Scorched3D 44.3 and browser players can join.

## Quick start

You need Docker with Compose v2 and a few gigabytes free for the build. Download the Compose file into its own folder:

```bash
mkdir scorchdroid && cd scorchdroid
curl -O https://raw.githubusercontent.com/roge-rm/ScorchDroid/master/dedicated-server/docker-compose.yml
```

Create `.env` beside it and set `ADMIN_PASSWORD` to your chosen password. Then run:

```bash
docker compose up -d --build
```

The build fetches this repository and its submodules, then compiles the server and browser game. The first build takes about ten minutes.

Open `http://<server address>:8080` and sign in. Phones on the same network find it under Multiplayer → Join Game. Desktop players and players elsewhere enter its address on port `27270`.

The browser game is at `http://<server address>:8080/play/`. It needs no admin password. Choose This server under Multiplayer → Join Game to play with the phone players.

```bash
docker compose down          # stop, keeping settings and saved games
docker compose down -v       # stop and delete settings and saved games
```

### From a checkout

You can use the Compose file at the repository root too:

```bash
git clone --recurse-submodules https://github.com/roge-rm/ScorchDroid.git
cd ScorchDroid
cp .env.example .env          # set ADMIN_PASSWORD before starting
docker compose up --build
```

The checkout needs its submodules for the upstream source and game data.

## Configuration

Set these in `.env` beside `docker-compose.yml`:

| Variable | Default | What it does |
|---|---|---|
| `ADMIN_PASSWORD` | none | Required to start the admin page. |
| `SERVER_NAME` | `ScorchDroid` | Initial server name. Change it under Settings after the first start. |
| `GAME_PORT` | `27270` | Game port. For other ports, players enter `address:port`. |
| `WEB_PORT` | `8080` | Admin page and browser game. |
| `PLAY_MAX_CONNECTIONS` | `32` | Maximum connected browser players. |
| `WEB_BIND` | `0.0.0.0` | Use `127.0.0.1` for access through an SSH tunnel or local proxy. |
| `LAN_DISCOVERY` | `1` | Announces the server to phones on the local network. Needs host networking. |
| `HTTPS` | `0` | Set to `1` when a proxy serves the admin page over HTTPS. This marks its cookie Secure. |
| `PUBLIC_LISTING` | `0` | Set to `1` to put the server in the game's Browse Servers list. See below. |
| `PUBLIC_GAME_PORT`, `PUBLIC_WEB_PORT` | `GAME_PORT`, `WEB_PORT` | The ports the internet uses, if a router maps them to different ones. |

Run `docker compose up -d` after changing `.env`. Change rounds, lives, teams, weapons, maps, bots, the game password and other game settings on the admin page under Settings.

## Docker Desktop and bridge networking

Host networking lets phones discover the server on the local network. For Docker Desktop or mapped ports, add the bridge file:

```bash
curl -O https://raw.githubusercontent.com/roge-rm/ScorchDroid/master/docker-compose.bridge.yml
docker compose -f docker-compose.yml -f docker-compose.bridge.yml up -d --build
```

Players then choose Enter address manually, or find it in Browse Servers if it's on the public list.

## Public server list

Set `PUBLIC_LISTING=1` and the server shows up in Browse Servers on every phone and in the browser game, with its map, round, players, bots and ping. The list lives at play.hunke.ws.

The list checks the server before showing it: it fetches a code from the web port and connects to the game port, both at the address the server registered from. So the server needs a public IP, and both ports have to be open to the internet. A server behind CGNAT, or with `WEB_BIND=127.0.0.1`, can't be listed.

The dashboard shows `Public list` as off, waiting for check, listed, or failed with the reason. A server with a game password shows a lock in the list, and players are asked for the password when they join.

## Browser players

The web container serves the game and relays connections from `/play/ws` to the game server. Browser players need no extra setup.

- Keep `AllowSameIP` on, its default. Browser players share the web container's address, so an IP ban catches all of them. Ban by name when needed.
- An HTTPS proxy must pass WebSocket connections through to `/play/ws`.
- `PLAY_MAX_CONNECTIONS` limits browser connections, with a default of 32.

## Administering it

The Dashboard shows players, chat, logs and server state. You can kick, ban, mute, slap, take money from or kill a player, start a new round, kill all tanks or add a bot.

Commands fail if the player has left. Add a bot is unavailable while bot balancing is on, so raise the player count to add more bots.

The game keeps running if the admin page stops. On Settings, Save applies changes next round. Save and restart now disconnects players and restarts the server.

## Mods

Mount a mod directory under `globalmods` and choose it on Settings. Uncomment and adapt the mount in the Compose file:

```yaml
    volumes:
      - ./mods/mymod:/opt/scorchdroid/data/globalmods/mymod:ro
```

Changing mods restarts the server and disconnects everyone.

## Updating

```bash
docker compose build --pull
docker compose up -d
```

The standalone Compose file builds the current default branch. To keep a version fixed, add its tag or commit to the build context:

```yaml
      context: https://github.com/roge-rm/ScorchDroid.git#v1.0.1
```

Settings and saved games stay in the `config` volume.

## Backups

The `config` volume holds `server.xml`, bans and saved games:

```bash
docker run --rm -v scorchdroid_config:/config -v "$PWD":/out debian:trixie-slim \
    tar czf /out/scorchdroid-config.tar.gz -C /config .
```

Deleting the volume removes those files. The next start creates a fresh config with default settings.

## Running without Docker

You need a C++ compiler, CMake and zlib. From a checkout with submodules:

```bash
cmake -S dedicated-server -B build/server -DCMAKE_BUILD_TYPE=Release
cmake --build build/server -j
./build/server/dedicated_server --config ~/scorchdroid/server.xml \
    --data-root third_party/scorched3d --control-socket /run/user/1000/sd.sock
```

Use `--help` for flags and environment variables. The FastAPI admin app is in `web-admin/`; set `SCORCHDROID_CONTROL_SOCKET` to the server's socket path.

## Troubleshooting

- Admin page exits: check that `.env` sets `ADMIN_PASSWORD`.
- Phones cannot find the server: use host networking with `LAN_DISCOVERY=1` on the same subnet, or enter its address manually.
- Dashboard says the server is down: check `docker compose logs server` for the game server's error.
- Build fails in upstream `Vector.hpp`: use Debian trixie or newer in both build stages. Its `std::sinf` calls need GCC 13 or newer.
- Port is in use: change `GAME_PORT` or `WEB_PORT`, or use the bridge file.

For help, post in #scorchdroid [on my discord](https://discord.gg/9Wun47jGC6) with logs from both containers.

## Access

The admin page uses one password, a signed session cookie and CSRF tokens. For internet access, put it behind an HTTPS proxy and set `HTTPS=1`, or bind it to `127.0.0.1` and use an SSH tunnel.

The browser game and its relay are open to anyone who can reach them. Set `ServerPassword` under Settings to restrict game access.

The [technical notes](../docs/dedicated-server.md) describe the build and control protocol.
