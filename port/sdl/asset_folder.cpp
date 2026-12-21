// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// Serves an extracted asset folder in place of the MIX files: each archive-named directory becomes
// an in-memory MIX, with PNG and text files turned back into the game's formats.

#include "asset_folder.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <zlib.h>

extern int RA2_HiDPI_Scale;
extern int RA2_HiDPI_Base_Scale;
void RA2_HiDPI_Register_Shape(unsigned char const * original, size_t original_size, unsigned char const * scaled, size_t scaled_size, int scale);
void * RA2_HiDPI_Begin_Tiles(unsigned char const * original, size_t original_size, int scale);
void RA2_HiDPI_Add_Tile(void * set, int offset, unsigned char const * diamond, unsigned char const * extra, size_t extra_size);
void RA2_HiDPI_Register_Picture(char const * name, int scale, int width, int height, int channels, unsigned char const * pixels);

namespace {

typedef std::vector<uint8_t> Bytes;

struct Archive;

struct Node {
	enum Kind { RAW, MEMORY, ARCHIVE };
	uint32_t Id;
	Kind Type;
	std::string Path;
	std::string Name;
	std::string Convert;
	// Pre-scaled art by scale, 2 to 4.
	std::string Scaled[5];
	Bytes Data;
	Archive * Child;
	uint64_t Offset;
	uint64_t Size;
	Node() : Id(0), Type(RAW), Child(NULL), Offset(0), Size(0) {}
};

struct Archive {
	std::string Name;
	std::string Path;
	std::vector<Node> Nodes;
	Bytes Header;
	uint64_t Size;
	Archive() : Size(0) {}
};

std::vector<std::unique_ptr<Archive>> Archives;
std::mutex ScaledLock;
size_t ScaledCount = 0;
std::vector<Archive *> Top;
bool Active = false;
std::mutex Lock;

uint32_t const CRC_TABLE_POLY = 0xEDB88320u;

uint32_t File_Id(std::string const & name)
{
	std::string data;
	for (char c : name) data += (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
	size_t rest = data.size() & 3;
	if (rest) {
		size_t base = data.size() - rest;
		char first = data[base];
		data += (char)rest;
		for (size_t i = rest + 1; i < 4; i++) data += first;
	}
	static uint32_t table[256];
	static bool made = false;
	if (!made) {
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i;
			for (int k = 0; k < 8; k++) c = (c & 1) ? (CRC_TABLE_POLY ^ (c >> 1)) : (c >> 1);
			table[i] = c;
		}
		made = true;
	}
	uint32_t crc = 0xFFFFFFFFu;
	for (unsigned char c : data) crc = table[(crc ^ c) & 0xFF] ^ (crc >> 8);
	return crc ^ 0xFFFFFFFFu;
}

bool Ends_With(std::string const & text, char const * tail)
{
	size_t n = strlen(tail);
	return text.size() >= n && strcasecmp(text.c_str() + text.size() - n, tail) == 0;
}

std::string Lower(std::string text)
{
	for (char & c : text) c = (char)tolower((unsigned char)c);
	return text;
}

bool Read_File(std::string const & path, Bytes & out)
{
	int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd < 0) return false;
	struct stat st;
	bool ok = fstat(fd, &st) == 0;
	out.resize(ok ? (size_t)st.st_size : 0);
	size_t done = 0;
	while (ok && done < out.size()) {
		ssize_t got = read(fd, out.data() + done, out.size() - done);
		if (got <= 0) ok = false;
		else done += (size_t)got;
	}
	close(fd);
	return ok;
}

/*
** PNG files as extract.py writes them: 8-bit indexed or RGB, not interlaced, with a ra2 text chunk.
*/
struct Png {
	int Width, Height, Channels;
	Bytes Pixels;
	Bytes Palette;
	std::string Meta;
};

uint32_t Big32(uint8_t const * p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

bool Inflate(uint8_t const * data, size_t size, Bytes & out, size_t expected)
{
	out.resize(expected);
	z_stream z;
	memset(&z, 0, sizeof(z));
	if (inflateInit(&z) != Z_OK) return false;
	z.next_in = (Bytes::value_type *)data;
	z.avail_in = (uInt)size;
	z.next_out = out.data();
	z.avail_out = (uInt)out.size();
	int result = inflate(&z, Z_FINISH);
	size_t got = out.size() - z.avail_out;
	inflateEnd(&z);
	if (expected == 0) return result == Z_STREAM_END;
	return got == expected;
}

bool Inflate_Text(uint8_t const * data, size_t size, std::string & out)
{
	Bytes buffer(size * 8 + 1024);
	for (int attempt = 0; attempt < 6; attempt++) {
		uLongf length = buffer.size();
		int result = uncompress(buffer.data(), &length, data, size);
		if (result == Z_OK) {
			out.assign((char const *)buffer.data(), length);
			return true;
		}
		if (result != Z_BUF_ERROR) return false;
		buffer.resize(buffer.size() * 4);
	}
	return false;
}

// Undoes one row's PNG filter from IN into OUT, given the row above (all zeros for the first row).
void Unfilter_Row(int filter, uint8_t const * in, uint8_t const * prior, uint8_t * out, size_t stride, size_t bpp)
{
	size_t first = std::min(bpp, stride);
	switch (filter) {
		case 1:
			memcpy(out, in, first);
			for (size_t x = first; x < stride; x++) out[x] = (uint8_t)(in[x] + out[x - bpp]);
			break;
		case 2:
			for (size_t x = 0; x < stride; x++) out[x] = (uint8_t)(in[x] + prior[x]);
			break;
		case 3:
			for (size_t x = 0; x < first; x++) out[x] = (uint8_t)(in[x] + prior[x] / 2);
			for (size_t x = first; x < stride; x++) out[x] = (uint8_t)(in[x] + (out[x - bpp] + prior[x]) / 2);
			break;
		case 4:
			for (size_t x = 0; x < first; x++) out[x] = (uint8_t)(in[x] + prior[x]);
			for (size_t x = first; x < stride; x++) {
				int a = out[x - bpp], b = prior[x], c = prior[x - bpp];
				int p = a + b - c;
				int pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
				out[x] = (uint8_t)(in[x] + ((pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c)));
			}
			break;
		default:
			memcpy(out, in, stride);
			break;
	}
}

bool Decode_Png(Bytes const & file, Png & png, std::string & error, bool need_meta = true)
{
	static uint8_t const SIGNATURE[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
	if (file.size() < 8 || memcmp(file.data(), SIGNATURE, 8) != 0) {
		error = "not a PNG";
		return false;
	}
	Bytes idat;
	int depth = 0, color = -1, interlace = 0;
	png.Width = png.Height = 0;
	size_t pos = 8;
	while (pos + 8 <= file.size()) {
		uint32_t length = Big32(&file[pos]);
		char type[5] = { (char)file[pos + 4], (char)file[pos + 5], (char)file[pos + 6], (char)file[pos + 7], 0 };
		uint8_t const * data = &file[pos + 8];
		if (pos + 12 + length > file.size()) break;
		if (strcmp(type, "IHDR") == 0) {
			png.Width = (int)Big32(data);
			png.Height = (int)Big32(data + 4);
			depth = data[8];
			color = data[9];
			interlace = data[12];
		} else if (strcmp(type, "PLTE") == 0) {
			png.Palette.assign(data, data + length);
		} else if (strcmp(type, "IDAT") == 0) {
			idat.insert(idat.end(), data, data + length);
		} else if (strcmp(type, "tEXt") == 0 || strcmp(type, "zTXt") == 0 || strcmp(type, "iTXt") == 0) {
			size_t key = strnlen((char const *)data, length);
			if (key == 3 && memcmp(data, "ra2", 3) == 0) {
				if (type[0] == 't') {
					png.Meta.assign((char const *)data + 4, length - 4);
				} else if (type[0] == 'z') {
					Inflate_Text(data + 5, length - 5, png.Meta);
				} else {
					size_t at = 4;
					bool packed = data[at] != 0;
					at += 2;
					at += strnlen((char const *)data + at, length - at) + 1;
					at += strnlen((char const *)data + at, length - at) + 1;
					if (packed) Inflate_Text(data + at, length - at, png.Meta);
					else png.Meta.assign((char const *)data + at, length - at);
				}
			}
		} else if (strcmp(type, "IEND") == 0) {
			break;
		}
		pos += 12 + length;
	}
	if (depth != 8 || interlace != 0 || (color != 3 && color != 2) || png.Width <= 0 || png.Height <= 0) {
		error = "the PNG must stay 8-bit indexed or RGB and not interlaced";
		return false;
	}
	if (need_meta && png.Meta.empty()) {
		error = "the PNG lost its ra2 text chunk";
		return false;
	}
	int bpp = color == 3 ? 1 : 3;
	png.Channels = bpp;
	size_t stride = (size_t)png.Width * bpp;
	Bytes raw;
	if (!Inflate(idat.data(), idat.size(), raw, (stride + 1) * png.Height)) {
		error = "broken PNG image data";
		return false;
	}
	png.Pixels.resize(stride * png.Height);
	std::vector<uint8_t> zero(stride, 0);
	for (int y = 0; y < png.Height; y++) {
		uint8_t filter = raw[y * (stride + 1)];
		uint8_t const * in = &raw[y * (stride + 1) + 1];
		uint8_t * out = &png.Pixels[y * stride];
		uint8_t const * prior = y > 0 ? out - stride : zero.data();
		Unfilter_Row(filter, in, prior, out, stride, bpp);
	}
	return true;
}

/*
** The metadata lines: a keyword and its values.
*/
struct Meta {
	std::vector<std::vector<std::string>> Lines;

	explicit Meta(std::string const & text)
	{
		size_t start = 0;
		while (start < text.size()) {
			size_t end = text.find('\n', start);
			if (end == std::string::npos) end = text.size();
			std::vector<std::string> words;
			size_t at = start;
			while (at < end) {
				while (at < end && isspace((unsigned char)text[at])) at++;
				size_t word = at;
				while (at < end && !isspace((unsigned char)text[at])) at++;
				if (at > word) words.push_back(text.substr(word, at - word));
			}
			if (!words.empty()) Lines.push_back(words);
			start = end + 1;
		}
	}

	std::vector<std::string> const * Find(char const * key) const
	{
		for (auto const & line : Lines) {
			if (line[0] == key) return &line;
		}
		return NULL;
	}

	long Int(char const * key, size_t index) const
	{
		auto line = Find(key);
		return (line != NULL && index + 1 < line->size()) ? strtol((*line)[index + 1].c_str(), NULL, 10) : 0;
	}
};

Bytes Hex(std::string const & text)
{
	Bytes out;
	for (size_t i = 0; i + 1 < text.size(); i += 2) out.push_back((uint8_t)strtoul(text.substr(i, 2).c_str(), NULL, 16));
	return out;
}

void Put16(Bytes & out, int value)
{
	out.push_back((uint8_t)value);
	out.push_back((uint8_t)(value >> 8));
}

void Put32(Bytes & out, uint32_t value)
{
	for (int i = 0; i < 4; i++) out.push_back((uint8_t)(value >> (i * 8)));
}

int32_t Get32(uint8_t const * p)
{
	return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

void Place(Bytes & out, size_t at, Bytes const & blob)
{
	if (out.size() < at + blob.size()) out.resize(at + blob.size(), 0);
	if (!blob.empty()) memcpy(&out[at], blob.data(), blob.size());
}

/*
** Shapes: frames sit on canvas-sized cells of the sheet; the metadata keeps every header field.
*/
Bytes Shape_Rle(Bytes const & pixels, int width, int height, Bytes const * over)
{
	Bytes out;
	for (int y = 0; y < height; y++) {
		uint8_t const * row = &pixels[(size_t)y * width];
		int extra = over != NULL && (size_t)y < over->size() ? (*over)[y] : 0;
		Bytes line;
		int x = 0;
		while (x < width) {
			if (row[x] == 0) {
				int run = 0;
				while (x < width && row[x] == 0 && run < 255) {
					run++;
					x++;
				}
				if (x == width && run + extra <= 255) {
					run += extra;
					extra = 0;
				}
				line.push_back(0);
				line.push_back((uint8_t)run);
			} else {
				line.push_back(row[x]);
				x++;
			}
		}
		Put16(out, (int)line.size() + 2);
		out.insert(out.end(), line.begin(), line.end());
	}
	return out;
}

bool Build_Shape(Png const & png, Meta const & meta, Bytes & out, std::string & error)
{
	if (png.Channels != 1) {
		error = "a shape sheet must stay indexed";
		return false;
	}
	int cell_w = (int)meta.Int("cell", 0), cell_h = (int)meta.Int("cell", 1);
	int columns = (int)meta.Int("columns", 0);
	std::vector<std::vector<std::string> const *> frames;
	std::vector<long> offsets;
	std::vector<Bytes> overs;
	for (auto const & line : meta.Lines) {
		if (line[0] == "frame" && line.size() >= 9) frames.push_back(&line);
	}
	offsets.assign(frames.size(), -1);
	overs.assign(frames.size(), Bytes());
	for (auto const & line : meta.Lines) {
		if (line.size() < 3) continue;
		size_t i = strtoul(line[1].c_str(), NULL, 10);
		if (i >= frames.size()) continue;
		if (line[0] == "offset") offsets[i] = strtol(line[2].c_str(), NULL, 10);
		if (line[0] == "over") overs[i] = Hex(line[2]);
	}
	out.clear();
	Put16(out, 0);
	Put16(out, (int)meta.Int("canvas", 0));
	Put16(out, (int)meta.Int("canvas", 1));
	Put16(out, (int)frames.size());
	size_t base = 8 + frames.size() * 24;
	Bytes body;
	for (size_t i = 0; i < frames.size(); i++) {
		auto const & f = *frames[i];
		int x = atoi(f[1].c_str()), y = atoi(f[2].c_str()), w = atoi(f[3].c_str()), h = atoi(f[4].c_str());
		int flags = atoi(f[5].c_str()), size = atoi(f[6].c_str());
		Bytes color = Hex(f[7]), unused = Hex(f[8]);
		long offset;
		if (w == 0 || h == 0) {
			offset = offsets[i] < 0 ? 0 : offsets[i];
		} else {
			int left = (int)(i % columns) * cell_w + x;
			int top = (int)(i / columns) * cell_h + y;
			if (left + w > png.Width || top + h > png.Height) {
				error = "a frame lies outside the sheet";
				return false;
			}
			Bytes crop((size_t)w * h);
			for (int r = 0; r < h; r++) memcpy(&crop[(size_t)r * w], &png.Pixels[(size_t)(top + r) * png.Width + left], w);
			Bytes encoded = (flags & 2) ? Shape_Rle(crop, w, h, &overs[i]) : crop;
			offset = offsets[i] < 0 ? (long)(base + body.size()) : offsets[i];
			if (offset >= (long)base) Place(body, offset - base, encoded);
		}
		Put16(out, x);
		Put16(out, y);
		Put16(out, w);
		Put16(out, h);
		Put16(out, flags);
		Put16(out, size);
		color.resize(3);
		unused.resize(5);
		out.insert(out.end(), color.begin(), color.end());
		out.insert(out.end(), unused.begin(), unused.end());
		Put32(out, (uint32_t)offset);
	}
	out.insert(out.end(), body.begin(), body.end());
	if (auto tail = meta.Find("tail")) {
		Bytes bytes = Hex((*tail)[1]);
		out.insert(out.end(), bytes.begin(), bytes.end());
	}
	return true;
}

/*
** Isometric tiles: one sheet row per tile with the diamond, its extra image and both depth layers.
*/
bool Build_Tiles(Png const & png, Meta const & meta, Bytes & out, std::string & error)
{
	if (png.Channels != 1) {
		error = "a tile sheet must stay indexed";
		return false;
	}
	int cx = (int)meta.Int("blocks", 0), cy = (int)meta.Int("blocks", 1);
	int bw = (int)meta.Int("blocks", 2), bh = (int)meta.Int("blocks", 3);
	int row_h = (int)meta.Int("layout", 0), extra_w = (int)meta.Int("layout", 1);
	auto offsets_line = meta.Find("offsets");
	if (offsets_line == NULL || (int)offsets_line->size() != cx * cy + 1) {
		error = "bad tile offsets";
		return false;
	}
	std::vector<int32_t> offsets;
	for (size_t i = 1; i < offsets_line->size(); i++) offsets.push_back((int32_t)strtol((*offsets_line)[i].c_str(), NULL, 10));
	std::vector<std::pair<int, int>> rows;
	int rx = bw / 2, rw = 0;
	for (int y = 0; y < bh; y++) {
		if (y < bh / 2) {
			rw += 4;
			rx -= 2;
		} else {
			rw -= 4;
			rx += 2;
		}
		rows.push_back(std::make_pair(rx, rw));
	}
	auto pixel_row = [&](int left, int top, int width) -> bool {
		return left >= 0 && top >= 0 && left + width <= png.Width && top < png.Height;
	};
	auto diamond = [&](int left, int top, Bytes & block) -> bool {
		block.clear();
		for (int y = 0; y < bh; y++) {
			int x = rows[y].first, w = rows[y].second;
			if (w <= 0) continue;
			if (!pixel_row(left + x, top + y, w)) return false;
			uint8_t const * p = &png.Pixels[(size_t)(top + y) * png.Width + left + x];
			block.insert(block.end(), p, p + w);
		}
		return true;
	};
	auto rect = [&](int left, int top, int w, int h, Bytes & block) -> bool {
		block.clear();
		for (int y = 0; y < h; y++) {
			if (!pixel_row(left, top + y, w)) return false;
			uint8_t const * p = &png.Pixels[(size_t)(top + y) * png.Width + left];
			block.insert(block.end(), p, p + w);
		}
		return true;
	};
	out.clear();
	Put32(out, cx);
	Put32(out, cy);
	Put32(out, bw);
	Put32(out, bh);
	for (int32_t o : offsets) Put32(out, (uint32_t)o);
	int n = 0;
	Bytes block;
	for (auto const & line : meta.Lines) {
		if (line[0] != "tile" || line.size() < 3) continue;
		int index = atoi(line[1].c_str());
		Bytes record = Hex(line[2]);
		if (index < 0 || index >= (int)offsets.size() || record.size() != 52) {
			error = "bad tile record";
			return false;
		}
		size_t offset = (size_t)offsets[index];
		int32_t extra = Get32(&record[8]), zdata = Get32(&record[12]), extra_z = Get32(&record[16]);
		int32_t ew = Get32(&record[28]), eh = Get32(&record[32]);
		uint32_t bits = (uint32_t)Get32(&record[36]);
		int top = n * row_h;
		Place(out, offset, record);
		if (!diamond(0, top, block)) goto outside;
		Place(out, offset + 52, block);
		if (bits & 2) {
			if (!diamond(bw + extra_w, top, block)) goto outside;
			Place(out, offset + zdata, block);
		}
		if ((bits & 1) && ew > 0 && eh > 0) {
			if (!rect(bw, top, ew, eh, block)) goto outside;
			Place(out, offset + extra, block);
			if (bits & 2) {
				if (!rect(2 * bw + extra_w, top, ew, eh, block)) goto outside;
				Place(out, offset + extra_z, block);
			}
		}
		n++;
	}
	for (auto const & line : meta.Lines) {
		if (line[0] == "bytes" && line.size() >= 3) {
			Place(out, strtoul(line[1].c_str(), NULL, 10), Hex(line[2]));
		} else if (line[0] == "tail" && line.size() >= 2) {
			Bytes bytes = Hex(line[1]);
			out.insert(out.end(), bytes.begin(), bytes.end());
		}
	}
	return true;
outside:
	error = "a tile lies outside the sheet";
	return false;
}

/*
** PCX pictures: the metadata keeps the 128-byte header, row padding and how runs were split.
*/
void Pcx_Encode(Bytes const & raw, size_t chunk, Bytes & out)
{
	size_t start = 0;
	while (start < raw.size()) {
		size_t end = chunk ? std::min(raw.size(), start + chunk) : raw.size();
		size_t i = start;
		while (i < end) {
			uint8_t value = raw[i];
			size_t run = 1;
			while (i + run < end && raw[i + run] == value && run < 63) run++;
			if (run > 1 || value >= 0xC0) {
				out.push_back((uint8_t)(0xC0 | run));
				out.push_back(value);
			} else {
				out.push_back(value);
			}
			i += run;
		}
		start = end;
	}
}

bool Build_Pcx(Png const & png, Meta const & meta, Bytes & out, std::string & error)
{
	auto header_line = meta.Find("header");
	if (header_line == NULL) {
		error = "missing PCX header";
		return false;
	}
	Bytes header = Hex((*header_line)[1]);
	if (header.size() != 128) {
		error = "bad PCX header";
		return false;
	}
	int planes = header[65];
	int line = header[66] | (header[67] << 8);
	int w = png.Width, h = png.Height;
	if ((planes == 1 && png.Channels != 1) || (planes == 3 && png.Channels != 3) || line < w) {
		error = "the PCX picture changed kind";
		return false;
	}
	size_t chunk = (size_t)meta.Int("encode", 0);
	int pad = line - w;
	Bytes pads = meta.Find("pad") ? Hex((*meta.Find("pad"))[1]) : Bytes((size_t)h * planes * pad, 0);
	pads.resize((size_t)h * planes * pad, 0);
	Bytes raw;
	raw.reserve((size_t)line * planes * h);
	for (int r = 0; r < h; r++) {
		for (int p = 0; p < planes; p++) {
			size_t k = (size_t)r * planes + p;
			if (planes == 1) {
				raw.insert(raw.end(), &png.Pixels[(size_t)r * w], &png.Pixels[(size_t)r * w] + w);
			} else {
				for (int x = 0; x < w; x++) raw.push_back(png.Pixels[((size_t)r * w + x) * 3 + p]);
			}
			raw.insert(raw.end(), pads.begin() + k * pad, pads.begin() + (k + 1) * pad);
		}
	}
	out = header;
	Pcx_Encode(raw, chunk, out);
	if (auto extra = meta.Find("extra")) {
		Bytes bytes = Hex((*extra)[1]);
		out.insert(out.end(), bytes.begin(), bytes.end());
	}
	if (meta.Find("palette")) {
		Bytes palette = png.Palette;
		palette.resize(768, 0);
		out.push_back(0x0C);
		out.insert(out.end(), palette.begin(), palette.end());
	}
	return true;
}

/*
** String tables as text: a label per line, then for each string its kind and escaped text.
*/
std::vector<uint32_t> Utf8_Unescape(std::string const & text)
{
	std::vector<uint32_t> points;
	for (size_t i = 0; i < text.size();) {
		unsigned char c = (unsigned char)text[i];
		uint32_t cp;
		int extra;
		if (c < 0x80) { cp = c; extra = 0; }
		else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
		else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
		else { cp = c & 0x07; extra = 3; }
		i++;
		for (int k = 0; k < extra && i < text.size(); k++, i++) cp = (cp << 6) | ((unsigned char)text[i] & 0x3F);
		points.push_back(cp);
	}
	std::vector<uint32_t> out;
	for (size_t i = 0; i < points.size(); i++) {
		if (points[i] == '\\' && i + 1 < points.size()) {
			uint32_t next = points[i + 1];
			if (next == 'u' && i + 5 < points.size()) {
				char hex[5] = { (char)points[i + 2], (char)points[i + 3], (char)points[i + 4], (char)points[i + 5], 0 };
				out.push_back((uint32_t)strtoul(hex, NULL, 16));
				i += 5;
				continue;
			}
			out.push_back(next == 'n' ? '\n' : next == 'r' ? '\r' : next == 't' ? '\t' : next);
			i++;
			continue;
		}
		out.push_back(points[i]);
	}
	return out;
}

bool Build_Strings(Bytes const & file, Bytes & out, std::string & error)
{
	std::string text(file.begin(), file.end());
	std::vector<std::string> lines;
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos) end = text.size();
		std::string line = text.substr(start, end - start);
		if (!line.empty() && line[0] != ';') lines.push_back(line);
		start = end + 1;
	}
	auto split = [](std::string const & line) {
		std::vector<std::string> parts;
		size_t at = 0;
		while (true) {
			size_t tab = line.find('\t', at);
			parts.push_back(line.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
			if (tab == std::string::npos) break;
			at = tab + 1;
		}
		return parts;
	};
	if (lines.empty() || split(lines[0]).size() < 5 || split(lines[0])[0] != "csf") {
		error = "not a string table text";
		return false;
	}
	std::vector<std::string> head = split(lines[0]);
	uint32_t version = strtoul(head[1].c_str(), NULL, 10), unused = strtoul(head[2].c_str(), NULL, 10);
	uint32_t language = strtoul(head[3].c_str(), NULL, 10), strings = strtoul(head[4].c_str(), NULL, 10);
	Bytes body, tail;
	uint32_t labels = 0;
	auto latin = [](std::vector<uint32_t> const & points) {
		Bytes bytes;
		for (uint32_t p : points) bytes.push_back((uint8_t)p);
		return bytes;
	};
	for (size_t l = 1; l < lines.size(); l++) {
		std::vector<std::string> parts = split(lines[l]);
		if (parts[0] == "tail" && parts.size() > 1) {
			tail = Hex(parts[1]);
			continue;
		}
		if (parts.size() < 2) {
			error = "bad string table line";
			return false;
		}
		Bytes name = latin(Utf8_Unescape(parts[0]));
		uint32_t pairs = strtoul(parts[1].c_str(), NULL, 10);
		body.insert(body.end(), { ' ', 'L', 'B', 'L' });
		Put32(body, pairs);
		Put32(body, (uint32_t)name.size());
		body.insert(body.end(), name.begin(), name.end());
		size_t i = 2;
		for (uint32_t p = 0; p < pairs; p++) {
			bool wide = i < parts.size() && parts[i] == "WRTS";
			if (i + (wide ? 2 : 1) >= parts.size()) {
				error = "a string is missing its text";
				return false;
			}
			Bytes extra = wide ? latin(Utf8_Unescape(parts[i + 1])) : Bytes();
			std::vector<uint32_t> value = Utf8_Unescape(parts[i + (wide ? 2 : 1)]);
			i += wide ? 3 : 2;
			std::vector<uint16_t> units;
			for (uint32_t cp : value) {
				if (cp >= 0x10000) {
					cp -= 0x10000;
					units.push_back((uint16_t)(0xD800 + (cp >> 10)));
					units.push_back((uint16_t)(0xDC00 + (cp & 0x3FF)));
				} else {
					units.push_back((uint16_t)cp);
				}
			}
			if (wide) body.insert(body.end(), { 'W', 'R', 'T', 'S' });
			else body.insert(body.end(), { ' ', 'R', 'T', 'S' });
			Put32(body, (uint32_t)units.size());
			for (uint16_t u : units) {
				body.push_back((uint8_t)~(u & 0xFF));
				body.push_back((uint8_t)~(u >> 8));
			}
			if (wide) {
				Put32(body, (uint32_t)extra.size());
				body.insert(body.end(), extra.begin(), extra.end());
			}
		}
		labels++;
	}
	out.clear();
	out.insert(out.end(), { ' ', 'F', 'S', 'C' });
	Put32(out, version);
	Put32(out, labels);
	Put32(out, strings);
	Put32(out, unused);
	Put32(out, language);
	out.insert(out.end(), body.begin(), body.end());
	out.insert(out.end(), tail.begin(), tail.end());
	return true;
}

bool Build_Palette(Bytes const & file, Bytes & out, std::string & error)
{
	out.clear();
	std::string text(file.begin(), file.end());
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos) end = text.size();
		if (text[start] != ';') {
			char const * p = text.c_str() + start;
			char const * stop = text.c_str() + end;
			while (p < stop) {
				char * next;
				long value = strtol(p, &next, 10);
				if (next == p) break;
				out.push_back((uint8_t)value);
				p = next;
			}
		}
		start = end + 1;
	}
	if (out.size() != 768) {
		error = "a palette needs 256 colours";
		return false;
	}
	return true;
}

// Builds the pre-scaled art for a shape and hands it to the high-DPI drawing.
void Register_Scaled(Node const & node, int scale)
{
	Bytes file, data;
	Png png;
	std::string error;
	if (Read_File(node.Scaled[scale], file) && Decode_Png(file, png, error)) {
		Meta meta(png.Meta);
		if (!meta.Lines.empty() && meta.Lines[0][0] == "shp" && Build_Shape(png, meta, data, error)) {
			std::lock_guard<std::mutex> hold(ScaledLock);
			RA2_HiDPI_Register_Shape(node.Data.data(), node.Data.size(), data.data(), data.size(), scale);
			ScaledCount++;
			return;
		}
	}
	std::lock_guard<std::mutex> hold(ScaledLock);
	fprintf(stderr, "[assets] %s: %s; drawing the game-sized art instead\n", node.Scaled[scale].c_str(), error.empty() ? "not a shape" : error.c_str());
}

// Hands the pre-scaled art of a tile set to the high-DPI drawing: the sheet is the game-sized
// sheet enlarged N times, so the game-sized sheet's layout finds each tile in it.
void Register_Scaled_Tiles(Node const & node, Meta const & meta, int scale)
{
	Bytes file;
	Png png;
	std::string error;
	if (!Read_File(node.Scaled[scale], file) || !Decode_Png(file, png, error, false)) {
		std::lock_guard<std::mutex> hold(ScaledLock);
		fprintf(stderr, "[assets] %s: %s; drawing the game-sized art instead\n", node.Scaled[scale].c_str(), error.c_str());
		return;
	}
	int bw = (int)meta.Int("blocks", 2), bh = (int)meta.Int("blocks", 3);
	int row_h = (int)meta.Int("layout", 0);
	auto offsets_line = meta.Find("offsets");
	if (png.Channels != 1 || offsets_line == NULL) {
		std::lock_guard<std::mutex> hold(ScaledLock);
		fprintf(stderr, "[assets] %s: not an indexed tile sheet; drawing the game-sized art instead\n", node.Scaled[scale].c_str());
		return;
	}
	auto block = [&](int left, int top, int w, int h, Bytes & out) -> bool {
		out.clear();
		if (left < 0 || top < 0 || left + w > png.Width || top + h > png.Height) return false;
		for (int y = 0; y < h; y++) {
			uint8_t const * p = &png.Pixels[(size_t)(top + y) * png.Width + left];
			out.insert(out.end(), p, p + w);
		}
		return true;
	};
	std::lock_guard<std::mutex> hold(ScaledLock);
	void * set = RA2_HiDPI_Begin_Tiles(node.Data.data(), node.Data.size(), scale);
	if (set == NULL) return;
	int n = 0;
	Bytes diamond, extra;
	for (auto const & line : meta.Lines) {
		if (line[0] != "tile" || line.size() < 3) continue;
		int index = atoi(line[1].c_str());
		Bytes record = Hex(line[2]);
		if (index < 0 || index + 1 >= (int)offsets_line->size() || record.size() != 52) break;
		int offset = (int)strtol((*offsets_line)[index + 1].c_str(), NULL, 10);
		int32_t ew = Get32(&record[28]), eh = Get32(&record[32]);
		uint32_t bits = (uint32_t)Get32(&record[36]);
		int top = n * row_h * scale;
		if (block(0, top, bw * scale, bh * scale, diamond)) {
			bool has_extra = (bits & 1) && ew > 0 && eh > 0 && block(bw * scale, top, ew * scale, eh * scale, extra);
			RA2_HiDPI_Add_Tile(set, offset, diamond.data(), has_extra ? extra.data() : NULL, has_extra ? extra.size() : 0);
		}
		n++;
	}
	ScaledCount++;
}

// Hands the pre-scaled art of a PCX picture to the high-DPI drawing, by file name.
void Register_Scaled_Picture(Node const & node, Png const & original)
{
	Bytes file;
	Png png;
	std::string error;
	int scale = RA2_HiDPI_Base_Scale;
	bool read = Read_File(node.Scaled[scale], file) && Decode_Png(file, png, error, false);
	std::lock_guard<std::mutex> hold(ScaledLock);
	if (!read || png.Channels != original.Channels || png.Width != original.Width * scale || png.Height != original.Height * scale) {
		fprintf(stderr, "[assets] %s: %s; drawing the game-sized art instead\n", node.Scaled[scale].c_str(), error.empty() ? "not the picture enlarged by the scale" : error.c_str());
		return;
	}
	RA2_HiDPI_Register_Picture(node.Name.c_str(), scale, png.Width, png.Height, png.Channels, png.Pixels.data());
	ScaledCount++;
}

bool Rebuild(Node & node, std::string & error)
{
	Bytes file;
	if (!Read_File(node.Path, file)) {
		error = "cannot read the file";
		return false;
	}
	if (node.Convert == "pal") return Build_Palette(file, node.Data, error);
	if (node.Convert == "csf") return Build_Strings(file, node.Data, error);
	Png png;
	if (!Decode_Png(file, png, error)) return false;
	Meta meta(png.Meta);
	if (meta.Lines.empty()) {
		error = "empty ra2 text chunk";
		return false;
	}
	std::string const & kind = meta.Lines[0][0];
	if (kind == "shp") {
		if (!Build_Shape(png, meta, node.Data, error)) return false;
		for (int scale = 2; scale <= 4; scale++) {
			if (!node.Scaled[scale].empty()) Register_Scaled(node, scale);
		}
		return true;
	}
	if (kind == "tmp") {
		if (!Build_Tiles(png, meta, node.Data, error)) return false;
		for (int scale = 2; scale <= 4; scale++) {
			if (!node.Scaled[scale].empty()) Register_Scaled_Tiles(node, meta, scale);
		}
		return true;
	}
	if (kind == "pcx") {
		if (!Build_Pcx(png, meta, node.Data, error)) return false;
		if (!node.Scaled[RA2_HiDPI_Base_Scale].empty()) Register_Scaled_Picture(node, png);
		return true;
	}
	error = "unknown picture kind " + kind;
	return false;
}

/*
** Folder scanning: a directory is an archive, _unnamed holds files known only by their ID, and a
** converted file carries its original name with .png or .txt added.
*/
char const * const IMAGE_EXTENSIONS[] = { ".shp.png", ".sha.png", ".tem.png", ".sno.png", ".urb.png", ".ubn.png", ".des.png", ".lun.png", ".pcx.png" };

// Pre-scaled art: NAME_x2.png, NAME_x3.png or NAME_x4.png beside NAME.png; returns the scale.
int Scaled_Suffix(std::string const & file)
{
	if (file.size() < 8) return 0;
	std::string tail = Lower(file.substr(file.size() - 7));
	if (tail[0] != '_' || tail[1] != 'x' || tail.substr(3) != ".png") return 0;
	return (tail[2] >= '2' && tail[2] <= '4') ? tail[2] - '0' : 0;
}

bool Is_Archive_Name(std::string const & name)
{
	return Ends_With(name, ".mix") || Ends_With(name, ".mmx") || Ends_With(name, ".yro");
}

Archive * Scan(std::string const & path, std::string const & name, std::vector<Node *> & jobs);

void Add_Entry(Archive * archive, std::string const & dir, std::string const & file, bool by_id, std::vector<Node *> & jobs)
{
	std::string path = dir + "/" + file;
	struct stat st;
	if (stat(path.c_str(), &st) != 0) return;
	Node node;
	std::string name = file;
	if (S_ISDIR(st.st_mode)) {
		node.Type = Node::ARCHIVE;
	} else {
		for (char const * suffix : IMAGE_EXTENSIONS) {
			if (Ends_With(file, suffix)) {
				name = file.substr(0, file.size() - 4);
				node.Convert = "image";
			}
		}
		if (Ends_With(file, ".csf.txt") || Ends_With(file, ".pal.txt")) {
			name = file.substr(0, file.size() - 4);
			node.Convert = Lower(name.substr(name.size() - 3));
		}
		node.Type = node.Convert.empty() ? Node::RAW : Node::MEMORY;
		node.Size = (uint64_t)st.st_size;
	}
	if (by_id) {
		if (name.size() < 8) return;
		node.Id = (uint32_t)strtoul(name.substr(0, 8).c_str(), NULL, 16);
	} else {
		node.Id = File_Id(name);
	}
	node.Path = path;
	node.Name = name;
	archive->Nodes.push_back(node);
	if (node.Type == Node::ARCHIVE) {
		archive->Nodes.back().Child = Scan(path, name, jobs);
	}
}

Archive * Scan(std::string const & path, std::string const & name, std::vector<Node *> & jobs)
{
	Archives.push_back(std::unique_ptr<Archive>(new Archive));
	Archive * archive = Archives.back().get();
	archive->Name = name;
	archive->Path = path;
	DIR * dir = opendir(path.c_str());
	if (dir == NULL) return archive;
	std::vector<std::string> files;
	while (struct dirent * e = readdir(dir)) {
		if (e->d_name[0] != '.') files.push_back(e->d_name);
	}
	closedir(dir);
	std::sort(files.begin(), files.end());
	std::map<std::string, std::string> scaled[5];
	for (auto const & file : files) {
		if (int scale = Scaled_Suffix(file)) {
			scaled[scale][Lower(file.substr(0, file.size() - 7))] = path + "/" + file;
			continue;
		}
		if (file == "_unnamed") {
			std::string sub = path + "/" + file;
			DIR * inner = opendir(sub.c_str());
			if (inner == NULL) continue;
			std::vector<std::string> hashed;
			while (struct dirent * e = readdir(inner)) {
				if (e->d_name[0] != '.') hashed.push_back(e->d_name);
			}
			closedir(inner);
			std::sort(hashed.begin(), hashed.end());
			for (auto const & h : hashed) Add_Entry(archive, sub, h, true, jobs);
		} else {
			Add_Entry(archive, path, file, false, jobs);
		}
	}
	for (Node & node : archive->Nodes) {
		if (node.Type != Node::MEMORY || node.Convert != "image") continue;
		for (int scale = 2; scale <= 4; scale++) {
			auto found = scaled[scale].find(Lower(node.Name));
			if (found != scaled[scale].end()) node.Scaled[scale] = found->second;
		}
	}
	return archive;
}

int32_t Signed(uint32_t id)
{
	return (int32_t)id;
}

/*
** Lays out an archive once its files have sizes: a plain MIX header, the index sorted by signed
** ID as the game's binary search expects, and the files one after another.
*/
void Layout(Archive * archive)
{
	for (Node & node : archive->Nodes) {
		if (node.Type == Node::ARCHIVE) {
			Layout(node.Child);
			node.Size = node.Child->Size;
		}
	}
	std::stable_sort(archive->Nodes.begin(), archive->Nodes.end(), [](Node const & a, Node const & b) { return Signed(a.Id) < Signed(b.Id); });
	for (size_t i = 1; i < archive->Nodes.size();) {
		if (archive->Nodes[i].Id == archive->Nodes[i - 1].Id) {
			fprintf(stderr, "[assets] %s and %s share an ID; the first is used\n", archive->Nodes[i - 1].Path.c_str(), archive->Nodes[i].Path.c_str());
			archive->Nodes.erase(archive->Nodes.begin() + i);
		} else {
			i++;
		}
	}
	uint64_t offset = 0;
	Bytes & h = archive->Header;
	h.clear();
	Put32(h, 0);
	Put16(h, (int)archive->Nodes.size());
	Put32(h, 0);
	for (Node & node : archive->Nodes) {
		node.Offset = offset;
		Put32(h, node.Id);
		Put32(h, (uint32_t)offset);
		Put32(h, (uint32_t)node.Size);
		offset += node.Size;
	}
	h[6] = (uint8_t)offset;
	h[7] = (uint8_t)(offset >> 8);
	h[8] = (uint8_t)(offset >> 16);
	h[9] = (uint8_t)(offset >> 24);
	archive->Size = h.size() + offset;
}

/*
** Open files of RAW entries, kept for the most recent reads only.
*/
struct OpenFile {
	Node const * Owner;
	int Fd;
};
std::list<OpenFile> Open_Files;

int Fd_For(Node const & node)
{
	for (auto it = Open_Files.begin(); it != Open_Files.end(); ++it) {
		if (it->Owner == &node) {
			Open_Files.splice(Open_Files.begin(), Open_Files, it);
			return it->Fd;
		}
	}
	int fd = open(node.Path.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd < 0) return -1;
	if (Open_Files.size() >= 32) {
		close(Open_Files.back().Fd);
		Open_Files.pop_back();
	}
	Open_Files.push_front(OpenFile{ &node, fd });
	return fd;
}

size_t Read_Archive(Archive const * archive, uint64_t offset, uint8_t * buffer, size_t count)
{
	size_t done = 0;
	uint64_t head = archive->Header.size();
	while (count > 0 && offset < archive->Size) {
		size_t take;
		if (offset < head) {
			take = (size_t)std::min<uint64_t>(count, head - offset);
			memcpy(buffer, &archive->Header[offset], take);
		} else {
			uint64_t at = offset - head;
			auto const & nodes = archive->Nodes;
			auto it = std::upper_bound(nodes.begin(), nodes.end(), at, [](uint64_t v, Node const & n) { return v < n.Offset; });
			if (it == nodes.begin()) break;
			Node const & node = *(it - 1);
			uint64_t within = at - node.Offset;
			if (within >= node.Size) break;
			take = (size_t)std::min<uint64_t>(count, node.Size - within);
			if (node.Type == Node::MEMORY) {
				memcpy(buffer, &node.Data[within], take);
			} else if (node.Type == Node::ARCHIVE) {
				take = Read_Archive(node.Child, within, buffer, take);
				if (take == 0) break;
			} else {
				int fd = Fd_For(node);
				ssize_t got = fd < 0 ? -1 : pread(fd, buffer, take, (off_t)within);
				if (got <= 0) break;
				take = (size_t)got;
			}
		}
		buffer += take;
		offset += take;
		count -= take;
		done += take;
	}
	return done;
}

/*
** With RA2_ASSETS_CHECK=FILE, writes every file's ID path, size and CRC-32 as the game will read
** it, for port/assets/verify.py to compare with the original archives.
*/
void Write_Check(FILE * out, Archive const * archive, std::string const & prefix)
{
	for (Node const & node : archive->Nodes) {
		char id[16];
		snprintf(id, sizeof(id), "%08X", node.Id);
		if (node.Type == Node::ARCHIVE) {
			Write_Check(out, node.Child, prefix + "/" + id);
			continue;
		}
		uLong crc = crc32(0L, Z_NULL, 0);
		if (node.Type == Node::MEMORY) {
			crc = crc32(crc, node.Data.data(), (uInt)node.Data.size());
		} else {
			Bytes chunk(1 << 20);
			int fd = open(node.Path.c_str(), O_RDONLY);
			ssize_t got;
			while (fd >= 0 && (got = read(fd, chunk.data(), chunk.size())) > 0) crc = crc32(crc, chunk.data(), (uInt)got);
			if (fd >= 0) close(fd);
		}
		fprintf(out, "%s %s %llu %08lX\n", prefix.c_str(), id, (unsigned long long)node.Size, (unsigned long)crc);
	}
}

void Collect_Jobs(Archive * archive, std::vector<Node *> & jobs)
{
	for (Node & node : archive->Nodes) {
		if (node.Type == Node::MEMORY) jobs.push_back(&node);
		if (node.Type == Node::ARCHIVE) Collect_Jobs(node.Child, jobs);
	}
}

}

extern "C" bool RA2_Assets_Load(char const * folder)
{
	auto start = std::chrono::steady_clock::now();
	DIR * dir = opendir(folder);
	if (dir == NULL) {
		fprintf(stderr, "[assets] cannot open the asset folder %s\n", folder);
		return false;
	}
	std::vector<std::string> names;
	while (struct dirent * e = readdir(dir)) {
		if (e->d_name[0] != '.' && Is_Archive_Name(e->d_name)) names.push_back(e->d_name);
	}
	closedir(dir);
	std::sort(names.begin(), names.end());
	std::vector<Node *> jobs;
	for (auto const & name : names) {
		std::string path = std::string(folder) + "/" + name;
		struct stat st;
		if (stat(path.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) continue;
		Top.push_back(Scan(path, name, jobs));
	}
	if (Top.empty()) {
		fprintf(stderr, "[assets] %s holds no archive directories\n", folder);
		return false;
	}
	jobs.clear();
	for (Archive * archive : Top) Collect_Jobs(archive, jobs);
	// The largest files go first, so no big picture is left to finish alone on one core.
	std::vector<std::pair<uint64_t, Node *>> costs;
	for (Node * node : jobs) {
		uint64_t cost = 0;
		struct stat st;
		if (stat(node->Path.c_str(), &st) == 0) cost += (uint64_t)st.st_size;
		for (int scale = 2; scale <= 4; scale++) {
			if (!node->Scaled[scale].empty() && stat(node->Scaled[scale].c_str(), &st) == 0) cost += (uint64_t)st.st_size;
		}
		costs.push_back(std::make_pair(cost, node));
	}
	std::stable_sort(costs.begin(), costs.end(), [](std::pair<uint64_t, Node *> const & a, std::pair<uint64_t, Node *> const & b) { return a.first > b.first; });
	for (size_t i = 0; i < jobs.size(); i++) jobs[i] = costs[i].second;
	std::atomic<size_t> next(0);
	std::atomic<size_t> failed(0);
	std::mutex report;
	auto work = [&]() {
		for (size_t i = next++; i < jobs.size(); i = next++) {
			Node & node = *jobs[i];
			std::string error;
			if (Rebuild(node, error)) {
				node.Size = node.Data.size();
			} else {
				std::lock_guard<std::mutex> hold(report);
				fprintf(stderr, "[assets] %s: %s; the game will not find %s\n", node.Path.c_str(), error.c_str(), node.Name.c_str());
				node.Data.clear();
				node.Size = 0;
				failed++;
			}
		}
	};
	unsigned threads = std::max(1u, std::thread::hardware_concurrency());
	std::vector<std::thread> pool;
	for (unsigned t = 0; t < threads; t++) pool.emplace_back(work);
	for (auto & t : pool) t.join();
	size_t files = 0;
	for (auto const & archive : Archives) files += archive->Nodes.size();
	for (Archive * archive : Top) Layout(archive);
	Active = true;
	if (char const * check = getenv("RA2_ASSETS_CHECK")) {
		if (FILE * out = fopen(check, "w")) {
			for (Archive * archive : Top) Write_Check(out, archive, archive->Name);
			fclose(out);
		}
	}
	if (ScaledCount > 0) fprintf(stderr, "[assets] %zu pre-scaled pictures loaded\n", ScaledCount);
	fprintf(stderr, "[assets] serving %zu archives (%zu files, %zu rebuilt from PNG or text) from %s in %.1f s\n",
		Top.size(), files, jobs.size() - failed, folder,
		std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
	return true;
}

extern "C" bool RA2_Assets_Active(void)
{
	return Active;
}

extern "C" void * RA2_Assets_Open(char const * name, char const * resolved)
{
	if (!Active || name == NULL) return NULL;
	char const * base = name;
	for (char const * p = name; *p; p++) {
		if (*p == '\\' || *p == '/') base = p + 1;
	}
	if (base != name) {
		char cwd[PATH_MAX], dir[PATH_MAX], real[PATH_MAX];
		std::string folder(resolved != NULL ? resolved : name);
		size_t slash = folder.find_last_of('/');
		folder = slash == std::string::npos ? "." : folder.substr(0, slash);
		snprintf(dir, sizeof(dir), "%s", folder.c_str());
		if (getcwd(cwd, sizeof(cwd)) == NULL || realpath(dir, real) == NULL || strcmp(cwd, real) != 0) return NULL;
	}
	for (Archive * archive : Top) {
		if (strcasecmp(archive->Name.c_str(), base) == 0) return archive;
	}
	return NULL;
}

extern "C" uint64_t RA2_Assets_Size(void * archive)
{
	return archive ? ((Archive *)archive)->Size : 0;
}

extern "C" size_t RA2_Assets_Read(void * archive, uint64_t offset, void * buffer, size_t count)
{
	if (archive == NULL) return 0;
	std::lock_guard<std::mutex> hold(Lock);
	return Read_Archive((Archive *)archive, offset, (uint8_t *)buffer, count);
}

extern "C" size_t RA2_Assets_Count(void)
{
	return Top.size();
}

extern "C" char const * RA2_Assets_Name(size_t index)
{
	return index < Top.size() ? Top[index]->Name.c_str() : NULL;
}

extern "C" uint64_t RA2_Assets_Size_At(size_t index)
{
	return index < Top.size() ? Top[index]->Size : 0;
}
