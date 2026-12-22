#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors
"""Internet game server of the SDL build: one shared lobby, where players find each other.

Players of one game are told each other's addresses and connect directly. Those who cannot are
connected through this server, so nobody opens a port at home. It needs Python 3.8 or
later, no packages, and one UDP port.
"""

import argparse
import hashlib
import hmac
import ipaddress
import os
import select
import signal
import socket
import struct
import sys
import time

MAGIC = b"R2NT"
VERSION = 1
HELLO, COOKIE, WELCOME, DATA, BYE, FULL, WANT, PEER = range(1, 9)
FLAG_LOBBY = 1

# magic, type, flags, version, token, cookie
HELLO_FORMAT = struct.Struct("<4sBBH16s8s")
# magic, type, 3 unused, cookie
COOKIE_FORMAT = struct.Struct("<4sB3x8s")
# magic, type, 3 unused, the player's address, players online, unused
WELCOME_FORMAT = struct.Struct("<4sB3x4sHH")
# magic, type, the other player's address (zero: everyone in the lobby)
DATA_FORMAT = struct.Struct("<4sB4s")
# magic, type, 3 unused, token
BYE_FORMAT = struct.Struct("<4sB3x16s")

# magic, type, players wanted, own local addresses, unused; then the players (4 bytes each) and the
# local addresses (IPv4 and port, 6 bytes each)
WANT_FORMAT = struct.Struct("<4sBBBx")
# magic, type, 4 or 6, local addresses, unused, the player, the pair's key, port, address; then the
# local addresses
PEER_FORMAT = struct.Struct("<4sBBBx4s8sH16s")

EVERYONE = b"\0\0\0\0"
MAX_PAYLOAD = 1024
MAX_WANTED = 7
MAX_LOCALS = 4
SILENT_SECONDS = 60
COOKIE_SECONDS = 120


class Player:
    def __init__(self, ident, token, address, now, burst):
        self.ident = ident
        self.token = token
        self.address = address
        self.heard = now
        self.lobby = True
        self.budget = burst
        self.filled = now
        self.wanted = ()
        self.locals = b""


class Server:
    def __init__(self, sock, max_players=500, per_host=16, rate=2000, quiet=False):
        self.sock = sock
        self.max_players = max_players
        self.per_host = per_host
        self.rate = rate
        self.quiet = quiet
        self.secret = os.urandom(32)
        self.by_ident = {}
        self.by_address = {}

    def log(self, text):
        if not self.quiet:
            print(time.strftime("%Y-%m-%d %H:%M:%S ") + text, flush=True)

    def send(self, data, address):
        try:
            self.sock.sendto(data, address)
        except OSError:
            pass

    def cookie(self, address, period):
        text = "%s|%d|%d" % (address[0], address[1], period)
        return hmac.new(self.secret, text.encode(), hashlib.sha256).digest()[:8]

    def cookie_is_good(self, cookie, address, now):
        period = int(now // COOKIE_SECONDS)
        return any(hmac.compare_digest(cookie, self.cookie(address, p)) for p in (period, period - 1))

    def drop(self, player, why):
        self.by_ident.pop(player.ident, None)
        if self.by_address.get(player.address) is player:
            del self.by_address[player.address]
        self.log("player %s %s, %d online" % (player.ident.hex(), why, len(self.by_ident)))

    def hello(self, data, address, now):
        if len(data) != HELLO_FORMAT.size:
            return
        _, _, flags, version, token, cookie = HELLO_FORMAT.unpack(data)
        if version != VERSION:
            return
        # A sender proves it receives at its address before anything is kept about it, and the
        # answer is shorter than the question.
        if not self.cookie_is_good(cookie, address, now):
            self.send(COOKIE_FORMAT.pack(MAGIC, COOKIE, self.cookie(address, int(now // COOKIE_SECONDS))), address)
            return

        # The address given to a player comes from its token, so it survives a change of network
        # and a restart of the server.
        ident = hashlib.sha256(token).digest()[:4]
        player = self.by_ident.get(ident)
        if player is not None and player.token != token:
            return
        if player is None:
            same_host = sum(1 for p in self.by_ident.values() if p.address[0] == address[0])
            if len(self.by_ident) >= self.max_players or same_host >= self.per_host or ident in (EVERYONE, b"\xff" * 4):
                self.send(COOKIE_FORMAT.pack(MAGIC, FULL, b"\0" * 8), address)
                return
            player = Player(ident, token, address, now, self.rate)
            self.by_ident[ident] = player
            self.log("player %s joined, %d online" % (ident.hex(), len(self.by_ident)))
        if player.address != address:
            if self.by_address.get(player.address) is player:
                del self.by_address[player.address]
            player.address = address
        self.by_address[address] = player
        player.heard = now
        player.lobby = bool(flags & FLAG_LOBBY)
        self.send(WELCOME_FORMAT.pack(MAGIC, WELCOME, ident, min(len(self.by_ident), 65535), 0), address)

    def data(self, data, address, now):
        player = self.by_address.get(address)
        if player is None or not DATA_FORMAT.size < len(data) <= DATA_FORMAT.size + MAX_PAYLOAD:
            return
        player.heard = now
        to = data[5:9]
        if to == EVERYONE:
            others = [p for p in self.by_ident.values() if p.lobby and p is not player]
        else:
            other = self.by_ident.get(to)
            others = [other] if other is not None and other is not player else []

        # Each player may cause a limited number of packets a second.
        player.budget = min(self.rate, player.budget + (now - player.filled) * self.rate)
        player.filled = now
        if len(others) > player.budget:
            return
        player.budget -= len(others)

        packet = DATA_FORMAT.pack(MAGIC, DATA, player.ident) + data[DATA_FORMAT.size:]
        for other in others:
            self.send(packet, other.address)

    def want(self, data, address, now):
        player = self.by_address.get(address)
        if player is None or len(data) < WANT_FORMAT.size:
            return
        _, _, wanted, locals_ = WANT_FORMAT.unpack_from(data)
        if wanted > MAX_WANTED or locals_ > MAX_LOCALS or len(data) != WANT_FORMAT.size + wanted * 4 + locals_ * 6:
            return
        player.heard = now
        start = WANT_FORMAT.size
        player.wanted = tuple(data[start + i * 4:start + i * 4 + 4] for i in range(wanted))
        player.locals = data[start + wanted * 4:]
        for ident in player.wanted:
            other = self.by_ident.get(ident)
            # An address is given out only between two players who each ask for the other.
            if other is not None and other is not player and player.ident in other.wanted:
                self.introduce(other, player)

    def introduce(self, other, player):
        ip = ipaddress.ip_address(other.address[0].split("%")[0])
        if ip.version == 6 and ip.ipv4_mapped is not None:
            ip = ip.ipv4_mapped
        # Local addresses help only players behind the same router.
        locals_ = other.locals if other.address[0] == player.address[0] else b""
        pair = b"".join(sorted((other.ident, player.ident)))
        key = hmac.new(self.secret, b"pair" + pair, hashlib.sha256).digest()[:8]
        packet = PEER_FORMAT.pack(MAGIC, PEER, ip.version, len(locals_) // 6, other.ident, key, other.address[1], ip.packed)
        self.send(packet + locals_, player.address)

    def bye(self, data, address):
        player = self.by_address.get(address)
        if player is not None and len(data) == BYE_FORMAT.size and BYE_FORMAT.unpack(data)[2] == player.token:
            self.drop(player, "left")

    def handle(self, data, address, now):
        if len(data) < 5 or data[:4] != MAGIC:
            return
        kind = data[4]
        if kind == DATA:
            self.data(data, address, now)
        elif kind == HELLO:
            self.hello(data, address, now)
        elif kind == WANT:
            self.want(data, address, now)
        elif kind == BYE:
            self.bye(data, address)

    def sweep(self, now):
        for player in list(self.by_ident.values()):
            if now - player.heard > SILENT_SECONDS:
                self.drop(player, "went silent")

    def run(self):
        swept = 0.0
        while True:
            readable, _, _ = select.select([self.sock], [], [], 1.0)
            now = time.monotonic()
            for _ in range(256 if readable else 0):
                try:
                    data, address = self.sock.recvfrom(2048)
                except BlockingIOError:
                    break
                except OSError:
                    continue
                self.handle(data, address, now)
            if now - swept >= 5:
                swept = now
                self.sweep(now)


def open_socket(bind, port):
    if bind:
        family = socket.AF_INET6 if ":" in bind else socket.AF_INET
        sock = socket.socket(family, socket.SOCK_DGRAM)
        sock.bind((bind, port))
    else:
        try:
            sock = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
            sock.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
            sock.bind(("::", port))
        except OSError:
            sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            sock.bind(("", port))
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
    sock.setblocking(False)
    return sock


def main():
    parser = argparse.ArgumentParser(description="Internet game server for the SDL build.")
    parser.add_argument("--port", type=int, default=8054, help="UDP port (default 8054)")
    parser.add_argument("--bind", default="", help="address to listen on (default: all)")
    parser.add_argument("--max-players", type=int, default=500)
    parser.add_argument("--per-host", type=int, default=16, help="most players from one address")
    parser.add_argument("--quiet", action="store_true", help="log nothing")
    args = parser.parse_args()
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    server = Server(open_socket(args.bind, args.port), args.max_players, args.per_host, quiet=args.quiet)
    server.log("listening on UDP port %d" % args.port)
    try:
        server.run()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
