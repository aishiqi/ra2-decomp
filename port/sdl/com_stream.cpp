// SPDX-License-Identifier: MIT
// Memory streams: the IStream over shared bytes used by storages and CreateStreamOnHGlobal.
#include <windows.h>
#include <objbase.h>

#include "com_stream.h"

#include <stdlib.h>
#include <string.h>

RA2ComBuffer::RA2ComBuffer(void) :
	Changes(0),
	References(1),
	Data(NULL),
	Length(0),
	Capacity(0),
	GlobalBlock(NULL),
	DeleteGlobal(false)
{
}

RA2ComBuffer::~RA2ComBuffer(void)
{
	free(Data);
	if (GlobalBlock != NULL && DeleteGlobal) {
		GlobalFree(GlobalBlock);
	}
}

RA2ComBuffer *RA2ComBuffer::Create(void)
{
	return new RA2ComBuffer();
}

RA2ComBuffer *RA2ComBuffer::Create_Global(HGLOBAL global, bool delete_on_release)
{
	RA2ComBuffer *buffer = new RA2ComBuffer();
	if (global == NULL) {
		global = GlobalAlloc(GMEM_MOVEABLE | GMEM_NODISCARD, 0);
		if (global == NULL) {
			delete buffer;
			return NULL;
		}
		buffer->Length = 0;
	} else {
		buffer->Length = (ULONG)GlobalSize(global);
	}
	buffer->GlobalBlock = global;
	buffer->DeleteGlobal = delete_on_release;
	return buffer;
}

void RA2ComBuffer::Add_Ref(void)
{
	__atomic_add_fetch(&References, 1, __ATOMIC_SEQ_CST);
}

void RA2ComBuffer::Release(void)
{
	if (__atomic_sub_fetch(&References, 1, __ATOMIC_SEQ_CST) == 0) {
		delete this;
	}
}

bool RA2ComBuffer::Resize(ULONG size)
{
	if (GlobalBlock != NULL) {
		if (size > GlobalSize(GlobalBlock)) {
			HGLOBAL grown = GlobalReAlloc(GlobalBlock, size, GMEM_MOVEABLE);
			if (grown == NULL) {
				return false;
			}
			GlobalBlock = grown;
		}
	} else if (size > Capacity) {
		ULONG grown = Capacity < 256 ? 256 : Capacity;
		while (grown < size) {
			grown = grown > 0x7FFFFFFF ? size : grown * 2;
		}
		BYTE *data = (BYTE *)realloc(Data, grown);
		if (data == NULL) {
			return false;
		}
		Data = data;
		Capacity = grown;
	}
	if (size > Length) {
		memset(Bytes() + Length, 0, size - Length);
	}
	Length = size;
	++Changes;
	return true;
}

BYTE *RA2ComBuffer::Bytes(void)
{
	if (GlobalBlock != NULL) {
		BYTE *data = (BYTE *)GlobalLock(GlobalBlock);
		GlobalUnlock(GlobalBlock);
		return data;
	}
	return Data;
}

namespace {

// Identifies this runtime's own stream objects when queried; never handed out to the game.
const IID IID_RA2MemoryStream = {0x5241324D, 0x454D, 0x5354, {0x52, 0x45, 0x41, 0x4D, 0x00, 0x00, 0x00, 0x01}};

class MemoryStream : public IStream
{
public:
	MemoryStream(RA2ComBuffer *buffer, const OLECHAR *name, DWORD mode) :
		References(1),
		Buffer(buffer),
		Position(0),
		Name(name == NULL ? NULL : RA2_Com_Copy_String(name)),
		Mode(mode)
	{
		Buffer->Add_Ref();
	}

	~MemoryStream(void)
	{
		Buffer->Release();
		CoTaskMemFree(Name);
	}

	RA2ComBuffer *Shared_Buffer(void) { return Buffer; }

	STDMETHODIMP QueryInterface(REFIID riid, void **object)
	{
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == IID_IUnknown || riid == IID_ISequentialStream || riid == IID_IStream || riid == IID_RA2MemoryStream) {
			*object = static_cast<IStream *>(this);
			AddRef();
			return S_OK;
		}
		*object = NULL;
		return E_NOINTERFACE;
	}

	STDMETHODIMP_(ULONG) AddRef(void) { return __atomic_add_fetch(&References, 1, __ATOMIC_SEQ_CST); }

	STDMETHODIMP_(ULONG) Release(void)
	{
		ULONG count = __atomic_sub_fetch(&References, 1, __ATOMIC_SEQ_CST);
		if (count == 0) {
			delete this;
		}
		return count;
	}

	STDMETHODIMP Read(void *pv, ULONG cb, ULONG *pcbRead)
	{
		if (pv == NULL && cb != 0) {
			return STG_E_INVALIDPOINTER;
		}
		ULONG size = Buffer->Size();
		ULONG count = 0;
		if (Position < size) {
			count = (ULONGLONG)cb < size - Position ? cb : (ULONG)(size - Position);
			memcpy(pv, Buffer->Bytes() + Position, count);
			Position += count;
		}
		if (pcbRead != NULL) {
			*pcbRead = count;
		}
		return S_OK;
	}

	STDMETHODIMP Write(const void *pv, ULONG cb, ULONG *pcbWritten)
	{
		if (pcbWritten != NULL) {
			*pcbWritten = 0;
		}
		if (pv == NULL && cb != 0) {
			return STG_E_INVALIDPOINTER;
		}
		if ((Mode & (STGM_WRITE | STGM_READWRITE)) == 0) {
			return STG_E_ACCESSDENIED;
		}
		if (cb == 0) {
			return S_OK;
		}
		ULONGLONG end = Position + cb;
		if (end > 0xFFFFFFFFULL) {
			return STG_E_MEDIUMFULL;
		}
		if (end > Buffer->Size() && !Buffer->Resize((ULONG)end)) {
			return STG_E_MEDIUMFULL;
		}
		memcpy(Buffer->Bytes() + Position, pv, cb);
		Position = end;
		++Buffer->Changes;
		if (pcbWritten != NULL) {
			*pcbWritten = cb;
		}
		return S_OK;
	}

	STDMETHODIMP Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER *plibNewPosition)
	{
		LONGLONG base;
		switch (dwOrigin) {
			case STREAM_SEEK_SET:
				base = 0;
				break;
			case STREAM_SEEK_CUR:
				base = (LONGLONG)Position;
				break;
			case STREAM_SEEK_END:
				base = Buffer->Size();
				break;
			default:
				return STG_E_INVALIDFUNCTION;
		}
		LONGLONG target = base + dlibMove.QuadPart;
		if (target < 0) {
			return STG_E_INVALIDFUNCTION;
		}
		Position = (ULONGLONG)target;
		if (plibNewPosition != NULL) {
			plibNewPosition->QuadPart = Position;
		}
		return S_OK;
	}

	STDMETHODIMP SetSize(ULARGE_INTEGER libNewSize)
	{
		if (libNewSize.QuadPart > 0xFFFFFFFFULL) {
			return STG_E_MEDIUMFULL;
		}
		if ((Mode & (STGM_WRITE | STGM_READWRITE)) == 0) {
			return STG_E_ACCESSDENIED;
		}
		return Buffer->Resize((ULONG)libNewSize.QuadPart) ? S_OK : STG_E_MEDIUMFULL;
	}

	STDMETHODIMP CopyTo(IStream *pstm, ULARGE_INTEGER cb, ULARGE_INTEGER *pcbRead, ULARGE_INTEGER *pcbWritten)
	{
		if (pstm == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		ULONG size = Buffer->Size();
		ULONGLONG count = Position < size ? size - Position : 0;
		if (cb.QuadPart < count) {
			count = cb.QuadPart;
		}
		ULONG written = 0;
		HRESULT hr = S_OK;
		if (count != 0) {
			// Copy through a private block, since the target may share this buffer.
			BYTE *copy = (BYTE *)malloc((size_t)count);
			if (copy == NULL) {
				return E_OUTOFMEMORY;
			}
			memcpy(copy, Buffer->Bytes() + Position, (size_t)count);
			Position += count;
			hr = pstm->Write(copy, (ULONG)count, &written);
			free(copy);
		}
		if (pcbRead != NULL) {
			pcbRead->QuadPart = count;
		}
		if (pcbWritten != NULL) {
			pcbWritten->QuadPart = written;
		}
		return hr;
	}

	STDMETHODIMP Commit(DWORD grfCommitFlags) { return S_OK; }
	STDMETHODIMP Revert(void) { return S_OK; }
	STDMETHODIMP LockRegion(ULARGE_INTEGER libOffset, ULARGE_INTEGER cb, DWORD dwLockType) { return STG_E_INVALIDFUNCTION; }
	STDMETHODIMP UnlockRegion(ULARGE_INTEGER libOffset, ULARGE_INTEGER cb, DWORD dwLockType) { return STG_E_INVALIDFUNCTION; }

	STDMETHODIMP Stat(STATSTG *pstatstg, DWORD grfStatFlag)
	{
		if (pstatstg == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		memset(pstatstg, 0, sizeof(*pstatstg));
		if ((grfStatFlag & STATFLAG_NONAME) == 0 && Name != NULL) {
			pstatstg->pwcsName = RA2_Com_Copy_String(Name);
		}
		pstatstg->type = STGTY_STREAM;
		pstatstg->cbSize.QuadPart = Buffer->Size();
		pstatstg->grfMode = Mode;
		return S_OK;
	}

	STDMETHODIMP Clone(IStream **ppstm)
	{
		if (ppstm == NULL) {
			return STG_E_INVALIDPOINTER;
		}
		MemoryStream *clone = new MemoryStream(Buffer, Name, Mode);
		clone->Position = Position;
		*ppstm = clone;
		return S_OK;
	}

private:
	ULONG References;
	RA2ComBuffer *Buffer;
	ULONGLONG Position;
	OLECHAR *Name;
	DWORD Mode;
};

}

IStream *RA2_Com_Memory_Stream(RA2ComBuffer *buffer, const OLECHAR *name, DWORD mode)
{
	return new MemoryStream(buffer, name, mode);
}

STDAPI CreateStreamOnHGlobal(HGLOBAL hGlobal, BOOL fDeleteOnRelease, LPSTREAM *ppstm)
{
	if (ppstm == NULL) {
		return E_INVALIDARG;
	}
	*ppstm = NULL;
	RA2ComBuffer *buffer = RA2ComBuffer::Create_Global(hGlobal, fDeleteOnRelease != FALSE);
	if (buffer == NULL) {
		return E_OUTOFMEMORY;
	}
	*ppstm = RA2_Com_Memory_Stream(buffer, NULL, STGM_READWRITE);
	buffer->Release();
	return S_OK;
}

STDAPI GetHGlobalFromStream(LPSTREAM pstm, HGLOBAL *phglobal)
{
	if (phglobal == NULL) {
		return E_INVALIDARG;
	}
	*phglobal = NULL;
	if (pstm == NULL) {
		return E_INVALIDARG;
	}
	IStream *own = NULL;
	if (FAILED(pstm->QueryInterface(IID_RA2MemoryStream, (void **)&own))) {
		return E_INVALIDARG;
	}
	HGLOBAL global = static_cast<MemoryStream *>(own)->Shared_Buffer()->Global();
	own->Release();
	if (global == NULL) {
		return E_INVALIDARG;
	}
	*phglobal = global;
	return S_OK;
}
