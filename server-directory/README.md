# ScorchDroid server directory

The public list of dedicated servers. Servers register themselves, and the
directory lists one once it has checked it can reach it. One Python file,
standard library only.

## Run it

    python3 directory.py

Settings are environment variables:

| Variable | Default |
|---|---|
| `SCORCHDROID_DIRECTORY_BIND` | `127.0.0.1` |
| `SCORCHDROID_DIRECTORY_PORT` | `27305` |
| `SCORCHDROID_DIRECTORY_STATE_DIR` | `/srv/scorchdroid` (ban file and blocked words) |
| `SCORCHDROID_DIRECTORY_NOTIFY` | `notify-dan` (run with a message when an address is first verified, failures ignored) |
| `SCORCHDROID_DIRECTORY_ALLOW_PRIVATE` | unset (set to `1` to accept private and loopback addresses, for testing on a LAN) |

On play.hunke.ws the unit sets `SCORCHDROID_DIRECTORY_NOTIFY` to `notify.py`, which sends the same ntfy alert as `notify-dan` with its own token copy in `/etc/scorchdroid/ntfy-token` (root:scorchdroid, 640), so the shared token stays root only.

`scorchdroid.service` is an example systemd unit.

## Caddy

    handle /scorchdroid/servers {
        reverse_proxy 127.0.0.1:27305
    }

The address of a server is the last `X-Forwarded-For` entry, used only when
the connection comes from this machine.

## Endpoints

- `GET /servers` lists verified servers: `host`, `port`, `web`, `ws`, `name`,
  `map`, `players`, `slots`, `v`, and the optional game stats.
- The optional game stats, in a POST and in each GET entry when sent: `state` (20 characters),
  `round`, `rounds`, `turn`, `turns` (0 to 10000), `mod` (24), `version` (16),
  `humans`, `bots` (0 to 64), `uptime` (seconds, up to 10 years), `locked` (true
  when joining needs a password) and `tanks` (up to 64 of `name` (24), `bot`,
  `team` (0 to 4), `score`, `kills`, `wins` within 10^9). A bad value gets `400`.
  A blocked tank name is shown as `Player`.
- `POST /servers` with a JSON body of 8 KB at most (`name`, `map`, `players`,
  `slots`, `port`, `web`, `ws` optional, `v`). The first POST from an address
  and port gets `202` and `{"code": "..."}`. The server has to serve that code
  at `http://<ip>:<web>/.well-known/scorchdroid-check`. The directory fetches
  it and connects to the game port, and lists the server if both work. Later
  POSTs get `204`, or `202` with a new code every 10 minutes. POST at least
  every 100 seconds or the entry expires.

IPv4 only: a POST from an IPv6 address gets `403`.

Limits: 2 entries per address, 64 verified and 16 still waiting for their
check (`503`, reasons `full` and `busy`), 6 POSTs a minute per address (`429`),
body over 8 KB (`413`). A record whose check fails is removed.

## Ban file and blocked words

`banned` in the state directory, one IP or CIDR range per line, `#` for
comments. `blocked-words` has one word per line, matched anywhere in a name or
map, ignoring case. Both are reread when they change.

## fail2ban

Rejects are logged to stderr as `reject ip=1.2.3.4 reason=rate`, with reasons
`rate`, `bad`, `toolarge`, `blocked`, `banned`, `ipv6`, `limit`, `busy`, `full` and `verify`.
The filter counts only `rate` and `toolarge`.
Copy `fail2ban-filter-scorchdroid.conf` to `/etc/fail2ban/filter.d/scorchdroid.conf`
and `fail2ban-jail-scorchdroid.conf` to `/etc/fail2ban/jail.d/scorchdroid.conf`.

## Tests

    python3 -m unittest discover server-directory
