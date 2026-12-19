// SPDX-License-Identifier: MIT
// Structured storage: docfiles held in memory as a tree of elements and saved in this runtime's format.
#include <windows.h>
#include <objbase.h>

#include "com_stream.h"

#include <stdlib.h>
#include <string.h>

#include <vector>

#define STGMOVE_MOVE 0
#define STGMOVE_COPY 1

namespace {

const BYTE FILE_MAGIC[8] = {'R', 'A', '2', 'S', 'T', 'G', 0, 1};
const ULONG MAX_NAME = 31;

// Identifies this runtime's own storage objects when queried; never handed out to the game.
const IID IID_RA2Storage = {0x5241324D, 0x5354, 0x4F52, {0x41, 0x47, 0x45, 0x00, 0x00, 0x00, 0x00, 0x01}};

bool Can_Write(DWORD mode)
{
	return (mode & (STGM_WRITE | STGM_READWRITE)) != 0;
}

HRESULT Check_Name(const OLECHAR *name)
{
	if (name == NULL) {
		return STG_E_INVALIDNAME;
	}
	size_t length = RA2_Com_String_Length(name);
	if (length == 0 || length > MAX_NAME) {
		return STG_E_INVALIDNAME;
	}
	for (size_t i = 0; i < length; ++i) {
		OLECHAR c = name[i];
		if (c == '/' || c == '\\' || c == ':' || c == '!') {
			return STG_E_INVALIDNAME;
		}
	}
	return S_OK;
}

/*
** Property values are owned copies: strings, identifiers and blobs live in task memory, so
** PropVariantClear frees them.
*/
HRESULT Copy_Value(const PROPVARIANT &from, PROPVARIANT &to)
{
	memset(&to, 0, sizeof(to));
	switch (from.vt) {
		case VT_EMPTY:
		case VT_NULL:
		case VT_I1:
		case VT_UI1:
		case VT_I2:
		case VT_UI2:
		case VT_BOOL:
		case VT_I4:
		case VT_UI4:
		case VT_INT:
		case VT_UINT:
		case VT_R4:
		case VT_ERROR:
		case VT_I8:
		case VT_UI8:
		case VT_R8:
		case VT_CY:
		case VT_DATE:
		case VT_FILETIME:
			to = from;
			return S_OK;
		case VT_LPWSTR:
			to.vt = VT_LPWSTR;
			if (from.pwszVal != NULL) {
				to.pwszVal = (LPWSTR)RA2_Com_Copy_String(from.pwszVal);
				if (to.pwszVal == NULL) {
					to.vt = VT_EMPTY;
					return E_OUTOFMEMORY;
				}
			}
			return S_OK;
		case VT_BSTR:
			to.vt = VT_BSTR;
			if (from.bstrVal != NULL) {
				to.bstrVal = SysAllocStringLen(from.bstrVal, SysStringLen(from.bstrVal));
				if (to.bstrVal == NULL) {
					to.vt = VT_EMPTY;
					return E_OUTOFMEMORY;
				}
			}
			return S_OK;
		case VT_LPSTR:
			to.vt = VT_LPSTR;
			if (from.pszVal != NULL) {
				size_t size = strlen(from.pszVal) + 1;
				to.pszVal = (LPSTR)CoTaskMemAlloc(size);
				if (to.pszVal == NULL) {
					to.vt = VT_EMPTY;
					return E_OUTOFMEMORY;
				}
				memcpy(to.pszVal, from.pszVal, size);
			}
			return S_OK;
		case VT_CLSID:
			to.vt = VT_CLSID;
			if (from.puuid != NULL) {
				to.puuid = (CLSID *)CoTaskMemAlloc(sizeof(CLSID));
				if (to.puuid == NULL) {
					to.vt = VT_EMPTY;
					return E_OUTOFMEMORY;
				}
				*to.puuid = *from.puuid;
			}
			return S_OK;
		case VT_BLOB:
			to.vt = VT_BLOB;
			to.blob.cbSize = from.blob.cbSize;
			if (from.blob.cbSize != 0) {
				if (from.blob.pBlobData == NULL) {
					to.vt = VT_EMPTY;
					return STG_E_INVALIDPARAMETER;
				}
				to.blob.pBlobData = (BYTE *)CoTaskMemAlloc(from.blob.cbSize);
				if (to.blob.pBlobData == NULL) {
					to.vt = VT_EMPTY;
					return E_OUTOFMEMORY;
				}
				memcpy(to.blob.pBlobData, from.blob.pBlobData, from.blob.cbSize);
			}
			return S_OK;
		default:
			return STG_E_INVALIDPARAMETER;
	}
}

// Bytes of the inline value for scalar types, or -1 for types stored with a length.
int Scalar_Size(VARTYPE vt)
{
	switch (vt) {
		case VT_EMPTY:
		case VT_NULL:
			return 0;
		case VT_I1:
		case VT_UI1:
			return 1;
		case VT_I2:
		case VT_UI2:
		case VT_BOOL:
			return 2;
		case VT_I4:
		case VT_UI4:
		case VT_INT:
		case VT_UINT:
		case VT_R4:
		case VT_ERROR:
			return 4;
		case VT_I8:
		case VT_UI8:
		case VT_R8:
		case VT_CY:
		case VT_DATE:
		case VT_FILETIME:
			return 8;
		default:
			return -1;
	}
}

class Counted
{
public:
	Counted(void) : References(1) {}
	virtual ~Counted(void) {}

	void Add_Ref(void) { ++References; }
	void Release(void)
	{
		if (--References == 0) {
			delete this;
		}
	}

private:
	LONG References;
};

struct Property
{
	PROPID Id;
	PROPVARIANT Value;
};

struct PropertyName
{
	PROPID Id;
	OLECHAR *Name;
};

class PropertySet : public Counted
{
public:
	PropertySet(REFFMTID format) : Format(format), Class(GUID_NULL), Flags(0), CodePage(1200)
	{
		RA2_Com_File_Time_Now(&Created);
		Modified = Accessed = Created;
	}

	~PropertySet(void)
	{
		for (size_t i = 0; i < Properties.size(); ++i) {
			PropVariantClear(&Properties[i].Value);
		}
		for (size_t i = 0; i < Names.size(); ++i) {
			CoTaskMemFree(Names[i].Name);
		}
	}

	Property *Find(PROPID id)
	{
		for (size_t i = 0; i < Properties.size(); ++i) {
			if (Properties[i].Id == id) {
				return &Properties[i];
			}
		}
		return NULL;
	}

	PropertyName *Find_Name(PROPID id)
	{
		for (size_t i = 0; i < Names.size(); ++i) {
			if (Names[i].Id == id) {
				return &Names[i];
			}
		}
		return NULL;
	}

	bool Id_Of(const OLECHAR *name, PROPID &id)
	{
		for (size_t i = 0; i < Names.size(); ++i) {
			if (RA2_Com_Same_Name(Names[i].Name, name)) {
				id = Names[i].Id;
				return true;
			}
		}
		return false;
	}

	FMTID Format;
	CLSID Class;
	DWORD Flags;
	WORD CodePage;
	FILETIME Created;
	FILETIME Modified;
	FILETIME Accessed;
	std::vector<Property> Properties;
	std::vector<PropertyName> Names;
};

class Element : public Counted
{
public:
	Element(const OLECHAR *name, DWORD type) :
		Name(name == NULL ? NULL : RA2_Com_Copy_String(name)),
		Type(type),
		Class(GUID_NULL),
		StateBits(0),
		Data(type == STGTY_STREAM ? RA2ComBuffer::Create() : NULL)
	{
		RA2_Com_File_Time_Now(&Created);
		Modified = Accessed = Created;
	}

	~Element(void)
	{
		CoTaskMemFree(Name);
		if (Data != NULL) {
			Data->Release();
		}
		for (size_t i = 0; i < Children.size(); ++i) {
			Children[i]->Release();
		}
		for (size_t i = 0; i < Sets.size(); ++i) {
			Sets[i]->Release();
		}
	}

	int Index_Of(const OLECHAR *name) const
	{
		for (size_t i = 0; i < Children.size(); ++i) {
			if (RA2_Com_Same_Name(Children[i]->Name, name)) {
				return (int)i;
			}
		}
		return -1;
	}

	Element *Find(const OLECHAR *name) const
	{
		int index = Index_Of(name);
		return index < 0 ? NULL : Children[index];
	}

	void Remove(int index)
	{
		Children[index]->Release();
		Children.erase(Children.begin() + index);
	}

	int Set_Index(REFFMTID format) const
	{
		for (size_t i = 0; i < Sets.size(); ++i) {
			if (Sets[i]->Format == format) {
				return (int)i;
			}
		}
		return -1;
	}

	void Touch(void) { RA2_Com_File_Time_Now(&Modified); }

	// Total of every change counter below this element, so saving can skip an unchanged tree.
	ULONG Signature(void) const
	{
		ULONG total = Data != NULL ? Data->Changes : 0;
		for (size_t i = 0; i < Children.size(); ++i) {
			total += Children[i]->Signature();
		}
		return total;
	}

	OLECHAR *Name;
	DWORD Type;
	CLSID Class;
	DWORD StateBits;
	FILETIME Created;
	FILETIME Modified;
	FILETIME Accessed;
	RA2ComBuffer *Data;
	std::vector<Element *> Children;
	std::vector<PropertySet *> Sets;
};

class Writer
{
public:
	void Bytes(const void *data, size_t size)
	{
		const BYTE *p = (const BYTE *)data;
		Out.insert(Out.end(), p, p + size);
	}
	void U16(WORD value) { Bytes(&value, sizeof(value)); }
	void U32(DWORD value) { Bytes(&value, sizeof(value)); }
	void Guid(const GUID &value) { Bytes(&value, sizeof(value)); }
	void Time(const FILETIME &value)
	{
		U32(value.dwLowDateTime);
		U32(value.dwHighDateTime);
	}
	void Text(const OLECHAR *text)
	{
		size_t length = RA2_Com_String_Length(text);
		U32((DWORD)length);
		Bytes(text, length * sizeof(OLECHAR));
	}

	std::vector<BYTE> Out;
};

class Reader
{
public:
	Reader(const BYTE *data, size_t size) : Data(data), Size(size), Offset(0), Failed(false) {}

	bool Bytes(void *out, size_t size)
	{
		if (Failed || size > Size - Offset) {
			Failed = true;
			return false;
		}
		memcpy(out, Data + Offset, size);
		Offset += size;
		return true;
	}
	WORD U16(void)
	{
		WORD value = 0;
		Bytes(&value, sizeof(value));
		return value;
	}
	DWORD U32(void)
	{
		DWORD value = 0;
		Bytes(&value, sizeof(value));
		return value;
	}
	GUID Guid(void)
	{
		GUID value = GUID_NULL;
		Bytes(&value, sizeof(value));
		return value;
	}
	FILETIME Time(void)
	{
		FILETIME value;
		value.dwLowDateTime = U32();
		value.dwHighDateTime = U32();
		return value;
	}
	// Reads a length-prefixed string into task memory; NULL on failure.
	OLECHAR *Text(void)
	{
		DWORD length = U32();
		if (Failed || length > (Size - Offset) / sizeof(OLECHAR)) {
			Failed = true;
			return NULL;
		}
		OLECHAR *text = (OLECHAR *)CoTaskMemAlloc((length + 1) * sizeof(OLECHAR));
		if (text == NULL) {
			Failed = true;
			return NULL;
		}
		Bytes(text, length * sizeof(OLECHAR));
		text[length] = 0;
		return text;
	}
	size_t Remaining(void) const { return Failed ? 0 : Size - Offset; }

	const BYTE *Data;
	size_t Size;
	size_t Offset;
	bool Failed;
};

void Write_Value(Writer &out, const PROPVARIANT &value)
{
	out.U16(value.vt);
	int size = Scalar_Size(value.vt);
	if (size >= 0) {
		out.Bytes(&value.cVal, size);
		return;
	}
	switch (value.vt) {
		case VT_LPWSTR:
			out.Text(value.pwszVal);
			break;
		case VT_BSTR:
			out.U32(value.bstrVal == NULL ? 0 : SysStringLen(value.bstrVal));
			out.Bytes(value.bstrVal, value.bstrVal == NULL ? 0 : SysStringLen(value.bstrVal) * sizeof(OLECHAR));
			break;
		case VT_LPSTR: {
			size_t length = value.pszVal == NULL ? 0 : strlen(value.pszVal);
			out.U32((DWORD)length);
			out.Bytes(value.pszVal, length);
			break;
		}
		case VT_CLSID:
			out.Guid(value.puuid == NULL ? GUID_NULL : *value.puuid);
			break;
		case VT_BLOB:
			out.U32(value.blob.cbSize);
			out.Bytes(value.blob.pBlobData, value.blob.cbSize);
			break;
		default:
			break;
	}
}

bool Read_Value(Reader &in, PROPVARIANT &value)
{
	memset(&value, 0, sizeof(value));
	VARTYPE vt = in.U16();
	int size = Scalar_Size(vt);
	if (size >= 0) {
		if (!in.Bytes(&value.cVal, size)) {
			return false;
		}
		value.vt = vt;
		return true;
	}
	switch (vt) {
		case VT_LPWSTR:
			value.pwszVal = (LPWSTR)in.Text();
			break;
		case VT_BSTR: {
			OLECHAR *text = in.Text();
			if (text != NULL) {
				value.bstrVal = SysAllocString(text);
				CoTaskMemFree(text);
			}
			break;
		}
		case VT_LPSTR: {
			DWORD length = in.U32();
			if (in.Failed || length > in.Remaining()) {
				in.Failed = true;
				return false;
			}
			value.pszVal = (LPSTR)CoTaskMemAlloc(length + 1);
			if (value.pszVal == NULL) {
				in.Failed = true;
				return false;
			}
			in.Bytes(value.pszVal, length);
			value.pszVal[length] = 0;
			break;
		}
		case VT_CLSID:
			value.puuid = (CLSID *)CoTaskMemAlloc(sizeof(CLSID));
			if (value.puuid == NULL) {
				in.Failed = true;
				return false;
			}
			*value.puuid = in.Guid();
			break;
		case VT_BLOB: {
			DWORD length = in.U32();
			if (in.Failed || length > in.Remaining()) {
				in.Failed = true;
				return false;
			}
			value.blob.cbSize = length;
			if (length != 0) {
				value.blob.pBlobData = (BYTE *)CoTaskMemAlloc(length);
				if (value.blob.pBlobData == NULL) {
					in.Failed = true;
					return false;
				}
				in.Bytes(value.blob.pBlobData, length);
			}
			break;
		}
		default:
			in.Failed = true;
			return false;
	}
	value.vt = vt;
	if (in.Failed) {
		PropVariantClear(&value);
		return false;
	}
	return true;
}

void Write_Set(Writer &out, const PropertySet &set)
{
	out.Guid(set.Format);
	out.Guid(set.Class);
	out.U32(set.Flags);
	out.U16(set.CodePage);
	out.Time(set.Created);
	out.Time(set.Modified);
	out.Time(set.Accessed);
	out.U32((DWORD)set.Properties.size());
	for (size_t i = 0; i < set.Properties.size(); ++i) {
		out.U32(set.Properties[i].Id);
		Write_Value(out, set.Properties[i].Value);
	}
	out.U32((DWORD)set.Names.size());
	for (size_t i = 0; i < set.Names.size(); ++i) {
		out.U32(set.Names[i].Id);
		out.Text(set.Names[i].Name);
	}
}

PropertySet *Read_Set(Reader &in)
{
	PropertySet *set = new PropertySet(in.Guid());
	set->Class = in.Guid();
	set->Flags = in.U32();
	set->CodePage = in.U16();
	set->Created = in.Time();
	set->Modified = in.Time();
	set->Accessed = in.Time();
	DWORD count = in.U32();
	for (DWORD i = 0; i < count && !in.Failed; ++i) {
		Property property;
		property.Id = in.U32();
		if (!Read_Value(in, property.Value)) {
			break;
		}
		set->Properties.push_back(property);
	}
	count = in.U32();
	for (DWORD i = 0; i < count && !in.Failed; ++i) {
		PropertyName name;
		name.Id = in.U32();
		name.Name = in.Text();
		if (name.Name == NULL) {
			break;
		}
		set->Names.push_back(name);
	}
	if (in.Failed) {
		set->Release();
		return NULL;
	}
	return set;
}

void Write_Element(Writer &out, Element &element)
{
	out.U32(element.Type);
	out.Text(element.Name);
	out.Guid(element.Class);
	out.U32(element.StateBits);
	out.Time(element.Created);
	out.Time(element.Modified);
	if (element.Type == STGTY_STREAM) {
		out.U32(element.Data->Size());
		out.Bytes(element.Data->Bytes(), element.Data->Size());
		return;
	}
	out.U32((DWORD)element.Sets.size());
	for (size_t i = 0; i < element.Sets.size(); ++i) {
		Write_Set(out, *element.Sets[i]);
	}
	out.U32((DWORD)element.Children.size());
	for (size_t i = 0; i < element.Children.size(); ++i) {
		Write_Element(out, *element.Children[i]);
	}
}

Element *Read_Element(Reader &in, int depth)
{
	DWORD type = in.U32();
	OLECHAR *name = in.Text();
	if (in.Failed || depth > 64 || (type != STGTY_STREAM && type != STGTY_STORAGE)) {
		CoTaskMemFree(name);
		return NULL;
	}
	Element *element = new Element(name, type);
	CoTaskMemFree(name);
	element->Class = in.Guid();
	element->StateBits = in.U32();
	element->Created = in.Time();
	element->Modified = in.Time();
	element->Accessed = element->Modified;
	if (type == STGTY_STREAM) {
		DWORD size = in.U32();
		if (in.Failed || size > in.Remaining() || !element->Data->Resize(size)) {
			element->Release();
			return NULL;
		}
		in.Bytes(element->Data->Bytes(), size);
		return element;
	}
	DWORD count = in.U32();
	for (DWORD i = 0; i < count && !in.Failed; ++i) {
		PropertySet *set = Read_Set(in);
		if (set == NULL) {
			break;
		}
		element->Sets.push_back(set);
	}
	count = in.U32();
	for (DWORD i = 0; i < count && !in.Failed; ++i) {
		Element *child = Read_Element(in, depth + 1);
		if (child == NULL) {
			in.Failed = true;
			break;
		}
		element->Children.push_back(child);
	}
	if (in.Failed) {
		element->Release();
		return NULL;
	}
	return element;
}

// Converts a storage file name to the multibyte form the file functions take.
bool Narrow_Path(const OLECHAR *name, char *path, int size)
{
	return WideCharToMultiByte(CP_ACP, 0, name, -1, path, size, NULL, NULL) > 0;
}

HRESULT Load_File(const char *path, std::vector<BYTE> &bytes)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return STG_E_FILENOTFOUND;
	}
	DWORD size = GetFileSize(file, NULL);
	HRESULT hr = S_OK;
	if (size == INVALID_FILE_SIZE) {
		hr = STG_E_READFAULT;
	} else {
		bytes.resize(size);
		DWORD count = 0;
		if (size != 0 && (!ReadFile(file, bytes.data(), size, &count, NULL) || count != size)) {
			hr = STG_E_READFAULT;
		}
	}
	CloseHandle(file);
	return hr;
}

// Owns the element tree of one docfile and saves it to its file.
class Docfile : public Counted
{
public:
	// Takes over the caller's reference to the root.
	Docfile(Element *root, const char *path, DWORD mode) :
		Root(root),
		Path(path == NULL ? NULL : strdup(path)),
		Mode(mode),
		Changes(0),
		Saved(0)
	{
		Saved = Signature();
	}

	~Docfile(void)
	{
		if (Path != NULL && Can_Write(Mode)) {
			Flush(false);
		}
		if (Mode & STGM_DELETEONRELEASE) {
			if (Path != NULL) {
				DeleteFileA(Path);
			}
		}
		Root->Release();
		free(Path);
	}

	ULONG Signature(void) const { return Changes + Root->Signature(); }

	// Writes the tree to a temporary file that then replaces the docfile.
	HRESULT Flush(bool always)
	{
		if (Path == NULL || !Can_Write(Mode)) {
			return S_OK;
		}
		ULONG signature = Signature();
		if (!always && signature == Saved) {
			return S_OK;
		}
		Writer out;
		out.Bytes(FILE_MAGIC, sizeof(FILE_MAGIC));
		Write_Element(out, *Root);

		size_t length = strlen(Path);
		char *temporary = (char *)malloc(length + 5);
		if (temporary == NULL) {
			return E_OUTOFMEMORY;
		}
		memcpy(temporary, Path, length);
		memcpy(temporary + length, ".tmp", 5);

		HRESULT hr = S_OK;
		HANDLE file = CreateFileA(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (file == INVALID_HANDLE_VALUE) {
			hr = STG_E_ACCESSDENIED;
		} else {
			DWORD written = 0;
			BOOL ok = WriteFile(file, out.Out.data(), (DWORD)out.Out.size(), &written, NULL);
			CloseHandle(file);
			if (!ok || written != out.Out.size()) {
				DeleteFileA(temporary);
				hr = STG_E_WRITEFAULT;
			} else if (!MoveFileExA(temporary, Path, MOVEFILE_REPLACE_EXISTING)) {
				DeleteFileA(temporary);
				hr = STG_E_WRITEFAULT;
			}
		}
		free(temporary);
		if (SUCCEEDED(hr)) {
			Saved = signature;
		}
		return hr;
	}

	void Changed(void) { ++Changes; }

	Element *Root;
	char *Path;
	DWORD Mode;
	ULONG Changes;
	ULONG Saved;
};

STATSTG Element_Stat(Element &element, DWORD mode, DWORD flags)
{
	STATSTG stat;
	memset(&stat, 0, sizeof(stat));
	if ((flags & STATFLAG_NONAME) == 0 && element.Name != NULL) {
		stat.pwcsName = RA2_Com_Copy_String(element.Name);
	}
	stat.type = element.Type;
	if (element.Data != NULL) {
		stat.cbSize.QuadPart = element.Data->Size();
	}
	stat.mtime = element.Modified;
	stat.ctime = element.Created;
	stat.atime = element.Accessed;
	stat.grfMode = mode;
	stat.clsid = element.Class;
	stat.grfStateBits = element.StateBits;
	return stat;
}

void Copy_Item(const STATSTG &from, STATSTG &to)
{
	to = from;
	to.pwcsName = from.pwcsName == NULL ? NULL : RA2_Com_Copy_String(from.pwcsName);
}
void Free_Item(STATSTG &item) { CoTaskMemFree(item.pwcsName); }

void Copy_Item(const STATPROPSTG &from, STATPROPSTG &to)
{
	to = from;
	to.lpwstrName = from.lpwstrName == NULL ? NULL : RA2_Com_Copy_String(from.lpwstrName);
}
void Free_Item(STATPROPSTG &item) { CoTaskMemFree(item.lpwstrName); }

void Copy_Item(const STATPROPSETSTG &from, STATPROPSETSTG &to) { to = from; }
void Free_Item(STATPROPSETSTG &) {}

// Enumerates a snapshot taken when it was made; Next hands out copies the caller frees.
template<class Interface, class Item, const IID *Iid>
class Enumerator : public Interface
{
public:
	Enumerator(void) : References(1), Position(0) {}

	~Enumerator(void)
	{
		for (size_t i = 0; i < Items.size(); ++i) {
			Free_Item(Items[i]);
		}
	}

	STDMETHODIMP QueryInterface(REFIID riid, void **object)
	{
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == IID_IUnknown || riid == *Iid) {
			*object = static_cast<Interface *>(this);
			AddRef();
			return S_OK;
		}
		*object = NULL;
		return E_NOINTERFACE;
	}

	STDMETHODIMP_(ULONG) AddRef(void) { return ++References; }

	STDMETHODIMP_(ULONG) Release(void)
	{
		ULONG count = --References;
		if (count == 0) {
			delete this;
		}
		return count;
	}

	STDMETHODIMP Next(ULONG celt, Item *rgelt, ULONG *pceltFetched)
	{
		if (rgelt == NULL || (celt > 1 && pceltFetched == NULL)) {
			return STG_E_INVALIDPOINTER;
		}
		ULONG count = 0;
		while (count < celt && Position < Items.size()) {
			Copy_Item(Items[Position++], rgelt[count++]);
		}
		if (pceltFetched != NULL) {
			*pceltFetched = count;
		}
		return count == celt ? S_OK : S_FALSE;
	}

	STDMETHODIMP Skip(ULONG celt)
	{
		size_t left = Items.size() - Position;
		if (celt > left) {
			Position = Items.size();
			return S_FALSE;
		}
		Position += celt;
		return S_OK;
	}

	STDMETHODIMP Reset(void)
	{
		Position = 0;
		return S_OK;
	}

	STDMETHODIMP Clone(Interface **ppenum)
	{
		if (ppenum == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		Enumerator *clone = new Enumerator();
		for (size_t i = 0; i < Items.size(); ++i) {
			Item copy;
			Copy_Item(Items[i], copy);
			clone->Items.push_back(copy);
		}
		clone->Position = Position;
		*ppenum = clone;
		return S_OK;
	}

	// Takes ownership of an item's allocations.
	void Add(const Item &item) { Items.push_back(item); }

private:
	ULONG References;
	size_t Position;
	std::vector<Item> Items;
};

typedef Enumerator<IEnumSTATSTG, STATSTG, &IID_IEnumSTATSTG> ElementEnumerator;
typedef Enumerator<IEnumSTATPROPSTG, STATPROPSTG, &IID_IEnumSTATPROPSTG> PropertyEnumerator;
typedef Enumerator<IEnumSTATPROPSETSTG, STATPROPSETSTG, &IID_IEnumSTATPROPSETSTG> SetEnumerator;

class PropertyStorage : public IPropertyStorage
{
public:
	PropertyStorage(Docfile *doc, Element *owner, PropertySet *set, DWORD mode) :
		References(1),
		Doc(doc),
		Owner(owner),
		Set(set),
		Mode(mode)
	{
		Doc->Add_Ref();
		Owner->Add_Ref();
		Set->Add_Ref();
	}

	~PropertyStorage(void)
	{
		Set->Release();
		Owner->Release();
		Doc->Release();
	}

	STDMETHODIMP QueryInterface(REFIID riid, void **object)
	{
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == IID_IUnknown || riid == IID_IPropertyStorage) {
			*object = static_cast<IPropertyStorage *>(this);
			AddRef();
			return S_OK;
		}
		*object = NULL;
		return E_NOINTERFACE;
	}

	STDMETHODIMP_(ULONG) AddRef(void) { return ++References; }

	STDMETHODIMP_(ULONG) Release(void)
	{
		ULONG count = --References;
		if (count == 0) {
			delete this;
		}
		return count;
	}

	STDMETHODIMP ReadMultiple(ULONG cpspec, const PROPSPEC rgpspec[], PROPVARIANT rgpropvar[])
	{
		if (cpspec == 0) {
			return S_FALSE;
		}
		if (rgpspec == NULL || rgpropvar == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		bool found = false;
		for (ULONG i = 0; i < cpspec; ++i) {
			memset(&rgpropvar[i], 0, sizeof(rgpropvar[i]));
			PROPID id;
			if (!Resolve(rgpspec[i], id)) {
				continue;
			}
			if (id == PID_CODEPAGE) {
				rgpropvar[i].vt = VT_I2;
				rgpropvar[i].iVal = (SHORT)Set->CodePage;
				found = true;
				continue;
			}
			Property *property = Set->Find(id);
			if (property == NULL) {
				continue;
			}
			HRESULT hr = Copy_Value(property->Value, rgpropvar[i]);
			if (FAILED(hr)) {
				FreePropVariantArray(i, rgpropvar);
				return hr;
			}
			found = true;
		}
		return found ? S_OK : S_FALSE;
	}

	STDMETHODIMP WriteMultiple(ULONG cpspec, const PROPSPEC rgpspec[], const PROPVARIANT rgpropvar[], PROPID propidNameFirst)
	{
		if (cpspec == 0) {
			return S_OK;
		}
		if (rgpspec == NULL || rgpropvar == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		for (ULONG i = 0; i < cpspec; ++i) {
			PROPID id;
			if (rgpspec[i].ulKind == PRSPEC_LPWSTR) {
				if (rgpspec[i].lpwstr == NULL) {
					return STG_E_INVALIDPARAMETER;
				}
				if (!Set->Id_Of(rgpspec[i].lpwstr, id)) {
					id = propidNameFirst < PID_FIRST_USABLE ? PID_FIRST_USABLE : propidNameFirst;
					while (Set->Find(id) != NULL || Set->Find_Name(id) != NULL) {
						++id;
					}
					PropertyName name;
					name.Id = id;
					name.Name = RA2_Com_Copy_String(rgpspec[i].lpwstr);
					Set->Names.push_back(name);
				}
			} else if (rgpspec[i].ulKind == PRSPEC_PROPID) {
				id = rgpspec[i].propid;
			} else {
				return STG_E_INVALIDPARAMETER;
			}
			if (id == PID_DICTIONARY || id == PID_ILLEGAL) {
				return STG_E_INVALIDPARAMETER;
			}
			if (id == PID_CODEPAGE) {
				if (rgpropvar[i].vt != VT_I2) {
					return STG_E_INVALIDPARAMETER;
				}
				Set->CodePage = (WORD)rgpropvar[i].iVal;
				continue;
			}
			PROPVARIANT copy;
			HRESULT hr = Copy_Value(rgpropvar[i], copy);
			if (FAILED(hr)) {
				return hr;
			}
			Property *property = Set->Find(id);
			if (property != NULL) {
				PropVariantClear(&property->Value);
				property->Value = copy;
			} else {
				Property added;
				added.Id = id;
				added.Value = copy;
				Set->Properties.push_back(added);
			}
		}
		Changed();
		return S_OK;
	}

	STDMETHODIMP DeleteMultiple(ULONG cpspec, const PROPSPEC rgpspec[])
	{
		if (cpspec != 0 && rgpspec == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		for (ULONG i = 0; i < cpspec; ++i) {
			PROPID id;
			if (!Resolve(rgpspec[i], id)) {
				continue;
			}
			for (size_t p = 0; p < Set->Properties.size(); ++p) {
				if (Set->Properties[p].Id == id) {
					PropVariantClear(&Set->Properties[p].Value);
					Set->Properties.erase(Set->Properties.begin() + p);
					break;
				}
			}
		}
		Changed();
		return S_OK;
	}

	STDMETHODIMP ReadPropertyNames(ULONG cpropid, const PROPID rgpropid[], LPOLESTR rglpwstrName[])
	{
		if (cpropid != 0 && (rgpropid == NULL || rglpwstrName == NULL)) {
			return STG_E_INVALIDPOINTER;
		}
		bool found = false;
		for (ULONG i = 0; i < cpropid; ++i) {
			PropertyName *name = Set->Find_Name(rgpropid[i]);
			rglpwstrName[i] = name == NULL ? NULL : RA2_Com_Copy_String(name->Name);
			found = found || name != NULL;
		}
		return found ? S_OK : S_FALSE;
	}

	STDMETHODIMP WritePropertyNames(ULONG cpropid, const PROPID rgpropid[], const LPOLESTR rglpwstrName[])
	{
		if (cpropid != 0 && (rgpropid == NULL || rglpwstrName == NULL)) {
			return STG_E_INVALIDPOINTER;
		}
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		for (ULONG i = 0; i < cpropid; ++i) {
			if (rgpropid[i] < PID_FIRST_USABLE || rglpwstrName[i] == NULL) {
				return STG_E_INVALIDPARAMETER;
			}
			PropertyName *name = Set->Find_Name(rgpropid[i]);
			OLECHAR *copy = RA2_Com_Copy_String(rglpwstrName[i]);
			if (name != NULL) {
				CoTaskMemFree(name->Name);
				name->Name = copy;
			} else {
				PropertyName added;
				added.Id = rgpropid[i];
				added.Name = copy;
				Set->Names.push_back(added);
			}
		}
		Changed();
		return S_OK;
	}

	STDMETHODIMP DeletePropertyNames(ULONG cpropid, const PROPID rgpropid[])
	{
		if (cpropid != 0 && rgpropid == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		for (ULONG i = 0; i < cpropid; ++i) {
			for (size_t n = 0; n < Set->Names.size(); ++n) {
				if (Set->Names[n].Id == rgpropid[i]) {
					CoTaskMemFree(Set->Names[n].Name);
					Set->Names.erase(Set->Names.begin() + n);
					break;
				}
			}
		}
		Changed();
		return S_OK;
	}

	STDMETHODIMP Commit(DWORD grfCommitFlags) { return Doc->Flush(false); }
	STDMETHODIMP Revert(void) { return S_OK; }

	STDMETHODIMP Enum(IEnumSTATPROPSTG **ppenum)
	{
		if (ppenum == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		PropertyEnumerator *list = new PropertyEnumerator();
		for (size_t i = 0; i < Set->Properties.size(); ++i) {
			STATPROPSTG item;
			item.propid = Set->Properties[i].Id;
			item.vt = Set->Properties[i].Value.vt;
			PropertyName *name = Set->Find_Name(item.propid);
			item.lpwstrName = name == NULL ? NULL : RA2_Com_Copy_String(name->Name);
			list->Add(item);
		}
		*ppenum = list;
		return S_OK;
	}

	STDMETHODIMP SetTimes(const FILETIME *pctime, const FILETIME *patime, const FILETIME *pmtime)
	{
		if (pctime != NULL) {
			Set->Created = *pctime;
		}
		if (patime != NULL) {
			Set->Accessed = *patime;
		}
		if (pmtime != NULL) {
			Set->Modified = *pmtime;
		}
		Doc->Changed();
		return S_OK;
	}

	STDMETHODIMP SetClass(REFCLSID clsid)
	{
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		Set->Class = clsid;
		Doc->Changed();
		return S_OK;
	}

	STDMETHODIMP Stat(STATPROPSETSTG *pstatpsstg)
	{
		if (pstatpsstg == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		pstatpsstg->fmtid = Set->Format;
		pstatpsstg->clsid = Set->Class;
		pstatpsstg->grfFlags = Set->Flags;
		pstatpsstg->mtime = Set->Modified;
		pstatpsstg->ctime = Set->Created;
		pstatpsstg->atime = Set->Accessed;
		pstatpsstg->dwOSVersion = 0;
		return S_OK;
	}

private:
	bool Resolve(const PROPSPEC &spec, PROPID &id)
	{
		if (spec.ulKind == PRSPEC_PROPID) {
			id = spec.propid;
			return true;
		}
		if (spec.ulKind == PRSPEC_LPWSTR && spec.lpwstr != NULL) {
			return Set->Id_Of(spec.lpwstr, id);
		}
		return false;
	}

	void Changed(void)
	{
		RA2_Com_File_Time_Now(&Set->Modified);
		Doc->Changed();
	}

	ULONG References;
	Docfile *Doc;
	Element *Owner;
	PropertySet *Set;
	DWORD Mode;
};

class Storage : public IStorage, public IPropertySetStorage
{
public:
	Storage(Docfile *doc, Element *element, DWORD mode) :
		References(1),
		Doc(doc),
		Node(element),
		Mode(mode)
	{
		Doc->Add_Ref();
		Node->Add_Ref();
	}

	~Storage(void)
	{
		Node->Release();
		Doc->Release();
	}

	Element *Node_Of(void) { return Node; }

	STDMETHODIMP QueryInterface(REFIID riid, void **object)
	{
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == IID_IUnknown || riid == IID_IStorage || riid == IID_RA2Storage) {
			*object = static_cast<IStorage *>(this);
		} else if (riid == IID_IPropertySetStorage) {
			*object = static_cast<IPropertySetStorage *>(this);
		} else {
			*object = NULL;
			return E_NOINTERFACE;
		}
		AddRef();
		return S_OK;
	}

	STDMETHODIMP_(ULONG) AddRef(void) { return ++References; }

	STDMETHODIMP_(ULONG) Release(void)
	{
		ULONG count = --References;
		if (count == 0) {
			delete this;
		}
		return count;
	}

	STDMETHODIMP CreateStream(const OLECHAR *pwcsName, DWORD grfMode, DWORD reserved1, DWORD reserved2, IStream **ppstm)
	{
		if (ppstm == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		*ppstm = NULL;
		Element *element = NULL;
		HRESULT hr = Create_Element(pwcsName, grfMode, STGTY_STREAM, element);
		if (FAILED(hr)) {
			return hr;
		}
		*ppstm = RA2_Com_Memory_Stream(element->Data, element->Name, grfMode);
		return *ppstm == NULL ? E_OUTOFMEMORY : S_OK;
	}

	STDMETHODIMP OpenStream(const OLECHAR *pwcsName, void *reserved1, DWORD grfMode, DWORD reserved2, IStream **ppstm)
	{
		if (ppstm == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		*ppstm = NULL;
		HRESULT hr = Check_Name(pwcsName);
		if (FAILED(hr)) {
			return hr;
		}
		if (Can_Write(grfMode) && !Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		Element *element = Node->Find(pwcsName);
		if (element == NULL || element->Type != STGTY_STREAM) {
			return STG_E_FILENOTFOUND;
		}
		*ppstm = RA2_Com_Memory_Stream(element->Data, element->Name, grfMode);
		return *ppstm == NULL ? E_OUTOFMEMORY : S_OK;
	}

	STDMETHODIMP CreateStorage(const OLECHAR *pwcsName, DWORD grfMode, DWORD reserved1, DWORD reserved2, IStorage **ppstg)
	{
		if (ppstg == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		*ppstg = NULL;
		Element *element = NULL;
		HRESULT hr = Create_Element(pwcsName, grfMode, STGTY_STORAGE, element);
		if (FAILED(hr)) {
			return hr;
		}
		*ppstg = new Storage(Doc, element, grfMode);
		return S_OK;
	}

	STDMETHODIMP OpenStorage(const OLECHAR *pwcsName, IStorage *pstgPriority, DWORD grfMode, SNB snbExclude, DWORD reserved, IStorage **ppstg)
	{
		if (ppstg == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		*ppstg = NULL;
		HRESULT hr = Check_Name(pwcsName);
		if (FAILED(hr)) {
			return hr;
		}
		if (Can_Write(grfMode) && !Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		Element *element = Node->Find(pwcsName);
		if (element == NULL || element->Type != STGTY_STORAGE) {
			return STG_E_FILENOTFOUND;
		}
		*ppstg = new Storage(Doc, element, grfMode);
		return S_OK;
	}

	STDMETHODIMP CopyTo(DWORD ciidExclude, const IID *rgiidExclude, SNB snbExclude, IStorage *pstgDest)
	{
		if (pstgDest == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		bool skip_streams = false;
		bool skip_storages = false;
		bool skip_sets = false;
		for (DWORD i = 0; rgiidExclude != NULL && i < ciidExclude; ++i) {
			skip_streams = skip_streams || rgiidExclude[i] == IID_IStream;
			skip_storages = skip_storages || rgiidExclude[i] == IID_IStorage;
			skip_sets = skip_sets || rgiidExclude[i] == IID_IPropertySetStorage;
		}
		for (size_t i = 0; i < Node->Children.size(); ++i) {
			Element *child = Node->Children[i];
			if (Excluded(snbExclude, child->Name)) {
				continue;
			}
			if ((child->Type == STGTY_STREAM && skip_streams) || (child->Type == STGTY_STORAGE && skip_storages)) {
				continue;
			}
			HRESULT hr = Copy_Element(child, pstgDest, child->Name);
			if (FAILED(hr)) {
				return hr;
			}
		}
		if (!skip_sets) {
			Copy_Sets(Node, pstgDest);
		}
		pstgDest->SetClass(Node->Class);
		pstgDest->SetStateBits(Node->StateBits, 0xFFFFFFFF);
		return S_OK;
	}

	STDMETHODIMP MoveElementTo(const OLECHAR *pwcsName, IStorage *pstgDest, const OLECHAR *pwcsNewName, DWORD grfFlags)
	{
		if (pstgDest == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		HRESULT hr = Check_Name(pwcsName);
		if (SUCCEEDED(hr)) {
			hr = Check_Name(pwcsNewName);
		}
		if (FAILED(hr)) {
			return hr;
		}
		int index = Node->Index_Of(pwcsName);
		if (index < 0) {
			return STG_E_FILENOTFOUND;
		}
		if (grfFlags == STGMOVE_MOVE && !Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		Element *element = Node->Children[index];
		element->Add_Ref();
		hr = Copy_Element(element, pstgDest, pwcsNewName);
		if (SUCCEEDED(hr) && grfFlags == STGMOVE_MOVE) {
			index = Node->Index_Of(pwcsName);
			if (index >= 0 && Node->Children[index] == element) {
				Remove_Child(index);
				Changed();
			}
		}
		element->Release();
		return hr;
	}

	STDMETHODIMP Commit(DWORD grfCommitFlags) { return Doc->Flush(false); }
	STDMETHODIMP Revert(void) { return S_OK; }

	STDMETHODIMP EnumElements(DWORD reserved1, void *reserved2, DWORD reserved3, IEnumSTATSTG **ppenum)
	{
		if (ppenum == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		ElementEnumerator *list = new ElementEnumerator();
		for (size_t i = 0; i < Node->Children.size(); ++i) {
			list->Add(Element_Stat(*Node->Children[i], 0, STATFLAG_DEFAULT));
		}
		*ppenum = list;
		return S_OK;
	}

	STDMETHODIMP DestroyElement(const OLECHAR *pwcsName)
	{
		HRESULT hr = Check_Name(pwcsName);
		if (FAILED(hr)) {
			return hr;
		}
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		int index = Node->Index_Of(pwcsName);
		if (index < 0) {
			return STG_E_FILENOTFOUND;
		}
		Remove_Child(index);
		Changed();
		return S_OK;
	}

	STDMETHODIMP RenameElement(const OLECHAR *pwcsOldName, const OLECHAR *pwcsNewName)
	{
		HRESULT hr = Check_Name(pwcsOldName);
		if (SUCCEEDED(hr)) {
			hr = Check_Name(pwcsNewName);
		}
		if (FAILED(hr)) {
			return hr;
		}
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		Element *element = Node->Find(pwcsOldName);
		if (element == NULL) {
			return STG_E_FILENOTFOUND;
		}
		Element *other = Node->Find(pwcsNewName);
		if (other != NULL && other != element) {
			return STG_E_FILEALREADYEXISTS;
		}
		OLECHAR *name = RA2_Com_Copy_String(pwcsNewName);
		if (name == NULL) {
			return E_OUTOFMEMORY;
		}
		CoTaskMemFree(element->Name);
		element->Name = name;
		Changed();
		return S_OK;
	}

	STDMETHODIMP SetElementTimes(const OLECHAR *pwcsName, const FILETIME *pctime, const FILETIME *patime, const FILETIME *pmtime)
	{
		Element *element = Node;
		if (pwcsName != NULL) {
			element = Node->Find(pwcsName);
			if (element == NULL) {
				return STG_E_FILENOTFOUND;
			}
		}
		if (pctime != NULL) {
			element->Created = *pctime;
		}
		if (patime != NULL) {
			element->Accessed = *patime;
		}
		if (pmtime != NULL) {
			element->Modified = *pmtime;
		}
		Doc->Changed();
		return S_OK;
	}

	STDMETHODIMP SetClass(REFCLSID clsid)
	{
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		Node->Class = clsid;
		Doc->Changed();
		return S_OK;
	}

	STDMETHODIMP SetStateBits(DWORD grfStateBits, DWORD grfMask)
	{
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		Node->StateBits = (Node->StateBits & ~grfMask) | (grfStateBits & grfMask);
		Doc->Changed();
		return S_OK;
	}

	STDMETHODIMP Stat(STATSTG *pstatstg, DWORD grfStatFlag)
	{
		if (pstatstg == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		*pstatstg = Element_Stat(*Node, Mode, grfStatFlag);
		if (Node == Doc->Root && Doc->Path != NULL && (grfStatFlag & STATFLAG_NONAME) == 0) {
			CoTaskMemFree(pstatstg->pwcsName);
			int length = MultiByteToWideChar(CP_ACP, 0, Doc->Path, -1, NULL, 0);
			pstatstg->pwcsName = (LPOLESTR)CoTaskMemAlloc(length * sizeof(OLECHAR));
			if (pstatstg->pwcsName != NULL) {
				MultiByteToWideChar(CP_ACP, 0, Doc->Path, -1, pstatstg->pwcsName, length);
			}
		}
		return S_OK;
	}

	STDMETHODIMP Create(REFFMTID rfmtid, const CLSID *pclsid, DWORD grfFlags, DWORD grfMode, IPropertyStorage **ppprstg)
	{
		if (ppprstg == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		*ppprstg = NULL;
		if (!Can_Write(Mode) || !Can_Write(grfMode)) {
			return STG_E_ACCESSDENIED;
		}
		int index = Node->Set_Index(rfmtid);
		if (index >= 0) {
			if ((grfMode & STGM_CREATE) == 0) {
				return STG_E_FILEALREADYEXISTS;
			}
			Node->Sets[index]->Release();
			Node->Sets.erase(Node->Sets.begin() + index);
		}
		PropertySet *set = new PropertySet(rfmtid);
		set->Class = pclsid != NULL ? *pclsid : GUID_NULL;
		set->Flags = grfFlags;
		Node->Sets.push_back(set);
		Changed();
		*ppprstg = new PropertyStorage(Doc, Node, set, grfMode);
		return S_OK;
	}

	STDMETHODIMP Open(REFFMTID rfmtid, DWORD grfMode, IPropertyStorage **ppprstg)
	{
		if (ppprstg == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		*ppprstg = NULL;
		if (Can_Write(grfMode) && !Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		int index = Node->Set_Index(rfmtid);
		if (index < 0) {
			return STG_E_FILENOTFOUND;
		}
		*ppprstg = new PropertyStorage(Doc, Node, Node->Sets[index], grfMode);
		return S_OK;
	}

	STDMETHODIMP Delete(REFFMTID rfmtid)
	{
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		int index = Node->Set_Index(rfmtid);
		if (index < 0) {
			return STG_E_FILENOTFOUND;
		}
		Node->Sets[index]->Release();
		Node->Sets.erase(Node->Sets.begin() + index);
		Changed();
		return S_OK;
	}

	STDMETHODIMP Enum(IEnumSTATPROPSETSTG **ppenum)
	{
		if (ppenum == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		SetEnumerator *list = new SetEnumerator();
		for (size_t i = 0; i < Node->Sets.size(); ++i) {
			STATPROPSETSTG item;
			PropertySet *set = Node->Sets[i];
			item.fmtid = set->Format;
			item.clsid = set->Class;
			item.grfFlags = set->Flags;
			item.mtime = set->Modified;
			item.ctime = set->Created;
			item.atime = set->Accessed;
			item.dwOSVersion = 0;
			list->Add(item);
		}
		*ppenum = list;
		return S_OK;
	}

private:
	void Changed(void)
	{
		Node->Touch();
		Doc->Changed();
	}

	// Keeps the docfile's change total rising when an element and its counters go away.
	void Remove_Child(int index)
	{
		Doc->Changes += Node->Children[index]->Signature() + 1;
		Node->Remove(index);
	}

	static bool Excluded(SNB exclude, const OLECHAR *name)
	{
		for (; exclude != NULL && *exclude != NULL; ++exclude) {
			if (RA2_Com_Same_Name(*exclude, name)) {
				return true;
			}
		}
		return false;
	}

	HRESULT Create_Element(const OLECHAR *name, DWORD mode, DWORD type, Element *&created)
	{
		HRESULT hr = Check_Name(name);
		if (FAILED(hr)) {
			return hr;
		}
		if (!Can_Write(Mode)) {
			return STG_E_ACCESSDENIED;
		}
		int index = Node->Index_Of(name);
		if (index >= 0) {
			if ((mode & STGM_CREATE) == 0) {
				return STG_E_FILEALREADYEXISTS;
			}
			Remove_Child(index);
		}
		created = new Element(name, type);
		Node->Children.push_back(created);
		Changed();
		return S_OK;
	}

	// Copies property sets directly when the target is a storage of this runtime.
	static void Copy_Sets(Element *from, IStorage *target)
	{
		IStorage *own = NULL;
		if (from->Sets.empty() || FAILED(target->QueryInterface(IID_RA2Storage, (void **)&own))) {
			return;
		}
		Storage *storage = static_cast<Storage *>(own);
		Element *to = storage->Node;
		for (size_t i = 0; i < from->Sets.size(); ++i) {
			PropertySet *source = from->Sets[i];
			int index = to->Set_Index(source->Format);
			if (index >= 0) {
				to->Sets[index]->Release();
				to->Sets.erase(to->Sets.begin() + index);
			}
			PropertySet *set = new PropertySet(source->Format);
			set->Class = source->Class;
			set->Flags = source->Flags;
			set->CodePage = source->CodePage;
			set->Created = source->Created;
			set->Modified = source->Modified;
			set->Accessed = source->Accessed;
			for (size_t p = 0; p < source->Properties.size(); ++p) {
				Property property;
				property.Id = source->Properties[p].Id;
				if (SUCCEEDED(Copy_Value(source->Properties[p].Value, property.Value))) {
					set->Properties.push_back(property);
				}
			}
			for (size_t n = 0; n < source->Names.size(); ++n) {
				PropertyName name;
				name.Id = source->Names[n].Id;
				name.Name = RA2_Com_Copy_String(source->Names[n].Name);
				set->Names.push_back(name);
			}
			to->Sets.push_back(set);
		}
		storage->Doc->Changed();
		own->Release();
	}

	HRESULT Copy_Element(Element *element, IStorage *target, const OLECHAR *name)
	{
		const DWORD mode = STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE;
		if (element->Type == STGTY_STREAM) {
			IStream *stream = NULL;
			HRESULT hr = target->CreateStream(name, mode, 0, 0, &stream);
			if (FAILED(hr)) {
				return hr;
			}
			// Copy through a private block, since the target may share this element's bytes.
			ULONG size = element->Data->Size();
			BYTE *copy = (BYTE *)malloc(size == 0 ? 1 : size);
			if (copy == NULL) {
				stream->Release();
				return E_OUTOFMEMORY;
			}
			memcpy(copy, element->Data->Bytes(), size);
			ULONG written = 0;
			hr = stream->Write(copy, size, &written);
			free(copy);
			stream->Release();
			return hr;
		}
		IStorage *child = NULL;
		HRESULT hr = target->CreateStorage(name, mode, 0, 0, &child);
		if (FAILED(hr)) {
			return hr;
		}
		Storage source(Doc, element, Mode);
		hr = source.CopyTo(0, NULL, NULL, child);
		child->Release();
		return hr;
	}

	ULONG References;
	Docfile *Doc;
	Element *Node;
	DWORD Mode;
};

HRESULT Open_Root(Element *root, const char *path, DWORD mode, IStorage **ppstgOpen)
{
	Docfile *doc = new Docfile(root, path, mode);
	Storage *storage = new Storage(doc, doc->Root, mode);
	doc->Release();
	*ppstgOpen = storage;
	return S_OK;
}

}

STDAPI StgCreateDocfile(const OLECHAR *pwcsName, DWORD grfMode, DWORD reserved, IStorage **ppstgOpen)
{
	if (ppstgOpen == NULL) {
		return STG_E_INVALIDPOINTER;
	}
	*ppstgOpen = NULL;
	if (!Can_Write(grfMode)) {
		return STG_E_INVALIDFLAG;
	}
	char path[MAX_PATH];
	if (pwcsName == NULL) {
		Element *root = new Element(L"Root Entry", STGTY_STORAGE);
		return Open_Root(root, NULL, grfMode | STGM_DELETEONRELEASE, ppstgOpen);
	}
	if (!Narrow_Path(pwcsName, path, sizeof(path))) {
		return STG_E_INVALIDNAME;
	}
	if ((grfMode & (STGM_CREATE | STGM_CONVERT)) == 0 && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
		return STG_E_FILEALREADYEXISTS;
	}
	Element *root = new Element(L"Root Entry", STGTY_STORAGE);
	Docfile *doc = new Docfile(root, path, grfMode);
	HRESULT hr = doc->Flush(true);
	if (FAILED(hr)) {
		doc->Mode = 0;
		doc->Release();
		return hr;
	}
	*ppstgOpen = new Storage(doc, doc->Root, grfMode);
	doc->Release();
	return S_OK;
}

STDAPI StgOpenStorage(const OLECHAR *pwcsName, IStorage *pstgPriority, DWORD grfMode, SNB snbExclude, DWORD reserved, IStorage **ppstgOpen)
{
	if (ppstgOpen == NULL) {
		return STG_E_INVALIDPOINTER;
	}
	*ppstgOpen = NULL;
	char path[MAX_PATH];
	if (pwcsName == NULL || !Narrow_Path(pwcsName, path, sizeof(path))) {
		return STG_E_INVALIDNAME;
	}
	std::vector<BYTE> bytes;
	HRESULT hr = Load_File(path, bytes);
	if (FAILED(hr)) {
		return hr;
	}
	if (bytes.size() < sizeof(FILE_MAGIC) || memcmp(bytes.data(), FILE_MAGIC, sizeof(FILE_MAGIC)) != 0) {
		return STG_E_FILEALREADYEXISTS;
	}
	Reader in(bytes.data() + sizeof(FILE_MAGIC), bytes.size() - sizeof(FILE_MAGIC));
	Element *root = Read_Element(in, 0);
	if (root == NULL || root->Type != STGTY_STORAGE) {
		if (root != NULL) {
			root->Release();
		}
		return STG_E_INVALIDHEADER;
	}
	for (SNB exclude = snbExclude; exclude != NULL && *exclude != NULL; ++exclude) {
		Element *element = root->Find(*exclude);
		if (element != NULL && element->Type == STGTY_STREAM) {
			element->Data->Resize(0);
		}
	}
	return Open_Root(root, path, grfMode & ~STGM_DELETEONRELEASE, ppstgOpen);
}

STDAPI StgIsStorageFile(const OLECHAR *pwcsName)
{
	char path[MAX_PATH];
	if (pwcsName == NULL || !Narrow_Path(pwcsName, path, sizeof(path))) {
		return STG_E_INVALIDNAME;
	}
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return STG_E_FILENOTFOUND;
	}
	BYTE magic[sizeof(FILE_MAGIC)];
	DWORD count = 0;
	BOOL ok = ReadFile(file, magic, sizeof(magic), &count, NULL);
	CloseHandle(file);
	return ok && count == sizeof(magic) && memcmp(magic, FILE_MAGIC, sizeof(magic)) == 0 ? S_OK : S_FALSE;
}
