// SPDX-License-Identifier: MIT
// ATL object classes: CComObject, CComObjectNoLock and CComCoClass, built on atlbase.h.
#pragma once
#include "atlbase.h"

namespace ATL {

template<class Base>
class CComObject : public Base
{
public:
	typedef Base _BaseClass;

	CComObject(void * = NULL) { _Module.Lock(); }

	virtual ~CComObject()
	{
		this->m_dwRef = 1L;
		this->FinalRelease();
		_Module.Unlock();
	}

	STDMETHOD_(ULONG, AddRef)() { return this->InternalAddRef(); }

	STDMETHOD_(ULONG, Release)()
	{
		ULONG count = this->InternalRelease();
		if (count == 0) {
			delete this;
		}
		return count;
	}

	STDMETHOD(QueryInterface)(REFIID iid, void **ppvObject) { return this->_InternalQueryInterface(iid, ppvObject); }

	template<class Q>
	HRESULT STDMETHODCALLTYPE QueryInterface(Q **pp) { return QueryInterface(__uuidof(Q), (void **)pp); }

	// Creates an object with a reference count of zero.
	static HRESULT WINAPI CreateInstance(CComObject<Base> **pp)
	{
		if (pp == NULL) {
			return E_POINTER;
		}
		HRESULT hr = E_OUTOFMEMORY;
		CComObject<Base> *p = new CComObject<Base>();
		if (p != NULL) {
			p->SetVoid(NULL);
			p->InternalFinalConstructAddRef();
			hr = p->FinalConstruct();
			p->InternalFinalConstructRelease();
			if (hr != S_OK) {
				delete p;
				p = NULL;
			}
		}
		*pp = p;
		return hr;
	}
};

template<class Base>
class CComObjectNoLock : public Base
{
public:
	typedef Base _BaseClass;

	CComObjectNoLock(void * = NULL) {}

	virtual ~CComObjectNoLock()
	{
		this->m_dwRef = 1L;
		this->FinalRelease();
	}

	STDMETHOD_(ULONG, AddRef)() { return this->InternalAddRef(); }

	STDMETHOD_(ULONG, Release)()
	{
		ULONG count = this->InternalRelease();
		if (count == 0) {
			delete this;
		}
		return count;
	}

	STDMETHOD(QueryInterface)(REFIID iid, void **ppvObject) { return this->_InternalQueryInterface(iid, ppvObject); }
};

template<class T, const CLSID *pclsid = &CLSID_NULL>
class CComCoClass
{
public:
	static const CLSID &WINAPI GetObjectCLSID() { return *pclsid; }

	template<class Q>
	static HRESULT CreateInstance(Q **pp)
	{
		CComObject<T> *p = NULL;
		HRESULT hr = CComObject<T>::CreateInstance(&p);
		if (SUCCEEDED(hr)) {
			p->AddRef();
			hr = p->QueryInterface(__uuidof(Q), (void **)pp);
			p->Release();
		}
		return hr;
	}
};

}
