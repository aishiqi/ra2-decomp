// SPDX-License-Identifier: MIT
// advapi32: a registry kept in memory and saved, after every change, to registry.reg in the
// per-user data folder; and the user name.
#include <windows.h>
#include <pthread.h>
#include <pwd.h>
#include <unistd.h>

namespace {

struct RegValue {
	char *name;
	DWORD type;
	BYTE *data;
	DWORD size;
	RegValue *next;
};

struct RegKey {
	char *name;
	RegKey *parent;
	RegKey *children;
	RegKey *next;
	RegValue *values;
};

const DWORD KEY_MAGIC = 0x52454B59;

struct KeyHandle {
	DWORD magic;
	RegKey *key;
};

const char *const Root_Names[7] = {
	"HKEY_CLASSES_ROOT", "HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE", "HKEY_USERS",
	"HKEY_PERFORMANCE_DATA", "HKEY_CURRENT_CONFIG", "HKEY_DYN_DATA",
};
RegKey Roots[7];
bool Loaded;
pthread_mutex_t Reg_Lock = PTHREAD_MUTEX_INITIALIZER;

char *Dup(const char *s, size_t n)
{
	char *d = (char *)malloc(n + 1);
	memcpy(d, s, n);
	d[n] = '\0';
	return d;
}

RegKey *Child(RegKey *parent, const char *name, size_t len, bool create, bool *created)
{
	RegKey *last = NULL;
	for (RegKey *k = parent->children; k; k = k->next) {
		if (strlen(k->name) == len && strncasecmp(k->name, name, len) == 0) return k;
		last = k;
	}
	if (!create) return NULL;
	RegKey *k = (RegKey *)calloc(1, sizeof(RegKey));
	k->name = Dup(name, len);
	k->parent = parent;
	if (last) last->next = k;
	else parent->children = k;
	if (created) *created = true;
	return k;
}

/* Walks a backslash-separated path below BASE; returns NULL if a component is missing. */
RegKey *Walk(RegKey *base, const char *path, bool create, bool *created)
{
	if (created) *created = false;
	RegKey *k = base;
	const char *p = path ? path : "";
	while (*p && k) {
		while (*p == '\\') ++p;
		if (!*p) break;
		const char *end = strchr(p, '\\');
		size_t len = end ? (size_t)(end - p) : strlen(p);
		k = Child(k, p, len, create, created);
		p += len;
	}
	return k;
}

RegValue *Find_Value(RegKey *k, const char *name)
{
	const char *n = name ? name : "";
	for (RegValue *v = k->values; v; v = v->next) {
		if (strcasecmp(v->name, n) == 0) return v;
	}
	return NULL;
}

void Set_Value(RegKey *k, const char *name, DWORD type, const BYTE *data, DWORD size)
{
	RegValue *v = Find_Value(k, name);
	if (v == NULL) {
		v = (RegValue *)calloc(1, sizeof(RegValue));
		v->name = Dup(name ? name : "", strlen(name ? name : ""));
		RegValue **tail = &k->values;
		while (*tail) tail = &(*tail)->next;
		*tail = v;
	}
	free(v->data);
	v->type = type;
	v->size = size;
	v->data = (BYTE *)malloc(size ? size : 1);
	if (size && data) memcpy(v->data, data, size);
}

const char *Store_Path(void)
{
	static char path[PATH_MAX];
	if (path[0] == '\0') snprintf(path, sizeof(path), "%s/registry.reg", ra2_data_folder(NULL));
	return path;
}

void Write_Key(FILE *f, RegKey *k, const char *path)
{
	if (k->values || !k->children) {
		fprintf(f, "[%s]\n", path);
		for (RegValue *v = k->values; v; v = v->next) {
			if (v->name[0] == '\0') {
				fputc('@', f);
			} else {
				fputc('"', f);
				for (const char *c = v->name; *c; ++c) {
					if (*c == '"' || *c == '\\') fputc('\\', f);
					fputc(*c, f);
				}
				fputc('"', f);
			}
			fprintf(f, "=%u:", (unsigned)v->type);
			for (DWORD i = 0; i < v->size; ++i) fprintf(f, "%02x", v->data[i]);
			fputc('\n', f);
		}
	}
	for (RegKey *c = k->children; c; c = c->next) {
		size_t n = strlen(path) + strlen(c->name) + 2;
		char *sub = (char *)malloc(n);
		snprintf(sub, n, "%s\\%s", path, c->name);
		Write_Key(f, c, sub);
		free(sub);
	}
}

/* Writes a new file and renames it over the old one, so a crash never leaves half a store. */
void Save(void)
{
	char tmp[PATH_MAX + 8];
	snprintf(tmp, sizeof(tmp), "%s.new", Store_Path());
	FILE *f = ::fopen(tmp, "wb");
	if (f == NULL) return;
	for (int i = 0; i < 7; ++i) {
		if (Roots[i].children || Roots[i].values) Write_Key(f, &Roots[i], Root_Names[i]);
	}
	if (fclose(f) == 0) rename(tmp, Store_Path());
}

int Hex(int c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

void Load(void)
{
	if (Loaded) return;
	Loaded = true;
	for (int i = 0; i < 7; ++i) Roots[i].name = (char *)Root_Names[i];
	FILE *f = ::fopen(Store_Path(), "rb");
	if (f == NULL) return;
	char *line = NULL;
	size_t cap = 0;
	ssize_t len;
	RegKey *current = NULL;
	while ((len = getline(&line, &cap, f)) > 0) {
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
		if (line[0] == '[') {
			char *end = strrchr(line, ']');
			if (end) *end = '\0';
			char *path = line + 1;
			char *slash = strchr(path, '\\');
			if (slash) *slash = '\0';
			current = NULL;
			for (int i = 0; i < 7; ++i) {
				if (strcasecmp(path, Root_Names[i]) == 0) current = Walk(&Roots[i], slash ? slash + 1 : "", true, NULL);
			}
			continue;
		}
		if (current == NULL || (line[0] != '"' && line[0] != '@')) continue;
		char name[1024];
		size_t n = 0;
		char *p = line;
		if (*p == '@') {
			++p;
		} else {
			for (++p; *p && *p != '"' && n < sizeof(name) - 1; ++p) {
				if (*p == '\\' && p[1]) ++p;
				name[n++] = *p;
			}
			if (*p == '"') ++p;
		}
		name[n] = '\0';
		if (*p++ != '=') continue;
		DWORD type = (DWORD)strtoul(p, &p, 10);
		if (*p++ != ':') continue;
		size_t hex = strlen(p) / 2;
		BYTE *data = (BYTE *)malloc(hex ? hex : 1);
		for (size_t i = 0; i < hex; ++i) data[i] = (BYTE)(Hex(p[2 * i]) << 4 | Hex(p[2 * i + 1]));
		Set_Value(current, name, type, data, (DWORD)hex);
		free(data);
	}
	free(line);
	fclose(f);
}

/* Called with Reg_Lock held. */
RegKey *Key_From(HKEY h)
{
	Load();
	LONG_PTR v = (LONG_PTR)h;
	for (int i = 0; i < 7; ++i) {
		if (v == (LONG_PTR)(LONG)(0x80000000u + (unsigned)i)) return &Roots[i];
	}
	if (h == NULL) return NULL;
	KeyHandle *k = (KeyHandle *)h;
	return k->magic == KEY_MAGIC ? k->key : NULL;
}

HKEY New_Handle(RegKey *k)
{
	KeyHandle *h = (KeyHandle *)malloc(sizeof(KeyHandle));
	h->magic = KEY_MAGIC;
	h->key = k;
	return (HKEY)h;
}

bool Is_Live(RegKey *k)
{
	while (k->parent) {
		bool found = false;
		for (RegKey *c = k->parent->children; c; c = c->next) {
			if (c == k) found = true;
		}
		if (!found) return false;
		k = k->parent;
	}
	return true;
}

}

extern "C" LONG RegOpenKeyExA(HKEY hkey, LPCSTR sub, DWORD options, REGSAM sam, PHKEY result)
{
	(void)options;
	(void)sam;
	if (result == NULL) return ERROR_INVALID_PARAMETER;
	*result = NULL;
	pthread_mutex_lock(&Reg_Lock);
	RegKey *base = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (base != NULL) {
		RegKey *k = Walk(base, sub, false, NULL);
		if (k == NULL) {
			r = ERROR_FILE_NOT_FOUND;
		} else {
			*result = New_Handle(k);
			r = ERROR_SUCCESS;
		}
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" LONG RegOpenKeyA(HKEY hkey, LPCSTR sub, PHKEY result) { return RegOpenKeyExA(hkey, sub, 0, KEY_ALL_ACCESS, result); }

extern "C" LONG RegCreateKeyExA(HKEY hkey, LPCSTR sub, DWORD reserved, LPSTR cls, DWORD options, REGSAM sam, LPSECURITY_ATTRIBUTES sa, PHKEY result, LPDWORD disposition)
{
	(void)reserved;
	(void)cls;
	(void)options;
	(void)sam;
	(void)sa;
	if (result == NULL) return ERROR_INVALID_PARAMETER;
	*result = NULL;
	pthread_mutex_lock(&Reg_Lock);
	RegKey *base = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (base != NULL) {
		bool created = false;
		RegKey *k = Walk(base, sub, true, &created);
		*result = New_Handle(k);
		if (disposition) *disposition = created ? REG_CREATED_NEW_KEY : REG_OPENED_EXISTING_KEY;
		if (created) Save();
		r = ERROR_SUCCESS;
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" LONG RegCreateKeyA(HKEY hkey, LPCSTR sub, PHKEY result)
{
	return RegCreateKeyExA(hkey, sub, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, result, NULL);
}

extern "C" LONG RegCloseKey(HKEY hkey)
{
	LONG_PTR v = (LONG_PTR)hkey;
	if (v >= (LONG_PTR)(LONG)0x80000000u && v <= (LONG_PTR)(LONG)0x80000006u) return ERROR_SUCCESS;
	KeyHandle *h = (KeyHandle *)hkey;
	if (h == NULL || h->magic != KEY_MAGIC) return ERROR_INVALID_HANDLE;
	h->magic = 0;
	free(h);
	return ERROR_SUCCESS;
}

extern "C" LONG RegFlushKey(HKEY hkey)
{
	pthread_mutex_lock(&Reg_Lock);
	LONG r = Key_From(hkey) ? ERROR_SUCCESS : ERROR_INVALID_HANDLE;
	if (r == ERROR_SUCCESS) Save();
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

/* A key with subkeys cannot be deleted, as on Windows NT. Open handles to it stay valid. */
extern "C" LONG RegDeleteKeyA(HKEY hkey, LPCSTR sub)
{
	pthread_mutex_lock(&Reg_Lock);
	RegKey *base = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (base != NULL) {
		RegKey *k = Walk(base, sub, false, NULL);
		if (k == NULL || k->parent == NULL) {
			r = k == NULL ? ERROR_FILE_NOT_FOUND : ERROR_ACCESS_DENIED;
		} else if (k->children) {
			r = ERROR_ACCESS_DENIED;
		} else {
			for (RegKey **p = &k->parent->children; *p; p = &(*p)->next) {
				if (*p == k) {
					*p = k->next;
					break;
				}
			}
			k->next = NULL;
			Save();
			r = ERROR_SUCCESS;
		}
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" LONG RegDeleteValueA(HKEY hkey, LPCSTR name)
{
	pthread_mutex_lock(&Reg_Lock);
	RegKey *k = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (k != NULL) {
		r = ERROR_FILE_NOT_FOUND;
		for (RegValue **p = &k->values; *p; p = &(*p)->next) {
			if (strcasecmp((*p)->name, name ? name : "") == 0) {
				RegValue *v = *p;
				*p = v->next;
				free(v->name);
				free(v->data);
				free(v);
				if (Is_Live(k)) Save();
				r = ERROR_SUCCESS;
				break;
			}
		}
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" LONG RegQueryValueExA(HKEY hkey, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
	(void)reserved;
	if (data != NULL && size == NULL) return ERROR_INVALID_PARAMETER;
	pthread_mutex_lock(&Reg_Lock);
	RegKey *k = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (k != NULL) {
		RegValue *v = Find_Value(k, name);
		if (v == NULL) {
			r = ERROR_FILE_NOT_FOUND;
		} else {
			if (type) *type = v->type;
			if (data != NULL && *size < v->size) {
				r = ERROR_MORE_DATA;
			} else {
				if (data != NULL) memcpy(data, v->data, v->size);
				r = ERROR_SUCCESS;
			}
			if (size) *size = v->size;
		}
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" LONG RegQueryValueA(HKEY hkey, LPCSTR sub, LPSTR data, PLONG size)
{
	HKEY k;
	LONG r = RegOpenKeyExA(hkey, sub, 0, KEY_READ, &k);
	if (r != ERROR_SUCCESS) return r;
	DWORD type, n = size ? (DWORD)*size : 0;
	r = RegQueryValueExA(k, NULL, NULL, &type, (LPBYTE)data, size ? &n : NULL);
	if (r == ERROR_FILE_NOT_FOUND) {
		if (data && size && *size > 0) data[0] = '\0';
		n = 1;
		r = ERROR_SUCCESS;
	}
	if (size) *size = (LONG)n;
	RegCloseKey(k);
	return r;
}

extern "C" LONG RegSetValueExA(HKEY hkey, LPCSTR name, DWORD reserved, DWORD type, const BYTE *data, DWORD size)
{
	(void)reserved;
	pthread_mutex_lock(&Reg_Lock);
	RegKey *k = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (k != NULL) {
		Set_Value(k, name, type, data, size);
		if (Is_Live(k)) Save();
		r = ERROR_SUCCESS;
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" LONG RegSetValueA(HKEY hkey, LPCSTR sub, DWORD type, LPCSTR data, DWORD size)
{
	(void)size;
	if (type != REG_SZ || data == NULL) return ERROR_INVALID_PARAMETER;
	HKEY k;
	LONG r = RegCreateKeyA(hkey, sub, &k);
	if (r != ERROR_SUCCESS) return r;
	r = RegSetValueExA(k, NULL, 0, REG_SZ, (const BYTE *)data, (DWORD)strlen(data) + 1);
	RegCloseKey(k);
	return r;
}

extern "C" LONG RegEnumKeyExA(HKEY hkey, DWORD index, LPSTR name, LPDWORD name_len, LPDWORD reserved, LPSTR cls, LPDWORD cls_len, PFILETIME written)
{
	(void)reserved;
	pthread_mutex_lock(&Reg_Lock);
	RegKey *k = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (k != NULL) {
		RegKey *c = k->children;
		for (DWORD i = 0; c && i < index; ++i) c = c->next;
		if (c == NULL) {
			r = ERROR_NO_MORE_ITEMS;
		} else {
			DWORD n = (DWORD)strlen(c->name);
			if (name == NULL || name_len == NULL || *name_len <= n) {
				r = ERROR_MORE_DATA;
			} else {
				memcpy(name, c->name, n + 1);
				*name_len = n;
				if (cls && cls_len && *cls_len) cls[0] = '\0';
				if (cls_len) *cls_len = 0;
				if (written) memset(written, 0, sizeof(*written));
				r = ERROR_SUCCESS;
			}
		}
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" LONG RegEnumKeyA(HKEY hkey, DWORD index, LPSTR name, DWORD name_len)
{
	return RegEnumKeyExA(hkey, index, name, &name_len, NULL, NULL, NULL, NULL);
}

extern "C" LONG RegEnumValueA(HKEY hkey, DWORD index, LPSTR name, LPDWORD name_len, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
	(void)reserved;
	pthread_mutex_lock(&Reg_Lock);
	RegKey *k = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (k != NULL) {
		RegValue *v = k->values;
		for (DWORD i = 0; v && i < index; ++i) v = v->next;
		if (v == NULL) {
			r = ERROR_NO_MORE_ITEMS;
		} else {
			DWORD n = (DWORD)strlen(v->name);
			if (name == NULL || name_len == NULL || *name_len <= n) {
				r = ERROR_MORE_DATA;
			} else {
				memcpy(name, v->name, n + 1);
				*name_len = n;
				if (type) *type = v->type;
				r = ERROR_SUCCESS;
				if (data != NULL && (size == NULL || *size < v->size)) r = ERROR_MORE_DATA;
				else if (data != NULL) memcpy(data, v->data, v->size);
				if (size) *size = v->size;
			}
		}
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" LONG RegQueryInfoKeyA(HKEY hkey, LPSTR cls, LPDWORD cls_len, LPDWORD reserved, LPDWORD subkeys, LPDWORD max_subkey, LPDWORD max_class, LPDWORD values, LPDWORD max_value_name, LPDWORD max_value, LPDWORD security, PFILETIME written)
{
	(void)reserved;
	pthread_mutex_lock(&Reg_Lock);
	RegKey *k = Key_From(hkey);
	LONG r = ERROR_INVALID_HANDLE;
	if (k != NULL) {
		DWORD nk = 0, mk = 0, nv = 0, mvn = 0, mv = 0;
		for (RegKey *c = k->children; c; c = c->next) {
			++nk;
			if (strlen(c->name) > mk) mk = (DWORD)strlen(c->name);
		}
		for (RegValue *v = k->values; v; v = v->next) {
			++nv;
			if (strlen(v->name) > mvn) mvn = (DWORD)strlen(v->name);
			if (v->size > mv) mv = v->size;
		}
		if (cls && cls_len && *cls_len) cls[0] = '\0';
		if (cls_len) *cls_len = 0;
		if (subkeys) *subkeys = nk;
		if (max_subkey) *max_subkey = mk;
		if (max_class) *max_class = 0;
		if (values) *values = nv;
		if (max_value_name) *max_value_name = mvn;
		if (max_value) *max_value = mv;
		if (security) *security = 0;
		if (written) memset(written, 0, sizeof(*written));
		r = ERROR_SUCCESS;
	}
	pthread_mutex_unlock(&Reg_Lock);
	return r;
}

extern "C" BOOL GetUserNameA(LPSTR buffer, LPDWORD size)
{
	struct passwd *pw = getpwuid(getuid());
	const char *name = pw && pw->pw_name ? pw->pw_name : "Player";
	DWORD n = (DWORD)strlen(name) + 1;
	if (size == NULL) {
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (buffer == NULL || *size < n) {
		*size = n;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(buffer, name, n);
	*size = n;
	return TRUE;
}
