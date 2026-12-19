// SPDX-License-Identifier: MIT
// Compiler COM support: _com_ptr_t smart pointers, _COM_SMARTPTR_TYPEDEF and _com_issue_error.
#pragma once
#include "win32.h"

#ifdef __cplusplus

#include <type_traits>

// Reports a failed HRESULT; this build has no exceptions, so it does not return.
void __stdcall _com_issue_error(HRESULT hr);
void __stdcall _com_issue_errorex(HRESULT hr, IUnknown *punk, REFIID riid);

class _com_error
{
public:
	explicit _com_error(HRESULT hr) : Result(hr) {}
	HRESULT Error() const { return Result; }

private:
	HRESULT Result;
};

template<class _Interface, const IID *_IID>
class _com_IIID
{
public:
	typedef _Interface Interface;

	static _Interface *GetInterfacePtr() { return NULL; }
	static const IID &GetIID() { return *_IID; }
};

template<class _IIID>
class _com_ptr_t
{
public:
	typedef _IIID ThisIIID;
	typedef typename _IIID::Interface Interface;

	static const IID &GetIID() { return _IIID::GetIID(); }

	_com_ptr_t() : Pointer(NULL) {}

	// Accepts only the null constant: NULL or 0.
	template<class N, typename std::enable_if<std::is_integral<N>::value, int>::type = 0>
	_com_ptr_t(N null) : Pointer(NULL)
	{
		if (null != 0) {
			_com_issue_error(E_POINTER);
		}
	}

	_com_ptr_t(decltype(nullptr)) : Pointer(NULL) {}

	_com_ptr_t(Interface *p) : Pointer(p) { _AddRef(); }

	_com_ptr_t(Interface *p, bool add_ref) : Pointer(p)
	{
		if (add_ref) {
			_AddRef();
		}
	}

	_com_ptr_t(const _com_ptr_t &that) : Pointer(that.Pointer) { _AddRef(); }

	explicit _com_ptr_t(const CLSID &clsid, IUnknown *outer = NULL, DWORD context = CLSCTX_ALL) : Pointer(NULL)
	{
		HRESULT hr = CreateInstance(clsid, outer, context);
		if (FAILED(hr) && hr != E_NOINTERFACE) {
			_com_issue_error(hr);
		}
	}

	// Any other interface pointer or smart pointer is queried for this interface.
	template<class P, typename std::enable_if<!std::is_integral<P>::value, int>::type = 0>
	_com_ptr_t(const P &p) : Pointer(NULL)
	{
		HRESULT hr = _QueryInterface(p);
		if (FAILED(hr) && hr != E_NOINTERFACE) {
			_com_issue_error(hr);
		}
	}

	~_com_ptr_t() { _Release(); }

	_com_ptr_t &operator=(Interface *p)
	{
		if (Pointer != p) {
			Interface *old = Pointer;
			Pointer = p;
			_AddRef();
			if (old != NULL) {
				old->Release();
			}
		}
		return *this;
	}

	_com_ptr_t &operator=(const _com_ptr_t &that) { return operator=(that.Pointer); }

	template<class N, typename std::enable_if<std::is_integral<N>::value, int>::type = 0>
	_com_ptr_t &operator=(N null)
	{
		if (null != 0) {
			_com_issue_error(E_POINTER);
		}
		_Release();
		Pointer = NULL;
		return *this;
	}

	_com_ptr_t &operator=(decltype(nullptr))
	{
		_Release();
		Pointer = NULL;
		return *this;
	}

	template<class P, typename std::enable_if<!std::is_integral<P>::value, int>::type = 0>
	_com_ptr_t &operator=(const P &p)
	{
		HRESULT hr = _QueryInterface(p);
		if (FAILED(hr) && hr != E_NOINTERFACE) {
			_com_issue_error(hr);
		}
		return *this;
	}

	void Attach(Interface *p)
	{
		_Release();
		Pointer = p;
	}

	void Attach(Interface *p, bool add_ref)
	{
		_Release();
		Pointer = p;
		if (add_ref) {
			_AddRef();
		}
	}

	Interface *Detach()
	{
		Interface *p = Pointer;
		Pointer = NULL;
		return p;
	}

	operator Interface *() const { return Pointer; }
	operator Interface &() const
	{
		if (Pointer == NULL) {
			_com_issue_error(E_POINTER);
		}
		return *Pointer;
	}

	Interface &operator*() const
	{
		if (Pointer == NULL) {
			_com_issue_error(E_POINTER);
		}
		return *Pointer;
	}

	// Releases the held interface so the pointer can be filled by an out parameter.
	Interface **operator&()
	{
		_Release();
		Pointer = NULL;
		return &Pointer;
	}

	Interface *operator->() const
	{
		if (Pointer == NULL) {
			_com_issue_error(E_POINTER);
		}
		return Pointer;
	}

	bool operator!() const { return Pointer == NULL; }

	template<class P, typename std::enable_if<!std::is_integral<P>::value, int>::type = 0>
	bool operator==(P p) const { return _CompareUnknown(p) == 0; }
	template<class P, typename std::enable_if<!std::is_integral<P>::value, int>::type = 0>
	bool operator!=(P p) const { return _CompareUnknown(p) != 0; }
	bool operator==(Interface *p) const { return Pointer == p; }
	bool operator!=(Interface *p) const { return Pointer != p; }
	bool operator==(const _com_ptr_t &p) const { return Pointer == p.Pointer; }
	bool operator!=(const _com_ptr_t &p) const { return Pointer != p.Pointer; }
	bool operator==(decltype(nullptr)) const { return Pointer == NULL; }
	bool operator!=(decltype(nullptr)) const { return Pointer != NULL; }
	bool operator==(decltype(NULL) null) const { return null == 0 ? Pointer == NULL : false; }
	bool operator!=(decltype(NULL) null) const { return null == 0 ? Pointer != NULL : true; }
	bool operator==(int null) const { return null == 0 ? Pointer == NULL : false; }
	bool operator!=(int null) const { return null == 0 ? Pointer != NULL : true; }

	void AddRef()
	{
		if (Pointer == NULL) {
			_com_issue_error(E_POINTER);
		}
		Pointer->AddRef();
	}

	void Release()
	{
		if (Pointer == NULL) {
			_com_issue_error(E_POINTER);
		}
		Pointer->Release();
		Pointer = NULL;
	}

	Interface *GetInterfacePtr() const { return Pointer; }
	Interface *&GetInterfacePtr() { return Pointer; }

	HRESULT CreateInstance(const CLSID &clsid, IUnknown *outer = NULL, DWORD context = CLSCTX_ALL)
	{
		_Release();
		Pointer = NULL;
		if (outer != NULL) {
			IUnknown *unknown = NULL;
			HRESULT hr = CoCreateInstance(clsid, outer, context, IID_IUnknown, (void **)&unknown);
			if (FAILED(hr)) {
				return hr;
			}
			hr = unknown->QueryInterface(GetIID(), (void **)&Pointer);
			unknown->Release();
			return hr;
		}
		return CoCreateInstance(clsid, outer, context, GetIID(), (void **)&Pointer);
	}

	HRESULT CreateInstance(LPCWSTR progid, IUnknown *outer = NULL, DWORD context = CLSCTX_ALL)
	{
		CLSID clsid;
		HRESULT hr = CLSIDFromProgID(progid, &clsid);
		if (FAILED(hr)) {
			return hr;
		}
		return CreateInstance(clsid, outer, context);
	}

	template<class Q>
	HRESULT QueryInterface(const IID &iid, Q *&p) const
	{
		if (Pointer == NULL) {
			return E_POINTER;
		}
		return Pointer->QueryInterface(iid, (void **)&p);
	}

	template<class Q>
	HRESULT QueryInterface(const IID &iid, Q **p) const
	{
		if (Pointer == NULL) {
			return E_POINTER;
		}
		return Pointer->QueryInterface(iid, (void **)p);
	}

private:
	Interface *Pointer;

	void _AddRef()
	{
		if (Pointer != NULL) {
			Pointer->AddRef();
		}
	}

	void _Release()
	{
		if (Pointer != NULL) {
			Pointer->Release();
		}
	}

	template<class P>
	static IUnknown *_Unknown(P *p) { return p == NULL ? NULL : reinterpret_cast<IUnknown *>(p); }

	template<class Q>
	static Q *_Raw(Q *p) { return p; }

	template<class Q>
	static typename Q::Interface *_Raw(const _com_ptr_t<Q> &p) { return p.GetInterfacePtr(); }

	template<class P>
	HRESULT _QueryInterface(const P &p)
	{
		HRESULT hr;
		auto raw = _Raw(p);
		if (raw != NULL) {
			Interface *result = NULL;
			hr = raw->QueryInterface(GetIID(), (void **)&result);
			_Release();
			Pointer = SUCCEEDED(hr) ? result : NULL;
		} else {
			_Release();
			Pointer = NULL;
			hr = E_NOINTERFACE;
		}
		return hr;
	}

	template<class P>
	int _CompareUnknown(P p) const
	{
		IUnknown *a = NULL;
		IUnknown *b = NULL;
		auto raw = _Raw(p);
		if (Pointer != NULL) {
			Pointer->QueryInterface(IID_IUnknown, (void **)&a);
			a->Release();
		}
		if (raw != NULL) {
			raw->QueryInterface(IID_IUnknown, (void **)&b);
			b->Release();
		}
		return (int)(a != b);
	}
};

#define _COM_SMARTPTR _com_ptr_t
#define _COM_SMARTPTR_LEVEL2 _com_IIID
#define _COM_SMARTPTR_TYPEDEF(Interface, IID) \
	typedef _com_ptr_t<_com_IIID<Interface, &IID> > Interface##Ptr

_COM_SMARTPTR_TYPEDEF(IUnknown, __uuidof(IUnknown));
_COM_SMARTPTR_TYPEDEF(IClassFactory, __uuidof(IClassFactory));
_COM_SMARTPTR_TYPEDEF(IMalloc, __uuidof(IMalloc));
_COM_SMARTPTR_TYPEDEF(ISequentialStream, __uuidof(ISequentialStream));
_COM_SMARTPTR_TYPEDEF(IStream, __uuidof(IStream));
_COM_SMARTPTR_TYPEDEF(IEnumSTATSTG, __uuidof(IEnumSTATSTG));
_COM_SMARTPTR_TYPEDEF(IStorage, __uuidof(IStorage));
_COM_SMARTPTR_TYPEDEF(IPropertyStorage, __uuidof(IPropertyStorage));
_COM_SMARTPTR_TYPEDEF(IPropertySetStorage, __uuidof(IPropertySetStorage));
_COM_SMARTPTR_TYPEDEF(IEnumSTATPROPSTG, __uuidof(IEnumSTATPROPSTG));
_COM_SMARTPTR_TYPEDEF(IEnumSTATPROPSETSTG, __uuidof(IEnumSTATPROPSETSTG));
_COM_SMARTPTR_TYPEDEF(IPersist, __uuidof(IPersist));
_COM_SMARTPTR_TYPEDEF(IPersistStream, __uuidof(IPersistStream));
_COM_SMARTPTR_TYPEDEF(IPersistStreamInit, __uuidof(IPersistStreamInit));
_COM_SMARTPTR_TYPEDEF(IEnumConnections, __uuidof(IEnumConnections));
_COM_SMARTPTR_TYPEDEF(IConnectionPoint, __uuidof(IConnectionPoint));
_COM_SMARTPTR_TYPEDEF(IEnumConnectionPoints, __uuidof(IEnumConnectionPoints));
_COM_SMARTPTR_TYPEDEF(IConnectionPointContainer, __uuidof(IConnectionPointContainer));
_COM_SMARTPTR_TYPEDEF(IDispatch, __uuidof(IDispatch));
_COM_SMARTPTR_TYPEDEF(ITypeInfo, __uuidof(ITypeInfo));
_COM_SMARTPTR_TYPEDEF(ITypeLib, __uuidof(ITypeLib));

#endif
