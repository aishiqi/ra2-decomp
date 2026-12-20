#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors
"""Extracts every MIX archive in a game folder into a tree of the same structure, as PNG, text or
the original bytes, each checked to rebuild exactly: extract.py GAME_DIR OUT_DIR [--exe] [--jobs]."""

import argparse
import os
import re
import struct
import sys
import time
from collections import Counter
from multiprocessing import Pool

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import convert  # noqa: E402
import mixlib  # noqa: E402
import names as namelib  # noqa: E402

MIX_EXTENSIONS = (".mix", ".mmx", ".yro")
STREAMED = ("movies", "movmd")
TEXT_KINDS = ("ini", "txt", "map", "mpr", "html", "htm", "inf", "str", "cfg", "pkt", "mmx", "yro")
EXTRA_WORDS = [
	"local", "cache", "conquer", "generic", "isogen", "temperat", "snow", "urban", "urbann", "desert",
	"lunar", "isotemp", "isosnow", "isourb", "isoubn", "isodes", "isolun", "audio", "cameo", "load",
	"neutral", "sidec01", "sidec02", "sidec01md", "sidec02md", "side1", "side2", "side3", "tem", "sno",
	"urb", "ubn", "des", "lun", "localmd", "cachemd", "conqmd", "genermd", "isogenmd", "ntrlmd",
	"loadmd", "audiomd", "cameomd", "mousepal", "keyboard", "mouse", "language", "langmd",
]


def looks_mix(blob):
	if len(blob) < 10:
		return False
	first, = struct.unpack_from("<H", blob, 0)
	if first == 0:
		flags, = struct.unpack_from("<I", blob, 0)
		return flags in (0, 0x10000, 0x20000, 0x30000)
	count, size = struct.unpack_from("<HI", blob, 0)
	return 6 + count * 12 + size == len(blob)


class Mix:
	"""One archive: its label (the path under the output folder), entries and bytes."""

	def __init__(self, label, entries, body, data, path=None):
		self.label, self.entries, self.body, self.data, self.path = label, entries, body, data, path
		self.children = {}

	def blob(self, entry):
		if self.data is None:
			with open(self.path, "rb") as f:
				f.seek(self.body + entry.offset)
				return f.read(min(entry.size, 1 << 16))
		return self.data[self.body + entry.offset:self.body + entry.offset + entry.size]


def open_mix(label, data, path=None):
	try:
		entries, body, flags = mixlib.read_index(data)
	except Exception:
		return None
	limit = (len(data) if path is None else os.path.getsize(path)) - body
	if not entries or any(e.offset + e.size > limit for e in entries):
		return None
	return Mix(label, entries, body, data if path is None else None, path)


def discover(game):
	"""Every MIX in the game folder and, recursively, inside them."""
	mixes = []

	def walk(mix):
		mixes.append(mix)
		if mix.data is None:
			return
		for e in mix.entries:
			blob = mix.blob(e)
			if looks_mix(blob):
				child = open_mix(None, blob)
				if child is not None:
					mix.children[e.id] = child
					walk(child)

	for top in sorted(os.listdir(game)):
		path = os.path.join(game, top)
		if not top.lower().endswith(MIX_EXTENSIONS) or not os.path.isfile(path):
			continue
		if top.lower().startswith(STREAMED):
			with open(path, "rb") as f:
				head = f.read(1 << 20)
			mix = open_mix(top, head, path)
		else:
			with open(path, "rb") as f:
				mix = open_mix(top, f.read())
		if mix is None:
			print("  skipped %s: not a MIX this tool reads" % top)
			continue
		mix.label = top
		walk(mix)
	return mixes


def plausible(name, head, size):
	"""Whether a file's first bytes agree with the format its name claims."""
	ext = name.rsplit(".", 1)[-1] if "." in name else ""
	if ext in ("shp", "sha") or ext in convert.IMAGE_TILE_EXTENSIONS:
		if len(head) >= 8:
			zero, w, h, count = struct.unpack_from("<4h", head, 0)
			if zero == 0 and w > 0 and h > 0 and count > 0 and 8 + count * 24 <= size:
				return True
		if ext in convert.IMAGE_TILE_EXTENSIONS and len(head) >= 16:
			cx, cy, bw, bh = struct.unpack_from("<4i", head, 0)
			return bw == 60 and bh == 30 and 0 < cx <= 64 and 0 < cy <= 64
		return False
	if ext == "wav":
		return head[:4] == b"RIFF"
	if ext == "vxl":
		return head[:16].startswith(b"Voxel Animation")
	if ext == "bik":
		return head[:3] == b"BIK"
	if ext == "pcx":
		return head[:1] == b"\x0a"
	if ext == "csf":
		return head[:4] == b" FSC"
	if ext == "pal":
		return size == 768
	if ext == "mix":
		if len(head) < 10:
			return False
		first, = struct.unpack_from("<H", head, 0)
		if first == 0:
			return struct.unpack_from("<I", head, 0)[0] in (0, 0x10000, 0x20000, 0x30000)
		count, body = struct.unpack_from("<HI", head, 0)
		return 6 + count * 12 + body == size
	if ext in ("ini", "txt", "map", "mpr", "pkt", "html", "htm", "str", "cfg", "inf"):
		sample = head[:512]
		printable = sum(1 for b in sample if 32 <= b < 127 or b in (9, 10, 13))
		return bool(sample) and printable >= len(sample) * 0.9
	return True


def sniff(head):
	"""A file extension for a file with no known name, from its content."""
	if looks_mix(head):
		return "mix"
	if head[:4] == b"RIFF":
		return "wav"
	if head[:3] == b"BIK":
		return "bik"
	if head[:16].startswith(b"Voxel Animation"):
		return "vxl"
	if head[:4] == b" FSC":
		return "csf"
	if len(head) >= 16:
		cx, cy, bw, bh = struct.unpack_from("<4i", head, 0)
		if bw == 60 and bh == 30 and 0 < cx <= 64 and 0 < cy <= 64:
			return "tem"
	if len(head) >= 8:
		zero, w, h, count = struct.unpack_from("<4h", head, 0)
		if zero == 0 and 0 < w < 2048 and 0 < h < 2048 and 0 < count < 4096:
			return "shp"
	if head[:1] == b"\x0a" and len(head) > 3 and head[1] == 5 and head[3] == 8:
		return "pcx"
	sample = head[:512]
	if sample and sum(1 for b in sample if 32 <= b < 127 or b in (9, 10, 13)) >= len(sample) * 0.95:
		return "txt"
	return "bin"


def resolve_names(mixes, exe, game):
	heads = {}
	for mix in mixes:
		for e in mix.entries:
			if e.id not in heads:
				heads[e.id] = (mix.blob(e)[:512], e.size)

	def check(id, name):
		head, size = heads[id]
		return plausible(name, head, size)

	resolver = namelib.Resolver(heads.keys(), check)
	for word in EXTRA_WORDS:
		resolver.try_word(word)
	for top in os.listdir(game):
		resolver.try_word(top, True)
		resolver.try_word(top.rsplit(".", 1)[0], True)
	if exe:
		with open(exe, "rb") as f:
			for text in set(namelib.strings_of(f.read())):
				resolver.feed_text(text, False)
				if namelib.FORMAT.fullmatch(text):
					resolver.feed_format(text)
	print("  %d names from the exe" % len(resolver.names))
	fed = set()
	while True:
		before = len(resolver.names)
		for mix in mixes:
			if mix.data is None:
				continue
			for e in mix.entries:
				name = resolver.names.get(e.id)
				if not name or (id(mix), e.id) in fed or name.rsplit(".", 1)[-1] not in TEXT_KINDS:
					continue
				fed.add((id(mix), e.id))
				blob = mix.blob(e)
				if blob[:2] == b"\0\0":
					continue
				text = blob.decode("latin-1")
				resolver.feed_text(text)
				resolver.feed_theater(text)
		print("  %d names after reading the text files" % len(resolver.names))
		if len(resolver.names) == before:
			return resolver.names


def safe(name):
	return re.sub(r'[\\/:*?"<>|\x00-\x1f]', "_", name)


def preview_palette(label, name, palettes):
	"""The palette a PNG preview is drawn with; the pixel values never depend on it."""
	low = label.lower()
	ext = name.rsplit(".", 1)[-1] if "." in name else ""
	theater = {"tem": "tem", "sno": "sno", "urb": "urb", "ubn": "ubn", "des": "des", "lun": "lun"}.get(ext)
	for key, short in (("temperat", "tem"), ("isotemp", "tem"), ("snow", "sno"), ("isosnow", "sno"),
			("urbann", "ubn"), ("isoubn", "ubn"), ("urban", "urb"), ("isourb", "urb"), ("desert", "des"),
			("isodes", "des"), ("lunar", "lun"), ("isolun", "lun")):
		if theater is None and key in low:
			theater = short
	if ext in convert.IMAGE_TILE_EXTENSIONS:
		return palettes.get("iso%s.pal" % theater) or palettes.get("isotem.pal")
	if name.startswith("mouse"):
		return palettes.get("mousepal.pal")
	if "cameo" in low or name.endswith(("icon.shp", "uico.shp")):
		return palettes.get("cameo.pal") or palettes.get("cameomd.pal")
	if "sidec" in low or name.startswith(("side", "tab", "power", "repair", "sell")):
		return palettes.get("sidebar.pal")
	if theater:
		return palettes.get("unit%s.pal" % theater) or palettes.get("unittem.pal")
	return palettes.get("unittem.pal")


def convert_one(job):
	path, kind, data, pal = job
	try:
		out = convert.forward(kind, data, pal)
		if convert.backward(kind, out) != data:
			raise convert.Unsupported("does not round-trip")
		return path, out, None
	except convert.Unsupported as e:
		return path, data, str(e)


def main():
	parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
	parser.add_argument("game")
	parser.add_argument("out")
	parser.add_argument("--exe", help="the game exe, for file names (default: gamemd.exe in GAME)")
	parser.add_argument("--jobs", type=int, default=os.cpu_count())
	parser.add_argument("--no-movies", action="store_true", help="skip the movie archives")
	args = parser.parse_args()
	start = time.time()
	exe = args.exe or os.path.join(args.game, "gamemd.exe")
	if not os.path.isfile(exe):
		exe = None

	print("Reading the archives")
	mixes = discover(args.game)
	if args.no_movies:
		mixes = [m for m in mixes if not (m.label or "").lower().startswith(STREAMED)]
	print("  %d archives, %d files" % (len(mixes), sum(len(m.entries) for m in mixes)))
	print("Finding file names")
	names = resolve_names(mixes, exe, args.game)

	palettes = {}
	for mix in mixes:
		for e in mix.entries:
			name = names.get(e.id)
			if name and name.endswith(".pal") and name not in palettes and mix.data is not None:
				palettes[name] = mix.blob(e)

	print("Writing files")
	jobs = []
	counts = Counter()
	unnamed = 0
	listing = []

	def place(mix, directory):
		nonlocal unnamed
		os.makedirs(directory, exist_ok=True)
		for e in mix.entries:
			name = names.get(e.id)
			child = mix.children.get(e.id)
			if name is None:
				unnamed += 1
				head = mix.blob(e)[:512]
				ext = "mix" if child is not None else sniff(head)
				name = "_unnamed/%08X.%s" % (e.id, ext)
			target = os.path.join(directory, *[safe(p) for p in name.split("/")])
			listing.append("%08X %10d %s" % (e.id, e.size, os.path.relpath(target, args.out)))
			if child is not None:
				counts["archive"] += 1
				place(child, target)
				continue
			os.makedirs(os.path.dirname(target), exist_ok=True)
			if mix.data is None:
				with open(mix.path, "rb") as src, open(target, "wb") as dst:
					src.seek(mix.body + e.offset)
					left = e.size
					while left:
						chunk = src.read(min(left, 8 << 20))
						dst.write(chunk)
						left -= len(chunk)
				counts["raw"] += 1
				continue
			blob = mix.blob(e)
			kind, suffix = convert.converter_for(name)
			if kind:
				jobs.append((target + suffix, kind, blob, preview_palette(mix.label or directory, os.path.basename(name), palettes)))
			else:
				with open(target, "wb") as f:
					f.write(blob)
				counts["raw"] += 1

	for mix in mixes:
		if mix.label:
			place(mix, os.path.join(args.out, mix.label))

	print("Converting %d pictures, palettes and string tables" % len(jobs))
	failed = []
	with Pool(args.jobs) as pool:
		done = 0
		for path, out, error in pool.imap_unordered(convert_one, jobs, chunksize=16):
			if error is None:
				with open(path, "wb") as f:
					f.write(out)
				counts["converted ." + path.rsplit(".", 1)[-1]] += 1
			else:
				original = path.rsplit(".", 1)[0]
				with open(original, "wb") as f:
					f.write(out)
				failed.append("%s: %s" % (os.path.relpath(original, args.out), error))
				counts["kept raw"] += 1
			done += 1
			if done % 1000 == 0:
				print("  %d / %d" % (done, len(jobs)))

	with open(os.path.join(args.out, "_files.txt"), "w") as f:
		f.write("# ID, size in the archive, path\n")
		f.write("\n".join(sorted(listing)) + "\n")
	with open(os.path.join(args.out, "_not_converted.txt"), "w") as f:
		f.write("\n".join(failed) + ("\n" if failed else ""))
	print("Done in %.0f s: %s; %d files without a known name" % (time.time() - start,
		", ".join("%d %s" % (v, k) for k, v in sorted(counts.items())), unnamed))
	if failed:
		print("  %d files kept in their own format, listed in _not_converted.txt" % len(failed))


if __name__ == "__main__":
	main()
