#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors
"""Checks each file listed by RA2_ASSETS_CHECK=LIST (ID path, size, CRC-32) against the original
MIX files and lists any that differ or are missing: verify.py GAME_DIR LIST."""

import os
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import extract  # noqa: E402


def main():
	game, listing = sys.argv[1], sys.argv[2]
	served = {}
	with open(listing) as f:
		for line in f:
			prefix, id, size, crc = line.split()
			served[(prefix.lower(), id)] = (int(size), crc)
	original = {}

	def walk(mix, prefix):
		for e in mix.entries:
			key = "%08X" % e.id
			child = mix.children.get(e.id)
			if child is not None:
				walk(child, prefix + "/" + key)
				continue
			if mix.data is None:
				crc = 0
				with open(mix.path, "rb") as src:
					src.seek(mix.body + e.offset)
					left = e.size
					while left:
						chunk = src.read(min(left, 8 << 20))
						crc = zlib.crc32(chunk, crc)
						left -= len(chunk)
			else:
				crc = zlib.crc32(mix.blob(e))
			original[(prefix.lower(), key)] = (e.size, "%08X" % (crc & 0xFFFFFFFF))

	for mix in extract.discover(game):
		if mix.label:
			walk(mix, mix.label)
	missing = [k for k in original if k not in served]
	different = [k for k in original if k in served and served[k] != original[k]]
	extra = [k for k in served if k not in original]
	print("%d original files, %d served: %d identical, %d different, %d missing, %d extra" % (
		len(original), len(served), len(original) - len(missing) - len(different), len(different), len(missing), len(extra)))
	for title, keys in (("different", different), ("missing", missing), ("extra", extra)):
		for k in sorted(keys)[:20]:
			print("  %s: %s/%s" % (title, k[0], k[1]))
	return 1 if missing or different else 0


if __name__ == "__main__":
	sys.exit(main())
