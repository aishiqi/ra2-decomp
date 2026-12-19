// SPDX-License-Identifier: MIT
// The ATL subset the game uses: module, thread models, object roots, COM maps, CComPtr, AtlAdvise.
#pragma once
#include "win32.h"

#ifndef _ATL_PACKING
#define _ATL_PACKING 8
#endif
#define ATLASSERT(expr) ((void)0)
#define ATLTRACE(...) ((void)0)
#define ATL_NO_VTABLE __declspec(novtable)
#define _ATL_SIMPLEMAPENTRY ((ATL::_ATL_CREATORARGFUNC *)1)
#define offsetofclass(base, derived) ((DWORD_PTR)(static_cast<base *>((derived *)_ATL_PACKING)) - _ATL_PACKING)

namespace ATL {

typedef HRESULT(WINAPI _ATL_CREATORFUNC)(void *pv, REFIID riid, LPVOID *ppv);
typedef HRESULT(WINAPI _ATL_CREATORARGFUNC)(void *pv, REFIID riid, LPVOID *ppv, DWORD_PTR dw);
typedef const struct _ATL_CATMAP_ENTRY *(_ATL_CATMAPFUNC)(void);

struct _ATL_INTMAP_ENTRY
{
	const IID *piid;
	DWORD_PTR dw;
	_ATL_CREATORARGFUNC *pFunc;
};

struct _ATL_OBJMAP_ENTRY
{
	const CLSID *pclsid;
	HRESULT(WINAPI *pfnUpdateRegistry)(BOOL bRegister);
	_ATL_CREATORFUNC *pfnGetClassObject;
	_ATL_CREATORFUNC *pfnCreateInstance;
	IUnknown *pCF;
	DWORD dwRegister;
	LPCTSTR(WINAPI *pfnGetObjectDescription)(void);
	_ATL_CATMAPFUNC *pfnGetCategoryMap;
	void(WINAPI *pfnObjectMain)(bool bStarting);
};

// Walks a COM map: simple entries are interface offsets from the object, others call pFunc.
inline HRESULT WINAPI AtlInternalQueryInterface(void *pThis, const _ATL_INTMAP_ENTRY *pEntries, REFIID iid, void **ppvObject)
{
	if (ppvObject == NULL) {
		return E_POINTER;
	}
	*ppvObject = NULL;
	if (iid == IID_IUnknown) {
		IUnknown *unknown = (IUnknown *)((DWORD_PTR)pThis + pEntries->dw);
		unknown->AddRef();
		*ppvObject = unknown;
		return S_OK;
	}
	for (; pEntries->pFunc != NULL; ++pEntries) {
		bool blind = pEntries->piid == NULL;
		if (blind || *pEntries->piid == iid) {
			if (pEntries->pFunc == _ATL_SIMPLEMAPENTRY) {
				IUnknown *unknown = (IUnknown *)((DWORD_PTR)pThis + pEntries->dw);
				unknown->AddRef();
				*ppvObject = unknown;
				return S_OK;
			}
			HRESULT hr = pEntries->pFunc(pThis, iid, ppvObject, pEntries->dw);
			if (hr == S_OK || (!blind && FAILED(hr))) {
				return hr;
			}
		}
	}
	return E_NOINTERFACE;
}

inline HRESULT WINAPI AtlAdvise(IUnknown *pUnkCP, IUnknown *pUnk, const IID &iid, LPDWORD pdw)
{
	if (pUnkCP == NULL) {
		return E_INVALIDARG;
	}
	IConnectionPointContainer *container = NULL;
	HRESULT hr = pUnkCP->QueryInterface(IID_IConnectionPointContainer, (void **)&container);
	if (SUCCEEDED(hr)) {
		IConnectionPoint *point = NULL;
		hr = container->FindConnectionPoint(iid, &point);
		if (SUCCEEDED(hr)) {
			hr = point->Advise(pUnk, pdw);
			point->Release();
		}
		container->Release();
	}
	return hr;
}

inline HRESULT WINAPI AtlUnadvise(IUnknown *pUnkCP, const IID &iid, DWORD dw)
{
	if (pUnkCP == NULL) {
		return E_INVALIDARG;
	}
	IConnectionPointContainer *container = NULL;
	HRESULT hr = pUnkCP->QueryInterface(IID_IConnectionPointContainer, (void **)&container);
	if (SUCCEEDED(hr)) {
		IConnectionPoint *point = NULL;
		hr = container->FindConnectionPoint(iid, &point);
		if (SUCCEEDED(hr)) {
			hr = point->Unadvise(dw);
			point->Release();
		}
		container->Release();
	}
	return hr;
}

inline IUnknown *WINAPI AtlComPtrAssign(IUnknown **pp, IUnknown *lp)
{
	if (lp != NULL) {
		lp->AddRef();
	}
	if (*pp != NULL) {
		(*pp)->Release();
	}
	*pp = lp;
	return lp;
}

class CComSingleThreadModel
{
public:
	static ULONG WINAPI Increment(LONG *p) { return ++(*p); }
	static ULONG WINAPI Decrement(LONG *p) { return --(*p); }
	typedef CComSingleThreadModel ThreadModelNoCS;
};

class CComMultiThreadModel
{
public:
	static ULONG WINAPI Increment(LONG *p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
	static ULONG WINAPI Decrement(LONG *p) { return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST); }
	typedef CComMultiThreadModel ThreadModelNoCS;
};

typedef CComMultiThreadModel CComGlobalsThreadModel;
typedef CComSingleThreadModel CComObjectThreadModel;

class CComModule
{
public:
	_ATL_OBJMAP_ENTRY *m_pObjMap;
	HINSTANCE m_hInst;
	HINSTANCE m_hInstResource;
	HINSTANCE m_hInstTypeLib;
	LONG m_nLockCnt;
	const GUID *m_pLibID;

	CComModule() : m_pObjMap(NULL), m_hInst(NULL), m_hInstResource(NULL), m_hInstTypeLib(NULL), m_nLockCnt(0), m_pLibID(NULL) {}

	HRESULT Init(_ATL_OBJMAP_ENTRY *p, HINSTANCE h, const GUID *plibid = NULL)
	{
		m_pObjMap = p;
		m_hInst = m_hInstResource = m_hInstTypeLib = h;
		m_nLockCnt = 0;
		m_pLibID = plibid;
		return S_OK;
	}

	void Term()
	{
		if (m_pObjMap != NULL) {
			for (_ATL_OBJMAP_ENTRY *entry = m_pObjMap; entry->pclsid != NULL; ++entry) {
				if (entry->pCF != NULL) {
					entry->pCF->Release();
					entry->pCF = NULL;
				}
			}
		}
		m_pObjMap = NULL;
	}

	LONG Lock() { return CComGlobalsThreadModel::Increment(&m_nLockCnt); }
	LONG Unlock() { return CComGlobalsThreadModel::Decrement(&m_nLockCnt); }
	LONG GetLockCount() { return m_nLockCnt; }
	HINSTANCE GetModuleInstance() { return m_hInst; }
	HINSTANCE GetResourceInstance() { return m_hInstResource; }
	HINSTANCE GetTypeLibInstance() { return m_hInstTypeLib; }
};

class CComObjectRootBase
{
public:
	CComObjectRootBase() : m_dwRef(0) {}

	HRESULT FinalConstruct() { return S_OK; }
	void FinalRelease() {}
	void InternalFinalConstructAddRef() {}
	void InternalFinalConstructRelease() {}
	void SetVoid(void *) {}

	static HRESULT WINAPI InternalQueryInterface(void *pThis, const _ATL_INTMAP_ENTRY *pEntries, REFIID iid, void **ppvObject)
	{
		return AtlInternalQueryInterface(pThis, pEntries, iid, ppvObject);
	}

	ULONG OuterAddRef() { return m_pOuterUnknown->AddRef(); }
	ULONG OuterRelease() { return m_pOuterUnknown->Release(); }
	HRESULT OuterQueryInterface(REFIID iid, void **ppvObject) { return m_pOuterUnknown->QueryInterface(iid, ppvObject); }

	union {
		LONG m_dwRef;
		IUnknown *m_pOuterUnknown;
	};
};

template<class ThreadModel>
class CComObjectRootEx : public CComObjectRootBase
{
public:
	typedef ThreadModel _ThreadModel;

	ULONG InternalAddRef() { return _ThreadModel::Increment(&m_dwRef); }
	ULONG InternalRelease() { return _ThreadModel::Decrement(&m_dwRef); }
	void Lock() {}
	void Unlock() {}
};

typedef CComObjectRootEx<CComObjectThreadModel> CComObjectRoot;

template<class T>
class _NoAddRefReleaseOnCComPtr : public T
{
private:
	virtual ULONG STDMETHODCALLTYPE AddRef() = 0;
	virtual ULONG STDMETHODCALLTYPE Release() = 0;
};

template<class T>
class CComPtr
{
public:
	typedef T _PtrClass;

	CComPtr() : p(NULL) {}
	CComPtr(T *lp) : p(lp)
	{
		if (p != NULL) {
			p->AddRef();
		}
	}
	CComPtr(const CComPtr<T> &lp) : p(lp.p)
	{
		if (p != NULL) {
			p->AddRef();
		}
	}
	~CComPtr()
	{
		if (p != NULL) {
			p->Release();
		}
	}

	void Release()
	{
		T *old = p;
		if (old != NULL) {
			p = NULL;
			old->Release();
		}
	}

	operator T *() const { return p; }
	T &operator*() const { return *p; }
	T **operator&() { return &p; }
	T *operator->() const { return p; }
	bool operator!() const { return p == NULL; }
	bool operator<(T *pT) const { return p < pT; }
	bool operator==(T *pT) const { return p == pT; }
	bool operator!=(T *pT) const { return p != pT; }

	T *operator=(T *lp)
	{
		if (p != lp) {
			if (lp != NULL) {
				lp->AddRef();
			}
			if (p != NULL) {
				p->Release();
			}
			p = lp;
		}
		return p;
	}

	T *operator=(const CComPtr<T> &lp) { return operator=(lp.p); }

	void Attach(T *p2)
	{
		if (p != NULL) {
			p->Release();
		}
		p = p2;
	}

	T *Detach()
	{
		T *pt = p;
		p = NULL;
		return pt;
	}

	HRESULT CopyTo(T **ppT)
	{
		if (ppT == NULL) {
			return E_POINTER;
		}
		*ppT = p;
		if (p != NULL) {
			p->AddRef();
		}
		return S_OK;
	}

	HRESULT CoCreateInstance(REFCLSID rclsid, LPUNKNOWN pUnkOuter = NULL, DWORD dwClsContext = CLSCTX_ALL)
	{
		return ::CoCreateInstance(rclsid, pUnkOuter, dwClsContext, __uuidof(T), (void **)&p);
	}

	template<class Q>
	HRESULT QueryInterface(Q **pp) const
	{
		return p->QueryInterface(__uuidof(Q), (void **)pp);
	}

	bool IsEqualObject(IUnknown *pOther)
	{
		if (p == NULL && pOther == NULL) {
			return true;
		}
		if (p == NULL || pOther == NULL) {
			return false;
		}
		IUnknown *a = NULL;
		IUnknown *b = NULL;
		p->QueryInterface(IID_IUnknown, (void **)&a);
		pOther->QueryInterface(IID_IUnknown, (void **)&b);
		bool same = a == b;
		if (a != NULL) {
			a->Release();
		}
		if (b != NULL) {
			b->Release();
		}
		return same;
	}

	T *p;
};

template<class T, const IID *piid = &__uuidof(T)>
class CComQIPtr : public CComPtr<T>
{
public:
	CComQIPtr() {}
	CComQIPtr(T *lp) : CComPtr<T>(lp) {}
	CComQIPtr(IUnknown *lp)
	{
		if (lp != NULL) {
			lp->QueryInterface(*piid, (void **)&this->p);
		}
	}
	T *operator=(T *lp) { return CComPtr<T>::operator=(lp); }
};

}

#define BEGIN_COM_MAP(x) \
public: \
	typedef x _ComMapClass; \
	IUnknown *GetUnknown() { return (IUnknown *)((DWORD_PTR)this + _GetEntries()->dw); } \
	HRESULT _InternalQueryInterface(REFIID iid, void **ppvObject) \
	{ \
		return InternalQueryInterface(this, _GetEntries(), iid, ppvObject); \
	} \
	static const ATL::_ATL_INTMAP_ENTRY *WINAPI _GetEntries() \
	{ \
		static const ATL::_ATL_INTMAP_ENTRY _entries[] = {

#define COM_INTERFACE_ENTRY(x) {&__uuidof(x), offsetofclass(x, _ComMapClass), _ATL_SIMPLEMAPENTRY},
#define COM_INTERFACE_ENTRY_IID(iid, x) {&iid, offsetofclass(x, _ComMapClass), _ATL_SIMPLEMAPENTRY},
#define COM_INTERFACE_ENTRY2(x, x2) {&__uuidof(x), (DWORD_PTR)((x *)(x2 *)((_ComMapClass *)8)) - 8, _ATL_SIMPLEMAPENTRY},

#define END_COM_MAP() \
			{NULL, 0, 0} \
		}; \
		return _entries; \
	} \
	virtual ULONG STDMETHODCALLTYPE AddRef(void) = 0; \
	virtual ULONG STDMETHODCALLTYPE Release(void) = 0; \
	STDMETHOD(QueryInterface)(REFIID, void **) = 0;

#define DECLARE_REGISTRY_RESOURCEID(x)
#define DECLARE_NOT_AGGREGATABLE(x)
#define DECLARE_PROTECT_FINAL_CONSTRUCT()
#define BEGIN_OBJECT_MAP(x) static ATL::_ATL_OBJMAP_ENTRY x[] = {
#define END_OBJECT_MAP() {NULL, NULL, NULL, NULL, NULL, 0, NULL, NULL, NULL}};

#ifndef _ATL_NO_AUTOMATIC_NAMESPACE
using namespace ATL;
#endif
