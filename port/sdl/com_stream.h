// SPDX-License-Identifier: MIT
// Shared parts of the COM runtime: OLE strings, file times and the bytes behind memory streams.
#pragma once

#include <stddef.h>

size_t RA2_Com_String_Length(const OLECHAR *text);
// Copies a string into task memory; CoTaskMemFree releases it.
OLECHAR *RA2_Com_Copy_String(const OLECHAR *text);
// Compares two element names the way structured storage does, ignoring ASCII case.
bool RA2_Com_Same_Name(const OLECHAR *a, const OLECHAR *b);
void RA2_Com_File_Time_Now(FILETIME *time);

// Reference-counted bytes shared by every stream opened on one element or global memory block.
class RA2ComBuffer
{
public:
	// An empty buffer in its own memory; starts with one reference.
	static RA2ComBuffer *Create(void);
	// A buffer that keeps its bytes in a movable global block; a NULL handle allocates one.
	static RA2ComBuffer *Create_Global(HGLOBAL global, bool delete_on_release);

	void Add_Ref(void);
	void Release(void);

	ULONG Size(void) const { return Length; }
	bool Resize(ULONG size);
	BYTE *Bytes(void);
	HGLOBAL Global(void) const { return GlobalBlock; }

	// Counts the changes made, so an owner can tell whether the contents were modified.
	ULONG Changes;

private:
	RA2ComBuffer(void);
	~RA2ComBuffer(void);

	LONG References;
	BYTE *Data;
	ULONG Length;
	ULONG Capacity;
	HGLOBAL GlobalBlock;
	bool DeleteGlobal;
};

// A stream over shared bytes, starting at offset zero with one reference.
IStream *RA2_Com_Memory_Stream(RA2ComBuffer *buffer, const OLECHAR *name, DWORD mode);
