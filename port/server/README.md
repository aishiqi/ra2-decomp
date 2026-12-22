# Internet play

The main menu's Internet button needs a place where players find each other. It can be a Supabase
project, which needs no machine of one's own, or the game server in this folder.

## With Supabase

Any project works, the free plan included, with no tables or settings to change; its Realtime
service has to allow public channels, as it does by default. The game needs the project's address
and its publishable key, in `RA2MD.INI`:

```ini
[Internet]
Server=https://PROJECT.supabase.co
Key=sb_publishable_...
```

`--server=` and `--server-key=` do the same on the command line, and
`cmake -DRA2_INTERNET_SERVER=... -DRA2_INTERNET_KEY=...` builds them in. Never use a secret key: the
key is readable in every copy of the game.

Players learn their own internet address from a public STUN server (Google's or Cloudflare's), tell
it encrypted to the players of their game, and connect directly. Two players who cannot connect
directly play over Supabase, which uses up its message quota quickly: about 55 messages a second for
a game of two. The lobby itself, chat included, can be read by anyone who has the key.

## With the game server

`ra2_server.py` makes the main menu's Internet button work. Every player connects to it, sees the
same lobby, and hosts or joins games there. The server then tells the players of a game each
other's addresses, and they connect directly. Where two players' routers do not allow that, their
packets pass through the server instead, so nobody has to open a port at home. It holds no game
files and stores nothing.

It needs Python 3.8 or later and one open UDP port, 8054 unless `--port` says otherwise.

### On a Linux server

```bash
sudo mkdir -p /opt/ra2-server
sudo cp ra2_server.py /opt/ra2-server/
sudo cp ra2-server.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now ra2-server
sudo ufw allow 8054/udp
```

A cloud provider's own firewall has to allow UDP 8054 as well. `journalctl -u ra2-server` shows
players joining and leaving, by number and never by address.

### In the game

The server is taken from the first of these that is set:

1. `--server=HOST[:PORT]` on the command line.
2. `Server=HOST[:PORT]` in the `[Internet]` section of `RA2MD.INI`.
3. The build's default: `cmake -DRA2_INTERNET_SERVER=HOST[:PORT]`.

`--no-direct` keeps a player's address from the others: all of that player's packets then go through
the server.

`--internet` with `--lan-host` or `--lan-join` hosts or joins through the server without the menus.

## Limits

- The lobby is open to anyone who knows the server's address, and traffic is not encrypted.
- `--max-players` (500), `--per-host` (16 from one address) and a cap on packets a second hold back
  floods.
- Players of one game, and anyone let into its lobby, can learn each other's internet addresses. The
  server gives an address out only between two players who are in the same game.
- Players connect directly only if both reach the server over IPv4, or both over IPv6. Two players
  whose routers use a new port for every destination, as many mobile networks do, go through the
  server.
