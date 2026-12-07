# Public server list

Dedicated servers list themselves on play.hunke.ws and the join screen shows
them next to the LAN ones. Built on Portager's directory
(`~/Projects/games/Portager/server/directory.py`), with open registration
instead of a shared token, so anyone running the Docker image can list.

Upstream's master server (`servers.php?register=` plus the UDP
`ServerBrowserInfo` queries) is dead and isn't part of the game protocol, so
this uses its own JSON directory. Nothing changes in the game's wire format.

## Directory (play.hunke.ws)

`/srv/scorchdroid/directory.py`, user `scorchdroid`, `scorchdroid.service`,
on 127.0.0.1:27305. Caddy `handle /scorchdroid/servers` above the builds'
catch-all. No new firewall ports. Python standard library only, like
Portager's.

- `GET /servers`: `{"servers": [...]}`, CORS `*`, no-store. Only verified
  entries.
- `POST /servers`: JSON body, 2 KB at most. Fields: `name`, `map`, `players`,
  `slots`, `port` (game), `web` (web port), `ws` (relay path, optional),
  `v` (protocol version). The address is the request's source IP from
  Caddy's `X-Forwarded-For`, never from the body.
- Verification, before an entry is listed and again every 10 minutes:
  1. The directory answers the first POST with a one-time code.
  2. The server serves it at `http://<ip>:<web>/.well-known/scorchdroid-check`.
  3. The directory fetches that (3 s timeout, 256 bytes) and opens a TCP
     connection to `<ip>:<port>`. Both must work.
  It only ever probes the address the request came from.
- IPv4 only, since the game's sockets are. IPv6 sources get 403.
- A failed check removes the record. 16 unverified at most, apart from
  the 64 listed.
- Limits: 2 entries per address, 64 listed, 6 POSTs a
  minute per address, expiry 100 s after the last POST.
- Text: name 40 and map 40 characters, printable only, control characters
  stripped, optional word list in `/srv/scorchdroid/blocked-words`.
- Ban file `/srv/scorchdroid/banned` (IPs and CIDR ranges), reread when it
  changes.
- `notify-dan` the first time an address gets verified.
- Rejects are logged with the source IP; a fail2ban jail on that log bans
  repeat offenders.

## Registration (web-admin container)

`web-admin/app/listing.py`, started from `lifespan` like the LAN advertiser.

- Off unless `PUBLIC_LISTING=1`. `DIRECTORY_URL` defaults to
  `https://play.hunke.ws/scorchdroid/servers`.
- Posts every 30 s with the state from `control.py`. Keeps the code the
  directory hands back and serves it at `/.well-known/scorchdroid-check`.
- Logs the first failure and the first success, not every one. Shows the
  listing state on the dashboard.
- New `.env.example` entries and a short section in `docs/dedicated-server.md`
  and the README, including that the web port has to be reachable from the
  internet for the check.

## Client

- Shared Compose join screen: a "Public servers" list beside the LAN list,
  fetched from the directory URL with a 5 s timeout.
- Before showing a row, try a TCP connect to the game port (4 at a time,
  1.8 s) for the ping. Rows show name, map, players/slots, ping and a
  "community server" label.
- Join goes through the existing direct-connect path.
- Browser build: an HTTPS page can't open `ws://` to a server, so each row
  links to `http://<host>:<web>/play/`, the server's own copy of the game,
  in a new tab. No ping.
- Skip entries with the wrong `v`.

## Steps

0. Message hardening, as an upstream patch, before the list goes public.
   The 2026-12-06 audit found, in the shared code both the client and the
   dedicated server build:
   - `ComsSimulateMessage.cpp:71`: a sender-named class is cast to
     `SimAction*` unchecked (e.g. `EconomyNone`); `actionCount` unbounded,
     parsed actions leak on failure. Same for LoadLevel's replay.
   - `NetBuffer.cpp:501`: string read scans for the zero byte past the end.
   - `NetBuffer.cpp:539-546`: nested buffer size used for `resize()` before
     checking the bytes left; 0xFFFFFFFF aborts on `bad_alloc`.
   - `NetBuffer.cpp:150-179`: failed `uncompress` still returns true, and
     the length is set to the declared size, not the real one.
   - `ClientContext.cpp:370-380`: catch-up loop runs to a server-sent
     `actualTime`; a huge value hangs the client.
   - `LandscapeDefinitionCache.cpp:41-45`: unknown landscape name aborts
     the app; names go through `getModFile` with no `..` check.
   The port has no mod download (`ClientContext.cpp:274-296` claims every
   file), so no file writes. `ModFileEntryLoader.cpp:26-70` has no path
   check: never turn mod download on without fixing that.
   Not yet read: each `SimAction::readMessage`/`invokeAction` and
   `Tank::readMessage`, and the server's handlers for client messages.
1. Directory with host tests (verification, limits, ban file, expiry), run
   locally.
2. Deploy on play: user, unit, Caddy block, fail2ban jail, `resources.md`
   row. Ask Dan before touching the box.
3. Registration in web-admin, tested against a local directory.
4. Client list on Android and the browser build.

Done 2026-12-06: all four steps, reviewed, review fixes in. Steps 0, 1 and 3 (host tests 516+ pass, directory 24,
web-admin 5). Step 0 also added patch 0029: a login from 127.0.0.1 no
longer gets admin without a password, since the browser relay connects
from there.

Live on play.hunke.ws since 2026-12-06 (see server-directory/README.md).
The client is a Browse Servers screen with game stats, not rows in the
Join dialog.

Done 2026-12-06 as well: a join password prompt (LAN, Browse Servers, the
browser build), and patch 0030 (checked mod file reads and names, admin
login lockout of 60 s per address after 3 failures). Shots aren't checked
against inventory, an upstream rule, left alone. `ClientFileHandler` (not
built in the port) still trusts its chunk size; fix it if the upstream
client is ever built with mod download.

Before release:
- Reviewer reads the whole diff.
- A real server listed from outside the LAN, joined from a phone and from
  the browser build's link.
- The web-admin dashboard's "Public list" line seen in a running container.
- Desktop 44.3 client still joins a patched dedicated server.
- Joining a server with a password, right and wrong, from a phone and the
  browser; Wi-Fi Direct asks the host to accept again after a wrong one.
- Browse Servers layout on a phone in both orientations and in the browser,
  and the browser's Open tab not blocked as a popup.
