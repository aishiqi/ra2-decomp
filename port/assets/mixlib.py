# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors
"""Reads Red Alert 2 MIX archives: the plain and the encrypted header, and the file ID hash."""

import base64
import struct
import zlib

# The public key the game decrypts MIX headers with; the exponent is the fixed 65537.
PUBLIC_KEY = "AihRvNoIbTn85FZRYNZRcT+i6KpU+maCsEqr3Q5q+LDB5tH7Tz2qQ38V"
EXPONENT = 65537
FLAG_DIGEST = 0x00010000
FLAG_ENCRYPTED = 0x00020000


def file_id(name):
	"""The ID a MIX stores for a file name: CRC-32 of the upper-case name with the game's padding."""
	data = name.encode("latin-1", "replace").upper()
	rest = len(data) & 3
	if rest:
		base = len(data) - rest
		data += bytes([rest]) + bytes([data[base]]) * (3 - rest)
	return zlib.crc32(data) & 0xFFFFFFFF


def signed(value):
	return value - (1 << 32) if value & 0x80000000 else value


def _pi_words(count):
	"""The first hex digits of pi's fraction as 32-bit words: Blowfish's initial tables."""
	digits = count * 8 + 8
	bits = digits * 4 + 64
	one = 1 << bits

	def arctan_inv(x):
		total = term = one // x
		x2, n, sign = x * x, 1, -1
		while term:
			term //= x2
			n += 2
			total += sign * (term // n)
			sign = -sign
		return total

	pi = 16 * arctan_inv(5) - 4 * arctan_inv(239)
	frac = (pi - (3 << bits)) >> (bits - digits * 4)
	text = "%0*x" % (digits, frac)
	return [int(text[i * 8:i * 8 + 8], 16) for i in range(count)]


_INIT = None


class Blowfish:
	def __init__(self, key):
		global _INIT
		if _INIT is None:
			_INIT = _pi_words(18 + 1024)
		self.p = list(_INIT[:18])
		self.s = [list(_INIT[18 + i * 256:18 + (i + 1) * 256]) for i in range(4)]
		j = 0
		for i in range(18):
			data = 0
			for _ in range(4):
				data = (data << 8) | key[j % len(key)]
				j += 1
			self.p[i] ^= data
		left = right = 0
		for i in range(0, 18, 2):
			left, right = self._encrypt(left, right)
			self.p[i], self.p[i + 1] = left, right
		for box in self.s:
			for i in range(0, 256, 2):
				left, right = self._encrypt(left, right)
				box[i], box[i + 1] = left, right

	def _f(self, x):
		s = self.s
		return ((((s[0][x >> 24] + s[1][(x >> 16) & 255]) & 0xFFFFFFFF) ^ s[2][(x >> 8) & 255]) + s[3][x & 255]) & 0xFFFFFFFF

	def _encrypt(self, left, right):
		for i in range(16):
			left ^= self.p[i]
			right ^= self._f(left)
			left, right = right, left
		left, right = right, left
		return left ^ self.p[17], right ^ self.p[16]

	def decrypt(self, data):
		out = bytearray()
		for i in range(0, len(data) - 7, 8):
			left, right = struct.unpack(">II", data[i:i + 8])
			for k in range(17, 1, -1):
				left ^= self.p[k]
				right ^= self._f(left)
				left, right = right, left
			left, right = right, left
			out += struct.pack(">II", left ^ self.p[0], right ^ self.p[1])
		return bytes(out)


def _modulus():
	der = base64.b64decode(PUBLIC_KEY)
	assert der[0] == 2
	length = der[1]
	return int.from_bytes(der[2:2 + length], "big")


def _blowfish_key(source):
	n = _modulus()
	plain = (n.bit_length() - 2) // 8
	crypt = plain + 1
	key = b""
	for i in range(0, len(source) - crypt + 1, crypt):
		block = int.from_bytes(source[i:i + crypt], "little")
		key += pow(block, EXPONENT, n).to_bytes(crypt + 1, "little")[:plain]
	return key[:56]


class Entry:
	__slots__ = ("id", "offset", "size")

	def __init__(self, id, offset, size):
		self.id, self.offset, self.size = id, offset, size


def read_index(data):
	"""Returns (entries, body_start, flags) for the MIX bytes in data."""
	first, = struct.unpack_from("<H", data, 0)
	flags = 0
	pos = 0
	if first == 0:
		flags, = struct.unpack_from("<I", data, 0)
		pos = 4
	if flags & FLAG_ENCRYPTED:
		key = _blowfish_key(data[pos:pos + 80])
		pos += 80
		fish = Blowfish(key)
		head = fish.decrypt(data[pos:pos + 8])
		count, size = struct.unpack_from("<HI", head, 0)
		total = (6 + count * 12 + 7) & ~7
		plain = fish.decrypt(data[pos:pos + total])
		index = plain[6:6 + count * 12]
		body = pos + total
	else:
		count, size = struct.unpack_from("<HI", data, pos)
		index = data[pos + 6:pos + 6 + count * 12]
		body = pos + 6 + count * 12
	entries = []
	for i in range(count):
		id, offset, length = struct.unpack_from("<III", index, i * 12)
		entries.append(Entry(id, offset, length))
	return entries, body, flags


def build_mix(files):
	"""A plain MIX from (id, bytes) pairs, with the index sorted as the game searches it."""
	files = sorted(files, key=lambda f: signed(f[0]))
	index = bytearray()
	body = bytearray()
	for id, blob in files:
		index += struct.pack("<III", id, len(body), len(blob))
		body += blob
	return struct.pack("<IHI", 0, len(files), len(body)) + bytes(index) + bytes(body)
