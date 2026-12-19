/* SPDX-License-Identifier: MIT */
/* copyres SRC DST: copies the cursor and icon resources of SRC into DST. */
#include <windows.h>
#include <stdio.h>

static HANDLE update;
static int copied;

static BOOL CALLBACK Lang(HMODULE m, LPCSTR type, LPCSTR name, WORD lang, LONG p)
{
	HRSRC r = FindResourceExA(m, type, name, lang);
	DWORD size = SizeofResource(m, r);
	void *data = LockResource(LoadResource(m, r));
	if (UpdateResourceA(update, type, name, lang, data, size)) copied++;
	else printf("UpdateResource failed %lu\n", GetLastError());
	return TRUE;
}

static BOOL CALLBACK Name(HMODULE m, LPCSTR type, LPSTR name, LONG p)
{
	return EnumResourceLanguagesA(m, type, name, Lang, 0);
}

int main(int argc, char **argv)
{
	static const int types[] = {1, 3, 12, 14};
	HMODULE src;
	int i;
	if (argc != 3) { printf("usage: copyres SRC DST\n"); return 2; }
	src = LoadLibraryExA(argv[1], NULL, LOAD_LIBRARY_AS_DATAFILE);
	if (!src) { printf("cannot load %s: %lu\n", argv[1], GetLastError()); return 1; }
	update = BeginUpdateResourceA(argv[2], FALSE);
	if (!update) { printf("cannot open %s: %lu\n", argv[2], GetLastError()); return 1; }
	for (i = 0; i < 4; i++) EnumResourceNamesA(src, MAKEINTRESOURCEA(types[i]), Name, 0);
	if (!EndUpdateResourceA(update, FALSE)) { printf("EndUpdateResource failed %lu\n", GetLastError()); return 1; }
	printf("copied %d resources\n", copied);
	return 0;
}
