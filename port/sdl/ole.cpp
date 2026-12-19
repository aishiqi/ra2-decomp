// SPDX-License-Identifier: MIT
// COM runtime: identifiers, task memory, BSTR, the in-process class registry and OLE helpers.
#include <windows.h>
#include <objbase.h>
#include <comdef.h>

#include "com_stream.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#define RA2_GUID(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
	EXTERN_C const GUID name = {l, w1, w2, {b1, b2, b3, b4, b5, b6, b7, b8}}

RA2_GUID(GUID_NULL, 0x00000000, 0x0000, 0x0000, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
RA2_GUID(IID_IUnknown, 0x00000000, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IClassFactory, 0x00000001, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IMalloc, 0x00000002, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IStorage, 0x0000000B, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IStream, 0x0000000C, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IEnumSTATSTG, 0x0000000D, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IPersistStream, 0x00000109, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IPersist, 0x0000010C, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IPropertyStorage, 0x00000138, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IEnumSTATPROPSTG, 0x00000139, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IPropertySetStorage, 0x0000013A, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_IEnumSTATPROPSETSTG, 0x0000013B, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_ISequentialStream, 0x0C733A30, 0x2A1C, 0x11CE, 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D);
RA2_GUID(IID_IPersistStreamInit, 0x7FD52380, 0x4E07, 0x101B, 0xAE, 0x2D, 0x08, 0x00, 0x2B, 0x2E, 0xC7, 0x13);
RA2_GUID(IID_IConnectionPointContainer, 0xB196B284, 0xBAB4, 0x101A, 0xB6, 0x9C, 0x00, 0xAA, 0x00, 0x34, 0x1D, 0x07);
RA2_GUID(IID_IEnumConnectionPoints, 0xB196B285, 0xBAB4, 0x101A, 0xB6, 0x9C, 0x00, 0xAA, 0x00, 0x34, 0x1D, 0x07);
RA2_GUID(IID_IConnectionPoint, 0xB196B286, 0xBAB4, 0x101A, 0xB6, 0x9C, 0x00, 0xAA, 0x00, 0x34, 0x1D, 0x07);
RA2_GUID(IID_IEnumConnections, 0xB196B287, 0xBAB4, 0x101A, 0xB6, 0x9C, 0x00, 0xAA, 0x00, 0x34, 0x1D, 0x07);
RA2_GUID(IID_IDispatch, 0x00020400, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_ITypeInfo, 0x00020401, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(IID_ITypeLib, 0x00020402, 0x0000, 0x0000, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
RA2_GUID(FMTID_SummaryInformation, 0xF29F85E0, 0x4FF9, 0x1068, 0xAB, 0x91, 0x08, 0x00, 0x2B, 0x27, 0xB3, 0xD9);

#define MK_E_UNAVAILABLE ((HRESULT)0x800401E3)

/*
** Task memory and BSTRs share one block layout: a 16-byte header whose last four bytes hold the
** byte length, so a BSTR keeps its length just before its text and either free routine works.
*/
namespace {

const uint32_t BLOCK_MAGIC = 0x4D4F4352;

struct BlockHeader
{
	uint32_t Magic;
	uint32_t Reserved[2];
	uint32_t Length;
};

BlockHeader *Header_Of(void *p) { return p == NULL ? NULL : (BlockHeader *)p - 1; }

void *Block_Alloc(size_t bytes)
{
	BlockHeader *header = (BlockHeader *)malloc(sizeof(BlockHeader) + bytes);
	if (header == NULL) {
		return NULL;
	}
	header->Magic = BLOCK_MAGIC;
	header->Reserved[0] = header->Reserved[1] = 0;
	header->Length = (uint32_t)bytes;
	return header + 1;
}

void Block_Free(void *p)
{
	BlockHeader *header = Header_Of(p);
	if (header != NULL && header->Magic == BLOCK_MAGIC) {
		header->Magic = 0;
		free(header);
	}
}

size_t Text_Length(const OLECHAR *text)
{
	size_t length = 0;
	if (text != NULL) {
		while (text[length] != 0) {
			++length;
		}
	}
	return length;
}

}

STDAPI_(LPVOID) CoTaskMemAlloc(SIZE_T cb)
{
	return Block_Alloc(cb);
}

STDAPI_(LPVOID) CoTaskMemRealloc(LPVOID pv, SIZE_T cb)
{
	if (pv == NULL) {
		return Block_Alloc(cb);
	}
	if (cb == 0) {
		Block_Free(pv);
		return NULL;
	}
	BlockHeader *header = Header_Of(pv);
	BlockHeader *grown = (BlockHeader *)realloc(header, sizeof(BlockHeader) + cb);
	if (grown == NULL) {
		return NULL;
	}
	grown->Length = (uint32_t)cb;
	return grown + 1;
}

STDAPI_(void) CoTaskMemFree(LPVOID pv)
{
	Block_Free(pv);
}

namespace {

class TaskMalloc : public IMalloc
{
public:
	STDMETHODIMP QueryInterface(REFIID riid, void **object)
	{
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == IID_IUnknown || riid == IID_IMalloc) {
			*object = static_cast<IMalloc *>(this);
			return S_OK;
		}
		*object = NULL;
		return E_NOINTERFACE;
	}
	STDMETHODIMP_(ULONG) AddRef() { return 1; }
	STDMETHODIMP_(ULONG) Release() { return 1; }
	void *STDMETHODCALLTYPE Alloc(SIZE_T cb) { return CoTaskMemAlloc(cb); }
	void *STDMETHODCALLTYPE Realloc(void *pv, SIZE_T cb) { return CoTaskMemRealloc(pv, cb); }
	void STDMETHODCALLTYPE Free(void *pv) { CoTaskMemFree(pv); }
	SIZE_T STDMETHODCALLTYPE GetSize(void *pv) { return pv == NULL ? (SIZE_T)-1 : Header_Of(pv)->Length; }
	int STDMETHODCALLTYPE DidAlloc(void *pv) { return pv != NULL && Header_Of(pv)->Magic == BLOCK_MAGIC; }
	void STDMETHODCALLTYPE HeapMinimize() {}
};

TaskMalloc TheTaskMalloc;

}

STDAPI CoGetMalloc(DWORD dwMemContext, LPMALLOC *ppMalloc)
{
	if (ppMalloc == NULL) {
		return E_INVALIDARG;
	}
	*ppMalloc = &TheTaskMalloc;
	return S_OK;
}

STDAPI_(BSTR) SysAllocStringLen(const OLECHAR *strIn, UINT ui)
{
	OLECHAR *text = (OLECHAR *)Block_Alloc((ui + 1) * sizeof(OLECHAR));
	if (text == NULL) {
		return NULL;
	}
	Header_Of(text)->Length = ui * sizeof(OLECHAR);
	if (strIn != NULL) {
		memcpy(text, strIn, ui * sizeof(OLECHAR));
	} else {
		memset(text, 0, ui * sizeof(OLECHAR));
	}
	text[ui] = 0;
	return text;
}

STDAPI_(BSTR) SysAllocString(const OLECHAR *psz)
{
	if (psz == NULL) {
		return NULL;
	}
	return SysAllocStringLen(psz, (UINT)Text_Length(psz));
}

STDAPI_(BSTR) SysAllocStringByteLen(LPCSTR psz, UINT len)
{
	char *text = (char *)Block_Alloc(len + sizeof(OLECHAR));
	if (text == NULL) {
		return NULL;
	}
	Header_Of(text)->Length = len;
	if (psz != NULL) {
		memcpy(text, psz, len);
	} else {
		memset(text, 0, len);
	}
	text[len] = 0;
	text[len + 1] = 0;
	return (BSTR)text;
}

STDAPI_(INT) SysReAllocStringLen(BSTR *pbstr, const OLECHAR *psz, UINT len)
{
	BSTR copy = SysAllocStringLen(psz, len);
	if (copy == NULL) {
		return FALSE;
	}
	SysFreeString(*pbstr);
	*pbstr = copy;
	return TRUE;
}

STDAPI_(INT) SysReAllocString(BSTR *pbstr, const OLECHAR *psz)
{
	return SysReAllocStringLen(pbstr, psz, (UINT)Text_Length(psz));
}

STDAPI_(void) SysFreeString(BSTR bstrString)
{
	Block_Free(bstrString);
}

STDAPI_(UINT) SysStringByteLen(BSTR bstr)
{
	return bstr == NULL ? 0 : Header_Of(bstr)->Length;
}

STDAPI_(UINT) SysStringLen(BSTR bstr)
{
	return SysStringByteLen(bstr) / sizeof(OLECHAR);
}

size_t RA2_Com_String_Length(const OLECHAR *text)
{
	return Text_Length(text);
}

OLECHAR *RA2_Com_Copy_String(const OLECHAR *text)
{
	size_t length = Text_Length(text);
	OLECHAR *copy = (OLECHAR *)CoTaskMemAlloc((length + 1) * sizeof(OLECHAR));
	if (copy != NULL) {
		if (length != 0) {
			memcpy(copy, text, length * sizeof(OLECHAR));
		}
		copy[length] = 0;
	}
	return copy;
}

bool RA2_Com_Same_Name(const OLECHAR *a, const OLECHAR *b)
{
	for (;; ++a, ++b) {
		OLECHAR x = (*a >= 'a' && *a <= 'z') ? (OLECHAR)(*a - 32) : *a;
		OLECHAR y = (*b >= 'a' && *b <= 'z') ? (OLECHAR)(*b - 32) : *b;
		if (x != y) {
			return false;
		}
		if (x == 0) {
			return true;
		}
	}
}

void RA2_Com_File_Time_Now(FILETIME *time)
{
	struct timeval now;
	gettimeofday(&now, NULL);
	// FILETIME counts 100 ns intervals from 1601-01-01; Unix time starts 11644473600 s later.
	uint64_t ticks = ((uint64_t)now.tv_sec + 11644473600ULL) * 10000000ULL + (uint64_t)now.tv_usec * 10ULL;
	time->dwLowDateTime = (DWORD)ticks;
	time->dwHighDateTime = (DWORD)(ticks >> 32);
}

STDAPI CoFileTimeNow(FILETIME *lpFileTime)
{
	if (lpFileTime == NULL) {
		return E_INVALIDARG;
	}
	RA2_Com_File_Time_Now(lpFileTime);
	return S_OK;
}

STDAPI CoCreateGuid(GUID *pguid)
{
	if (pguid == NULL) {
		return E_INVALIDARG;
	}
	arc4random_buf(pguid, sizeof(GUID));
	pguid->Data3 = (WORD)((pguid->Data3 & 0x0FFF) | 0x4000);
	pguid->Data4[0] = (BYTE)((pguid->Data4[0] & 0x3F) | 0x80);
	return S_OK;
}

STDAPI_(int) StringFromGUID2(REFGUID rguid, LPOLESTR lpsz, int cchMax)
{
	char text[40];
	snprintf(text, sizeof(text), "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
		(unsigned)rguid.Data1, rguid.Data2, rguid.Data3, rguid.Data4[0], rguid.Data4[1], rguid.Data4[2],
		rguid.Data4[3], rguid.Data4[4], rguid.Data4[5], rguid.Data4[6], rguid.Data4[7]);
	if (lpsz == NULL || cchMax < 39) {
		return 0;
	}
	for (int i = 0; i < 39; ++i) {
		lpsz[i] = (OLECHAR)text[i];
	}
	return 39;
}

STDAPI StringFromCLSID(REFCLSID rclsid, LPOLESTR *lplpsz)
{
	if (lplpsz == NULL) {
		return E_INVALIDARG;
	}
	*lplpsz = (LPOLESTR)CoTaskMemAlloc(39 * sizeof(OLECHAR));
	if (*lplpsz == NULL) {
		return E_OUTOFMEMORY;
	}
	StringFromGUID2(rclsid, *lplpsz, 39);
	return S_OK;
}

STDAPI StringFromIID(REFIID rclsid, LPOLESTR *lplpsz)
{
	return StringFromCLSID(rclsid, lplpsz);
}

namespace {

int Hex_Digit(OLECHAR c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

bool Read_Hex(const OLECHAR *&text, int digits, uint32_t &value)
{
	value = 0;
	for (int i = 0; i < digits; ++i) {
		int digit = Hex_Digit(*text);
		if (digit < 0) {
			return false;
		}
		value = (value << 4) | (uint32_t)digit;
		++text;
	}
	return true;
}

// Parses the registry form {XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}, nothing before or after it.
bool Parse_Guid(LPCOLESTR text, GUID *guid)
{
	uint32_t value;
	if (*text++ != '{') {
		return false;
	}
	if (!Read_Hex(text, 8, value) || *text++ != '-') {
		return false;
	}
	guid->Data1 = value;
	if (!Read_Hex(text, 4, value) || *text++ != '-') {
		return false;
	}
	guid->Data2 = (WORD)value;
	if (!Read_Hex(text, 4, value) || *text++ != '-') {
		return false;
	}
	guid->Data3 = (WORD)value;
	for (int i = 0; i < 8; ++i) {
		if (!Read_Hex(text, 2, value)) {
			return false;
		}
		guid->Data4[i] = (BYTE)value;
		if (i == 1 && *text++ != '-') {
			return false;
		}
	}
	return *text++ == '}' && *text == 0;
}

}

STDAPI CLSIDFromString(LPCOLESTR lpsz, LPCLSID pclsid)
{
	if (pclsid == NULL) {
		return E_INVALIDARG;
	}
	if (lpsz == NULL || *lpsz == 0) {
		*pclsid = GUID_NULL;
		return S_OK;
	}
	if (!Parse_Guid(lpsz, pclsid)) {
		*pclsid = GUID_NULL;
		return CO_E_CLASSSTRING;
	}
	return S_OK;
}

STDAPI IIDFromString(LPCOLESTR lpsz, LPIID lpiid)
{
	if (lpiid == NULL) {
		return E_INVALIDARG;
	}
	if (lpsz == NULL || *lpsz == 0) {
		*lpiid = GUID_NULL;
		return S_OK;
	}
	if (!Parse_Guid(lpsz, lpiid)) {
		*lpiid = GUID_NULL;
		return CO_E_IIDSTRING;
	}
	return S_OK;
}

STDAPI CLSIDFromProgID(LPCOLESTR lpszProgID, LPCLSID lpclsid)
{
	if (lpszProgID == NULL || lpclsid == NULL) {
		return E_INVALIDARG;
	}
	*lpclsid = GUID_NULL;
	return CO_E_CLASSSTRING;
}

/*
** The class registry holds the factories registered in this process. Activation never leaves the
** process, so a class with no registered factory is reported as not registered.
*/
namespace {

struct ClassEntry
{
	DWORD Cookie;
	CLSID Clsid;
	IUnknown *Factory;
	DWORD Context;
	DWORD Flags;
	bool Used;
};

struct ActiveEntry
{
	DWORD Cookie;
	CLSID Clsid;
	IUnknown *Object;
	bool Strong;
};

// A growable array of entries kept in registration order; a zero cookie marks a free slot.
template<class T>
struct EntryTable
{
	T *Entries;
	int Count;
	int Capacity;

	T *Add()
	{
		for (int i = 0; i < Count; ++i) {
			if (Entries[i].Cookie == 0) {
				return &Entries[i];
			}
		}
		if (Count == Capacity) {
			int grown = Capacity == 0 ? 32 : Capacity * 2;
			T *entries = (T *)realloc(Entries, grown * sizeof(T));
			if (entries == NULL) {
				return NULL;
			}
			Entries = entries;
			Capacity = grown;
		}
		return &Entries[Count++];
	}

	T *Find(DWORD cookie)
	{
		for (int i = 0; i < Count; ++i) {
			if (cookie != 0 && Entries[i].Cookie == cookie) {
				return &Entries[i];
			}
		}
		return NULL;
	}
};

EntryTable<ClassEntry> ClassTable;
EntryTable<ActiveEntry> ActiveTable;
DWORD NextCookie = 1;
LONG ComInitCount = 0;
LONG OleInitCount = 0;

pthread_mutex_t *Registry_Lock()
{
	static pthread_mutex_t lock;
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	pthread_once(&once, [] {
		pthread_mutexattr_t attr;
		pthread_mutexattr_init(&attr);
		pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
		pthread_mutex_init(&lock, &attr);
		pthread_mutexattr_destroy(&attr);
	});
	return &lock;
}

class RegistryGuard
{
public:
	RegistryGuard() { pthread_mutex_lock(Registry_Lock()); }
	~RegistryGuard() { pthread_mutex_unlock(Registry_Lock()); }
};

DWORD New_Cookie()
{
	DWORD cookie = NextCookie++;
	if (NextCookie == 0) {
		NextCookie = 1;
	}
	return cookie;
}

}

STDAPI CoInitializeEx(LPVOID pvReserved, DWORD dwCoInit)
{
	return __atomic_fetch_add(&ComInitCount, 1, __ATOMIC_SEQ_CST) == 0 ? S_OK : S_FALSE;
}

STDAPI CoInitialize(LPVOID pvReserved)
{
	return CoInitializeEx(pvReserved, COINIT_APARTMENTTHREADED);
}

STDAPI_(void) CoUninitialize(void)
{
	if (__atomic_load_n(&ComInitCount, __ATOMIC_SEQ_CST) > 0) {
		__atomic_fetch_sub(&ComInitCount, 1, __ATOMIC_SEQ_CST);
	}
}

STDAPI OleInitialize(LPVOID pvReserved)
{
	HRESULT hr = CoInitializeEx(pvReserved, COINIT_APARTMENTTHREADED);
	if (FAILED(hr)) {
		return hr;
	}
	return __atomic_fetch_add(&OleInitCount, 1, __ATOMIC_SEQ_CST) == 0 ? S_OK : S_FALSE;
}

STDAPI_(void) OleUninitialize(void)
{
	if (__atomic_load_n(&OleInitCount, __ATOMIC_SEQ_CST) > 0) {
		__atomic_fetch_sub(&OleInitCount, 1, __ATOMIC_SEQ_CST);
	}
	CoUninitialize();
}

STDAPI CoRegisterClassObject(REFCLSID rclsid, LPUNKNOWN pUnk, DWORD dwClsContext, DWORD flags, LPDWORD lpdwRegister)
{
	if (pUnk == NULL || lpdwRegister == NULL) {
		return E_INVALIDARG;
	}
	RegistryGuard guard;
	ClassEntry *entry = ClassTable.Add();
	if (entry == NULL) {
		return E_OUTOFMEMORY;
	}
	pUnk->AddRef();
	entry->Cookie = New_Cookie();
	entry->Clsid = rclsid;
	entry->Factory = pUnk;
	entry->Context = dwClsContext;
	entry->Flags = flags;
	entry->Used = false;
	*lpdwRegister = entry->Cookie;
	return S_OK;
}

STDAPI CoRevokeClassObject(DWORD dwRegister)
{
	IUnknown *factory = NULL;
	{
		RegistryGuard guard;
		ClassEntry *entry = ClassTable.Find(dwRegister);
		if (entry == NULL) {
			return CO_E_OBJNOTREG;
		}
		factory = entry->Factory;
		entry->Cookie = 0;
		entry->Factory = NULL;
	}
	factory->Release();
	return S_OK;
}

STDAPI CoGetClassObject(REFCLSID rclsid, DWORD dwClsContext, LPVOID pvReserved, REFIID riid, LPVOID *ppv)
{
	if (ppv == NULL) {
		return E_INVALIDARG;
	}
	*ppv = NULL;
	IUnknown *factory = NULL;
	{
		RegistryGuard guard;
		for (int i = 0; i < ClassTable.Count; ++i) {
			ClassEntry &entry = ClassTable.Entries[i];
			if (entry.Cookie == 0 || entry.Clsid != rclsid || (entry.Context & dwClsContext) == 0) {
				continue;
			}
			if ((entry.Flags & (REGCLS_MULTIPLEUSE | REGCLS_MULTI_SEPARATE)) == 0) {
				if (entry.Used) {
					continue;
				}
				entry.Used = true;
			}
			factory = entry.Factory;
			factory->AddRef();
			break;
		}
	}
	if (factory == NULL) {
		return REGDB_E_CLASSNOTREG;
	}
	HRESULT hr = factory->QueryInterface(riid, ppv);
	factory->Release();
	return hr;
}

STDAPI CoCreateInstance(REFCLSID rclsid, LPUNKNOWN pUnkOuter, DWORD dwClsContext, REFIID riid, LPVOID *ppv)
{
	if (ppv == NULL) {
		return E_POINTER;
	}
	*ppv = NULL;
	IClassFactory *factory = NULL;
	HRESULT hr = CoGetClassObject(rclsid, dwClsContext, NULL, IID_IClassFactory, (void **)&factory);
	if (FAILED(hr)) {
		return hr;
	}
	hr = factory->CreateInstance(pUnkOuter, riid, ppv);
	factory->Release();
	if (FAILED(hr)) {
		*ppv = NULL;
	}
	return hr;
}

STDAPI CoDisconnectObject(LPUNKNOWN pUnk, DWORD dwReserved)
{
	return pUnk == NULL ? E_INVALIDARG : S_OK;
}

STDAPI CoLockObjectExternal(LPUNKNOWN pUnk, BOOL fLock, BOOL fLastUnlockReleases)
{
	if (pUnk == NULL) {
		return E_INVALIDARG;
	}
	if (fLock) {
		pUnk->AddRef();
	} else {
		pUnk->Release();
	}
	return S_OK;
}

STDAPI RegisterActiveObject(IUnknown *punk, REFCLSID rclsid, DWORD dwFlags, DWORD *pdwRegister)
{
	if (punk == NULL || pdwRegister == NULL) {
		return E_INVALIDARG;
	}
	bool strong = (dwFlags & ACTIVEOBJECT_WEAK) == 0;
	RegistryGuard guard;
	ActiveEntry *entry = ActiveTable.Add();
	if (entry == NULL) {
		return E_OUTOFMEMORY;
	}
	if (strong) {
		punk->AddRef();
	}
	entry->Cookie = New_Cookie();
	entry->Clsid = rclsid;
	entry->Object = punk;
	entry->Strong = strong;
	*pdwRegister = entry->Cookie;
	return S_OK;
}

STDAPI RevokeActiveObject(DWORD dwRegister, void *pvReserved)
{
	IUnknown *object = NULL;
	bool strong = false;
	{
		RegistryGuard guard;
		ActiveEntry *entry = ActiveTable.Find(dwRegister);
		if (entry == NULL) {
			return E_INVALIDARG;
		}
		object = entry->Object;
		strong = entry->Strong;
		entry->Cookie = 0;
		entry->Object = NULL;
	}
	if (strong) {
		object->Release();
	}
	return S_OK;
}

STDAPI GetActiveObject(REFCLSID rclsid, void *pvReserved, IUnknown **ppunk)
{
	if (ppunk == NULL) {
		return E_INVALIDARG;
	}
	*ppunk = NULL;
	IUnknown *object = NULL;
	{
		RegistryGuard guard;
		for (int i = 0; i < ActiveTable.Count; ++i) {
			ActiveEntry &entry = ActiveTable.Entries[i];
			if (entry.Cookie != 0 && entry.Clsid == rclsid) {
				object = entry.Object;
				object->AddRef();
				break;
			}
		}
	}
	if (object == NULL) {
		return MK_E_UNAVAILABLE;
	}
	HRESULT hr = object->QueryInterface(IID_IUnknown, (void **)ppunk);
	object->Release();
	return hr;
}

STDAPI ReadClassStm(LPSTREAM pStm, CLSID *pclsid)
{
	if (pStm == NULL || pclsid == NULL) {
		return E_INVALIDARG;
	}
	ULONG read = 0;
	HRESULT hr = pStm->Read(pclsid, sizeof(CLSID), &read);
	if (FAILED(hr)) {
		return hr;
	}
	if (read != sizeof(CLSID)) {
		return STG_E_READFAULT;
	}
	return S_OK;
}

STDAPI WriteClassStm(LPSTREAM pStm, REFCLSID rclsid)
{
	if (pStm == NULL) {
		return E_INVALIDARG;
	}
	return pStm->Write(&rclsid, sizeof(CLSID), NULL);
}

STDAPI OleSaveToStream(LPPERSISTSTREAM pPStm, LPSTREAM pStm)
{
	if (pStm == NULL) {
		return E_INVALIDARG;
	}
	if (pPStm == NULL) {
		return WriteClassStm(pStm, CLSID_NULL);
	}
	CLSID clsid;
	HRESULT hr = pPStm->GetClassID(&clsid);
	if (FAILED(hr)) {
		return hr;
	}
	hr = WriteClassStm(pStm, clsid);
	if (FAILED(hr)) {
		return hr;
	}
	return pPStm->Save(pStm, TRUE);
}

STDAPI OleLoadFromStream(LPSTREAM pStm, REFIID iidInterface, LPVOID *ppvObj)
{
	if (ppvObj == NULL) {
		return E_INVALIDARG;
	}
	*ppvObj = NULL;
	CLSID clsid;
	HRESULT hr = ReadClassStm(pStm, &clsid);
	if (FAILED(hr)) {
		return hr;
	}
	IUnknown *object = NULL;
	hr = CoCreateInstance(clsid, NULL, CLSCTX_INPROC_SERVER | CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER, iidInterface, (void **)&object);
	if (FAILED(hr)) {
		return hr;
	}
	IPersistStream *persist = NULL;
	hr = object->QueryInterface(IID_IPersistStream, (void **)&persist);
	if (SUCCEEDED(hr)) {
		hr = persist->Load(pStm);
		persist->Release();
	}
	if (FAILED(hr)) {
		object->Release();
		return hr;
	}
	*ppvObj = object;
	return S_OK;
}

STDAPI_(void) VariantInit(VARIANTARG *pvarg)
{
	if (pvarg != NULL) {
		memset(pvarg, 0, sizeof(*pvarg));
		pvarg->vt = VT_EMPTY;
	}
}

STDAPI VariantClear(VARIANTARG *pvarg)
{
	if (pvarg == NULL) {
		return E_INVALIDARG;
	}
	if ((pvarg->vt & VT_BYREF) == 0) {
		switch (pvarg->vt) {
			case VT_BSTR:
				SysFreeString(pvarg->bstrVal);
				break;
			case VT_UNKNOWN:
				if (pvarg->punkVal != NULL) {
					pvarg->punkVal->Release();
				}
				break;
			case VT_DISPATCH:
				if (pvarg->pdispVal != NULL) {
					pvarg->pdispVal->Release();
				}
				break;
			default:
				break;
		}
	}
	memset(pvarg, 0, sizeof(*pvarg));
	pvarg->vt = VT_EMPTY;
	return S_OK;
}

STDAPI VariantCopy(VARIANTARG *pvargDest, const VARIANTARG *pvargSrc)
{
	if (pvargDest == NULL || pvargSrc == NULL) {
		return E_INVALIDARG;
	}
	if (pvargDest == pvargSrc) {
		return S_OK;
	}
	VariantClear(pvargDest);
	*pvargDest = *pvargSrc;
	if ((pvargSrc->vt & VT_BYREF) == 0) {
		switch (pvargSrc->vt) {
			case VT_BSTR:
				pvargDest->bstrVal = SysAllocStringByteLen((LPCSTR)pvargSrc->bstrVal, SysStringByteLen(pvargSrc->bstrVal));
				break;
			case VT_UNKNOWN:
				if (pvargDest->punkVal != NULL) {
					pvargDest->punkVal->AddRef();
				}
				break;
			case VT_DISPATCH:
				if (pvargDest->pdispVal != NULL) {
					pvargDest->pdispVal->AddRef();
				}
				break;
			default:
				break;
		}
	}
	return S_OK;
}

STDAPI PropVariantClear(PROPVARIANT *pvar)
{
	if (pvar == NULL) {
		return S_OK;
	}
	switch (pvar->vt) {
		case VT_BSTR:
			SysFreeString(pvar->bstrVal);
			break;
		case VT_LPSTR:
		case VT_LPWSTR:
		case VT_CLSID:
			CoTaskMemFree(pvar->pszVal);
			break;
		case VT_BLOB:
			CoTaskMemFree(pvar->blob.pBlobData);
			break;
		case VT_UNKNOWN:
		case VT_DISPATCH:
		case VT_STREAM:
		case VT_STORAGE:
			if (pvar->punkVal != NULL) {
				pvar->punkVal->Release();
			}
			break;
		default:
			break;
	}
	memset(pvar, 0, sizeof(*pvar));
	pvar->vt = VT_EMPTY;
	return S_OK;
}

STDAPI FreePropVariantArray(ULONG cVariants, PROPVARIANT *rgvars)
{
	if (rgvars == NULL) {
		return E_INVALIDARG;
	}
	for (ULONG i = 0; i < cVariants; ++i) {
		PropVariantClear(&rgvars[i]);
	}
	return S_OK;
}

STDAPI LoadTypeLib(LPCOLESTR szFile, ITypeLib **pptlib)
{
	if (pptlib == NULL) {
		return E_INVALIDARG;
	}
	*pptlib = NULL;
	return TYPE_E_CANTLOADLIBRARY;
}

STDAPI RegisterTypeLib(ITypeLib *ptlib, LPCOLESTR szFullPath, LPCOLESTR szHelpDir)
{
	return ptlib == NULL ? E_INVALIDARG : TYPE_E_CANTLOADLIBRARY;
}

void __stdcall _com_issue_error(HRESULT hr)
{
	fprintf(stderr, "COM error 0x%08X\n", (unsigned)hr);
	abort();
}

void __stdcall _com_issue_errorex(HRESULT hr, IUnknown *punk, REFIID riid)
{
	_com_issue_error(hr);
}
