// SPDX-License-Identifier: MIT
// Microsoft C runtime extensions on the macOS C library: path resolution, string and number
// helpers, 16-bit wide strings, Windows-style printf formatting, low-level file I/O and conio.
#include <windows.h>
#include <io.h>
#include <direct.h>
#include <dos.h>
#include <conio.h>
#include <share.h>
#include <malloc.h>
#include <mbstring.h>
#include <crtdbg.h>
#include <new.h>
#include <new>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <math.h>
#include <pthread.h>
#include <sys/mount.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#include <string>
#include <unordered_map>

#undef open
#undef access
#undef unlink
#undef sprintf
#undef vsprintf
#undef snprintf
#undef vsnprintf
#undef printf
#undef vprintf
#undef fprintf
#undef vfprintf
#undef fopen

/* Path resolution */

namespace {

/* A directory's names keyed in lower case, read again whenever the directory changes. */
struct Listing {
	struct timespec Changed;
	std::unordered_map<std::string, std::string> Names;
};

std::string Lower(const char *text)
{
	std::string out(text);
	for (size_t i = 0; i < out.size(); ++i) out[i] = (char)tolower((unsigned char)out[i]);
	return out;
}

/* Finds NAME in directory DIR ignoring case, into FOUND, from the directory's cached listing. */
bool Listed_Name(const char *dir, const char *name, char *found, size_t size)
{
	static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
	static std::unordered_map<std::string, Listing> listings;
	struct stat st;
	if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) return false;
	pthread_mutex_lock(&lock);
	Listing &listing = listings[dir];
	if (listing.Changed.tv_sec != st.st_mtimespec.tv_sec || listing.Changed.tv_nsec != st.st_mtimespec.tv_nsec || listing.Names.empty()) {
		listing.Names.clear();
		if (DIR *d = opendir(dir)) {
			while (struct dirent *e = readdir(d)) listing.Names.emplace(Lower(e->d_name), e->d_name);
			closedir(d);
		}
		listing.Changed = st.st_mtimespec;
	}
	std::unordered_map<std::string, std::string>::const_iterator it = listing.Names.find(Lower(name));
	bool ok = it != listing.Names.end();
	if (ok) snprintf(found, size, "%s", it->second.c_str());
	pthread_mutex_unlock(&lock);
	return ok;
}

/* Finds NAME in directory DIR (empty for the current one) ignoring case, into FOUND. */
bool Match_Component(const char *dir, const char *name, char *found, size_t size)
{
	char probe[PATH_MAX];
	snprintf(probe, sizeof(probe), "%s%s%s", dir, (dir[0] && strcmp(dir, "/") != 0) ? "/" : "", name);
	struct stat st;
	if (lstat(probe, &st) == 0) {
		snprintf(found, size, "%s", name);
		return true;
	}
	return Listed_Name(dir[0] ? dir : ".", name, found, size);
}

}

/* Drive D: is the game's CD drive: the folder named by RA2_CD_PATH, else the folder the game started in. */
extern "C" const char *ra2_cd_root(void)
{
	static char root[PATH_MAX];
	if (root[0] == '\0') {
		const char *env = getenv("RA2_CD_PATH");
		if (env != NULL && env[0] != '\0') snprintf(root, sizeof(root), "%s", env);
		else if (getcwd(root, sizeof(root)) == NULL) strcpy(root, ".");
	}
	return root;
}

extern "C" char *ra2_resolve_path(const char *path, char *out, size_t size)
{
	if (out == NULL || size == 0) return NULL;
	out[0] = '\0';
	if (path == NULL) return out;
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s", path);
	for (char *q = p; *q; ++q) {
		if (*q == '\\') *q = '/';
	}
	char *src = p;
	if ((src[0] == 'D' || src[0] == 'd') && src[1] == ':') {
		char cd[PATH_MAX];
		snprintf(cd, sizeof(cd), "%s/%s", ra2_cd_root(), src + 2);
		snprintf(p, sizeof(p), "%s", cd);
	} else if (isalpha((unsigned char)src[0]) && src[1] == ':') {
		src += 2;
	}
	size_t srclen = strlen(src);
	bool trailing = srclen > 0 && src[srclen - 1] == '/';

	char result[PATH_MAX];
	result[0] = '\0';
	if (src[0] == '/') strcpy(result, "/");
	bool missing = false;
	for (char *comp = strtok(src, "/"); comp != NULL; comp = strtok(NULL, "/")) {
		if (strcmp(comp, ".") == 0) continue;
		char found[NAME_MAX + 1];
		const char *use = comp;
		if (strcmp(comp, "..") != 0) {
			if (!missing && Match_Component(result, comp, found, sizeof(found))) use = found;
			else missing = true;
		}
		size_t n = strlen(result);
		if (n > 0 && result[n - 1] != '/') strlcat(result, "/", sizeof(result));
		strlcat(result, use, sizeof(result));
	}
	if (result[0] == '\0') strcpy(result, ".");
	if (trailing && result[strlen(result) - 1] != '/') strlcat(result, "/", sizeof(result));
	snprintf(out, size, "%s", result);
	return out;
}

/* Narrow strings and numbers */

extern "C" int ra2_memicmp(const void *a, const void *b, size_t n)
{
	const unsigned char *x = (const unsigned char *)a;
	const unsigned char *y = (const unsigned char *)b;
	for (size_t i = 0; i < n; ++i) {
		int d = tolower(x[i]) - tolower(y[i]);
		if (d != 0) return d;
	}
	return 0;
}

/* Characters are stored only when they change, so literals already in the right case stay untouched. */
extern "C" char *strupr(char *s)
{
	for (char *p = s; p && *p; ++p) {
		char c = (char)toupper((unsigned char)*p);
		if (c != *p) *p = c;
	}
	return s;
}

extern "C" char *strlwr(char *s)
{
	for (char *p = s; p && *p; ++p) {
		char c = (char)tolower((unsigned char)*p);
		if (c != *p) *p = c;
	}
	return s;
}

extern "C" char *strrev(char *s)
{
	if (s == NULL) return s;
	size_t n = strlen(s);
	for (size_t i = 0; i < n / 2; ++i) {
		char t = s[i];
		s[i] = s[n - 1 - i];
		s[n - 1 - i] = t;
	}
	return s;
}

extern "C" char *strset(char *s, int c)
{
	for (char *p = s; p && *p; ++p) *p = (char)c;
	return s;
}

extern "C" char *strnset(char *s, int c, size_t n)
{
	for (size_t i = 0; s && i < n && s[i]; ++i) s[i] = (char)c;
	return s;
}

namespace {

char *Unsigned_To_Text(unsigned long long v, char *buf, int radix, bool negative)
{
	if (buf == NULL) return NULL;
	if (radix < 2 || radix > 36) {
		buf[0] = '\0';
		return buf;
	}
	char tmp[72];
	int n = 0;
	do {
		int d = (int)(v % (unsigned)radix);
		tmp[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
		v /= (unsigned)radix;
	} while (v != 0);
	char *p = buf;
	if (negative) *p++ = '-';
	while (n > 0) *p++ = tmp[--n];
	*p = '\0';
	return buf;
}

}

/* A negative value prints with a sign only in radix 10, as the Microsoft runtime does. */
extern "C" char *itoa(int value, char *buf, int radix)
{
	if (radix == 10 && value < 0) return Unsigned_To_Text(0ULL - (unsigned long long)(long long)value, buf, 10, true);
	return Unsigned_To_Text((unsigned int)value, buf, radix, false);
}

extern "C" char *ltoa(long value, char *buf, int radix)
{
	return itoa((int)value, buf, radix);
}

extern "C" char *ultoa(unsigned long value, char *buf, int radix)
{
	return Unsigned_To_Text((unsigned int)value, buf, radix, false);
}

extern "C" char *_i64toa(long long value, char *buf, int radix)
{
	if (radix == 10 && value < 0) return Unsigned_To_Text(0ULL - (unsigned long long)value, buf, 10, true);
	return Unsigned_To_Text((unsigned long long)value, buf, radix, false);
}

extern "C" char *_ui64toa(unsigned long long value, char *buf, int radix)
{
	return Unsigned_To_Text(value, buf, radix, false);
}

extern "C" long long _atoi64(const char *s)
{
	return s ? strtoll(s, NULL, 10) : 0;
}

/* Paths */

extern "C" void _splitpath(const char *path, char *drive, char *dir, char *fname, char *ext)
{
	if (drive) drive[0] = '\0';
	if (dir) dir[0] = '\0';
	if (fname) fname[0] = '\0';
	if (ext) ext[0] = '\0';
	if (path == NULL) return;
	const char *p = path;
	if (isalpha((unsigned char)p[0]) && p[1] == ':') {
		if (drive) {
			drive[0] = p[0];
			drive[1] = ':';
			drive[2] = '\0';
		}
		p += 2;
	}
	const char *last_sep = NULL;
	const char *last_dot = NULL;
	for (const char *q = p; *q; ++q) {
		if (*q == '\\' || *q == '/') {
			last_sep = q;
			last_dot = NULL;
		} else if (*q == '.') {
			last_dot = q;
		}
	}
	const char *name = last_sep ? last_sep + 1 : p;
	if (dir && last_sep) {
		size_t n = (size_t)(name - p);
		if (n > _MAX_DIR - 1) n = _MAX_DIR - 1;
		memcpy(dir, p, n);
		dir[n] = '\0';
	}
	const char *end = last_dot ? last_dot : name + strlen(name);
	if (fname) {
		size_t n = (size_t)(end - name);
		if (n > _MAX_FNAME - 1) n = _MAX_FNAME - 1;
		memcpy(fname, name, n);
		fname[n] = '\0';
	}
	if (ext && last_dot) snprintf(ext, _MAX_EXT, "%s", last_dot);
}

extern "C" void _makepath(char *path, const char *drive, const char *dir, const char *fname, const char *ext)
{
	if (path == NULL) return;
	char s[_MAX_PATH * 2];
	s[0] = '\0';
	if (drive && *drive) snprintf(s, sizeof(s), "%c:", drive[0]);
	if (dir && *dir) {
		strlcat(s, dir, sizeof(s));
		size_t n = strlen(s);
		if (s[n - 1] != '\\' && s[n - 1] != '/') strlcat(s, "\\", sizeof(s));
	}
	if (fname) strlcat(s, fname, sizeof(s));
	if (ext && *ext) {
		if (*ext != '.') strlcat(s, ".", sizeof(s));
		strlcat(s, ext, sizeof(s));
	}
	snprintf(path, _MAX_PATH, "%s", s);
}

extern "C" char *_fullpath(char *abs, const char *rel, size_t size)
{
	char resolved[PATH_MAX];
	char full[PATH_MAX * 2];
	ra2_resolve_path(rel ? rel : ".", resolved, sizeof(resolved));
	if (resolved[0] == '/') {
		snprintf(full, sizeof(full), "%s", resolved);
	} else {
		char cwd[PATH_MAX];
		if (getcwd(cwd, sizeof(cwd)) == NULL) return NULL;
		snprintf(full, sizeof(full), "%s/%s", cwd, resolved);
	}
	char canon[PATH_MAX];
	if (realpath(full, canon) != NULL) snprintf(full, sizeof(full), "%s", canon);
	size_t need = strlen(full) + 1;
	if (abs == NULL) {
		size = need;
		abs = (char *)malloc(size);
		if (abs == NULL) return NULL;
	}
	if (need > size) {
		errno = ERANGE;
		return NULL;
	}
	memcpy(abs, full, need);
	return abs;
}

extern "C" FILE *ra2_fopen(const char *path, const char *mode)
{
	char resolved[PATH_MAX];
	if (path == NULL) return NULL;
	ra2_resolve_path(path, resolved, sizeof(resolved));
	return ::fopen(resolved, mode);
}

extern "C" FILE *ra2_fsopen(const char *path, const char *mode, int share)
{
	(void)share;
	return ra2_fopen(path, mode);
}

/* Floating point control */

namespace {
unsigned int Control_Word = _PC_53 | _MCW_EM;
}

/* Rounding is applied to the host's FPU; precision and exception masks are recorded only. */
extern "C" unsigned int _controlfp(unsigned int value, unsigned int mask)
{
	Control_Word = (Control_Word & ~mask) | (value & mask);
	if (mask & _MCW_RC) {
		int mode = FE_TONEAREST;
		switch (Control_Word & _MCW_RC) {
		case _RC_DOWN: mode = FE_DOWNWARD; break;
		case _RC_UP: mode = FE_UPWARD; break;
		case _RC_CHOP: mode = FE_TOWARDZERO; break;
		default: break;
		}
		fesetround(mode);
	}
	return Control_Word;
}

extern "C" unsigned int _control87(unsigned int value, unsigned int mask)
{
	return _controlfp(value, mask);
}

extern "C" unsigned int _statusfp(void)
{
	unsigned int s = 0;
	int e = fetestexcept(FE_ALL_EXCEPT);
	if (e & FE_INEXACT) s |= 0x01;
	if (e & FE_UNDERFLOW) s |= 0x02;
	if (e & FE_OVERFLOW) s |= 0x04;
	if (e & FE_DIVBYZERO) s |= 0x08;
	if (e & FE_INVALID) s |= 0x10;
	return s;
}

extern "C" unsigned int _clearfp(void)
{
	unsigned int s = _statusfp();
	feclearexcept(FE_ALL_EXCEPT);
	return s;
}

extern "C" unsigned int _clear87(void)
{
	return _clearfp();
}

extern "C" void _fpreset(void)
{
	feclearexcept(FE_ALL_EXCEPT);
	fesetround(FE_TONEAREST);
	Control_Word = _PC_53 | _MCW_EM;
}

extern "C" int _isnan(double v) { return isnan(v) ? 1 : 0; }
extern "C" int _finite(double v) { return isfinite(v) ? 1 : 0; }
extern "C" double _copysign(double a, double b) { return copysign(a, b); }
extern "C" double _hypot(double a, double b) { return hypot(a, b); }

/* Windows-style printf formatting */

namespace {

/* Collects output units, counting all of them even past the buffer's end. */
template <typename T>
struct Sink {
	T *buf;
	size_t cap;
	size_t len;
	FILE *file;
	void Put(unsigned c)
	{
		if (file != NULL) {
			if (sizeof(T) == 1) {
				fputc((int)(unsigned char)c, file);
			} else {
				char tmp[8];
				int n = ra2_wctomb(tmp, (wchar_t)c);
				if (n > 0) fwrite(tmp, 1, (size_t)n, file);
			}
		} else if (buf != NULL && len < cap) {
			buf[len] = (T)c;
		}
		++len;
	}
	void Put_Narrow(const char *s, size_t n)
	{
		for (size_t i = 0; i < n; ++i) Put((unsigned char)s[i]);
	}
};

size_t Wide_Length(const wchar_t *s)
{
	size_t n = 0;
	while (s[n]) ++n;
	return n;
}

/* Formats with Microsoft semantics: l is 32-bit, I64 and ll are 64-bit, and %S takes the other
   character width from the output's. */
template <typename T, typename F>
void Format(Sink<T> &out, const F *fmt, va_list args)
{
	const bool wide = sizeof(T) != 1;
	while (*fmt) {
		if (*fmt != '%') {
			out.Put((unsigned)*fmt++);
			continue;
		}
		const F *start = fmt++;
		if (*fmt == '%') {
			out.Put('%');
			++fmt;
			continue;
		}
		char flags[16];
		size_t nflags = 0;
		while ((*fmt == '-' || *fmt == '+' || *fmt == ' ' || *fmt == '#' || *fmt == '0' || *fmt == '\'') && nflags < sizeof(flags) - 2) {
			flags[nflags++] = (char)*fmt++;
		}
		flags[nflags] = '\0';
		int width = -1;
		if (*fmt == '*') {
			width = va_arg(args, int);
			if (width < 0) {
				flags[nflags++] = '-';
				flags[nflags] = '\0';
				width = -width;
			}
			++fmt;
		} else if (*fmt >= '0' && *fmt <= '9') {
			width = 0;
			while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (int)(*fmt++ - '0');
		}
		int prec = -1;
		if (*fmt == '.') {
			++fmt;
			prec = 0;
			if (*fmt == '*') {
				prec = va_arg(args, int);
				++fmt;
			} else {
				while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (int)(*fmt++ - '0');
			}
		}
		enum { LEN_NONE, LEN_HH, LEN_H, LEN_L, LEN_LL, LEN_PTR, LEN_LD, LEN_W } len = LEN_NONE;
		for (;;) {
			if (*fmt == 'h') {
				len = (len == LEN_H) ? LEN_HH : LEN_H;
				++fmt;
			} else if (*fmt == 'l') {
				len = (len == LEN_L) ? LEN_LL : LEN_L;
				++fmt;
			} else if (*fmt == 'L') {
				len = LEN_LD;
				++fmt;
			} else if (*fmt == 'w') {
				len = LEN_W;
				++fmt;
			} else if (*fmt == 'I') {
				if (fmt[1] == '6' && fmt[2] == '4') {
					len = LEN_LL;
					fmt += 3;
				} else if (fmt[1] == '3' && fmt[2] == '2') {
					len = LEN_L;
					fmt += 3;
				} else {
					len = LEN_PTR;
					++fmt;
				}
			} else if (*fmt == 'z' || *fmt == 't' || *fmt == 'j') {
				len = (*fmt == 'j') ? LEN_LL : LEN_PTR;
				++fmt;
			} else {
				break;
			}
		}
		F conv = *fmt;
		if (conv == 0) break;
		++fmt;

		char spec[64];
		int sl = snprintf(spec, sizeof(spec) - 8, "%%%s", flags);
		if (width >= 0) sl += snprintf(spec + sl, sizeof(spec) - 8 - sl, "%d", width);
		if (prec >= 0) sl += snprintf(spec + sl, sizeof(spec) - 8 - sl, ".%d", prec);
		bool left = strchr(flags, '-') != NULL;
		char tmp[512];
		int n = 0;
		switch (conv) {
		case 'd':
		case 'i': {
			long long v;
			if (len == LEN_LL) v = va_arg(args, long long);
			else if (len == LEN_PTR) v = (long long)va_arg(args, intptr_t);
			else v = va_arg(args, int);
			if (len == LEN_H) v = (short)v;
			if (len == LEN_HH) v = (signed char)v;
			strcpy(spec + sl, "lld");
			n = snprintf(tmp, sizeof(tmp), spec, v);
			break;
		}
		case 'u':
		case 'o':
		case 'x':
		case 'X': {
			unsigned long long v;
			if (len == LEN_LL) v = va_arg(args, unsigned long long);
			else if (len == LEN_PTR) v = (unsigned long long)va_arg(args, uintptr_t);
			else v = va_arg(args, unsigned int);
			if (len == LEN_H) v = (unsigned short)v;
			if (len == LEN_HH) v = (unsigned char)v;
			spec[sl] = 'l';
			spec[sl + 1] = 'l';
			spec[sl + 2] = (char)conv;
			spec[sl + 3] = '\0';
			n = snprintf(tmp, sizeof(tmp), spec, v);
			break;
		}
		case 'p': {
			void *v = va_arg(args, void *);
			n = snprintf(tmp, sizeof(tmp), "%0*llX", (int)(sizeof(void *) * 2), (unsigned long long)(uintptr_t)v);
			break;
		}
		case 'e':
		case 'E':
		case 'f':
		case 'F':
		case 'g':
		case 'G':
		case 'a':
		case 'A': {
			double v = va_arg(args, double);
			spec[sl] = (char)conv;
			spec[sl + 1] = '\0';
			n = snprintf(tmp, sizeof(tmp), spec, v);
			break;
		}
		case 'n': {
			void *p = va_arg(args, void *);
			if (p != NULL) {
				if (len == LEN_H) *(short *)p = (short)out.len;
				else *(int *)p = (int)out.len;
			}
			continue;
		}
		case 'c':
		case 'C': {
			/* The character's width follows the same rule as %s and %S below. */
			bool narrow_arg = (wide != (conv == 'C')) ? (len == LEN_H) : !(len == LEN_L || len == LEN_W);
			unsigned c = (unsigned)va_arg(args, int);
			c = narrow_arg ? (c & 0xFF) : (c & 0xFFFF);
			int pad = width > 1 ? width - 1 : 0;
			if (!left) while (pad-- > 0) out.Put(' ');
			if (!wide && !narrow_arg) {
				char mb[8];
				int k = ra2_wctomb(mb, (wchar_t)c);
				out.Put_Narrow(mb, k > 0 ? (size_t)k : 0);
			} else {
				out.Put(c);
			}
			if (left) while (pad-- > 0) out.Put(' ');
			continue;
		}
		case 's':
		case 'S':
		case 'Z': {
			/* In narrow output %s is narrow and %S wide; in wide output the reverse. */
			bool narrow_arg;
			if (len == LEN_H) narrow_arg = true;
			else if (len == LEN_L || len == LEN_W) narrow_arg = false;
			else narrow_arg = (conv == 's') ? !wide : wide;
			const void *p = va_arg(args, const void *);
			size_t count;
			if (p == NULL) {
				p = "(null)";
				narrow_arg = true;
			}
			count = narrow_arg ? strlen((const char *)p) : Wide_Length((const wchar_t *)p);
			if (prec >= 0 && (size_t)prec < count) count = (size_t)prec;
			int pad = width > (int)count ? width - (int)count : 0;
			if (!left) while (pad-- > 0) out.Put(' ');
			for (size_t i = 0; i < count; ++i) {
				if (narrow_arg) {
					unsigned char c = ((const unsigned char *)p)[i];
					if (wide) {
						wchar_t w;
						ra2_mbtowc(&w, (const char *)&c, 1);
						out.Put((unsigned)w);
					} else {
						out.Put(c);
					}
				} else {
					unsigned w = ((const wchar_t *)p)[i];
					if (wide) {
						out.Put(w);
					} else {
						char mb[8];
						int k = ra2_wctomb(mb, (wchar_t)w);
						out.Put_Narrow(mb, k > 0 ? (size_t)k : 0);
					}
				}
			}
			if (left) while (pad-- > 0) out.Put(' ');
			continue;
		}
		default:
			while (start < fmt) out.Put((unsigned)*start++);
			continue;
		}
		if (n > 0) out.Put_Narrow(tmp, (size_t)n < sizeof(tmp) ? (size_t)n : sizeof(tmp) - 1);
	}
}

template <typename T, typename F>
int Format_To(T *buf, size_t count, const F *fmt, va_list args)
{
	Sink<T> sink = {buf, count, 0, NULL};
	Format(sink, fmt, args);
	if (buf != NULL && count > 0) buf[sink.len < count ? sink.len : count - 1] = 0;
	return (int)sink.len;
}

}

extern "C" int ra2_vsnprintf(char *buf, size_t count, const char *fmt, va_list args)
{
	return Format_To(buf, count, fmt, args);
}

extern "C" int ra2_snprintf(char *buf, size_t count, const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = Format_To(buf, count, fmt, a);
	va_end(a);
	return r;
}

/* The Microsoft _snprintf: -1 when the text does not fit, and then no terminator. */
extern "C" int ra2_vsnprintf_ms(char *buf, size_t count, const char *fmt, va_list args)
{
	Sink<char> sink = {buf, count, 0, NULL};
	Format(sink, fmt, args);
	if (sink.len > count) return -1;
	if (sink.len < count) buf[sink.len] = '\0';
	return (int)sink.len;
}

extern "C" int ra2_snprintf_ms(char *buf, size_t count, const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = ra2_vsnprintf_ms(buf, count, fmt, a);
	va_end(a);
	return r;
}

extern "C" int ra2_vsprintf(char *buf, const char *fmt, va_list args)
{
	return Format_To(buf, (size_t)INT_MAX, fmt, args);
}

extern "C" int ra2_sprintf(char *buf, const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = Format_To(buf, (size_t)INT_MAX, fmt, a);
	va_end(a);
	return r;
}

extern "C" int ra2_vfprintf(FILE *f, const char *fmt, va_list args)
{
	Sink<char> sink = {NULL, 0, 0, f};
	Format(sink, fmt, args);
	return (int)sink.len;
}

extern "C" int ra2_fprintf(FILE *f, const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = ra2_vfprintf(f, fmt, a);
	va_end(a);
	return r;
}

extern "C" int ra2_vprintf(const char *fmt, va_list args)
{
	return ra2_vfprintf(stdout, fmt, args);
}

extern "C" int ra2_printf(const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = ra2_vfprintf(stdout, fmt, a);
	va_end(a);
	return r;
}

extern "C" int ra2_vswprintf(wchar_t *buf, const wchar_t *fmt, va_list args)
{
	return Format_To(buf, (size_t)INT_MAX, fmt, args);
}

extern "C" int ra2_swprintf(wchar_t *buf, const wchar_t *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = Format_To(buf, (size_t)INT_MAX, fmt, a);
	va_end(a);
	return r;
}

extern "C" int ra2_vsnwprintf(wchar_t *buf, size_t count, const wchar_t *fmt, va_list args)
{
	Sink<wchar_t> sink = {buf, count, 0, NULL};
	Format(sink, fmt, args);
	if (sink.len > count) return -1;
	if (sink.len < count) buf[sink.len] = 0;
	return (int)sink.len;
}

extern "C" int ra2_snwprintf(wchar_t *buf, size_t count, const wchar_t *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = ra2_vsnwprintf(buf, count, fmt, a);
	va_end(a);
	return r;
}

extern "C" int ra2_wprintf(const wchar_t *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	Sink<wchar_t> sink = {NULL, 0, 0, stdout};
	Format(sink, fmt, a);
	va_end(a);
	return (int)sink.len;
}

extern "C" int ra2_fwprintf(FILE *f, const wchar_t *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	Sink<wchar_t> sink = {NULL, 0, 0, f};
	Format(sink, fmt, a);
	va_end(a);
	return (int)sink.len;
}

extern "C" int wvsprintfA(LPSTR out, LPCSTR fmt, va_list args)
{
	return Format_To(out, 1024, fmt, args);
}

extern "C" int wsprintfA(LPSTR out, LPCSTR fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = Format_To(out, 1024, fmt, a);
	va_end(a);
	return r < 1024 ? r : 1023;
}

extern "C" int wvsprintfW(LPWSTR out, LPCWSTR fmt, va_list args)
{
	return Format_To(out, 1024, fmt, args);
}

extern "C" int wsprintfW(LPWSTR out, LPCWSTR fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = Format_To(out, 1024, fmt, a);
	va_end(a);
	return r < 1024 ? r : 1023;
}

/* 16-bit wide strings */

namespace {
inline unsigned Wide_Upper(unsigned c) { return (c < 0xD800 || c > 0xDFFF) ? (unsigned)towupper((wint_t)c) & 0xFFFF : c; }
inline unsigned Wide_Lower(unsigned c) { return (c < 0xD800 || c > 0xDFFF) ? (unsigned)towlower((wint_t)c) & 0xFFFF : c; }

/* Copies the ASCII prefix of S into a narrow buffer for the strto* functions. */
struct Narrow_Prefix {
	char text[128];
	explicit Narrow_Prefix(const wchar_t *s)
	{
		size_t i = 0;
		while (i < sizeof(text) - 1 && s[i] && s[i] < 0x80) {
			text[i] = (char)s[i];
			++i;
		}
		text[i] = '\0';
	}
	const char *c_str() const { return text; }
};
}

extern "C" size_t ra2_wcslen(const wchar_t *s) { return Wide_Length(s); }

extern "C" wchar_t *ra2_wcscpy(wchar_t *d, const wchar_t *s)
{
	wchar_t *r = d;
	while ((*d++ = *s++) != 0) {}
	return r;
}

extern "C" wchar_t *ra2_wcsncpy(wchar_t *d, const wchar_t *s, size_t n)
{
	size_t i = 0;
	for (; i < n && s[i]; ++i) d[i] = s[i];
	for (; i < n; ++i) d[i] = 0;
	return d;
}

extern "C" wchar_t *ra2_wcscat(wchar_t *d, const wchar_t *s)
{
	ra2_wcscpy(d + Wide_Length(d), s);
	return d;
}

extern "C" wchar_t *ra2_wcsncat(wchar_t *d, const wchar_t *s, size_t n)
{
	wchar_t *p = d + Wide_Length(d);
	size_t i = 0;
	for (; i < n && s[i]; ++i) p[i] = s[i];
	p[i] = 0;
	return d;
}

extern "C" int ra2_wcscmp(const wchar_t *a, const wchar_t *b)
{
	while (*a && *a == *b) {
		++a;
		++b;
	}
	return (int)(unsigned)*a - (int)(unsigned)*b;
}

extern "C" int ra2_wcsncmp(const wchar_t *a, const wchar_t *b, size_t n)
{
	for (size_t i = 0; i < n; ++i) {
		if (a[i] != b[i] || a[i] == 0) return (int)(unsigned)a[i] - (int)(unsigned)b[i];
	}
	return 0;
}

extern "C" int ra2_wcsicmp(const wchar_t *a, const wchar_t *b)
{
	for (;; ++a, ++b) {
		int d = (int)Wide_Lower(*a) - (int)Wide_Lower(*b);
		if (d != 0 || *a == 0) return d;
	}
}

extern "C" int ra2_wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n)
{
	for (size_t i = 0; i < n; ++i) {
		int d = (int)Wide_Lower(a[i]) - (int)Wide_Lower(b[i]);
		if (d != 0 || a[i] == 0) return d;
	}
	return 0;
}

extern "C" int ra2_wcscoll(const wchar_t *a, const wchar_t *b) { return ra2_wcscmp(a, b); }

extern "C" wchar_t *ra2_wcschr(const wchar_t *s, wchar_t c)
{
	for (;; ++s) {
		if (*s == c) return (wchar_t *)s;
		if (*s == 0) return NULL;
	}
}

extern "C" wchar_t *ra2_wcsrchr(const wchar_t *s, wchar_t c)
{
	const wchar_t *r = NULL;
	for (;; ++s) {
		if (*s == c) r = s;
		if (*s == 0) return (wchar_t *)r;
	}
}

extern "C" wchar_t *ra2_wcsstr(const wchar_t *s, const wchar_t *sub)
{
	size_t n = Wide_Length(sub);
	if (n == 0) return (wchar_t *)s;
	for (; *s; ++s) {
		if (ra2_wcsncmp(s, sub, n) == 0) return (wchar_t *)s;
	}
	return NULL;
}

extern "C" wchar_t *ra2_wcspbrk(const wchar_t *s, const wchar_t *set)
{
	for (; *s; ++s) {
		if (ra2_wcschr(set, *s) != NULL) return (wchar_t *)s;
	}
	return NULL;
}

extern "C" size_t ra2_wcscspn(const wchar_t *s, const wchar_t *set)
{
	size_t n = 0;
	while (s[n] && ra2_wcschr(set, s[n]) == NULL) ++n;
	return n;
}

extern "C" size_t ra2_wcsspn(const wchar_t *s, const wchar_t *set)
{
	size_t n = 0;
	while (s[n] && ra2_wcschr(set, s[n]) != NULL) ++n;
	return n;
}

extern "C" wchar_t *ra2_wcstok(wchar_t *s, const wchar_t *delim)
{
	static __thread wchar_t *next;
	if (s == NULL) s = next;
	if (s == NULL) return NULL;
	s += ra2_wcsspn(s, delim);
	if (*s == 0) {
		next = NULL;
		return NULL;
	}
	wchar_t *end = s + ra2_wcscspn(s, delim);
	if (*end) {
		*end = 0;
		next = end + 1;
	} else {
		next = NULL;
	}
	return s;
}

extern "C" wchar_t *ra2_wcsupr(wchar_t *s)
{
	for (wchar_t *p = s; *p; ++p) *p = (wchar_t)Wide_Upper(*p);
	return s;
}

extern "C" wchar_t *ra2_wcslwr(wchar_t *s)
{
	for (wchar_t *p = s; *p; ++p) *p = (wchar_t)Wide_Lower(*p);
	return s;
}

extern "C" wchar_t *ra2_wcsdup(const wchar_t *s)
{
	size_t n = (Wide_Length(s) + 1) * sizeof(wchar_t);
	wchar_t *d = (wchar_t *)malloc(n);
	if (d) memcpy(d, s, n);
	return d;
}

extern "C" wchar_t *ra2_wcsrev(wchar_t *s)
{
	size_t n = Wide_Length(s);
	for (size_t i = 0; i < n / 2; ++i) {
		wchar_t t = s[i];
		s[i] = s[n - 1 - i];
		s[n - 1 - i] = t;
	}
	return s;
}

extern "C" wchar_t *ra2_wcsset(wchar_t *s, wchar_t c)
{
	for (wchar_t *p = s; *p; ++p) *p = c;
	return s;
}

extern "C" long ra2_wcstol(const wchar_t *s, wchar_t **end, int base)
{
	Narrow_Prefix n(s);
	char *e;
	long v = strtol(n.c_str(), &e, base);
	if (end) *end = (wchar_t *)(s + (e - n.c_str()));
	return v;
}

extern "C" unsigned long ra2_wcstoul(const wchar_t *s, wchar_t **end, int base)
{
	Narrow_Prefix n(s);
	char *e;
	unsigned long v = strtoul(n.c_str(), &e, base);
	if (end) *end = (wchar_t *)(s + (e - n.c_str()));
	return v;
}

extern "C" double ra2_wcstod(const wchar_t *s, wchar_t **end)
{
	Narrow_Prefix n(s);
	char *e;
	double v = strtod(n.c_str(), &e);
	if (end) *end = (wchar_t *)(s + (e - n.c_str()));
	return v;
}

extern "C" int ra2_wtoi(const wchar_t *s) { return (int)ra2_wcstol(s, NULL, 10); }
extern "C" long ra2_wtol(const wchar_t *s) { return ra2_wcstol(s, NULL, 10); }
extern "C" double ra2_wtof(const wchar_t *s) { return ra2_wcstod(s, NULL); }

extern "C" wchar_t *ra2_itow(int value, wchar_t *buf, int radix)
{
	char tmp[72];
	itoa(value, tmp, radix);
	for (int i = 0;; ++i) {
		buf[i] = (unsigned char)tmp[i];
		if (tmp[i] == 0) break;
	}
	return buf;
}

extern "C" wchar_t *ra2_ltow(long value, wchar_t *buf, int radix) { return ra2_itow((int)value, buf, radix); }

extern "C" wchar_t *ra2_ultow(unsigned long value, wchar_t *buf, int radix)
{
	char tmp[72];
	ultoa(value, tmp, radix);
	for (int i = 0;; ++i) {
		buf[i] = (unsigned char)tmp[i];
		if (tmp[i] == 0) break;
	}
	return buf;
}

/* Narrows both strings and scans them with vsscanf; %s, %c and %[ store narrow text. */
extern "C" int ra2_swscanf(const wchar_t *buf, const wchar_t *fmt, ...)
{
	size_t nb = Wide_Length(buf), nf = Wide_Length(fmt);
	char *b = (char *)malloc(nb + 1);
	char *f = (char *)malloc(nf + 1);
	for (size_t i = 0; i <= nb; ++i) b[i] = (char)(buf[i] < 0x100 ? buf[i] : '?');
	for (size_t i = 0; i <= nf; ++i) f[i] = (char)(fmt[i] < 0x100 ? fmt[i] : '?');
	va_list a;
	va_start(a, fmt);
	int r = vsscanf(b, f, a);
	va_end(a);
	free(b);
	free(f);
	return r;
}

/* The "C" locale's conversions: code units below 256 map to the byte of the same value. */
extern "C" size_t ra2_wcstombs(char *d, const wchar_t *s, size_t n)
{
	size_t i = 0;
	for (; s[i]; ++i) {
		if (s[i] > 0xFF) return (size_t)-1;
		if (d) {
			if (i >= n) return n;
			d[i] = (char)s[i];
		}
	}
	if (d && i < n) d[i] = '\0';
	return i;
}

extern "C" size_t ra2_mbstowcs(wchar_t *d, const char *s, size_t n)
{
	size_t i = 0;
	for (; s[i]; ++i) {
		if (d) {
			if (i >= n) return n;
			d[i] = (unsigned char)s[i];
		}
	}
	if (d && i < n) d[i] = 0;
	return i;
}

extern "C" int ra2_mbtowc(wchar_t *d, const char *s, size_t n)
{
	if (s == NULL) return 0;
	if (n == 0) return -1;
	if (d) *d = (unsigned char)*s;
	return *s ? 1 : 0;
}

extern "C" int ra2_wctomb(char *d, wchar_t c)
{
	if (d == NULL) return 0;
	if (c > 0xFF) return -1;
	*d = (char)c;
	return 1;
}

extern "C" int ra2_putws(const wchar_t *s)
{
	for (; *s; ++s) {
		char c;
		if (ra2_wctomb(&c, *s) == 1) fputc(c, stdout);
		else fputc('?', stdout);
	}
	fputc('\n', stdout);
	return 0;
}

extern "C" wchar_t *ra2_wmemcpy(wchar_t *d, const wchar_t *s, size_t n) { return (wchar_t *)memcpy(d, s, n * sizeof(wchar_t)); }
extern "C" wchar_t *ra2_wmemmove(wchar_t *d, const wchar_t *s, size_t n) { return (wchar_t *)memmove(d, s, n * sizeof(wchar_t)); }

extern "C" wchar_t *ra2_wmemset(wchar_t *d, wchar_t c, size_t n)
{
	for (size_t i = 0; i < n; ++i) d[i] = c;
	return d;
}

extern "C" int ra2_wmemcmp(const wchar_t *a, const wchar_t *b, size_t n)
{
	for (size_t i = 0; i < n; ++i) {
		if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
	}
	return 0;
}

extern "C" wchar_t *ra2_wmemchr(const wchar_t *s, wchar_t c, size_t n)
{
	for (size_t i = 0; i < n; ++i) {
		if (s[i] == c) return (wchar_t *)(s + i);
	}
	return NULL;
}

/* Low-level file I/O */

extern "C" int ra2_open(const char *path, int flags, ...)
{
	int mode = 0;
	if (flags & O_CREAT) {
		va_list a;
		va_start(a, flags);
		mode = va_arg(a, int);
		va_end(a);
	}
	char resolved[PATH_MAX];
	ra2_resolve_path(path, resolved, sizeof(resolved));
	/* Microsoft's _S_IREAD and _S_IWRITE grant the owner only; others get read as on Windows. */
	if (flags & O_CREAT) mode = (mode & (S_IRUSR | S_IWUSR)) | S_IRUSR | S_IRGRP | S_IROTH;
	return ::open(resolved, flags, mode);
}

extern "C" int ra2_access(const char *path, int mode)
{
	char resolved[PATH_MAX];
	ra2_resolve_path(path, resolved, sizeof(resolved));
	/* Mode 6 is read and write; Windows has no execute check, so bit 0 is ignored. */
	return ::access(resolved, mode & (R_OK | W_OK));
}

extern "C" int ra2_unlink(const char *path)
{
	char resolved[PATH_MAX];
	ra2_resolve_path(path, resolved, sizeof(resolved));
	return ::unlink(resolved);
}

extern "C" int32_t filelength(int fd)
{
	struct stat st;
	if (fstat(fd, &st) != 0) return -1;
	return (long)st.st_size;
}

extern "C" int32_t ra2_tell(int fd)
{
	return (long)lseek(fd, 0, SEEK_CUR);
}

extern "C" int ra2_chsize(int fd, int32_t size)
{
	return ftruncate(fd, size);
}

extern "C" int ra2_setmode(int fd, int mode)
{
	(void)fd;
	(void)mode;
	return O_BINARY;
}

extern "C" int ra2_eof(int fd)
{
	off_t cur = lseek(fd, 0, SEEK_CUR);
	struct stat st;
	if (cur < 0 || fstat(fd, &st) != 0) return -1;
	return cur >= st.st_size ? 1 : 0;
}

namespace {

struct FindState {
	char dir[PATH_MAX];
	char pattern[MAX_PATH];
	DIR *handle;
};

bool Wild_Match(const char *pattern, const char *name)
{
	if (strcmp(pattern, "*.*") == 0 || strcmp(pattern, "*") == 0) return true;
	return fnmatch(pattern, name, FNM_CASEFOLD | FNM_NOESCAPE) == 0;
}

bool Find_Next(FindState *st, struct _finddata_t *data)
{
	while (struct dirent *e = readdir(st->handle)) {
		if (!Wild_Match(st->pattern, e->d_name)) continue;
		char full[PATH_MAX];
		snprintf(full, sizeof(full), "%s/%s", st->dir, e->d_name);
		struct stat s;
		if (stat(full, &s) != 0) continue;
		data->attrib = S_ISDIR(s.st_mode) ? _A_SUBDIR : _A_ARCH;
		if (!(s.st_mode & S_IWUSR)) data->attrib |= _A_RDONLY;
		if (e->d_name[0] == '.' && strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) data->attrib |= _A_HIDDEN;
		data->time_create = s.st_birthtime;
		data->time_access = s.st_atime;
		data->time_write = s.st_mtime;
		data->size = (unsigned long)s.st_size;
		snprintf(data->name, sizeof(data->name), "%s", e->d_name);
		return true;
	}
	return false;
}

}

extern "C" void ra2_split_find_spec(const char *spec, char *dir, size_t dsize, char *pattern, size_t psize)
{
	char s[PATH_MAX];
	snprintf(s, sizeof(s), "%s", spec ? spec : "");
	char *base = s;
	if (isalpha((unsigned char)base[0]) && base[1] == ':') base += 2;
	for (char *q = base; *q; ++q) {
		if (*q == '\\') *q = '/';
	}
	char *slash = strrchr(base, '/');
	if (slash == NULL) {
		snprintf(dir, dsize, ".");
		snprintf(pattern, psize, "%s", base);
	} else {
		snprintf(pattern, psize, "%s", slash + 1);
		if (slash == base) slash[1] = '\0';
		else slash[0] = '\0';
		snprintf(dir, dsize, "%s", base);
	}
	if (pattern[0] == '\0') snprintf(pattern, psize, "*");
}

extern "C" intptr_t _findfirst(const char *spec, struct _finddata_t *data)
{
	char dir[PATH_MAX];
	FindState *st = new FindState;
	ra2_split_find_spec(spec, dir, sizeof(dir), st->pattern, sizeof(st->pattern));
	ra2_resolve_path(dir, st->dir, sizeof(st->dir));
	st->handle = opendir(st->dir);
	if (st->handle == NULL || !Find_Next(st, data)) {
		if (st->handle) closedir(st->handle);
		delete st;
		errno = ENOENT;
		return -1;
	}
	return (intptr_t)st;
}

extern "C" int _findnext(intptr_t handle, struct _finddata_t *data)
{
	if (handle == -1 || handle == 0) return -1;
	FindState *st = (FindState *)handle;
	if (!Find_Next(st, data)) {
		errno = ENOENT;
		return -1;
	}
	return 0;
}

extern "C" int _findclose(intptr_t handle)
{
	if (handle == -1 || handle == 0) return -1;
	FindState *st = (FindState *)handle;
	closedir(st->handle);
	delete st;
	return 0;
}

/* Directories and drives */

extern "C" int ra2_mkdir(const char *path)
{
	char resolved[PATH_MAX];
	ra2_resolve_path(path, resolved, sizeof(resolved));
	return ::mkdir(resolved, 0755);
}

extern "C" int ra2_rmdir(const char *path)
{
	char resolved[PATH_MAX];
	ra2_resolve_path(path, resolved, sizeof(resolved));
	return ::rmdir(resolved);
}

extern "C" int ra2_chdir(const char *path)
{
	char resolved[PATH_MAX];
	ra2_resolve_path(path, resolved, sizeof(resolved));
	return ::chdir(resolved);
}

extern "C" char *ra2_getcwd(char *buf, int size)
{
	if (buf == NULL) return ::getcwd(NULL, size > 0 ? (size_t)size : 0);
	return ::getcwd(buf, (size_t)size);
}

/* Drive 3 (C:) is the only drive; its root is the filesystem root. */
extern "C" int _getdrive(void) { return 3; }

extern "C" int _chdrive(int drive) { return drive == 3 ? 0 : -1; }

extern "C" char *_getdcwd(int drive, char *buf, int size)
{
	if (drive != 0 && drive != 3) {
		errno = EACCES;
		return NULL;
	}
	return ra2_getcwd(buf, size);
}

extern "C" void _dos_getdrive(unsigned *drive)
{
	if (drive) *drive = 3;
}

extern "C" void _dos_setdrive(unsigned drive, unsigned *count)
{
	(void)drive;
	if (count) *count = 26;
}

extern "C" unsigned _dos_getdiskfree(unsigned drive, struct _diskfree_t *info)
{
	if (drive != 0 && drive != 3) return 15;
	struct statfs st;
	if (statfs(".", &st) != 0) return 15;
	unsigned long long bsize = st.f_bsize ? st.f_bsize : 4096;
	unsigned long long total = (unsigned long long)st.f_blocks;
	unsigned long long avail = (unsigned long long)st.f_bavail;
	if (total > 0xFFFFFFFFULL) total = 0xFFFFFFFFULL;
	if (avail > 0xFFFFFFFFULL) avail = 0xFFFFFFFFULL;
	info->bytes_per_sector = 512;
	info->sectors_per_cluster = (unsigned)(bsize / 512 ? bsize / 512 : 1);
	info->total_clusters = (unsigned)total;
	info->avail_clusters = (unsigned)avail;
	return 0;
}

/* Console */

namespace {
int Pushed_Char = -1;

int Read_Raw(bool echo)
{
	if (Pushed_Char >= 0) {
		int c = Pushed_Char;
		Pushed_Char = -1;
		return c;
	}
	struct termios old, raw;
	bool tty = tcgetattr(STDIN_FILENO, &old) == 0;
	if (tty) {
		raw = old;
		raw.c_lflag &= ~(ICANON | (echo ? 0 : ECHO));
		tcsetattr(STDIN_FILENO, TCSANOW, &raw);
	}
	unsigned char c = 0;
	ssize_t n = read(STDIN_FILENO, &c, 1);
	if (tty) tcsetattr(STDIN_FILENO, TCSANOW, &old);
	return n == 1 ? c : EOF;
}
}

extern "C" int kbhit(void)
{
	if (Pushed_Char >= 0) return 1;
	fd_set set;
	FD_ZERO(&set);
	FD_SET(STDIN_FILENO, &set);
	struct timeval tv = {0, 0};
	return select(STDIN_FILENO + 1, &set, NULL, NULL, &tv) > 0 ? 1 : 0;
}

extern "C" int getch(void) { return Read_Raw(false); }
extern "C" int getche(void) { return Read_Raw(true); }

extern "C" int ungetch(int c)
{
	if (Pushed_Char >= 0) return EOF;
	Pushed_Char = c & 0xFF;
	return Pushed_Char;
}

extern "C" int putch(int c)
{
	fputc(c, stdout);
	fflush(stdout);
	return c & 0xFF;
}

extern "C" int cprintf(const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	int r = ra2_vfprintf(stdout, fmt, a);
	va_end(a);
	fflush(stdout);
	return r;
}

extern "C" int cputs(const char *s)
{
	fputs(s, stdout);
	fflush(stdout);
	return 0;
}

/* Multibyte strings in a single-byte code page */

extern "C" unsigned int _mbsnccnt(const unsigned char *s, unsigned int count)
{
	unsigned int n = 0;
	while (n < count && s[n]) ++n;
	return n;
}

extern "C" unsigned int _mbsnbcnt(const unsigned char *s, unsigned int count)
{
	return _mbsnccnt(s, count);
}

extern "C" unsigned char *_mbsinc(const unsigned char *s) { return (unsigned char *)(s + 1); }

extern "C" unsigned char *_mbsdec(const unsigned char *start, const unsigned char *s)
{
	return s > start ? (unsigned char *)(s - 1) : NULL;
}

extern "C" size_t _mbslen(const unsigned char *s) { return strlen((const char *)s); }
extern "C" unsigned char *_mbschr(const unsigned char *s, unsigned int c) { return (unsigned char *)strchr((const char *)s, (int)c); }
extern "C" unsigned char *_mbsrchr(const unsigned char *s, unsigned int c) { return (unsigned char *)strrchr((const char *)s, (int)c); }
extern "C" unsigned char *_mbsstr(const unsigned char *s, const unsigned char *sub) { return (unsigned char *)strstr((const char *)s, (const char *)sub); }
extern "C" int _mbscmp(const unsigned char *a, const unsigned char *b) { return strcmp((const char *)a, (const char *)b); }
extern "C" int _mbsicmp(const unsigned char *a, const unsigned char *b) { return strcasecmp((const char *)a, (const char *)b); }
extern "C" int _mbsnicmp(const unsigned char *a, const unsigned char *b, size_t n) { return strncasecmp((const char *)a, (const char *)b, n); }
extern "C" unsigned char *_mbscpy(unsigned char *d, const unsigned char *s) { return (unsigned char *)strcpy((char *)d, (const char *)s); }
extern "C" unsigned char *_mbsncpy(unsigned char *d, const unsigned char *s, size_t n) { return (unsigned char *)strncpy((char *)d, (const char *)s, n); }
extern "C" int _ismbblead(unsigned int c) { (void)c; return 0; }
extern "C" int _ismbbtrail(unsigned int c) { (void)c; return 0; }

/* Debug reporting and the new handler */

extern "C" int _CrtDbgReport(int type, const char *file, int line, const char *module, const char *fmt, ...)
{
	(void)module;
	fprintf(stderr, "%s(%d) : %s: ", file ? file : "?", line, type == _CRT_ASSERT ? "assert" : (type == _CRT_ERROR ? "error" : "warning"));
	if (fmt) {
		va_list a;
		va_start(a, fmt);
		ra2_vfprintf(stderr, fmt, a);
		va_end(a);
	}
	fputc('\n', stderr);
	return 0;
}

namespace {
_PNH New_Handler;
int New_Mode;

/* A zero from the handler removes it, so the failed allocation then reports bad_alloc. */
void Run_New_Handler(void)
{
	if (New_Handler == NULL || New_Handler(0) == 0) std::set_new_handler(NULL);
}
}

_PNH _set_new_handler(_PNH handler)
{
	_PNH old = New_Handler;
	New_Handler = handler;
	std::set_new_handler(handler ? Run_New_Handler : NULL);
	return old;
}

_PNH _query_new_handler(void) { return New_Handler; }

int _set_new_mode(int mode)
{
	int old = New_Mode;
	New_Mode = mode;
	return old;
}

int _query_new_mode(void) { return New_Mode; }

/* Global operator new */

// Allocations come back zero-filled, as fresh Windows heap pages do, so members a constructor
// leaves unset never hold another object's stale data.
static void *Zeroed_New_Nothrow(size_t size) noexcept
{
	if (size == 0) size = 1;
	for (;;) {
		void *p = calloc(1, size);
		if (p != NULL) return p;
		std::new_handler handler = std::get_new_handler();
		if (handler == NULL) return NULL;
		handler();
	}
}

static void *Zeroed_New(size_t size)
{
	void *p = Zeroed_New_Nothrow(size);
	if (p == NULL) abort();
	return p;
}

void *operator new(size_t size) { return Zeroed_New(size); }
void *operator new[](size_t size) { return Zeroed_New(size); }
void *operator new(size_t size, const std::nothrow_t &) noexcept { return Zeroed_New_Nothrow(size); }
void *operator new[](size_t size, const std::nothrow_t &) noexcept { return Zeroed_New_Nothrow(size); }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
void operator delete[](void *p, size_t) noexcept { free(p); }
void operator delete(void *p, const std::nothrow_t &) noexcept { free(p); }
void operator delete[](void *p, const std::nothrow_t &) noexcept { free(p); }
