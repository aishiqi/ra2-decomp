# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors
"""Converts game formats to editable files and back: shapes, tiles and PCX pictures to PNG,
string tables and palettes to text. Each back conversion rebuilds the original bytes."""

import io
import math
import struct

from PIL import Image, PngImagePlugin

META_KEY = "ra2"


class Unsupported(Exception):
	pass


def _png(image, lines, transparent=True):
	info = PngImagePlugin.PngInfo()
	info.add_text(META_KEY, "\n".join(lines) + "\n")
	out = io.BytesIO()
	options = {"pnginfo": info, "optimize": False, "compress_level": 6}
	if transparent and image.mode == "P":
		options["transparency"] = 0
	image.save(out, "PNG", **options)
	return out.getvalue()


def _read_png(data):
	image = Image.open(io.BytesIO(data))
	image.load()
	text = image.text.get(META_KEY) if hasattr(image, "text") else None
	if text is None:
		raise Unsupported("no ra2 metadata")
	return image, [line.split() for line in text.splitlines() if line.strip()]


def _meta(lines, key):
	for line in lines:
		if line[0] == key:
			return line[1:]
	raise Unsupported("missing " + key)


def palette_bytes(pal):
	"""An 8-bit RGB palette from a game palette of 6-bit values; greys when there is none."""
	if pal is None or len(pal) < 768:
		return bytes(v for i in range(256) for v in (i, i, i))
	return bytes(((v & 63) << 2) | ((v & 63) >> 4) for v in pal[:768])


# Shapes (.shp, .sha): every frame is drawn on its own canvas-sized cell of one indexed sheet.

def _shp_rle_decode(data, width, height):
	"""Pixels, bytes used, and per row how far its last transparent run reaches past the width."""
	out = bytearray()
	over = bytearray()
	pos = 0
	for _ in range(height):
		length, = struct.unpack_from("<H", data, pos)
		end = pos + length
		pos += 2
		row = bytearray()
		while pos < end:
			b = data[pos]
			pos += 1
			if b == 0:
				row += bytes(data[pos])
				pos += 1
			else:
				row.append(b)
		out += row[:width].ljust(width, b"\0")
		over.append(min(max(len(row) - width, 0), 255))
	return bytes(out), pos, bytes(over)


def _shp_rle_encode(pixels, width, height, over=None):
	out = bytearray()
	for y in range(height):
		row = pixels[y * width:(y + 1) * width]
		extra = over[y] if over else 0
		line = bytearray()
		x = 0
		while x < width:
			if row[x] == 0:
				run = 0
				while x < width and row[x] == 0 and run < 255:
					run += 1
					x += 1
				if x == width and run + extra <= 255:
					run += extra
					extra = 0
				line += bytes((0, run))
			else:
				line.append(row[x])
				x += 1
		out += struct.pack("<H", len(line) + 2) + line
	return bytes(out)


def shp_parse(data):
	if len(data) < 8:
		raise Unsupported("short")
	zero, width, height, count = struct.unpack_from("<4h", data, 0)
	if zero != 0 or width <= 0 or height <= 0 or count <= 0 or 8 + count * 24 > len(data):
		raise Unsupported("not a shape")
	frames = []
	for i in range(count):
		x, y, w, h, flags, size = struct.unpack_from("<6h", data, 8 + i * 24)
		color = data[8 + i * 24 + 12:8 + i * 24 + 15]
		unused = data[8 + i * 24 + 15:8 + i * 24 + 20]
		offset, = struct.unpack_from("<i", data, 8 + i * 24 + 20)
		if w < 0 or h < 0 or x < 0 or y < 0 or offset < 0 or offset > len(data):
			raise Unsupported("bad frame")
		frames.append([x, y, w, h, flags, size, color, unused, offset])
	return width, height, frames


def shp_to_png(data, pal):
	width, height, frames = shp_parse(data)
	cell_w = max([width] + [f[0] + f[2] for f in frames])
	cell_h = max([height] + [f[1] + f[3] for f in frames])
	count = len(frames)
	columns = max(1, min(count, int(math.ceil(math.sqrt(count * cell_h / max(cell_w, 1))))))
	rows = (count + columns - 1) // columns
	sheet = Image.new("P", (cell_w * columns, cell_h * rows), 0)
	sheet.putpalette(palette_bytes(pal))
	lines = ["shp 1", "canvas %d %d" % (width, height), "cell %d %d" % (cell_w, cell_h), "columns %d" % columns]
	expected = 8 + count * 24
	for i, (x, y, w, h, flags, size, color, unused, offset) in enumerate(frames):
		lines.append("frame %d %d %d %d %d %d %s %s" % (x, y, w, h, flags, size, color.hex(), unused.hex()))
		if w == 0 or h == 0:
			if offset != 0:
				lines.append("offset %d %d" % (i, offset))
			continue
		if offset != expected:
			lines.append("offset %d %d" % (i, offset))
		if flags & 2:
			pixels, used, over = _shp_rle_decode(data[offset:], w, h)
			if any(over):
				lines.append("over %d %s" % (i, over.hex()))
			used += offset
			used -= offset
		else:
			pixels = data[offset:offset + w * h]
			used = w * h
			if len(pixels) < used:
				raise Unsupported("truncated frame")
		expected = offset + used
		frame = Image.frombytes("P", (w, h), pixels)
		sheet.paste(frame, ((i % columns) * cell_w + x, (i // columns) * cell_h + y))
	if expected != len(data):
		lines.append("tail %s" % data[expected:].hex())
	png = _png(sheet, lines)
	if png_to_shp(png) != data:
		raise Unsupported("shape does not round-trip")
	return png


def png_kind(png):
	"""shp, tmp or pcx: the format a converted PNG rebuilds."""
	image, lines = _read_png(png)
	return lines[0][0]


def png_to_shp(png):
	image, lines = _read_png(png)
	if image.mode != "P":
		raise Unsupported("shape sheet must be indexed")
	pixels = image.tobytes()
	sheet_w = image.size[0]
	width, height = map(int, _meta(lines, "canvas"))
	cell_w, cell_h = map(int, _meta(lines, "cell"))
	columns = int(_meta(lines, "columns")[0])
	frames = [l[1:] for l in lines if l[0] == "frame"]
	offsets = {int(l[1]): int(l[2]) for l in lines if l[0] == "offset"}
	overs = {int(l[1]): bytes.fromhex(l[2]) for l in lines if l[0] == "over"}
	tail = bytes.fromhex(_meta(lines, "tail")[0]) if any(l[0] == "tail" for l in lines) else b""
	header = bytearray(struct.pack("<4h", 0, width, height, len(frames)))
	body = bytearray()
	base = 8 + len(frames) * 24
	for i, f in enumerate(frames):
		x, y, w, h, flags, size = map(int, f[:6])
		color, unused = bytes.fromhex(f[6]), bytes.fromhex(f[7])
		if w == 0 or h == 0:
			offset = offsets.get(i, 0)
		else:
			left = (i % columns) * cell_w + x
			top = (i // columns) * cell_h + y
			crop = b"".join(pixels[(top + r) * sheet_w + left:(top + r) * sheet_w + left + w] for r in range(h))
			encoded = _shp_rle_encode(crop, w, h, overs.get(i)) if flags & 2 else crop
			offset = offsets.get(i, base + len(body))
			if offset - base > len(body):
				body += bytes(offset - base - len(body))
			body[offset - base:offset - base + len(encoded)] = encoded
		header += struct.pack("<6h", x, y, w, h, flags, size) + color + unused + struct.pack("<i", offset)
	return bytes(header + body + tail)


# Isometric tiles (.tem, .sno, .urb, .ubn, .des, .lun): one row per tile holding the diamond,
# its extra image, then the diamond's and the extra image's depth values.

def _diamond_rows(bw, bh):
	rows = []
	x, w = bw // 2, 0
	for y in range(bh):
		if y < bh // 2:
			w += 4
			x -= 2
		else:
			w -= 4
			x += 2
		rows.append((x, w))
	return rows


def tmp_parse(data):
	if len(data) < 16:
		raise Unsupported("short")
	cx, cy, bw, bh = struct.unpack_from("<4i", data, 0)
	if not (0 < cx <= 64 and 0 < cy <= 64 and bw == 60 and bh == 30) or 16 + cx * cy * 4 > len(data):
		raise Unsupported("not a tile set")
	offsets = list(struct.unpack_from("<%di" % (cx * cy), data, 16))
	return cx, cy, bw, bh, offsets


def tmp_to_png(data, pal):
	cx, cy, bw, bh, offsets = tmp_parse(data)
	diamond = bw * bh // 2
	tiles = []
	for index, offset in enumerate(offsets):
		if offset == 0:
			continue
		if offset + 52 + diamond > len(data):
			raise Unsupported("truncated tile")
		record = data[offset:offset + 52]
		x, y, extra, zdata, extra_z, ex, ey, ew, eh, bits = struct.unpack_from("<9iI", record, 0)
		has_extra, has_z = bits & 1, bits & 2
		if not has_extra:
			ew = eh = 0
		if ew < 0 or eh < 0 or ew > 1024 or eh > 1024:
			raise Unsupported("bad extra size")
		tiles.append((index, offset, record, has_extra, has_z, extra, zdata, extra_z, ew, eh))
	row_h = max([bh] + [t[9] for t in tiles])
	extra_w = max([0] + [t[8] for t in tiles])
	width = 2 * (bw + extra_w)
	sheet = Image.new("P", (max(width, 1), max(row_h * len(tiles), 1)), 0)
	sheet.putpalette(palette_bytes(pal))
	rows = _diamond_rows(bw, bh)
	lines = ["tmp 1", "blocks %d %d %d %d" % (cx, cy, bw, bh), "layout %d %d" % (row_h, extra_w),
		"offsets " + " ".join(str(o) for o in offsets)]
	ends = []
	for n, (index, offset, record, has_extra, has_z, extra, zdata, extra_z, ew, eh) in enumerate(tiles):
		top = n * row_h
		lines.append("tile %d %s" % (index, record.hex()))
		pixels = data[offset + 52:offset + 52 + diamond]
		layers = [(0, pixels)]
		end = offset + 52 + diamond
		if has_z:
			z = data[offset + zdata:offset + zdata + diamond]
			layers.append((bw + extra_w, z))
			end = max(end, offset + zdata + diamond)
		for left, values in layers:
			image = Image.new("P", (bw, bh), 0)
			pos = 0
			for y, (rx, rw) in enumerate(rows):
				image.paste(Image.frombytes("P", (rw, 1), values[pos:pos + rw]), (rx, y)) if rw else None
				pos += rw
			sheet.paste(image, (left, top))
		if has_extra and ew and eh:
			size = ew * eh
			block = data[offset + extra:offset + extra + size]
			if len(block) < size:
				raise Unsupported("truncated extra")
			sheet.paste(Image.frombytes("P", (ew, eh), block), (bw, top))
			end = max(end, offset + extra + size)
			if has_z:
				block = data[offset + extra_z:offset + extra_z + size]
				sheet.paste(Image.frombytes("P", (ew, eh), block), (2 * bw + extra_w, top))
				end = max(end, offset + extra_z + size)
		ends.append(end)
	png = _png(sheet, lines)
	rebuilt = png_to_tmp(png)
	if rebuilt != data:
		if len(rebuilt) <= len(data) and data[:len(rebuilt)] == rebuilt:
			lines.append("tail %s" % data[len(rebuilt):].hex())
		else:
			gaps = _tmp_gaps(rebuilt, data)
			if gaps is None:
				raise Unsupported("tile set does not round-trip")
			lines += gaps
		png = _png(sheet, lines)
		if png_to_tmp(png) != data:
			raise Unsupported("tile set does not round-trip")
	return png


def _tmp_gaps(rebuilt, data):
	"""Lines that restore bytes the pixels do not hold, such as filler between blocks."""
	if len(rebuilt) != len(data):
		return None
	lines = []
	i = 0
	while i < len(data):
		if rebuilt[i] != data[i]:
			j = i
			while j < len(data) and rebuilt[j] != data[j] and j - i < 4096:
				j += 1
			lines.append("bytes %d %s" % (i, data[i:j].hex()))
			i = j
		else:
			i += 1
	return lines if len(lines) < 64 else None


def png_to_tmp(png):
	image, lines = _read_png(png)
	pixels = image.tobytes()
	sheet_w = image.size[0]
	cx, cy, bw, bh = map(int, _meta(lines, "blocks"))
	row_h, extra_w = map(int, _meta(lines, "layout"))
	offsets = list(map(int, _meta(lines, "offsets")))
	diamond = bw * bh // 2
	rows = _diamond_rows(bw, bh)
	out = bytearray(struct.pack("<4i", cx, cy, bw, bh) + struct.pack("<%di" % len(offsets), *offsets))

	def put(at, blob):
		if len(out) < at + len(blob):
			out.extend(bytes(at + len(blob) - len(out)))
		out[at:at + len(blob)] = blob

	def rect(left, top, w, h):
		return b"".join(pixels[(top + r) * sheet_w + left:(top + r) * sheet_w + left + w] for r in range(h))

	def diamond_at(left, top):
		return b"".join(pixels[(top + y) * sheet_w + left + rx:(top + y) * sheet_w + left + rx + rw] for y, (rx, rw) in enumerate(rows))

	tiles = [l for l in lines if l[0] == "tile"]
	for n, line in enumerate(tiles):
		index, record = int(line[1]), bytes.fromhex(line[2])
		offset = offsets[index]
		x, y, extra, zdata, extra_z, ex, ey, ew, eh, bits = struct.unpack_from("<9iI", record, 0)
		top = n * row_h
		put(offset, record)
		put(offset + 52, diamond_at(0, top))
		if bits & 2:
			put(offset + zdata, diamond_at(bw + extra_w, top))
		if bits & 1 and ew > 0 and eh > 0:
			put(offset + extra, rect(bw, top, ew, eh))
			if bits & 2:
				put(offset + extra_z, rect(2 * bw + extra_w, top, ew, eh))
	for line in lines:
		if line[0] == "bytes":
			put(int(line[1]), bytes.fromhex(line[2]))
		elif line[0] == "tail":
			out += bytes.fromhex(line[1])
	return bytes(out)


# PCX pictures: 8-bit with a palette, or 24-bit in three planes.

def _pcx_decode(data, pos, total):
	out = bytearray()
	while len(out) < total and pos < len(data):
		b = data[pos]
		pos += 1
		if b >= 0xC0:
			count = b & 0x3F
			value = data[pos]
			pos += 1
			out += bytes((value,)) * count
		else:
			out.append(b)
	return bytes(out[:total]), pos, len(out) - total


def _pcx_encode(raw, chunk_size):
	"""Runs never cross a chunk_size boundary; 0 lets them run through the whole picture."""
	out = bytearray()
	chunks = [raw[i:i + chunk_size] for i in range(0, len(raw), chunk_size)] if chunk_size else [raw]
	for chunk in chunks:
		i = 0
		while i < len(chunk):
			value = chunk[i]
			run = 1
			while i + run < len(chunk) and chunk[i + run] == value and run < 63:
				run += 1
			if run > 1 or value >= 0xC0:
				out += bytes((0xC0 | run, value))
			else:
				out.append(value)
			i += run
	return bytes(out)


def pcx_to_png(data, pal=None):
	if len(data) < 128 or data[0] != 0x0A or data[2] != 1:
		raise Unsupported("not a PCX")
	bits, planes = data[3], data[65]
	x0, y0, x1, y1 = struct.unpack_from("<4H", data, 4)
	line, = struct.unpack_from("<H", data, 66)
	w, h = x1 - x0 + 1, y1 - y0 + 1
	if bits != 8 or planes not in (1, 3) or w <= 0 or h <= 0 or line < w:
		raise Unsupported("PCX kind")
	stride = line * planes
	raw, end, over = _pcx_decode(data, 128, stride * h)
	if len(raw) < stride * h:
		raise Unsupported("truncated PCX")
	lines = ["pcx 1", "header %s" % data[:128].hex()]
	if planes == 1:
		image = Image.frombytes("P", (w, h), b"".join(raw[r * line:r * line + w] for r in range(h)))
		trailer = data[end:]
		if len(trailer) >= 769 and trailer[-769] == 0x0C:
			image.putpalette(trailer[-768:])
			extra = trailer[:-769]
			lines.append("palette end")
		else:
			image.putpalette(palette_bytes(pal))
			extra = trailer
	else:
		rows = []
		for r in range(h):
			base = r * stride
			red, green, blue = raw[base:base + w], raw[base + line:base + line + w], raw[base + 2 * line:base + 2 * line + w]
			rows.append(bytes(v for px in zip(red, green, blue) for v in px))
		image = Image.frombytes("RGB", (w, h), b"".join(rows))
		extra = data[end:]
	if line > w:
		pads = bytearray()
		for r in range(h):
			for p in range(planes):
				pads += raw[r * stride + p * line + w:r * stride + (p + 1) * line]
		if any(pads):
			lines.append("pad %s" % pads.hex())
	if extra:
		lines.append("extra %s" % extra.hex())
	for chunk in (line, stride, 0):
		attempt = lines + ["encode %d" % chunk]
		png = _png(image, attempt, transparent=False)
		if png_to_pcx(png) == data:
			return png
	raise Unsupported("PCX does not round-trip")


def png_to_pcx(png):
	image, lines = _read_png(png)
	header = bytes.fromhex(_meta(lines, "header")[0])
	planes = header[65]
	line, = struct.unpack_from("<H", header, 66)
	w, h = image.size
	chunk = int(_meta(lines, "encode")[0])
	pads = bytes.fromhex(_meta(lines, "pad")[0]) if any(l[0] == "pad" for l in lines) else bytes(h * planes * (line - w))
	extra = bytes.fromhex(_meta(lines, "extra")[0]) if any(l[0] == "extra" for l in lines) else b""
	pad_size = line - w
	raw = bytearray()
	if planes == 1:
		pixels = image.tobytes()
		for r in range(h):
			raw += pixels[r * w:(r + 1) * w] + pads[r * pad_size:(r + 1) * pad_size]
	else:
		pixels = image.convert("RGB").tobytes()
		for r in range(h):
			row = pixels[r * w * 3:(r + 1) * w * 3]
			for p in range(3):
				k = r * 3 + p
				raw += row[p::3] + pads[k * pad_size:(k + 1) * pad_size]
	out = header + _pcx_encode(bytes(raw), chunk) + extra
	if any(l[0] == "palette" for l in lines):
		out += b"\x0c" + bytes(image.getpalette()[:768]).ljust(768, b"\0")
	return out


# String tables (.csf): one label per line, its strings tab-separated after it.

def _escape(text):
	out = []
	for ch in text:
		code = ord(ch)
		if ch == "\\":
			out.append("\\\\")
		elif ch == "\n":
			out.append("\\n")
		elif ch == "\r":
			out.append("\\r")
		elif ch == "\t":
			out.append("\\t")
		elif code < 32 or 0xD800 <= code < 0xE000 or code == 0xFEFF:
			out.append("\\u%04x" % code)
		else:
			out.append(ch)
	return "".join(out)


def _unescape(text):
	out = []
	i = 0
	while i < len(text):
		ch = text[i]
		if ch == "\\" and i + 1 < len(text):
			nxt = text[i + 1]
			if nxt == "u":
				out.append(chr(int(text[i + 2:i + 6], 16)))
				i += 6
				continue
			out.append({"n": "\n", "r": "\r", "t": "\t", "\\": "\\"}[nxt])
			i += 2
			continue
		out.append(ch)
		i += 1
	return "".join(out)


def csf_to_text(data):
	if data[:4] != b" FSC":
		raise Unsupported("not a string table")
	version, labels, strings, unused, language = struct.unpack_from("<5I", data, 4)
	pos = 24
	out = ["; Red Alert 2 string table. One label per line: NAME, then for each of its strings a tab,",
		"; the kind (RTS, or WRTS with a tab and its extra value) and the text, escaped as \\n \\t \\\\ \\uXXXX.",
		"csf\t%d\t%d\t%d\t%d" % (version, unused, language, strings)]
	for _ in range(labels):
		if data[pos:pos + 4] != b" LBL":
			raise Unsupported("bad label")
		pairs, length = struct.unpack_from("<2I", data, pos + 4)
		name = data[pos + 12:pos + 12 + length].decode("latin-1")
		pos += 12 + length
		parts = [_escape(name), str(pairs)]
		for _ in range(pairs):
			kind = data[pos:pos + 4]
			count, = struct.unpack_from("<I", data, pos + 4)
			raw = bytes(~b & 0xFF for b in data[pos + 8:pos + 8 + count * 2])
			text = raw.decode("utf-16-le", "surrogatepass")
			pos += 8 + count * 2
			if kind == b"WRTS":
				length, = struct.unpack_from("<I", data, pos)
				extra = data[pos + 4:pos + 4 + length].decode("latin-1")
				pos += 4 + length
				parts += ["WRTS", _escape(extra), _escape(text)]
			elif kind == b" RTS":
				parts += ["RTS", _escape(text)]
			else:
				raise Unsupported("bad string")
		out.append("\t".join(parts))
	if pos != len(data):
		out.append("tail\t%s" % data[pos:].hex())
	text = ("\n".join(out) + "\n").encode("utf-8", "surrogatepass")
	if text_to_csf(text) != data:
		raise Unsupported("string table does not round-trip")
	return text


def text_to_csf(text):
	lines = [l for l in text.decode("utf-8", "surrogatepass").split("\n") if l and not l.startswith(";")]
	head = lines[0].split("\t")
	version, unused, language, strings = map(int, head[1:5])
	body = bytearray()
	labels = 0
	tail = b""
	for line in lines[1:]:
		parts = line.split("\t")
		if parts[0] == "tail":
			tail = bytes.fromhex(parts[1])
			continue
		name = _unescape(parts[0]).encode("latin-1")
		pairs = int(parts[1])
		body += b" LBL" + struct.pack("<2I", pairs, len(name)) + name
		i = 2
		for _ in range(pairs):
			if parts[i] == "WRTS":
				extra, value = _unescape(parts[i + 1]).encode("latin-1"), _unescape(parts[i + 2])
				i += 3
			else:
				extra, value = None, _unescape(parts[i + 1])
				i += 2
			raw = value.encode("utf-16-le", "surrogatepass")
			body += (b"WRTS" if extra is not None else b" RTS") + struct.pack("<I", len(raw) // 2)
			body += bytes(~b & 0xFF for b in raw)
			if extra is not None:
				body += struct.pack("<I", len(extra)) + extra
		labels += 1
	return b" FSC" + struct.pack("<5I", version, labels, strings, unused, language) + bytes(body) + tail


# Palettes (.pal): 256 lines of red, green and blue, each 0 to 63.

def pal_to_text(data):
	if len(data) != 768:
		raise Unsupported("palette size")
	out = ["; Palette: 256 colours as red green blue, each 0 to 63 as the game stores them."]
	for i in range(256):
		out.append("%d %d %d" % tuple(data[i * 3:i * 3 + 3]))
	return ("\n".join(out) + "\n").encode("ascii")


def text_to_pal(text):
	values = []
	for line in text.decode("ascii").splitlines():
		if line.strip() and not line.startswith(";"):
			values += [int(v) for v in line.split()]
	return bytes(values)


# Which converter a file name gets, and the suffix its converted file carries.
IMAGE_TILE_EXTENSIONS = ("tem", "sno", "urb", "ubn", "des", "lun")


def converter_for(name):
	ext = name.rsplit(".", 1)[-1].lower() if "." in name else ""
	if ext in ("shp", "sha"):
		return "shp", ".png"
	if ext in IMAGE_TILE_EXTENSIONS:
		return "tile", ".png"
	if ext == "pcx":
		return "pcx", ".png"
	if ext == "csf":
		return "csf", ".txt"
	if ext == "pal":
		return "pal", ".txt"
	return None, ""


def forward(kind, data, pal):
	if kind == "shp":
		return shp_to_png(data, pal)
	if kind == "tmp":
		return tmp_to_png(data, pal)
	if kind == "tile":
		try:
			return tmp_to_png(data, pal)
		except Unsupported:
			return shp_to_png(data, pal)
	if kind == "pcx":
		return pcx_to_png(data, pal)
	if kind == "csf":
		return csf_to_text(data)
	if kind == "pal":
		out = pal_to_text(data)
		if text_to_pal(out) != data:
			raise Unsupported("palette does not round-trip")
		return out
	raise Unsupported(kind)


def backward(kind, data):
	if kind in ("tile", "image"):
		kind = png_kind(data)
	return {"shp": png_to_shp, "tmp": png_to_tmp, "pcx": png_to_pcx, "csf": text_to_csf, "pal": text_to_pal}[kind](data)
