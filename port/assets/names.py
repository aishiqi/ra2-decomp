# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors
"""Guesses the names behind MIX file IDs from the exe's strings and the game's own text files."""

import re

from mixlib import file_id

EXTENSIONS = [
	"", "shp", "vxl", "hva", "pal", "mix", "ini", "csf", "wav", "aud", "bag", "idx", "pcx", "fnt", "bik",
	"map", "mpr", "mmx", "yro", "txt", "tmp", "tem", "sno", "urb", "ubn", "des", "lun", "sha", "cps",
	"wsa", "vqa", "vqp", "bmp", "dat", "mrf", "html", "htm", "jpg", "gif", "str", "eng", "cfg", "tga",
	"mpb", "shr", "dds", "lng", "pkt", "inf", "bin", "ctx", "fnd", "wtr", "mpy", "rul",
]
THEATER_EXTENSIONS = ["tem", "sno", "urb", "ubn", "des", "lun"]
THEATER_LETTERS = "GTAUNLD"
SUFFIXES = [
	"", "tur", "barl", "wo", "mk", "bib", "icon", "uico", "ice", "dm", "_a", "_b", "_c", "_d", "_e",
	"_f", "_g", "_h", "_i", "_j", "_k", "_l", "_m", "_n", "_o", "_p", "_q", "_r", "_s", "_t", "_u", "_v",
	"_w", "_x", "_y", "_z", "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o",
	"p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z", "_damaged", "_dead", "dead", "wake", "lb",
	"_iso", "anim", "1", "2", "3", "4", "5", "6", "7", "8", "9", "00", "01", "02", "03", "04", "05",
	"tm", "sno", "_g", "_tur",
]

BAD_NAME = re.compile(r'[\\/:*?"<>|\x00-\x1f\x7f-\xff]')
FORMAT = re.compile(r"[A-Za-z0-9_\-]*%[0-9]*[sdc][A-Za-z0-9_%\-]*\.[A-Za-z%]{2,4}")
SPEC = re.compile(r"%(0?)([0-9]*)([sdc])")
STRING_FILLERS = ["", "tem", "sno", "urb", "ubn", "des", "lun", "temperat", "snow", "urban", "urbann",
	"desert", "lunar", "md", "640", "800", "1024", "a", "s", "y"]
TOKEN = re.compile(r"[A-Za-z0-9_\-.~ ]{2,60}")
WORD = re.compile(r"[A-Za-z0-9_\-~]{1,40}(?:\.[A-Za-z0-9]{1,4})?")


def strings_of(data, minimum=3):
	"""Printable ASCII runs in a binary."""
	return [m.group().decode("latin-1") for m in re.finditer(rb"[\x20-\x7e]{%d,}" % minimum, data)]


class Resolver:
	"""Finds names for the IDs in wanted; check(id, name) can refuse a name whose content disagrees."""

	def __init__(self, wanted, check=None):
		self.wanted = set(wanted)
		self.names = {}
		self.seen = set()
		self.check = check

	def try_name(self, name):
		name = name.strip().lower()
		if not name or name in self.seen or len(name) > 255 or BAD_NAME.search(name):
			return False
		self.seen.add(name)
		id = file_id(name)
		if id in self.wanted and id not in self.names:
			if self.check is not None and not self.check(id, name):
				return False
			self.names[id] = name
			return True
		return False

	def try_word(self, word, deep=True):
		"""A word as a file name and with every known extension; deep also tries art suffixes."""
		found = False
		word = word.strip().lower()
		if not word:
			return False
		stem, dot, ext = word.rpartition(".")
		if dot and 1 <= len(ext) <= 4:
			found |= self.try_name(word)
			word = stem
		for e in EXTENSIONS:
			found |= self.try_name(word + "." + e if e else word)
		if not deep or len(word) > 20 or " " in word:
			return found
		for suffix in SUFFIXES:
			for e in ("shp", "vxl", "hva"):
				found |= self.try_name(word + suffix + "." + e)
		if len(word) >= 2:
			for letter in THEATER_LETTERS:
				variant = word[0] + letter.lower() + word[2:]
				for e in ("shp", "vxl", "hva"):
					found |= self.try_name(variant + "." + e)
					found |= self.try_name(variant + "mk." + e)
		for e in THEATER_EXTENSIONS:
			found |= self.try_name(word + "." + e)
		return found

	def feed_format(self, text):
		"""A printf pattern from the exe, such as UNIT%s.PAL, with likely values for each field."""
		specs = SPEC.findall(text)
		if not specs or len(specs) > 3:
			return False
		choices = []
		for zero, width, kind in specs:
			if kind == "s":
				choices.append(STRING_FILLERS)
			elif kind == "c":
				choices.append([chr(c) for c in range(ord("a"), ord("z") + 1)] + [str(d) for d in range(10)])
			else:
				top = 100 if len(specs) == 1 else 20
				form = "%" + zero + width + "d"
				choices.append([form % n for n in range(top)])
		found = False
		parts = SPEC.split(text)
		combos = [[]]
		for values in choices:
			combos = [c + [v] for c in combos for v in values]
			if len(combos) > 60000:
				return False
		for combo in combos:
			name = parts[0]
			for i, value in enumerate(combo):
				name += value + parts[(i + 1) * 4]
			found |= self.try_name(name)
		return found

	def feed_text(self, text, deep=True):
		found = False
		for word in set(WORD.findall(text)):
			found |= self.try_word(word, deep)
		for value in set(re.findall(r"=\s*([^;\r\n]+)", text)):
			for part in value.split(","):
				part = part.strip()
				if 0 < len(part) <= 60:
					found |= self.try_word(part, deep)
		return found

	def feed_theater(self, text):
		"""Tile files a theater INI names: FileName plus a two-digit number and a variant letter."""
		found = False
		sections = re.split(r"^\s*\[", text, flags=re.M)
		for section in sections:
			name = re.search(r"^\s*FileName\s*=\s*([^\s;]+)", section, re.M | re.I)
			count = re.search(r"^\s*TilesInSet\s*=\s*(\d+)", section, re.M | re.I)
			if not name:
				continue
			total = int(count.group(1)) if count else 60
			for i in range(1, max(total, 1) + 1):
				for letter in [""] + [chr(c) for c in range(ord("a"), ord("z") + 1)]:
					base = "%s%02d%s" % (name.group(1).lower(), i, letter)
					for e in THEATER_EXTENSIONS:
						found |= self.try_name(base + "." + e)
		return found
