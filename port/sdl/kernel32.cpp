// SPDX-License-Identifier: MIT
// kernel32 on POSIX: kernel objects behind HANDLEs, files through the shared Windows path
// resolver, pthread threads and waits, virtual memory on mmap, time, locale and INI files.
#include <windows.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <pthread.h>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <crt_externs.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "asset_folder.h"

/* Errors */

namespace {
__thread DWORD Last_Error;

DWORD Error_From_Errno(int e)
{
	switch (e) {
	case 0: return ERROR_SUCCESS;
	case ENOENT: return ERROR_FILE_NOT_FOUND;
	case ENOTDIR: return ERROR_PATH_NOT_FOUND;
	case EMFILE:
	case ENFILE: return ERROR_TOO_MANY_OPEN_FILES;
	case EACCES:
	case EPERM:
	case EROFS: return ERROR_ACCESS_DENIED;
	case EBADF: return ERROR_INVALID_HANDLE;
	case ENOMEM: return ERROR_NOT_ENOUGH_MEMORY;
	case EEXIST: return ERROR_ALREADY_EXISTS;
	case EINVAL: return ERROR_INVALID_PARAMETER;
	case ENOSPC: return ERROR_DISK_FULL;
	case ENAMETOOLONG: return ERROR_FILENAME_EXCED_RANGE;
	case ENOTEMPTY: return ERROR_DIR_NOT_EMPTY;
	case EBUSY: return ERROR_BUSY;
	case EISDIR: return ERROR_ACCESS_DENIED;
	case ETIMEDOUT: return ERROR_TIMEOUT;
	case EPIPE: return ERROR_BROKEN_PIPE;
	default: return ERROR_GEN_FAILURE;
	}
}

BOOL Fail(DWORD error)
{
	Last_Error = error;
	return FALSE;
}

BOOL Fail_Errno(void)
{
	Last_Error = Error_From_Errno(errno);
	return FALSE;
}

void Resolve(const char *path, char *out)
{
	ra2_resolve_path(path, out, PATH_MAX);
}

/* Windows-facing paths read "C:\dir\file" for the POSIX "/dir/file"; the resolver reverses it. */
DWORD Return_Windows_Path(const char *posix, LPSTR buffer, DWORD size)
{
	char tmp[PATH_MAX + 4];
	size_t n = 0;
	if (posix[0] == '/') {
		tmp[n++] = 'C';
		tmp[n++] = ':';
	}
	for (const char *p = posix; *p && n < sizeof(tmp) - 1; ++p) tmp[n++] = (*p == '/') ? '\\' : *p;
	if (n == 2 && posix[0] == '/') tmp[n++] = '\\';
	tmp[n] = '\0';
	if (buffer == NULL || size <= n) return (DWORD)(n + 1);
	memcpy(buffer, tmp, n + 1);
	return (DWORD)n;
}

DWORD Copy_Out(const char *text, LPSTR buffer, DWORD size)
{
	size_t n = strlen(text);
	if (buffer == NULL || size <= n) return (DWORD)(n + 1);
	memcpy(buffer, text, n + 1);
	return (DWORD)n;
}
}

extern "C" DWORD GetLastError(void) { return Last_Error; }
extern "C" void SetLastError(DWORD code) { Last_Error = code; }

/* Kernel objects */

namespace {

enum ObjectType { OBJ_FILE = 1, OBJ_FIND, OBJ_EVENT, OBJ_MUTEX, OBJ_SEMAPHORE, OBJ_THREAD, OBJ_MAPPING, OBJ_HEAP };
const DWORD OBJECT_MAGIC = 0x4B4F424A;

struct KObject {
	DWORD magic;
	ObjectType type;
	int refs;
	char name[64];
	KObject *next_named;
	KObject(ObjectType t) : magic(OBJECT_MAGIC), type(t), refs(1), next_named(NULL) { name[0] = '\0'; }
	virtual ~KObject() { magic = 0; }
};

struct FileObject : KObject {
	int fd;
	bool delete_on_close;
	char path[PATH_MAX];
	void *archive;
	unsigned long long archive_pos;
	FileObject() : KObject(OBJ_FILE), fd(-1), delete_on_close(false), archive(NULL), archive_pos(0) { path[0] = '\0'; }
	~FileObject()
	{
		if (fd > 2) close(fd);
		if (delete_on_close) unlink(path);
	}
};

struct FindObject : KObject {
	DIR *dir;
	char path[PATH_MAX];
	char pattern[MAX_PATH];
	size_t archive_next;
	bool archives;
	FindObject() : KObject(OBJ_FIND), dir(NULL), archive_next(0), archives(false) {}
	~FindObject()
	{
		if (dir) closedir(dir);
	}
};

struct EventObject : KObject {
	bool manual;
	bool signaled;
	EventObject() : KObject(OBJ_EVENT), manual(false), signaled(false) {}
};

struct MutexObject : KObject {
	DWORD owner;
	int count;
	MutexObject() : KObject(OBJ_MUTEX), owner(0), count(0) {}
};

struct SemaphoreObject : KObject {
	LONG count;
	LONG maximum;
	SemaphoreObject() : KObject(OBJ_SEMAPHORE), count(0), maximum(0) {}
};

struct ThreadObject : KObject {
	pthread_t thread;
	LPTHREAD_START_ROUTINE start;
	void (*start_void)(void *);
	unsigned (*start_unsigned)(void *);
	void *arg;
	DWORD id;
	bool done;
	DWORD exit_code;
	int suspend_count;
	int priority;
	ThreadObject() : KObject(OBJ_THREAD), start(NULL), start_void(NULL), start_unsigned(NULL), arg(NULL), id(0), done(false), exit_code(STILL_ACTIVE), suspend_count(0), priority(0) {}
};

struct MappingObject : KObject {
	int fd;
	size_t size;
	void *anon;
	DWORD protect;
	MappingObject() : KObject(OBJ_MAPPING), fd(-1), size(0), anon(NULL), protect(0) {}
	~MappingObject()
	{
		if (fd >= 0) close(fd);
		if (anon) munmap(anon, size);
	}
};

/* One lock and condition guard the state of every waitable object. */
pthread_mutex_t Sync_Lock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t Sync_Cond = PTHREAD_COND_INITIALIZER;
KObject *Named_Objects;

const HANDLE PSEUDO_PROCESS = (HANDLE)(LONG_PTR)-1;
const HANDLE PSEUDO_THREAD = (HANDLE)(LONG_PTR)-2;

KObject *Lookup(HANDLE h, ObjectType type)
{
	if (h == NULL || h == INVALID_HANDLE_VALUE || h == PSEUDO_THREAD) return NULL;
	KObject *o = (KObject *)h;
	if (o->magic != OBJECT_MAGIC || (type != 0 && o->type != type)) return NULL;
	return o;
}

/* Called with Sync_Lock held. */
void Release_Locked(KObject *o)
{
	if (--o->refs > 0) return;
	if (o->name[0]) {
		for (KObject **p = &Named_Objects; *p; p = &(*p)->next_named) {
			if (*p == o) {
				*p = o->next_named;
				break;
			}
		}
	}
	delete o;
}

void Release(KObject *o)
{
	pthread_mutex_lock(&Sync_Lock);
	Release_Locked(o);
	pthread_mutex_unlock(&Sync_Lock);
}

/* Called with Sync_Lock held. */
KObject *Find_Named(const char *name)
{
	if (name == NULL || name[0] == '\0') return NULL;
	for (KObject *o = Named_Objects; o; o = o->next_named) {
		if (strcmp(o->name, name) == 0) return o;
	}
	return NULL;
}

void Add_Named(KObject *o, const char *name)
{
	if (name == NULL || name[0] == '\0') return;
	snprintf(o->name, sizeof(o->name), "%s", name);
	o->next_named = Named_Objects;
	Named_Objects = o;
}

FileObject *Std_Files[3];

FileObject *File_From(HANDLE h)
{
	return (FileObject *)Lookup(h, OBJ_FILE);
}

}

extern "C" BOOL CloseHandle(HANDLE h)
{
	if (h == PSEUDO_PROCESS || h == PSEUDO_THREAD) return TRUE;
	KObject *o = Lookup(h, (ObjectType)0);
	if (o == NULL) return Fail(ERROR_INVALID_HANDLE);
	for (int i = 0; i < 3; ++i) {
		if (o == Std_Files[i]) return TRUE;
	}
	Release(o);
	return TRUE;
}

extern "C" BOOL DuplicateHandle(HANDLE sp, HANDLE source, HANDLE tp, LPHANDLE target, DWORD access, BOOL inherit, DWORD options)
{
	(void)sp;
	(void)tp;
	(void)access;
	(void)inherit;
	if (target == NULL) return Fail(ERROR_INVALID_PARAMETER);
	if (source == PSEUDO_PROCESS || source == PSEUDO_THREAD) {
		*target = source;
		return TRUE;
	}
	KObject *o = Lookup(source, (ObjectType)0);
	if (o == NULL) return Fail(ERROR_INVALID_HANDLE);
	pthread_mutex_lock(&Sync_Lock);
	++o->refs;
	if (options & DUPLICATE_CLOSE_SOURCE) Release_Locked(o);
	pthread_mutex_unlock(&Sync_Lock);
	*target = o;
	return TRUE;
}

/* Threads */

namespace {
DWORD Next_Thread_Id = 1;
__thread DWORD Current_Thread_Id;
__thread ThreadObject *Current_Thread;

DWORD This_Thread_Id(void)
{
	if (Current_Thread_Id == 0) Current_Thread_Id = __atomic_fetch_add(&Next_Thread_Id, 1, __ATOMIC_SEQ_CST);
	return Current_Thread_Id;
}

void Finish_Thread(ThreadObject *t, DWORD code)
{
	pthread_mutex_lock(&Sync_Lock);
	t->done = true;
	t->exit_code = code;
	pthread_cond_broadcast(&Sync_Cond);
	Release_Locked(t);
	pthread_mutex_unlock(&Sync_Lock);
}

void *Thread_Main(void *param)
{
	ThreadObject *t = (ThreadObject *)param;
	Current_Thread = t;
	Current_Thread_Id = t->id;
	pthread_mutex_lock(&Sync_Lock);
	while (t->suspend_count > 0) pthread_cond_wait(&Sync_Cond, &Sync_Lock);
	pthread_mutex_unlock(&Sync_Lock);
	DWORD code = 0;
	if (t->start) code = t->start(t->arg);
	else if (t->start_unsigned) code = t->start_unsigned(t->arg);
	else if (t->start_void) t->start_void(t->arg);
	Finish_Thread(t, code);
	return NULL;
}

/* AUTO_CLOSE drops the caller's reference too, as _beginthread does. */
ThreadObject *Spawn_Thread(ThreadObject *t, size_t stack, bool suspended, bool auto_close)
{
	t->id = __atomic_fetch_add(&Next_Thread_Id, 1, __ATOMIC_SEQ_CST);
	t->suspend_count = suspended ? 1 : 0;
	t->refs = auto_close ? 1 : 2;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (stack >= PTHREAD_STACK_MIN) {
		long page = sysconf(_SC_PAGESIZE);
		pthread_attr_setstacksize(&attr, (stack + page - 1) / page * page);
	}
	int r = pthread_create(&t->thread, &attr, Thread_Main, t);
	pthread_attr_destroy(&attr);
	if (r != 0) {
		delete t;
		Last_Error = ERROR_NOT_ENOUGH_MEMORY;
		return NULL;
	}
	return t;
}

ThreadObject *Thread_From(HANDLE h)
{
	if (h == PSEUDO_THREAD) return Current_Thread;
	return (ThreadObject *)Lookup(h, OBJ_THREAD);
}

int Main_Thread_Priority;
}

extern "C" HANDLE CreateThread(LPSECURITY_ATTRIBUTES sa, SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID param, DWORD flags, LPDWORD id)
{
	(void)sa;
	ThreadObject *t = new ThreadObject;
	t->start = start;
	t->arg = param;
	if (Spawn_Thread(t, stack, (flags & CREATE_SUSPENDED) != 0, false) == NULL) return NULL;
	if (id) *id = t->id;
	return t;
}

extern "C" uintptr_t _beginthread(void (*start)(void *), unsigned stack, void *arg)
{
	ThreadObject *t = new ThreadObject;
	t->start_void = start;
	t->arg = arg;
	if (Spawn_Thread(t, stack, false, true) == NULL) return (uintptr_t)-1;
	return (uintptr_t)t;
}

extern "C" uintptr_t _beginthreadex(void *security, unsigned stack, unsigned (*start)(void *), void *arg, unsigned flags, unsigned *id)
{
	(void)security;
	ThreadObject *t = new ThreadObject;
	t->start_unsigned = start;
	t->arg = arg;
	if (Spawn_Thread(t, stack, (flags & CREATE_SUSPENDED) != 0, false) == NULL) return 0;
	if (id) *id = t->id;
	return (uintptr_t)t;
}

extern "C" void ExitThread(DWORD code)
{
	if (Current_Thread != NULL) Finish_Thread(Current_Thread, code);
	pthread_exit(NULL);
}

extern "C" void _endthread(void) { ExitThread(0); }
extern "C" void _endthreadex(unsigned code) { ExitThread(code); }

/* A running thread cannot be stopped safely on POSIX, so this reports failure. */
extern "C" BOOL TerminateThread(HANDLE h, DWORD code)
{
	(void)h;
	(void)code;
	return Fail(ERROR_ACCESS_DENIED);
}

/* Only a thread created suspended can be held; suspending a running thread fails. */
extern "C" DWORD SuspendThread(HANDLE h)
{
	ThreadObject *t = Thread_From(h);
	if (t == NULL) return (DWORD)Fail(ERROR_INVALID_HANDLE) - 1;
	pthread_mutex_lock(&Sync_Lock);
	DWORD prev = (DWORD)t->suspend_count;
	if (prev > 0) ++t->suspend_count;
	pthread_mutex_unlock(&Sync_Lock);
	if (prev == 0) {
		Last_Error = ERROR_NOT_SUPPORTED;
		return (DWORD)-1;
	}
	return prev;
}

extern "C" DWORD ResumeThread(HANDLE h)
{
	ThreadObject *t = Thread_From(h);
	if (t == NULL) {
		Last_Error = ERROR_INVALID_HANDLE;
		return (DWORD)-1;
	}
	pthread_mutex_lock(&Sync_Lock);
	DWORD prev = (DWORD)t->suspend_count;
	if (t->suspend_count > 0 && --t->suspend_count == 0) pthread_cond_broadcast(&Sync_Cond);
	pthread_mutex_unlock(&Sync_Lock);
	return prev;
}

extern "C" BOOL GetExitCodeThread(HANDLE h, LPDWORD code)
{
	ThreadObject *t = Thread_From(h);
	if (code == NULL) return Fail(ERROR_INVALID_PARAMETER);
	if (t == NULL) {
		if (h == PSEUDO_THREAD) {
			*code = STILL_ACTIVE;
			return TRUE;
		}
		return Fail(ERROR_INVALID_HANDLE);
	}
	pthread_mutex_lock(&Sync_Lock);
	*code = t->exit_code;
	pthread_mutex_unlock(&Sync_Lock);
	return TRUE;
}

/* Priorities are recorded and reported back; the host scheduler is left alone. */
extern "C" BOOL SetThreadPriority(HANDLE h, int priority)
{
	ThreadObject *t = Thread_From(h);
	if (t != NULL) t->priority = priority;
	else if (h == PSEUDO_THREAD) Main_Thread_Priority = priority;
	else return Fail(ERROR_INVALID_HANDLE);
	return TRUE;
}

extern "C" int GetThreadPriority(HANDLE h)
{
	ThreadObject *t = Thread_From(h);
	if (t != NULL) return t->priority;
	if (h == PSEUDO_THREAD) return Main_Thread_Priority;
	Last_Error = ERROR_INVALID_HANDLE;
	return THREAD_PRIORITY_ERROR_RETURN;
}

extern "C" HANDLE GetCurrentThread(void) { return PSEUDO_THREAD; }
extern "C" DWORD GetCurrentThreadId(void) { return This_Thread_Id(); }

extern "C" DWORD_PTR SetThreadAffinityMask(HANDLE h, DWORD_PTR mask)
{
	(void)h;
	return mask ? 1 : 0;
}

extern "C" void RA2_Video_Idle(void);

extern "C" void Sleep(DWORD ms)
{
	RA2_Video_Idle();
	if (ms == 0) {
		sched_yield();
		return;
	}
	struct timespec ts;
	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (long)(ms % 1000) * 1000000L;
	while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

extern "C" DWORD SleepEx(DWORD ms, BOOL alertable)
{
	(void)alertable;
	Sleep(ms);
	return 0;
}

extern "C" BOOL SwitchToThread(void)
{
	sched_yield();
	return TRUE;
}

extern "C" DWORD TlsAlloc(void)
{
	pthread_key_t key;
	if (pthread_key_create(&key, NULL) != 0) return TLS_OUT_OF_INDEXES;
	return (DWORD)key;
}

extern "C" BOOL TlsFree(DWORD index) { return pthread_key_delete((pthread_key_t)index) == 0; }
extern "C" LPVOID TlsGetValue(DWORD index)
{
	Last_Error = ERROR_SUCCESS;
	return pthread_getspecific((pthread_key_t)index);
}
extern "C" BOOL TlsSetValue(DWORD index, LPVOID value) { return pthread_setspecific((pthread_key_t)index, value) == 0; }

/* Critical sections */

namespace {
pthread_mutex_t Init_Lock = PTHREAD_MUTEX_INITIALIZER;

pthread_mutex_t *Section_Mutex(LPCRITICAL_SECTION cs)
{
	pthread_mutex_t *m = (pthread_mutex_t *)__atomic_load_n(&cs->LockSemaphore, __ATOMIC_ACQUIRE);
	if (m != NULL) return m;
	pthread_mutex_lock(&Init_Lock);
	m = (pthread_mutex_t *)cs->LockSemaphore;
	if (m == NULL) {
		m = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
		pthread_mutexattr_t attr;
		pthread_mutexattr_init(&attr);
		pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
		pthread_mutex_init(m, &attr);
		pthread_mutexattr_destroy(&attr);
		__atomic_store_n(&cs->LockSemaphore, (HANDLE)m, __ATOMIC_RELEASE);
	}
	pthread_mutex_unlock(&Init_Lock);
	return m;
}
}

extern "C" void InitializeCriticalSection(LPCRITICAL_SECTION cs)
{
	memset(cs, 0, sizeof(*cs));
	cs->LockCount = -1;
	Section_Mutex(cs);
}

extern "C" BOOL InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION cs, DWORD spin)
{
	InitializeCriticalSection(cs);
	cs->SpinCount = spin;
	return TRUE;
}

extern "C" void DeleteCriticalSection(LPCRITICAL_SECTION cs)
{
	pthread_mutex_t *m = (pthread_mutex_t *)cs->LockSemaphore;
	if (m != NULL) {
		pthread_mutex_destroy(m);
		free(m);
	}
	memset(cs, 0, sizeof(*cs));
}

extern "C" void EnterCriticalSection(LPCRITICAL_SECTION cs)
{
	pthread_mutex_lock(Section_Mutex(cs));
	cs->OwningThread = (HANDLE)(ULONG_PTR)This_Thread_Id();
	++cs->RecursionCount;
}

extern "C" BOOL TryEnterCriticalSection(LPCRITICAL_SECTION cs)
{
	if (pthread_mutex_trylock(Section_Mutex(cs)) != 0) return FALSE;
	cs->OwningThread = (HANDLE)(ULONG_PTR)This_Thread_Id();
	++cs->RecursionCount;
	return TRUE;
}

extern "C" void LeaveCriticalSection(LPCRITICAL_SECTION cs)
{
	if (--cs->RecursionCount == 0) cs->OwningThread = NULL;
	pthread_mutex_unlock(Section_Mutex(cs));
}

/* Events, mutexes, semaphores and waits */

extern "C" HANDLE CreateEventA(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL initial, LPCSTR name)
{
	(void)sa;
	pthread_mutex_lock(&Sync_Lock);
	KObject *found = Find_Named(name);
	if (found != NULL) {
		HANDLE r = NULL;
		if (found->type == OBJ_EVENT) {
			++found->refs;
			r = found;
			Last_Error = ERROR_ALREADY_EXISTS;
		} else {
			Last_Error = ERROR_INVALID_HANDLE;
		}
		pthread_mutex_unlock(&Sync_Lock);
		return r;
	}
	EventObject *e = new EventObject;
	e->manual = manual != FALSE;
	e->signaled = initial != FALSE;
	Add_Named(e, name);
	Last_Error = ERROR_SUCCESS;
	pthread_mutex_unlock(&Sync_Lock);
	return e;
}

namespace {
HANDLE Open_Named(LPCSTR name, ObjectType type)
{
	pthread_mutex_lock(&Sync_Lock);
	KObject *o = Find_Named(name);
	if (o != NULL && o->type == type) ++o->refs;
	else o = NULL;
	pthread_mutex_unlock(&Sync_Lock);
	if (o == NULL) Last_Error = ERROR_FILE_NOT_FOUND;
	return o;
}

BOOL Set_Event_State(HANDLE h, int op)
{
	EventObject *e = (EventObject *)Lookup(h, OBJ_EVENT);
	if (e == NULL) return Fail(ERROR_INVALID_HANDLE);
	pthread_mutex_lock(&Sync_Lock);
	if (op == 0) {
		e->signaled = false;
	} else {
		e->signaled = true;
		pthread_cond_broadcast(&Sync_Cond);
	}
	pthread_mutex_unlock(&Sync_Lock);
	if (op == 2) {
		/* A pulse releases the threads waiting now, then leaves the event reset. */
		sched_yield();
		pthread_mutex_lock(&Sync_Lock);
		e->signaled = false;
		pthread_mutex_unlock(&Sync_Lock);
	}
	return TRUE;
}
}

extern "C" HANDLE OpenEventA(DWORD access, BOOL inherit, LPCSTR name)
{
	(void)access;
	(void)inherit;
	return Open_Named(name, OBJ_EVENT);
}

extern "C" BOOL SetEvent(HANDLE h) { return Set_Event_State(h, 1); }
extern "C" BOOL ResetEvent(HANDLE h) { return Set_Event_State(h, 0); }
extern "C" BOOL PulseEvent(HANDLE h) { return Set_Event_State(h, 2); }

extern "C" HANDLE CreateMutexA(LPSECURITY_ATTRIBUTES sa, BOOL owned, LPCSTR name)
{
	(void)sa;
	pthread_mutex_lock(&Sync_Lock);
	KObject *found = Find_Named(name);
	if (found != NULL) {
		HANDLE r = NULL;
		if (found->type == OBJ_MUTEX) {
			++found->refs;
			r = found;
			Last_Error = ERROR_ALREADY_EXISTS;
		} else {
			Last_Error = ERROR_INVALID_HANDLE;
		}
		pthread_mutex_unlock(&Sync_Lock);
		return r;
	}
	MutexObject *m = new MutexObject;
	if (owned) {
		m->owner = This_Thread_Id();
		m->count = 1;
	}
	Add_Named(m, name);
	Last_Error = ERROR_SUCCESS;
	pthread_mutex_unlock(&Sync_Lock);
	return m;
}

extern "C" HANDLE OpenMutexA(DWORD access, BOOL inherit, LPCSTR name)
{
	(void)access;
	(void)inherit;
	return Open_Named(name, OBJ_MUTEX);
}

extern "C" BOOL ReleaseMutex(HANDLE h)
{
	MutexObject *m = (MutexObject *)Lookup(h, OBJ_MUTEX);
	if (m == NULL) return Fail(ERROR_INVALID_HANDLE);
	pthread_mutex_lock(&Sync_Lock);
	BOOL ok = FALSE;
	if (m->count > 0 && m->owner == This_Thread_Id()) {
		if (--m->count == 0) {
			m->owner = 0;
			pthread_cond_broadcast(&Sync_Cond);
		}
		ok = TRUE;
	}
	pthread_mutex_unlock(&Sync_Lock);
	if (!ok) Last_Error = ERROR_NOT_FOUND;
	return ok;
}

extern "C" HANDLE CreateSemaphoreA(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG maximum, LPCSTR name)
{
	(void)sa;
	if (maximum <= 0 || initial < 0 || initial > maximum) {
		Last_Error = ERROR_INVALID_PARAMETER;
		return NULL;
	}
	pthread_mutex_lock(&Sync_Lock);
	KObject *found = Find_Named(name);
	if (found != NULL) {
		HANDLE r = NULL;
		if (found->type == OBJ_SEMAPHORE) {
			++found->refs;
			r = found;
			Last_Error = ERROR_ALREADY_EXISTS;
		} else {
			Last_Error = ERROR_INVALID_HANDLE;
		}
		pthread_mutex_unlock(&Sync_Lock);
		return r;
	}
	SemaphoreObject *s = new SemaphoreObject;
	s->count = initial;
	s->maximum = maximum;
	Add_Named(s, name);
	Last_Error = ERROR_SUCCESS;
	pthread_mutex_unlock(&Sync_Lock);
	return s;
}

extern "C" HANDLE OpenSemaphoreA(DWORD access, BOOL inherit, LPCSTR name)
{
	(void)access;
	(void)inherit;
	return Open_Named(name, OBJ_SEMAPHORE);
}

extern "C" BOOL ReleaseSemaphore(HANDLE h, LONG count, LPLONG previous)
{
	SemaphoreObject *s = (SemaphoreObject *)Lookup(h, OBJ_SEMAPHORE);
	if (s == NULL) return Fail(ERROR_INVALID_HANDLE);
	pthread_mutex_lock(&Sync_Lock);
	BOOL ok = count > 0 && s->count + count <= s->maximum;
	if (previous) *previous = s->count;
	if (ok) {
		s->count += count;
		pthread_cond_broadcast(&Sync_Cond);
	}
	pthread_mutex_unlock(&Sync_Lock);
	if (!ok) Last_Error = ERROR_INVALID_PARAMETER;
	return ok;
}

namespace {

/* Both called with Sync_Lock held. */
bool Is_Signaled(KObject *o, DWORD self)
{
	switch (o->type) {
	case OBJ_EVENT: return ((EventObject *)o)->signaled;
	case OBJ_MUTEX: return ((MutexObject *)o)->count == 0 || ((MutexObject *)o)->owner == self;
	case OBJ_SEMAPHORE: return ((SemaphoreObject *)o)->count > 0;
	case OBJ_THREAD: return ((ThreadObject *)o)->done;
	default: return true;
	}
}

void Consume(KObject *o, DWORD self)
{
	switch (o->type) {
	case OBJ_EVENT:
		if (!((EventObject *)o)->manual) ((EventObject *)o)->signaled = false;
		break;
	case OBJ_MUTEX:
		((MutexObject *)o)->owner = self;
		++((MutexObject *)o)->count;
		break;
	case OBJ_SEMAPHORE:
		--((SemaphoreObject *)o)->count;
		break;
	default:
		break;
	}
}

DWORD Wait_Objects(DWORD count, const HANDLE *handles, BOOL all, DWORD ms)
{
	if (count == 0 || count > MAXIMUM_WAIT_OBJECTS || handles == NULL) {
		Last_Error = ERROR_INVALID_PARAMETER;
		return WAIT_FAILED;
	}
	KObject *objects[MAXIMUM_WAIT_OBJECTS];
	for (DWORD i = 0; i < count; ++i) {
		if (handles[i] == PSEUDO_PROCESS) {
			objects[i] = NULL;
			continue;
		}
		if (handles[i] == PSEUDO_THREAD) {
			objects[i] = Current_Thread;
			continue;
		}
		objects[i] = Lookup(handles[i], (ObjectType)0);
		if (objects[i] == NULL) {
			Last_Error = ERROR_INVALID_HANDLE;
			return WAIT_FAILED;
		}
	}
	DWORD self = This_Thread_Id();
	struct timespec deadline;
	if (ms != INFINITE) {
		struct timeval now;
		gettimeofday(&now, NULL);
		long long ns = (long long)now.tv_usec * 1000 + (long long)(ms % 1000) * 1000000LL;
		deadline.tv_sec = now.tv_sec + ms / 1000 + (time_t)(ns / 1000000000LL);
		deadline.tv_nsec = (long)(ns % 1000000000LL);
	}
	pthread_mutex_lock(&Sync_Lock);
	DWORD result = WAIT_TIMEOUT;
	for (;;) {
		if (all) {
			bool ready = true;
			for (DWORD i = 0; i < count && ready; ++i) {
				if (objects[i] != NULL && !Is_Signaled(objects[i], self)) ready = false;
			}
			if (ready) {
				for (DWORD i = 0; i < count; ++i) {
					if (objects[i] != NULL) Consume(objects[i], self);
				}
				result = WAIT_OBJECT_0;
				break;
			}
		} else {
			bool done = false;
			for (DWORD i = 0; i < count; ++i) {
				if (objects[i] == NULL || Is_Signaled(objects[i], self)) {
					if (objects[i] != NULL) Consume(objects[i], self);
					result = WAIT_OBJECT_0 + i;
					done = true;
					break;
				}
			}
			if (done) break;
		}
		if (ms == 0) break;
		if (ms == INFINITE) {
			pthread_cond_wait(&Sync_Cond, &Sync_Lock);
		} else if (pthread_cond_timedwait(&Sync_Cond, &Sync_Lock, &deadline) == ETIMEDOUT) {
			ms = 0;
		}
	}
	pthread_mutex_unlock(&Sync_Lock);
	return result;
}

}

extern "C" DWORD WaitForSingleObject(HANDLE h, DWORD ms) { return Wait_Objects(1, &h, FALSE, ms); }
extern "C" DWORD WaitForSingleObjectEx(HANDLE h, DWORD ms, BOOL alertable)
{
	(void)alertable;
	return Wait_Objects(1, &h, FALSE, ms);
}
extern "C" DWORD WaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms) { return Wait_Objects(n, h, all, ms); }
extern "C" DWORD WaitForMultipleObjectsEx(DWORD n, const HANDLE *h, BOOL all, DWORD ms, BOOL alertable)
{
	(void)alertable;
	return Wait_Objects(n, h, all, ms);
}

/* There are no other GUI processes to wait for, so any process counts as idle at once. */
extern "C" DWORD WaitForInputIdle(HANDLE process, DWORD ms)
{
	(void)process;
	(void)ms;
	return 0;
}

/* Files */

namespace {

FileObject *Std_File(int fd)
{
	if (Std_Files[fd] == NULL) {
		FileObject *f = new FileObject;
		f->fd = fd;
		Std_Files[fd] = f;
	}
	return Std_Files[fd];
}

const ULONGLONG EPOCH_DIFFERENCE = 116444736000000000ULL;

void Unix_To_FileTime(time_t sec, long nsec, FILETIME *ft)
{
	ULONGLONG v = (ULONGLONG)((long long)sec * 10000000LL + nsec / 100) + EPOCH_DIFFERENCE;
	ft->dwLowDateTime = (DWORD)v;
	ft->dwHighDateTime = (DWORD)(v >> 32);
}

ULONGLONG FileTime_Value(const FILETIME *ft)
{
	return ((ULONGLONG)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
}

void FileTime_To_Timespec(const FILETIME *ft, struct timespec *ts)
{
	long long v = (long long)(FileTime_Value(ft) - EPOCH_DIFFERENCE);
	ts->tv_sec = (time_t)(v / 10000000LL);
	ts->tv_nsec = (long)(v % 10000000LL) * 100;
}

DWORD Attributes_From_Stat(const struct stat &st, const char *name)
{
	DWORD a = 0;
	if (S_ISDIR(st.st_mode)) a |= FILE_ATTRIBUTE_DIRECTORY;
	if (!(st.st_mode & S_IWUSR)) a |= FILE_ATTRIBUTE_READONLY;
	const char *base = strrchr(name, '/');
	base = base ? base + 1 : name;
	if (base[0] == '.' && strcmp(base, ".") != 0 && strcmp(base, "..") != 0) a |= FILE_ATTRIBUTE_HIDDEN;
	if (!S_ISDIR(st.st_mode)) a |= FILE_ATTRIBUTE_ARCHIVE;
	return a ? a : FILE_ATTRIBUTE_NORMAL;
}

bool Is_Device_Name(const char *path)
{
	if (strncasecmp(path, "\\\\.\\", 4) == 0) return true;
	const char *base = path;
	for (const char *p = path; *p; ++p) {
		if (*p == '\\' || *p == '/') base = p + 1;
	}
	return (strncasecmp(base, "COM", 3) == 0 || strncasecmp(base, "LPT", 3) == 0) && isdigit((unsigned char)base[3]) && (base[4] == '\0' || base[4] == ':');
}

}

extern "C" HANDLE CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition, DWORD flags, HANDLE templ)
{
	(void)share;
	(void)sa;
	(void)templ;
	if (name == NULL) {
		Last_Error = ERROR_PATH_NOT_FOUND;
		return INVALID_HANDLE_VALUE;
	}
	if (Is_Device_Name(name)) {
		Last_Error = ERROR_FILE_NOT_FOUND;
		return INVALID_HANDLE_VALUE;
	}
	char path[PATH_MAX];
	Resolve(name, path);
	bool rd = (access & (GENERIC_READ | GENERIC_ALL | FILE_READ_DATA)) != 0;
	bool wr = (access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
	if (!wr && RA2_Assets_Active()) {
		void *archive = RA2_Assets_Open(name, path);
		if (archive != NULL) {
			FileObject *f = new FileObject;
			f->archive = archive;
			snprintf(f->path, sizeof(f->path), "%s", path);
			Last_Error = ERROR_SUCCESS;
			return f;
		}
	}
	int oflags = (rd && wr) ? O_RDWR : (wr ? O_WRONLY : O_RDONLY);
	struct stat st;
	bool existed = stat(path, &st) == 0;
	switch (disposition) {
	case CREATE_NEW: oflags |= O_CREAT | O_EXCL; break;
	case CREATE_ALWAYS: oflags |= O_CREAT | O_TRUNC; break;
	case OPEN_EXISTING: break;
	case OPEN_ALWAYS: oflags |= O_CREAT; break;
	case TRUNCATE_EXISTING: oflags |= O_TRUNC; break;
	default:
		Last_Error = ERROR_INVALID_PARAMETER;
		return INVALID_HANDLE_VALUE;
	}
	if (existed && S_ISDIR(st.st_mode)) {
		if (!(flags & FILE_FLAG_BACKUP_SEMANTICS)) {
			Last_Error = ERROR_ACCESS_DENIED;
			return INVALID_HANDLE_VALUE;
		}
		oflags = O_RDONLY;
	}
	mode_t mode = (flags & FILE_ATTRIBUTE_READONLY) ? 0444 : 0644;
	int fd = open(path, oflags | O_CLOEXEC, mode);
	if (fd < 0) {
		Last_Error = (errno == ENOENT && disposition != OPEN_EXISTING && disposition != TRUNCATE_EXISTING) ? ERROR_PATH_NOT_FOUND : Error_From_Errno(errno);
		if (errno == EEXIST) Last_Error = ERROR_FILE_EXISTS;
		return INVALID_HANDLE_VALUE;
	}
	FileObject *f = new FileObject;
	f->fd = fd;
	snprintf(f->path, sizeof(f->path), "%s", path);
	f->delete_on_close = (flags & FILE_FLAG_DELETE_ON_CLOSE) != 0;
	Last_Error = (existed && (disposition == CREATE_ALWAYS || disposition == OPEN_ALWAYS)) ? ERROR_ALREADY_EXISTS : ERROR_SUCCESS;
	return f;
}

/* Overlapped requests complete before the call returns: Internal holds the status, InternalHigh
   the byte count, and the request's event is set. */
extern "C" BOOL ReadFile(HANDLE h, LPVOID buffer, DWORD count, LPDWORD read_count, LPOVERLAPPED ov)
{
	FileObject *f = File_From(h);
	if (read_count) *read_count = 0;
	if (f == NULL) return Fail(ERROR_INVALID_HANDLE);
	size_t done = 0;
	off_t offset = ov ? (off_t)(((ULONGLONG)ov->OffsetHigh << 32) | ov->Offset) : 0;
	if (f->archive != NULL) {
		done = RA2_Assets_Read(f->archive, ov ? (unsigned long long)offset : f->archive_pos, buffer, count);
		if (!ov) f->archive_pos += done;
		count = 0;
	}
	while (done < count) {
		ssize_t n = ov ? pread(f->fd, (char *)buffer + done, count - done, offset + (off_t)done) : read(f->fd, (char *)buffer + done, count - done);
		if (n < 0) {
			if (errno == EINTR) continue;
			return Fail_Errno();
		}
		if (n == 0) break;
		done += (size_t)n;
		if (!ov && f->fd <= 2) break;
	}
	if (read_count) *read_count = (DWORD)done;
	if (ov) {
		ov->Internal = 0;
		ov->InternalHigh = done;
		if (ov->hEvent) SetEvent(ov->hEvent);
		if (done == 0 && count > 0) return Fail(ERROR_HANDLE_EOF);
	}
	return TRUE;
}

extern "C" BOOL WriteFile(HANDLE h, LPCVOID buffer, DWORD count, LPDWORD written, LPOVERLAPPED ov)
{
	FileObject *f = File_From(h);
	if (written) *written = 0;
	if (f == NULL) return Fail(ERROR_INVALID_HANDLE);
	size_t done = 0;
	off_t offset = ov ? (off_t)(((ULONGLONG)ov->OffsetHigh << 32) | ov->Offset) : 0;
	while (done < count) {
		ssize_t n = ov ? pwrite(f->fd, (const char *)buffer + done, count - done, offset + (off_t)done) : write(f->fd, (const char *)buffer + done, count - done);
		if (n < 0) {
			if (errno == EINTR) continue;
			return Fail_Errno();
		}
		done += (size_t)n;
	}
	if (written) *written = (DWORD)done;
	if (ov) {
		ov->Internal = 0;
		ov->InternalHigh = done;
		if (ov->hEvent) SetEvent(ov->hEvent);
	}
	return TRUE;
}

/* The completion routine runs before the call returns. */
extern "C" BOOL ReadFileEx(HANDLE h, LPVOID buffer, DWORD count, LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE done)
{
	DWORD n = 0;
	BOOL ok = ReadFile(h, buffer, count, &n, ov);
	if (ok && done) done(0, n, ov);
	return ok;
}

extern "C" BOOL WriteFileEx(HANDLE h, LPCVOID buffer, DWORD count, LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE done)
{
	DWORD n = 0;
	BOOL ok = WriteFile(h, buffer, count, &n, ov);
	if (ok && done) done(0, n, ov);
	return ok;
}

extern "C" DWORD SetFilePointer(HANDLE h, LONG distance, PLONG high, DWORD method)
{
	FileObject *f = File_From(h);
	if (f == NULL) {
		Last_Error = ERROR_INVALID_HANDLE;
		return INVALID_SET_FILE_POINTER;
	}
	long long offset = high ? (long long)(((ULONGLONG)(DWORD)*high << 32) | (DWORD)distance) : (long long)distance;
	int whence = method == FILE_CURRENT ? SEEK_CUR : (method == FILE_END ? SEEK_END : SEEK_SET);
	if (f->archive != NULL) {
		long long base = whence == SEEK_CUR ? (long long)f->archive_pos : (whence == SEEK_END ? (long long)RA2_Assets_Size(f->archive) : 0);
		if (base + offset < 0) {
			Last_Error = ERROR_NEGATIVE_SEEK;
			return INVALID_SET_FILE_POINTER;
		}
		f->archive_pos = (unsigned long long)(base + offset);
		if (high) *high = (LONG)(f->archive_pos >> 32);
		Last_Error = ERROR_SUCCESS;
		return (DWORD)f->archive_pos;
	}
	off_t r = lseek(f->fd, (off_t)offset, whence);
	if (r < 0) {
		Last_Error = errno == EINVAL ? ERROR_NEGATIVE_SEEK : Error_From_Errno(errno);
		return INVALID_SET_FILE_POINTER;
	}
	if (high) *high = (LONG)((ULONGLONG)r >> 32);
	Last_Error = ERROR_SUCCESS;
	return (DWORD)r;
}

extern "C" BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER distance, PLARGE_INTEGER pos, DWORD method)
{
	LONG high = distance.HighPart;
	DWORD low = SetFilePointer(h, (LONG)distance.LowPart, &high, method);
	if (low == INVALID_SET_FILE_POINTER && Last_Error != ERROR_SUCCESS) return FALSE;
	if (pos) {
		pos->LowPart = low;
		pos->HighPart = high;
	}
	return TRUE;
}

extern "C" DWORD GetFileSize(HANDLE h, LPDWORD high)
{
	FileObject *f = File_From(h);
	struct stat st;
	if (f != NULL && f->archive != NULL) {
		unsigned long long size = RA2_Assets_Size(f->archive);
		if (high) *high = (DWORD)(size >> 32);
		Last_Error = ERROR_SUCCESS;
		return (DWORD)size;
	}
	if (f == NULL || fstat(f->fd, &st) != 0) {
		Last_Error = ERROR_INVALID_HANDLE;
		return INVALID_FILE_SIZE;
	}
	if (high) *high = (DWORD)((ULONGLONG)st.st_size >> 32);
	Last_Error = ERROR_SUCCESS;
	return (DWORD)st.st_size;
}

extern "C" BOOL GetFileSizeEx(HANDLE h, PLARGE_INTEGER size)
{
	FileObject *f = File_From(h);
	struct stat st;
	if (f != NULL && f->archive != NULL) {
		size->QuadPart = (LONGLONG)RA2_Assets_Size(f->archive);
		return TRUE;
	}
	if (f == NULL || fstat(f->fd, &st) != 0) return Fail(ERROR_INVALID_HANDLE);
	size->QuadPart = st.st_size;
	return TRUE;
}

extern "C" DWORD GetFileType(HANDLE h)
{
	FileObject *f = File_From(h);
	struct stat st;
	if (f != NULL && f->archive != NULL) return FILE_TYPE_DISK;
	if (f == NULL || fstat(f->fd, &st) != 0) return FILE_TYPE_UNKNOWN;
	if (S_ISREG(st.st_mode) || S_ISDIR(st.st_mode)) return FILE_TYPE_DISK;
	if (S_ISCHR(st.st_mode)) return FILE_TYPE_CHAR;
	if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) return FILE_TYPE_PIPE;
	return FILE_TYPE_UNKNOWN;
}

extern "C" BOOL SetEndOfFile(HANDLE h)
{
	FileObject *f = File_From(h);
	if (f == NULL) return Fail(ERROR_INVALID_HANDLE);
	off_t pos = lseek(f->fd, 0, SEEK_CUR);
	if (pos < 0 || ftruncate(f->fd, pos) != 0) return Fail_Errno();
	return TRUE;
}

extern "C" BOOL FlushFileBuffers(HANDLE h)
{
	FileObject *f = File_From(h);
	if (f == NULL) return Fail(ERROR_INVALID_HANDLE);
	if (fsync(f->fd) != 0 && errno != EINVAL && errno != ENOTSUP) return Fail_Errno();
	return TRUE;
}

extern "C" BOOL GetFileTime(HANDLE h, LPFILETIME created, LPFILETIME accessed, LPFILETIME written)
{
	FileObject *f = File_From(h);
	struct stat st;
	if (f == NULL || fstat(f->fd, &st) != 0) return Fail(ERROR_INVALID_HANDLE);
	if (created) Unix_To_FileTime(st.st_birthtimespec.tv_sec, st.st_birthtimespec.tv_nsec, created);
	if (accessed) Unix_To_FileTime(st.st_atimespec.tv_sec, st.st_atimespec.tv_nsec, accessed);
	if (written) Unix_To_FileTime(st.st_mtimespec.tv_sec, st.st_mtimespec.tv_nsec, written);
	return TRUE;
}

extern "C" BOOL SetFileTime(HANDLE h, const FILETIME *created, const FILETIME *accessed, const FILETIME *written)
{
	(void)created;
	FileObject *f = File_From(h);
	if (f == NULL) return Fail(ERROR_INVALID_HANDLE);
	struct timespec ts[2];
	ts[0].tv_nsec = UTIME_OMIT;
	ts[1].tv_nsec = UTIME_OMIT;
	if (accessed) FileTime_To_Timespec(accessed, &ts[0]);
	if (written) FileTime_To_Timespec(written, &ts[1]);
	if (futimens(f->fd, ts) != 0) return Fail_Errno();
	return TRUE;
}

extern "C" BOOL GetFileInformationByHandle(HANDLE h, LPBY_HANDLE_FILE_INFORMATION info)
{
	FileObject *f = File_From(h);
	struct stat st;
	if (f == NULL || fstat(f->fd, &st) != 0) return Fail(ERROR_INVALID_HANDLE);
	memset(info, 0, sizeof(*info));
	info->dwFileAttributes = Attributes_From_Stat(st, f->path);
	Unix_To_FileTime(st.st_birthtimespec.tv_sec, st.st_birthtimespec.tv_nsec, &info->ftCreationTime);
	Unix_To_FileTime(st.st_atimespec.tv_sec, st.st_atimespec.tv_nsec, &info->ftLastAccessTime);
	Unix_To_FileTime(st.st_mtimespec.tv_sec, st.st_mtimespec.tv_nsec, &info->ftLastWriteTime);
	info->dwVolumeSerialNumber = (DWORD)st.st_dev;
	info->nFileSizeHigh = (DWORD)((ULONGLONG)st.st_size >> 32);
	info->nFileSizeLow = (DWORD)st.st_size;
	info->nNumberOfLinks = (DWORD)st.st_nlink;
	info->nFileIndexHigh = (DWORD)((ULONGLONG)st.st_ino >> 32);
	info->nFileIndexLow = (DWORD)st.st_ino;
	return TRUE;
}

/* Byte-range locks are advisory on POSIX and the game is the only user; they always succeed. */
extern "C" BOOL LockFile(HANDLE h, DWORD ol, DWORD oh, DWORD nl, DWORD nh)
{
	(void)ol;
	(void)oh;
	(void)nl;
	(void)nh;
	return File_From(h) ? TRUE : Fail(ERROR_INVALID_HANDLE);
}

extern "C" BOOL UnlockFile(HANDLE h, DWORD ol, DWORD oh, DWORD nl, DWORD nh)
{
	(void)ol;
	(void)oh;
	(void)nl;
	(void)nh;
	return File_From(h) ? TRUE : Fail(ERROR_INVALID_HANDLE);
}

extern "C" BOOL GetOverlappedResult(HANDLE h, LPOVERLAPPED ov, LPDWORD count, BOOL wait)
{
	(void)h;
	(void)wait;
	if (ov == NULL) return Fail(ERROR_INVALID_PARAMETER);
	if (count) *count = (DWORD)ov->InternalHigh;
	if (ov->Internal != 0) return Fail((DWORD)ov->Internal);
	return TRUE;
}

extern "C" BOOL CancelIo(HANDLE h)
{
	return File_From(h) ? TRUE : Fail(ERROR_INVALID_HANDLE);
}

extern "C" BOOL DeleteFileA(LPCSTR name)
{
	char path[PATH_MAX];
	Resolve(name, path);
	if (unlink(path) != 0) return Fail_Errno();
	return TRUE;
}

extern "C" BOOL CopyFileA(LPCSTR from, LPCSTR to, BOOL fail_if_exists)
{
	char src[PATH_MAX], dst[PATH_MAX];
	Resolve(from, src);
	Resolve(to, dst);
	int in = open(src, O_RDONLY);
	if (in < 0) return Fail_Errno();
	int out = open(dst, O_WRONLY | O_CREAT | (fail_if_exists ? O_EXCL : O_TRUNC), 0644);
	if (out < 0) {
		close(in);
		return errno == EEXIST ? Fail(ERROR_FILE_EXISTS) : Fail_Errno();
	}
	char buf[65536];
	ssize_t n;
	BOOL ok = TRUE;
	while ((n = read(in, buf, sizeof(buf))) > 0) {
		if (write(out, buf, (size_t)n) != n) {
			ok = Fail_Errno();
			break;
		}
	}
	if (n < 0) ok = Fail_Errno();
	close(in);
	close(out);
	return ok;
}

extern "C" BOOL MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags)
{
	char src[PATH_MAX], dst[PATH_MAX];
	Resolve(from, src);
	if (to == NULL) {
		if (unlink(src) != 0) return Fail_Errno();
		return TRUE;
	}
	Resolve(to, dst);
	struct stat st;
	if (!(flags & MOVEFILE_REPLACE_EXISTING) && stat(dst, &st) == 0) return Fail(ERROR_ALREADY_EXISTS);
	if (rename(src, dst) != 0) {
		if (errno == EXDEV && (flags & MOVEFILE_COPY_ALLOWED)) {
			if (!CopyFileA(from, to, FALSE)) return FALSE;
			unlink(src);
			return TRUE;
		}
		return Fail_Errno();
	}
	return TRUE;
}

extern "C" BOOL MoveFileA(LPCSTR from, LPCSTR to) { return MoveFileExA(from, to, MOVEFILE_COPY_ALLOWED); }

extern "C" BOOL CreateDirectoryA(LPCSTR name, LPSECURITY_ATTRIBUTES sa)
{
	(void)sa;
	char path[PATH_MAX];
	Resolve(name, path);
	if (mkdir(path, 0755) != 0) return Fail_Errno();
	return TRUE;
}

extern "C" BOOL RemoveDirectoryA(LPCSTR name)
{
	char path[PATH_MAX];
	Resolve(name, path);
	if (rmdir(path) != 0) return Fail_Errno();
	return TRUE;
}

extern "C" DWORD GetFileAttributesA(LPCSTR name)
{
	char path[PATH_MAX];
	struct stat st;
	if (name == NULL) {
		Last_Error = ERROR_INVALID_PARAMETER;
		return INVALID_FILE_ATTRIBUTES;
	}
	Resolve(name, path);
	if (RA2_Assets_Open(name, path) != NULL) return FILE_ATTRIBUTE_ARCHIVE;
	if (stat(path, &st) != 0) {
		Fail_Errno();
		return INVALID_FILE_ATTRIBUTES;
	}
	return Attributes_From_Stat(st, path);
}

extern "C" BOOL SetFileAttributesA(LPCSTR name, DWORD attributes)
{
	char path[PATH_MAX];
	struct stat st;
	Resolve(name, path);
	if (stat(path, &st) != 0) return Fail_Errno();
	mode_t mode = st.st_mode & 07777;
	mode = (attributes & FILE_ATTRIBUTE_READONLY) ? (mode & ~(mode_t)0222) : (mode | S_IWUSR);
	if (chmod(path, mode) != 0) return Fail_Errno();
	return TRUE;
}

namespace {
bool Find_Match(const char *pat, const char *name)
{
	bool all = strcmp(pat, "*.*") == 0 || strcmp(pat, "*") == 0;
	if (all || fnmatch(pat, name, FNM_CASEFOLD | FNM_NOESCAPE) == 0) return true;
	/* "name.*" also matches a name without an extension, as on Windows. */
	size_t pl = strlen(pat);
	return pl > 2 && strcmp(pat + pl - 2, ".*") == 0 && strlen(name) == pl - 2 && strncasecmp(pat, name, pl - 2) == 0;
}

bool Is_Archive_In_Folder(const char *name)
{
	for (size_t i = 0; i < RA2_Assets_Count(); ++i) {
		if (strcasecmp(RA2_Assets_Name(i), name) == 0) return true;
	}
	return false;
}

/* In the game folder, the asset folder's archives are listed after the real files they replace. */
bool Find_Fill(FindObject *f, LPWIN32_FIND_DATAA data)
{
	while (struct dirent *e = readdir(f->dir)) {
		if (!Find_Match(f->pattern, e->d_name)) continue;
		if (f->archives && Is_Archive_In_Folder(e->d_name)) continue;
		char full[PATH_MAX];
		snprintf(full, sizeof(full), "%s/%s", f->path, e->d_name);
		struct stat st;
		if (stat(full, &st) != 0) continue;
		memset(data, 0, sizeof(*data));
		data->dwFileAttributes = Attributes_From_Stat(st, full);
		Unix_To_FileTime(st.st_birthtimespec.tv_sec, st.st_birthtimespec.tv_nsec, &data->ftCreationTime);
		Unix_To_FileTime(st.st_atimespec.tv_sec, st.st_atimespec.tv_nsec, &data->ftLastAccessTime);
		Unix_To_FileTime(st.st_mtimespec.tv_sec, st.st_mtimespec.tv_nsec, &data->ftLastWriteTime);
		data->nFileSizeHigh = (DWORD)((ULONGLONG)st.st_size >> 32);
		data->nFileSizeLow = (DWORD)st.st_size;
		snprintf(data->cFileName, sizeof(data->cFileName), "%s", e->d_name);
		return true;
	}
	while (f->archives && f->archive_next < RA2_Assets_Count()) {
		size_t i = f->archive_next++;
		const char *name = RA2_Assets_Name(i);
		if (!Find_Match(f->pattern, name)) continue;
		memset(data, 0, sizeof(*data));
		data->dwFileAttributes = FILE_ATTRIBUTE_ARCHIVE;
		unsigned long long size = RA2_Assets_Size_At(i);
		data->nFileSizeHigh = (DWORD)(size >> 32);
		data->nFileSizeLow = (DWORD)size;
		snprintf(data->cFileName, sizeof(data->cFileName), "%s", name);
		return true;
	}
	return false;
}
}

extern "C" HANDLE FindFirstFileA(LPCSTR spec, LPWIN32_FIND_DATAA data)
{
	char dir[PATH_MAX];
	FindObject *f = new FindObject;
	ra2_split_find_spec(spec, dir, sizeof(dir), f->pattern, sizeof(f->pattern));
	Resolve(dir, f->path);
	f->dir = opendir(f->path);
	if (f->dir != NULL && RA2_Assets_Active()) {
		char cwd[PATH_MAX], real[PATH_MAX];
		f->archives = getcwd(cwd, sizeof(cwd)) != NULL && realpath(f->path, real) != NULL && strcmp(cwd, real) == 0;
	}
	if (f->dir == NULL) {
		Last_Error = errno == ENOENT ? ERROR_PATH_NOT_FOUND : Error_From_Errno(errno);
		delete f;
		return INVALID_HANDLE_VALUE;
	}
	if (!Find_Fill(f, data)) {
		delete f;
		Last_Error = ERROR_FILE_NOT_FOUND;
		return INVALID_HANDLE_VALUE;
	}
	return f;
}

extern "C" BOOL FindNextFileA(HANDLE h, LPWIN32_FIND_DATAA data)
{
	FindObject *f = (FindObject *)Lookup(h, OBJ_FIND);
	if (f == NULL) return Fail(ERROR_INVALID_HANDLE);
	if (!Find_Fill(f, data)) return Fail(ERROR_NO_MORE_FILES);
	return TRUE;
}

extern "C" BOOL FindClose(HANDLE h)
{
	FindObject *f = (FindObject *)Lookup(h, OBJ_FIND);
	if (f == NULL) return Fail(ERROR_INVALID_HANDLE);
	Release(f);
	return TRUE;
}

extern "C" DWORD GetCurrentDirectoryA(DWORD size, LPSTR buffer)
{
	char cwd[PATH_MAX];
	if (getcwd(cwd, sizeof(cwd)) == NULL) return (DWORD)Fail_Errno();
	return Return_Windows_Path(cwd, buffer, size);
}

extern "C" BOOL SetCurrentDirectoryA(LPCSTR name)
{
	char path[PATH_MAX];
	Resolve(name, path);
	if (chdir(path) != 0) return Fail_Errno();
	return TRUE;
}

extern "C" DWORD GetFullPathNameA(LPCSTR name, DWORD size, LPSTR buffer, LPSTR *file_part)
{
	if (name == NULL) return (DWORD)Fail(ERROR_INVALID_PARAMETER);
	char path[PATH_MAX], full[PATH_MAX * 2];
	Resolve(name, path);
	if (path[0] == '/') {
		snprintf(full, sizeof(full), "%s", path);
	} else {
		char cwd[PATH_MAX];
		if (getcwd(cwd, sizeof(cwd)) == NULL) return (DWORD)Fail_Errno();
		snprintf(full, sizeof(full), "%s/%s", cwd, strcmp(path, ".") == 0 ? "" : path);
	}
	DWORD n = Return_Windows_Path(full, buffer, size);
	if (file_part && buffer && n < size) {
		char *slash = strrchr(buffer, '\\');
		*file_part = (slash && slash[1]) ? slash + 1 : NULL;
	}
	return n;
}

extern "C" DWORD GetShortPathNameA(LPCSTR path, LPSTR out, DWORD size) { return Copy_Out(path, out, size); }
extern "C" DWORD GetLongPathNameA(LPCSTR path, LPSTR out, DWORD size) { return Copy_Out(path, out, size); }

extern "C" DWORD GetTempPathA(DWORD size, LPSTR buffer)
{
	const char *tmp = getenv("TMPDIR");
	char path[PATH_MAX];
	snprintf(path, sizeof(path), "%s", tmp && *tmp ? tmp : "/tmp/");
	size_t n = strlen(path);
	if (path[n - 1] != '/') strlcat(path, "/", sizeof(path));
	return Return_Windows_Path(path, buffer, size);
}

extern "C" UINT GetTempFileNameA(LPCSTR dir, LPCSTR prefix, UINT unique, LPSTR out)
{
	char name[PATH_MAX];
	char pre[4] = {0, 0, 0, 0};
	if (prefix) strncpy(pre, prefix, 3);
	const char *sep = (dir[0] && dir[strlen(dir) - 1] != '\\' && dir[strlen(dir) - 1] != '/') ? "\\" : "";
	if (unique != 0) {
		snprintf(name, sizeof(name), "%s%s%s%X.TMP", dir, sep, pre, unique & 0xFFFF);
		snprintf(out, MAX_PATH, "%s", name);
		return unique & 0xFFFF;
	}
	UINT start = (UINT)(getpid() ^ (UINT)time(NULL)) & 0xFFFF;
	for (UINT i = 0; i < 0x10000; ++i) {
		UINT u = ((start + i) & 0xFFFF) ? ((start + i) & 0xFFFF) : 1;
		snprintf(name, sizeof(name), "%s%s%s%X.TMP", dir, sep, pre, u);
		char path[PATH_MAX];
		Resolve(name, path);
		int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
		if (fd >= 0) {
			close(fd);
			snprintf(out, MAX_PATH, "%s", name);
			return u;
		}
		if (errno != EEXIST) break;
	}
	Fail_Errno();
	return 0;
}

namespace {
/* The per-user data folder; created on first use. */
const char *Data_Folder(const char *sub)
{
	static char path[PATH_MAX];
	const char *home = getenv("HOME");
	if (home == NULL || !*home) {
		struct passwd *pw = getpwuid(getuid());
		home = pw ? pw->pw_dir : "/tmp";
	}
	char tmp[PATH_MAX];
	snprintf(tmp, sizeof(tmp), "%s/Library", home);
	mkdir(tmp, 0755);
	strlcat(tmp, "/Application Support", sizeof(tmp));
	mkdir(tmp, 0755);
	strlcat(tmp, "/ra2-decomp", sizeof(tmp));
	mkdir(tmp, 0755);
	if (sub && *sub) {
		strlcat(tmp, "/", sizeof(tmp));
		strlcat(tmp, sub, sizeof(tmp));
		mkdir(tmp, 0755);
	}
	snprintf(path, sizeof(path), "%s", tmp);
	return path;
}
}

extern "C" const char *ra2_data_folder(const char *sub) { return Data_Folder(sub); }

extern "C" UINT GetWindowsDirectoryA(LPSTR buffer, UINT size) { return Return_Windows_Path(Data_Folder("Windows"), buffer, size); }

extern "C" UINT GetSystemDirectoryA(LPSTR buffer, UINT size)
{
	Data_Folder("Windows");
	return Return_Windows_Path(Data_Folder("Windows/System32"), buffer, size);
}

extern "C" DWORD SearchPathA(LPCSTR search, LPCSTR file, LPCSTR ext, DWORD size, LPSTR buffer, LPSTR *file_part)
{
	char name[PATH_MAX];
	snprintf(name, sizeof(name), "%s", file);
	if (ext && strchr(file, '.') == NULL) strlcat(name, ext, sizeof(name));
	char candidate[PATH_MAX * 2];
	const char *dirs[2] = {search, "."};
	for (int i = 0; i < 2; ++i) {
		if (dirs[i] == NULL) continue;
		if (strchr(name, '\\') || strchr(name, '/') || name[1] == ':') snprintf(candidate, sizeof(candidate), "%s", name);
		else snprintf(candidate, sizeof(candidate), "%s\\%s", dirs[i], name);
		if (GetFileAttributesA(candidate) != INVALID_FILE_ATTRIBUTES) return GetFullPathNameA(candidate, size, buffer, file_part);
	}
	Last_Error = ERROR_FILE_NOT_FOUND;
	return 0;
}

/* HFILE values are POSIX descriptors. */
extern "C" HFILE OpenFile(LPCSTR name, LPOFSTRUCT of, UINT style)
{
	char path[PATH_MAX];
	Resolve(name, path);
	if (of) {
		memset(of, 0, sizeof(*of));
		of->cBytes = sizeof(*of);
		of->fFixedDisk = 1;
		snprintf(of->szPathName, sizeof(of->szPathName), "%s", name);
	}
	if (style & OF_EXIST) {
		struct stat st;
		if (stat(path, &st) != 0) {
			if (of) of->nErrCode = (WORD)Error_From_Errno(errno);
			return HFILE_ERROR;
		}
		return 1;
	}
	int oflags = (style & 3) == OF_WRITE ? O_WRONLY : ((style & 3) == OF_READWRITE ? O_RDWR : O_RDONLY);
	if (style & OF_CREATE) oflags = O_RDWR | O_CREAT | O_TRUNC;
	int fd = open(path, oflags, 0644);
	if (fd < 0) {
		Fail_Errno();
		if (of) of->nErrCode = (WORD)Last_Error;
		return HFILE_ERROR;
	}
	return fd;
}

extern "C" HFILE _lopen(LPCSTR name, int mode)
{
	char path[PATH_MAX];
	Resolve(name, path);
	int oflags = (mode & 3) == OF_WRITE ? O_WRONLY : ((mode & 3) == OF_READWRITE ? O_RDWR : O_RDONLY);
	int fd = open(path, oflags);
	if (fd < 0) Fail_Errno();
	return fd < 0 ? HFILE_ERROR : fd;
}

extern "C" HFILE _lcreat(LPCSTR name, int attribute)
{
	char path[PATH_MAX];
	Resolve(name, path);
	int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, (attribute & 1) ? 0444 : 0644);
	if (fd < 0) Fail_Errno();
	return fd < 0 ? HFILE_ERROR : fd;
}

extern "C" UINT _lread(HFILE fd, LPVOID buffer, UINT count)
{
	ssize_t n = read(fd, buffer, count);
	return n < 0 ? (UINT)HFILE_ERROR : (UINT)n;
}

extern "C" UINT _lwrite(HFILE fd, LPCSTR buffer, UINT count)
{
	if (count == 0) return ftruncate(fd, lseek(fd, 0, SEEK_CUR)) == 0 ? 0 : (UINT)HFILE_ERROR;
	ssize_t n = write(fd, buffer, count);
	return n < 0 ? (UINT)HFILE_ERROR : (UINT)n;
}

extern "C" LONG _llseek(HFILE fd, LONG offset, int origin)
{
	off_t r = lseek(fd, offset, origin == 1 ? SEEK_CUR : (origin == 2 ? SEEK_END : SEEK_SET));
	return r < 0 ? HFILE_ERROR : (LONG)r;
}

extern "C" HFILE _lclose(HFILE fd) { return close(fd) == 0 ? 0 : HFILE_ERROR; }

extern "C" HANDLE GetStdHandle(DWORD which)
{
	if (which == STD_INPUT_HANDLE) return Std_File(0);
	if (which == STD_OUTPUT_HANDLE) return Std_File(1);
	if (which == STD_ERROR_HANDLE) return Std_File(2);
	Last_Error = ERROR_INVALID_PARAMETER;
	return INVALID_HANDLE_VALUE;
}

/* Drives and volumes: C: is the only drive, rooted at the filesystem root. */

namespace {
UINT Error_Mode;

bool Is_Drive_C(LPCSTR root)
{
	if (root == NULL || root[0] == '\0' || root[0] == '\\' || root[0] == '/') return true;
	return (root[0] == 'C' || root[0] == 'c') && (root[1] == ':' || root[1] == '\0');
}

/* The statistics for drive C: come from the volume holding the current directory. */
bool Volume_Stats(LPCSTR root, struct statfs *st)
{
	if (root == NULL || (Is_Drive_C(root) && (root[0] == '\0' || root[2] == '\0' || root[3] == '\0'))) return statfs(".", st) == 0;
	char path[PATH_MAX];
	Resolve(root, path);
	return statfs(path, st) == 0;
}
}

extern "C" const char *ra2_cd_root(void);

namespace {
bool Is_Drive_D(LPCSTR root)
{
	return root != NULL && (root[0] == 'D' || root[0] == 'd') && (root[1] == ':' || root[1] == '\0');
}
}

extern "C" UINT GetDriveTypeA(LPCSTR root)
{
	if (Is_Drive_D(root)) return DRIVE_CDROM;
	return Is_Drive_C(root) ? DRIVE_FIXED : DRIVE_NO_ROOT_DIR;
}
extern "C" DWORD GetLogicalDrives(void) { return (1u << 2) | (1u << 3); }

extern "C" DWORD GetLogicalDriveStringsA(DWORD size, LPSTR buffer)
{
	static const char drives[] = "C:\\\0D:\\\0";
	if (buffer == NULL || size < sizeof(drives)) return sizeof(drives);
	memcpy(buffer, drives, sizeof(drives));
	return sizeof(drives) - 1;
}

extern "C" BOOL GetVolumeInformationA(LPCSTR root, LPSTR name, DWORD name_size, LPDWORD serial, LPDWORD max_component, LPDWORD flags, LPSTR fs_name, DWORD fs_size)
{
	bool cd = Is_Drive_D(root);
	if (!cd && !Is_Drive_C(root)) return Fail(ERROR_PATH_NOT_FOUND);
	struct statfs st;
	if (statfs(cd ? ra2_cd_root() : ".", &st) != 0) return Fail_Errno();
	if (name && name_size) snprintf(name, name_size, "%s", cd ? "YR1" : "");
	if (serial) *serial = (DWORD)st.f_fsid.val[0] ^ (DWORD)st.f_fsid.val[1];
	if (max_component) *max_component = 255;
	if (flags) *flags = 0x00000003;
	if (fs_name && fs_size) snprintf(fs_name, fs_size, "%s", st.f_fstypename);
	return TRUE;
}

/* Sizes are capped at 2 GB, as Windows reports them through this older call. */
extern "C" BOOL GetDiskFreeSpaceA(LPCSTR root, LPDWORD spc, LPDWORD bps, LPDWORD free_clusters, LPDWORD total_clusters)
{
	struct statfs st;
	if (!Volume_Stats(root, &st)) return Fail_Errno();
	ULONGLONG cluster = st.f_bsize ? st.f_bsize : 4096;
	ULONGLONG cap = 0x7FFFFFFFULL / cluster;
	if (spc) *spc = (DWORD)(cluster / 512 ? cluster / 512 : 1);
	if (bps) *bps = 512;
	if (free_clusters) *free_clusters = (DWORD)((ULONGLONG)st.f_bavail < cap ? st.f_bavail : cap);
	if (total_clusters) *total_clusters = (DWORD)((ULONGLONG)st.f_blocks < cap ? st.f_blocks : cap);
	return TRUE;
}

extern "C" BOOL GetDiskFreeSpaceExA(LPCSTR dir, PULARGE_INTEGER avail, PULARGE_INTEGER total, PULARGE_INTEGER total_free)
{
	struct statfs st;
	if (!Volume_Stats(dir, &st)) return Fail_Errno();
	if (avail) avail->QuadPart = (ULONGLONG)st.f_bavail * st.f_bsize;
	if (total) total->QuadPart = (ULONGLONG)st.f_blocks * st.f_bsize;
	if (total_free) total_free->QuadPart = (ULONGLONG)st.f_bfree * st.f_bsize;
	return TRUE;
}

extern "C" UINT SetErrorMode(UINT mode)
{
	UINT old = Error_Mode;
	Error_Mode = mode;
	return old;
}

extern "C" BOOL DeviceIoControl(HANDLE h, DWORD code, LPVOID in, DWORD in_size, LPVOID out, DWORD out_size, LPDWORD returned, LPOVERLAPPED ov)
{
	(void)h;
	(void)code;
	(void)in;
	(void)in_size;
	(void)out;
	(void)out_size;
	(void)ov;
	if (returned) *returned = 0;
	return Fail(ERROR_NOT_SUPPORTED);
}

/* File mapping */

namespace {
struct View {
	void *base;
	size_t size;
	bool owned;
	View *next;
};
View *Views;
pthread_mutex_t View_Lock = PTHREAD_MUTEX_INITIALIZER;

int Prot_From_Page(DWORD protect)
{
	switch (protect & 0xFF) {
	case PAGE_NOACCESS: return PROT_NONE;
	case PAGE_READONLY: return PROT_READ;
	case PAGE_EXECUTE: return PROT_EXEC;
	case PAGE_EXECUTE_READ: return PROT_READ | PROT_EXEC;
	case PAGE_EXECUTE_READWRITE:
	case PAGE_EXECUTE_WRITECOPY: return PROT_READ | PROT_WRITE | PROT_EXEC;
	default: return PROT_READ | PROT_WRITE;
	}
}
}

extern "C" HANDLE CreateFileMappingA(HANDLE file, LPSECURITY_ATTRIBUTES sa, DWORD protect, DWORD size_high, DWORD size_low, LPCSTR name)
{
	(void)sa;
	pthread_mutex_lock(&Sync_Lock);
	KObject *found = Find_Named(name);
	if (found != NULL && found->type == OBJ_MAPPING) {
		++found->refs;
		Last_Error = ERROR_ALREADY_EXISTS;
		pthread_mutex_unlock(&Sync_Lock);
		return found;
	}
	pthread_mutex_unlock(&Sync_Lock);
	size_t size = (size_t)(((ULONGLONG)size_high << 32) | size_low);
	MappingObject *m = new MappingObject;
	m->protect = protect;
	if (file == INVALID_HANDLE_VALUE || file == NULL) {
		if (size == 0) {
			delete m;
			Last_Error = ERROR_INVALID_PARAMETER;
			return NULL;
		}
		m->anon = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED, -1, 0);
		if (m->anon == MAP_FAILED) {
			m->anon = NULL;
			delete m;
			Last_Error = ERROR_NOT_ENOUGH_MEMORY;
			return NULL;
		}
	} else {
		FileObject *f = File_From(file);
		struct stat st;
		if (f == NULL || fstat(f->fd, &st) != 0) {
			delete m;
			Last_Error = ERROR_INVALID_HANDLE;
			return NULL;
		}
		if (size > (size_t)st.st_size) {
			if ((protect & 0xFF) == PAGE_READONLY || ftruncate(f->fd, (off_t)size) != 0) {
				delete m;
				Last_Error = ERROR_ACCESS_DENIED;
				return NULL;
			}
		}
		m->fd = dup(f->fd);
		m->size = size ? size : (size_t)st.st_size;
	}
	if (m->anon) m->size = size;
	pthread_mutex_lock(&Sync_Lock);
	Add_Named(m, name);
	pthread_mutex_unlock(&Sync_Lock);
	Last_Error = ERROR_SUCCESS;
	return m;
}

extern "C" HANDLE OpenFileMappingA(DWORD access, BOOL inherit, LPCSTR name)
{
	(void)access;
	(void)inherit;
	return Open_Named(name, OBJ_MAPPING);
}

extern "C" LPVOID MapViewOfFileEx(HANDLE mapping, DWORD access, DWORD off_high, DWORD off_low, SIZE_T bytes, LPVOID base)
{
	(void)base;
	MappingObject *m = (MappingObject *)Lookup(mapping, OBJ_MAPPING);
	if (m == NULL) {
		Last_Error = ERROR_INVALID_HANDLE;
		return NULL;
	}
	size_t offset = (size_t)(((ULONGLONG)off_high << 32) | off_low);
	if (offset > m->size) {
		Last_Error = ERROR_INVALID_PARAMETER;
		return NULL;
	}
	if (bytes == 0) bytes = m->size - offset;
	void *addr;
	bool owned = false;
	if (m->anon) {
		addr = (char *)m->anon + offset;
	} else {
		int prot = (access & FILE_MAP_WRITE) || access == FILE_MAP_ALL_ACCESS ? PROT_READ | PROT_WRITE : PROT_READ;
		int flags = (access & FILE_MAP_COPY) && !(access & FILE_MAP_WRITE) ? MAP_PRIVATE : MAP_SHARED;
		if (flags == MAP_PRIVATE) prot = PROT_READ | PROT_WRITE;
		addr = mmap(NULL, bytes, prot, flags, m->fd, (off_t)offset);
		if (addr == MAP_FAILED) {
			Fail_Errno();
			return NULL;
		}
		owned = true;
	}
	View *v = new View;
	v->base = addr;
	v->size = bytes;
	v->owned = owned;
	pthread_mutex_lock(&View_Lock);
	v->next = Views;
	Views = v;
	pthread_mutex_unlock(&View_Lock);
	return addr;
}

extern "C" LPVOID MapViewOfFile(HANDLE mapping, DWORD access, DWORD off_high, DWORD off_low, SIZE_T bytes)
{
	return MapViewOfFileEx(mapping, access, off_high, off_low, bytes, NULL);
}

extern "C" BOOL UnmapViewOfFile(LPCVOID base)
{
	pthread_mutex_lock(&View_Lock);
	for (View **p = &Views; *p; p = &(*p)->next) {
		if ((*p)->base == base) {
			View *v = *p;
			*p = v->next;
			pthread_mutex_unlock(&View_Lock);
			if (v->owned) munmap(v->base, v->size);
			delete v;
			return TRUE;
		}
	}
	pthread_mutex_unlock(&View_Lock);
	return Fail(ERROR_INVALID_ADDRESS);
}

extern "C" BOOL FlushViewOfFile(LPCVOID base, SIZE_T bytes)
{
	long page = sysconf(_SC_PAGESIZE);
	uintptr_t start = (uintptr_t)base & ~(uintptr_t)(page - 1);
	size_t len = bytes ? bytes + ((uintptr_t)base - start) : (size_t)page;
	return msync((void *)start, len, MS_SYNC) == 0 ? TRUE : Fail_Errno();
}

/* Virtual memory */

namespace {
struct Region {
	char *base;
	size_t size;
	DWORD protect;
	Region *next;
};
Region *Regions;
pthread_mutex_t Region_Lock = PTHREAD_MUTEX_INITIALIZER;

size_t Page_Size(void)
{
	static size_t page;
	if (page == 0) page = (size_t)sysconf(_SC_PAGESIZE);
	return page;
}

/* Called with Region_Lock held. */
Region *Region_Of(const void *p)
{
	for (Region *r = Regions; r; r = r->next) {
		if ((const char *)p >= r->base && (const char *)p < r->base + r->size) return r;
	}
	return NULL;
}
}

extern "C" LPVOID VirtualAlloc(LPVOID address, SIZE_T size, DWORD type, DWORD protect)
{
	size_t page = Page_Size();
	if (size == 0) {
		Last_Error = ERROR_INVALID_PARAMETER;
		return NULL;
	}
	int prot = Prot_From_Page(protect);
	if (address != NULL) {
		char *start = (char *)((uintptr_t)address & ~(uintptr_t)(page - 1));
		size_t len = ((char *)address + size - start + page - 1) / page * page;
		pthread_mutex_lock(&Region_Lock);
		Region *r = Region_Of(start);
		pthread_mutex_unlock(&Region_Lock);
		if (r != NULL) {
			if (type & MEM_RESET) {
				madvise(start, len, MADV_FREE);
				return start;
			}
			if ((type & MEM_COMMIT) && mprotect(start, len, prot) != 0) {
				Fail_Errno();
				return NULL;
			}
			return start;
		}
	}
	size_t len = (size + page - 1) / page * page;
	void *p = mmap(address, len, (type & MEM_COMMIT) ? prot : PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0);
	if (p == MAP_FAILED) {
		Last_Error = ERROR_NOT_ENOUGH_MEMORY;
		return NULL;
	}
	if (address != NULL && p != address && ((uintptr_t)address & ~(uintptr_t)(page - 1)) != (uintptr_t)p) {
		munmap(p, len);
		Last_Error = ERROR_INVALID_ADDRESS;
		return NULL;
	}
	Region *r = new Region;
	r->base = (char *)p;
	r->size = len;
	r->protect = protect;
	pthread_mutex_lock(&Region_Lock);
	r->next = Regions;
	Regions = r;
	pthread_mutex_unlock(&Region_Lock);
	return p;
}

extern "C" BOOL VirtualFree(LPVOID address, SIZE_T size, DWORD type)
{
	size_t page = Page_Size();
	pthread_mutex_lock(&Region_Lock);
	if (type & MEM_RELEASE) {
		for (Region **p = &Regions; *p; p = &(*p)->next) {
			if ((*p)->base == address) {
				Region *r = *p;
				*p = r->next;
				pthread_mutex_unlock(&Region_Lock);
				munmap(r->base, r->size);
				delete r;
				return TRUE;
			}
		}
		pthread_mutex_unlock(&Region_Lock);
		return Fail(ERROR_INVALID_ADDRESS);
	}
	Region *r = Region_Of(address);
	pthread_mutex_unlock(&Region_Lock);
	if (r == NULL) return Fail(ERROR_INVALID_ADDRESS);
	char *start = (char *)((uintptr_t)address & ~(uintptr_t)(page - 1));
	size_t len = size ? ((char *)address + size - start + page - 1) / page * page : r->size - (size_t)(start - r->base);
	madvise(start, len, MADV_FREE);
	mprotect(start, len, PROT_NONE);
	return TRUE;
}

extern "C" SIZE_T VirtualQuery(LPCVOID address, PMEMORY_BASIC_INFORMATION info, SIZE_T length)
{
	if (info == NULL || length < sizeof(*info)) return 0;
	size_t page = Page_Size();
	memset(info, 0, sizeof(*info));
	info->BaseAddress = (PVOID)((uintptr_t)address & ~(uintptr_t)(page - 1));
	pthread_mutex_lock(&Region_Lock);
	Region *r = Region_Of(address);
	if (r != NULL) {
		info->AllocationBase = r->base;
		info->AllocationProtect = r->protect;
		info->RegionSize = r->size - (size_t)((char *)info->BaseAddress - r->base);
		info->State = MEM_COMMIT;
		info->Protect = r->protect;
		info->Type = MEM_PRIVATE;
	} else {
		/* Memory this module did not allocate is reported as one committed read-write page. */
		info->AllocationBase = info->BaseAddress;
		info->AllocationProtect = PAGE_READWRITE;
		info->RegionSize = page;
		info->State = MEM_COMMIT;
		info->Protect = PAGE_READWRITE;
		info->Type = MEM_PRIVATE;
	}
	pthread_mutex_unlock(&Region_Lock);
	return sizeof(*info);
}

extern "C" BOOL VirtualProtect(LPVOID address, SIZE_T size, DWORD protect, PDWORD old)
{
	size_t page = Page_Size();
	char *start = (char *)((uintptr_t)address & ~(uintptr_t)(page - 1));
	size_t len = ((char *)address + size - start + page - 1) / page * page;
	pthread_mutex_lock(&Region_Lock);
	Region *r = Region_Of(address);
	if (old) *old = r ? r->protect : PAGE_EXECUTE_READ;
	if (r) r->protect = protect;
	pthread_mutex_unlock(&Region_Lock);
	if (mprotect(start, len, Prot_From_Page(protect)) != 0) return Fail_Errno();
	return TRUE;
}

extern "C" BOOL VirtualLock(LPVOID address, SIZE_T size) { return mlock(address, size) == 0 ? TRUE : Fail_Errno(); }
extern "C" BOOL VirtualUnlock(LPVOID address, SIZE_T size) { return munlock(address, size) == 0 ? TRUE : Fail_Errno(); }

/* Values are capped at 2 GB, as Windows reports them to a program that is not large-address aware. */
extern "C" void GlobalMemoryStatus(LPMEMORYSTATUS status)
{
	unsigned long long total = 0;
	size_t len = sizeof(total);
	sysctlbyname("hw.memsize", &total, &len, NULL, 0);
	unsigned int free_pages = 0;
	len = sizeof(free_pages);
	sysctlbyname("vm.page_free_count", &free_pages, &len, NULL, 0);
	unsigned long long avail = (unsigned long long)free_pages * Page_Size();
	const unsigned long long cap = 0x7FFFFFFFULL;
	status->dwLength = sizeof(*status);
	status->dwMemoryLoad = total ? (DWORD)(100 - avail * 100 / total) : 0;
	status->dwTotalPhys = (SIZE_T)(total < cap ? total : cap);
	status->dwAvailPhys = (SIZE_T)(avail < cap ? avail : cap);
	status->dwTotalPageFile = (SIZE_T)cap;
	status->dwAvailPageFile = (SIZE_T)cap;
	status->dwTotalVirtual = (SIZE_T)cap;
	status->dwAvailVirtual = (SIZE_T)(cap - 0x10000000ULL);
}

/* Global, local and heap blocks: a header records the size, so a handle is the block itself. */

namespace {
const DWORD BLOCK_MAGIC = 0x424C4B31;

struct BlockHeader {
	size_t size;
	DWORD magic;
	UINT flags;
	LONG locks;
	DWORD pad;
};

BlockHeader *Header_Of(LPCVOID p)
{
	if (p == NULL) return NULL;
	BlockHeader *h = (BlockHeader *)p - 1;
	return h->magic == BLOCK_MAGIC ? h : NULL;
}

void *Block_Alloc(size_t size, bool zero, UINT flags)
{
	BlockHeader *h = (BlockHeader *)(zero ? calloc(1, sizeof(BlockHeader) + size) : malloc(sizeof(BlockHeader) + size));
	if (h == NULL) {
		Last_Error = ERROR_NOT_ENOUGH_MEMORY;
		return NULL;
	}
	h->size = size;
	h->magic = BLOCK_MAGIC;
	h->flags = flags;
	h->locks = 0;
	return h + 1;
}

void *Block_Realloc(void *p, size_t size, bool zero)
{
	if (p == NULL) return Block_Alloc(size, zero, 0);
	BlockHeader *h = Header_Of(p);
	if (h == NULL) {
		Last_Error = ERROR_INVALID_HANDLE;
		return NULL;
	}
	size_t old = h->size;
	BlockHeader *n = (BlockHeader *)realloc(h, sizeof(BlockHeader) + size);
	if (n == NULL) {
		Last_Error = ERROR_NOT_ENOUGH_MEMORY;
		return NULL;
	}
	if (zero && size > old) memset((char *)(n + 1) + old, 0, size - old);
	n->size = size;
	return n + 1;
}

bool Block_Free(void *p)
{
	BlockHeader *h = Header_Of(p);
	if (h == NULL) return p == NULL;
	h->magic = 0;
	free(h);
	return true;
}

char Process_Heap_Marker;
}

extern "C" HGLOBAL GlobalAlloc(UINT flags, SIZE_T bytes) { return Block_Alloc(bytes, (flags & GMEM_ZEROINIT) != 0, flags); }

extern "C" HGLOBAL GlobalReAlloc(HGLOBAL mem, SIZE_T bytes, UINT flags)
{
	if (flags & GMEM_MODIFY) {
		BlockHeader *h = Header_Of(mem);
		if (h) h->flags = flags & ~GMEM_MODIFY;
		return mem;
	}
	return Block_Realloc(mem, bytes, (flags & GMEM_ZEROINIT) != 0);
}

extern "C" HGLOBAL GlobalFree(HGLOBAL mem)
{
	if (!Block_Free(mem)) {
		Last_Error = ERROR_INVALID_HANDLE;
		return mem;
	}
	return NULL;
}

extern "C" LPVOID GlobalLock(HGLOBAL mem)
{
	BlockHeader *h = Header_Of(mem);
	if (h) ++h->locks;
	return mem;
}

extern "C" BOOL GlobalUnlock(HGLOBAL mem)
{
	BlockHeader *h = Header_Of(mem);
	if (h == NULL || h->locks == 0) {
		Last_Error = h ? ERROR_NOT_LOCKED : ERROR_INVALID_HANDLE;
		return FALSE;
	}
	--h->locks;
	if (h->locks == 0) Last_Error = ERROR_SUCCESS;
	return h->locks > 0;
}

extern "C" SIZE_T GlobalSize(HGLOBAL mem)
{
	BlockHeader *h = Header_Of(mem);
	return h ? h->size : 0;
}

extern "C" HGLOBAL GlobalHandle(LPCVOID mem) { return (HGLOBAL)mem; }

extern "C" UINT GlobalFlags(HGLOBAL mem)
{
	BlockHeader *h = Header_Of(mem);
	return h ? (UINT)(h->locks & 0xFF) | (h->flags & GMEM_DISCARDABLE) : 0x8000;
}

extern "C" SIZE_T GlobalCompact(DWORD min_free)
{
	(void)min_free;
	return 0x7FFFFFFF;
}

extern "C" HLOCAL LocalAlloc(UINT flags, SIZE_T bytes) { return Block_Alloc(bytes, (flags & LMEM_ZEROINIT) != 0, flags); }
extern "C" HLOCAL LocalReAlloc(HLOCAL mem, SIZE_T bytes, UINT flags) { return GlobalReAlloc(mem, bytes, flags); }
extern "C" HLOCAL LocalFree(HLOCAL mem) { return GlobalFree(mem); }
extern "C" LPVOID LocalLock(HLOCAL mem) { return GlobalLock(mem); }
extern "C" BOOL LocalUnlock(HLOCAL mem) { return GlobalUnlock(mem); }
extern "C" SIZE_T LocalSize(HLOCAL mem) { return GlobalSize(mem); }

extern "C" HANDLE GetProcessHeap(void) { return &Process_Heap_Marker; }

extern "C" HANDLE HeapCreate(DWORD options, SIZE_T initial, SIZE_T maximum)
{
	(void)options;
	(void)initial;
	(void)maximum;
	return malloc(1);
}

extern "C" BOOL HeapDestroy(HANDLE heap)
{
	if (heap != NULL && heap != &Process_Heap_Marker) free(heap);
	return TRUE;
}

extern "C" LPVOID HeapAlloc(HANDLE heap, DWORD flags, SIZE_T bytes)
{
	(void)heap;
	return Block_Alloc(bytes, (flags & HEAP_ZERO_MEMORY) != 0, 0);
}

extern "C" LPVOID HeapReAlloc(HANDLE heap, DWORD flags, LPVOID mem, SIZE_T bytes)
{
	(void)heap;
	if (flags & HEAP_REALLOC_IN_PLACE_ONLY) {
		BlockHeader *h = Header_Of(mem);
		if (h == NULL || bytes > h->size) {
			Last_Error = ERROR_NOT_ENOUGH_MEMORY;
			return NULL;
		}
		h->size = bytes;
		return mem;
	}
	return Block_Realloc(mem, bytes, (flags & HEAP_ZERO_MEMORY) != 0);
}

extern "C" BOOL HeapFree(HANDLE heap, DWORD flags, LPVOID mem)
{
	(void)heap;
	(void)flags;
	return Block_Free(mem) ? TRUE : Fail(ERROR_INVALID_PARAMETER);
}

extern "C" SIZE_T HeapSize(HANDLE heap, DWORD flags, LPCVOID mem)
{
	(void)heap;
	(void)flags;
	BlockHeader *h = Header_Of(mem);
	return h ? h->size : (SIZE_T)-1;
}

extern "C" BOOL HeapValidate(HANDLE heap, DWORD flags, LPCVOID mem)
{
	(void)heap;
	(void)flags;
	return mem == NULL || Header_Of(mem) != NULL;
}

extern "C" SIZE_T HeapCompact(HANDLE heap, DWORD flags)
{
	(void)heap;
	(void)flags;
	return 0x7FFFFFFF;
}

/* Only a null pointer is detected as bad; probing other addresses is not attempted. */
extern "C" BOOL IsBadReadPtr(const void *p, UINT_PTR n) { return p == NULL && n != 0; }
extern "C" BOOL IsBadWritePtr(LPVOID p, UINT_PTR n) { return p == NULL && n != 0; }
extern "C" BOOL IsBadCodePtr(FARPROC p) { return p == NULL; }
extern "C" BOOL IsBadStringPtrA(LPCSTR p, UINT_PTR n) { return p == NULL && n != 0; }

/* Messages, locale and code pages */

namespace {
struct ErrorText {
	DWORD code;
	const char *text;
};

const ErrorText Error_Texts[] = {
	{ERROR_SUCCESS, "The operation completed successfully."},
	{ERROR_INVALID_FUNCTION, "Incorrect function."},
	{ERROR_FILE_NOT_FOUND, "The system cannot find the file specified."},
	{ERROR_PATH_NOT_FOUND, "The system cannot find the path specified."},
	{ERROR_TOO_MANY_OPEN_FILES, "The system cannot open the file."},
	{ERROR_ACCESS_DENIED, "Access is denied."},
	{ERROR_INVALID_HANDLE, "The handle is invalid."},
	{ERROR_NOT_ENOUGH_MEMORY, "Not enough storage is available to process this command."},
	{ERROR_OUTOFMEMORY, "Not enough storage is available to complete this operation."},
	{ERROR_NO_MORE_FILES, "There are no more files."},
	{ERROR_SHARING_VIOLATION, "The process cannot access the file because it is being used by another process."},
	{ERROR_HANDLE_EOF, "Reached the end of the file."},
	{ERROR_NOT_SUPPORTED, "The request is not supported."},
	{ERROR_FILE_EXISTS, "The file exists."},
	{ERROR_INVALID_PARAMETER, "The parameter is incorrect."},
	{ERROR_DISK_FULL, "There is not enough space on the disk."},
	{ERROR_CALL_NOT_IMPLEMENTED, "This function is not supported on this system."},
	{ERROR_INSUFFICIENT_BUFFER, "The data area passed to a system call is too small."},
	{ERROR_INVALID_NAME, "The filename, directory name, or volume label syntax is incorrect."},
	{ERROR_MOD_NOT_FOUND, "The specified module could not be found."},
	{ERROR_PROC_NOT_FOUND, "The specified procedure could not be found."},
	{ERROR_ALREADY_EXISTS, "Cannot create a file when that file already exists."},
	{ERROR_MORE_DATA, "More data is available."},
	{ERROR_NO_MORE_ITEMS, "No more data is available."},
	{ERROR_IO_PENDING, "Overlapped I/O operation is in progress."},
	{ERROR_TIMEOUT, "This operation returned because the timeout period expired."},
};

/* Windows-1252 code points for bytes 0x80 to 0x9F; zero marks an unassigned byte. */
const WORD Cp1252_High[32] = {
	0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
	0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
};

unsigned Ansi_To_Unicode(unsigned char c)
{
	if (c >= 0x80 && c < 0xA0) return Cp1252_High[c - 0x80] ? Cp1252_High[c - 0x80] : c;
	return c;
}

int Unicode_To_Ansi(unsigned w)
{
	if (w < 0x80 || (w >= 0xA0 && w < 0x100)) return (int)w;
	for (int i = 0; i < 32; ++i) {
		if (Cp1252_High[i] == w) return 0x80 + i;
	}
	if (w >= 0x80 && w < 0xA0 && Cp1252_High[w - 0x80] == 0) return (int)w;
	return -1;
}
}

extern "C" DWORD FormatMessageA(DWORD flags, LPCVOID source, DWORD id, DWORD lang, LPSTR buffer, DWORD size, va_list *args)
{
	(void)lang;
	char text[2048];
	text[0] = '\0';
	if (flags & FORMAT_MESSAGE_FROM_STRING) {
		const char *fmt = (const char *)source;
		size_t n = 0;
		for (const char *p = fmt; p && *p && n < sizeof(text) - 1;) {
			if (*p == '%' && !(flags & FORMAT_MESSAGE_IGNORE_INSERTS) && p[1] >= '1' && p[1] <= '9' && args != NULL) {
				int index = 0;
				++p;
				while (*p >= '0' && *p <= '9') index = index * 10 + (*p++ - '0');
				if (*p == '!') {
					const char *end = strchr(p + 1, '!');
					p = end ? end + 1 : p + strlen(p);
				}
				const char *arg = NULL;
				if (flags & FORMAT_MESSAGE_ARGUMENT_ARRAY) {
					arg = ((const char **)args)[index - 1];
				} else {
					va_list copy;
					va_copy(copy, *args);
					for (int i = 1; i < index; ++i) va_arg(copy, const char *);
					arg = va_arg(copy, const char *);
					va_end(copy);
				}
				n += (size_t)snprintf(text + n, sizeof(text) - n, "%s", arg ? arg : "");
				if (n >= sizeof(text)) n = sizeof(text) - 1;
			} else if (*p == '%' && p[1] == 'n') {
				text[n++] = '\r';
				if (n < sizeof(text) - 1) text[n++] = '\n';
				p += 2;
			} else if (*p == '%' && p[1] != '\0' && !(flags & FORMAT_MESSAGE_IGNORE_INSERTS) && strchr("%. !", p[1])) {
				text[n++] = p[1];
				p += 2;
			} else {
				text[n++] = *p++;
			}
		}
		text[n] = '\0';
	} else if (flags & FORMAT_MESSAGE_FROM_SYSTEM) {
		const char *found = NULL;
		for (size_t i = 0; i < sizeof(Error_Texts) / sizeof(Error_Texts[0]); ++i) {
			if (Error_Texts[i].code == id) found = Error_Texts[i].text;
		}
		if (found == NULL) {
			Last_Error = 317;
			return 0;
		}
		snprintf(text, sizeof(text), "%s\r\n", found);
	} else {
		Last_Error = 317;
		return 0;
	}
	size_t n = strlen(text);
	if (flags & FORMAT_MESSAGE_ALLOCATE_BUFFER) {
		size_t alloc = n + 1 > size ? n + 1 : size;
		char *p = (char *)LocalAlloc(LMEM_FIXED, alloc);
		if (p == NULL) return 0;
		memcpy(p, text, n + 1);
		*(LPSTR *)buffer = p;
		return (DWORD)n;
	}
	if (buffer == NULL || size <= n) {
		Last_Error = ERROR_INSUFFICIENT_BUFFER;
		return 0;
	}
	memcpy(buffer, text, n + 1);
	return (DWORD)n;
}

/* The locale is US English with the Windows-1252 code page. */
extern "C" LANGID GetUserDefaultLangID(void) { return MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US); }
extern "C" LANGID GetSystemDefaultLangID(void) { return MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US); }
extern "C" LCID GetUserDefaultLCID(void) { return MAKELCID(GetUserDefaultLangID(), SORT_DEFAULT); }
extern "C" LCID GetSystemDefaultLCID(void) { return MAKELCID(GetSystemDefaultLangID(), SORT_DEFAULT); }
extern "C" LCID GetThreadLocale(void) { return GetUserDefaultLCID(); }

extern "C" int GetLocaleInfoA(LCID locale, LCTYPE type, LPSTR data, int size)
{
	(void)locale;
	const char *v;
	switch (type & ~LOCALE_NOUSEROVERRIDE) {
	case LOCALE_ILANGUAGE: v = "0409"; break;
	case LOCALE_SLANGUAGE: v = "English (United States)"; break;
	case LOCALE_SENGLANGUAGE: v = "English"; break;
	case LOCALE_SABBREVLANGNAME: v = "ENU"; break;
	case LOCALE_ICOUNTRY: v = "1"; break;
	case LOCALE_SCOUNTRY: v = "United States"; break;
	case LOCALE_IDEFAULTANSICODEPAGE: v = "1252"; break;
	case LOCALE_IDEFAULTCODEPAGE: v = "437"; break;
	case LOCALE_SDECIMAL: v = "."; break;
	case LOCALE_STHOUSAND: v = ","; break;
	default:
		Last_Error = ERROR_INVALID_FLAGS;
		return 0;
	}
	int n = (int)strlen(v) + 1;
	if (size == 0) return n;
	if (data == NULL || size < n) {
		Last_Error = ERROR_INSUFFICIENT_BUFFER;
		return 0;
	}
	memcpy(data, v, (size_t)n);
	return n;
}

extern "C" UINT GetACP(void) { return 1252; }
extern "C" UINT GetOEMCP(void) { return 437; }
extern "C" BOOL IsDBCSLeadByte(BYTE c)
{
	(void)c;
	return FALSE;
}
extern "C" BOOL IsDBCSLeadByteEx(UINT cp, BYTE c)
{
	(void)cp;
	(void)c;
	return FALSE;
}
extern "C" BOOL IsValidCodePage(UINT cp) { return cp == 1252 || cp == 437 || cp == CP_UTF8 || cp == 20127 || cp == 28591; }

extern "C" int MultiByteToWideChar(UINT cp, DWORD flags, LPCSTR src, int src_len, LPWSTR dst, int dst_len)
{
	(void)flags;
	if (src == NULL || dst_len < 0) {
		Last_Error = ERROR_INVALID_PARAMETER;
		return 0;
	}
	if (src_len < 0) src_len = (int)strlen(src) + 1;
	int out = 0;
	const unsigned char *s = (const unsigned char *)src;
	for (int i = 0; i < src_len;) {
		unsigned c = s[i];
		unsigned cp_out;
		int used = 1;
		if (cp == CP_UTF8) {
			int extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
			if (extra < 0 || i + extra >= src_len + (extra == 0 ? 1 : 0)) {
				cp_out = 0xFFFD;
			} else {
				cp_out = extra == 0 ? c : (c & (0x3F >> extra));
				for (int k = 1; k <= extra; ++k) cp_out = (cp_out << 6) | (s[i + k] & 0x3F);
				used = extra + 1;
			}
		} else {
			cp_out = Ansi_To_Unicode((unsigned char)c);
		}
		i += used;
		WORD units[2];
		int nunits = 1;
		if (cp_out >= 0x10000) {
			cp_out -= 0x10000;
			units[0] = (WORD)(0xD800 + (cp_out >> 10));
			units[1] = (WORD)(0xDC00 + (cp_out & 0x3FF));
			nunits = 2;
		} else {
			units[0] = (WORD)cp_out;
		}
		for (int k = 0; k < nunits; ++k) {
			if (dst_len != 0) {
				if (out >= dst_len) {
					Last_Error = ERROR_INSUFFICIENT_BUFFER;
					return 0;
				}
				dst[out] = units[k];
			}
			++out;
		}
	}
	return out;
}

extern "C" int WideCharToMultiByte(UINT cp, DWORD flags, LPCWSTR src, int src_len, LPSTR dst, int dst_len, LPCSTR def, LPBOOL used_def)
{
	(void)flags;
	if (src == NULL || dst_len < 0) {
		Last_Error = ERROR_INVALID_PARAMETER;
		return 0;
	}
	if (src_len < 0) {
		src_len = 0;
		while (src[src_len]) ++src_len;
		++src_len;
	}
	if (used_def) *used_def = FALSE;
	int out = 0;
	for (int i = 0; i < src_len; ++i) {
		unsigned w = src[i];
		char bytes[4];
		int n = 0;
		if (cp == CP_UTF8) {
			if (w >= 0xD800 && w < 0xDC00 && i + 1 < src_len && src[i + 1] >= 0xDC00 && src[i + 1] < 0xE000) {
				w = 0x10000 + ((w - 0xD800) << 10) + (src[i + 1] - 0xDC00);
				++i;
			}
			if (w < 0x80) {
				bytes[n++] = (char)w;
			} else if (w < 0x800) {
				bytes[n++] = (char)(0xC0 | (w >> 6));
				bytes[n++] = (char)(0x80 | (w & 0x3F));
			} else if (w < 0x10000) {
				bytes[n++] = (char)(0xE0 | (w >> 12));
				bytes[n++] = (char)(0x80 | ((w >> 6) & 0x3F));
				bytes[n++] = (char)(0x80 | (w & 0x3F));
			} else {
				bytes[n++] = (char)(0xF0 | (w >> 18));
				bytes[n++] = (char)(0x80 | ((w >> 12) & 0x3F));
				bytes[n++] = (char)(0x80 | ((w >> 6) & 0x3F));
				bytes[n++] = (char)(0x80 | (w & 0x3F));
			}
		} else {
			int a = Unicode_To_Ansi(w);
			if (a < 0) {
				a = def ? (unsigned char)*def : '?';
				if (used_def) *used_def = TRUE;
			}
			bytes[n++] = (char)a;
		}
		for (int k = 0; k < n; ++k) {
			if (dst_len != 0) {
				if (out >= dst_len) {
					Last_Error = ERROR_INSUFFICIENT_BUFFER;
					return 0;
				}
				dst[out] = bytes[k];
			}
			++out;
		}
	}
	return out;
}

/* lstr functions */

extern "C" LPSTR lstrcpyA(LPSTR d, LPCSTR s) { return strcpy(d, s); }

extern "C" LPSTR lstrcpynA(LPSTR d, LPCSTR s, int max)
{
	if (max <= 0) return d;
	int i = 0;
	for (; i < max - 1 && s[i]; ++i) d[i] = s[i];
	d[i] = '\0';
	return d;
}

extern "C" LPSTR lstrcatA(LPSTR d, LPCSTR s) { return strcat(d, s); }
extern "C" int lstrlenA(LPCSTR s) { return s ? (int)strlen(s) : 0; }

extern "C" int lstrcmpA(LPCSTR a, LPCSTR b)
{
	int r = strcmp(a ? a : "", b ? b : "");
	return r < 0 ? -1 : (r > 0 ? 1 : 0);
}

extern "C" int lstrcmpiA(LPCSTR a, LPCSTR b)
{
	int r = strcasecmp(a ? a : "", b ? b : "");
	return r < 0 ? -1 : (r > 0 ? 1 : 0);
}

extern "C" int lstrlenW(LPCWSTR s) { return s ? (int)ra2_wcslen(s) : 0; }
extern "C" LPWSTR lstrcpyW(LPWSTR d, LPCWSTR s) { return ra2_wcscpy(d, s); }

extern "C" LPWSTR lstrcpynW(LPWSTR d, LPCWSTR s, int max)
{
	if (max <= 0) return d;
	int i = 0;
	for (; i < max - 1 && s[i]; ++i) d[i] = s[i];
	d[i] = 0;
	return d;
}

extern "C" LPWSTR lstrcatW(LPWSTR d, LPCWSTR s) { return ra2_wcscat(d, s); }

extern "C" int lstrcmpW(LPCWSTR a, LPCWSTR b)
{
	int r = ra2_wcscmp(a, b);
	return r < 0 ? -1 : (r > 0 ? 1 : 0);
}

extern "C" int lstrcmpiW(LPCWSTR a, LPCWSTR b)
{
	int r = ra2_wcsicmp(a, b);
	return r < 0 ? -1 : (r > 0 ? 1 : 0);
}

extern "C" int MulDiv(int number, int numerator, int denominator)
{
	if (denominator == 0) return -1;
	long long p = (long long)number * numerator;
	long long half = (denominator < 0 ? -(long long)denominator : denominator) / 2;
	long long r = ((p < 0) != (denominator < 0)) ? (p - ((p < 0) ? half : -half)) / denominator : (p + ((p < 0) ? -half : half)) / denominator;
	if (r > INT_MAX || r < INT_MIN) return -1;
	return (int)r;
}

extern "C" int CompareStringA(LCID locale, DWORD flags, LPCSTR a, int na, LPCSTR b, int nb)
{
	(void)locale;
	if (na < 0) na = (int)strlen(a);
	if (nb < 0) nb = (int)strlen(b);
	int n = na < nb ? na : nb;
	int r = (flags & NORM_IGNORECASE) ? strncasecmp(a, b, (size_t)n) : strncmp(a, b, (size_t)n);
	if (r == 0) r = na - nb;
	return r < 0 ? CSTR_LESS_THAN : (r > 0 ? CSTR_GREATER_THAN : CSTR_EQUAL);
}

/* Processes */

namespace {
char *Command_Line;
DWORD Priority_Class = NORMAL_PRIORITY_CLASS;

void Append_Arg(char *&line, size_t &len, const char *arg)
{
	bool quote = arg[0] == '\0' || strpbrk(arg, " \t") != NULL;
	size_t need = len + strlen(arg) + 4;
	line = (char *)realloc(line, need);
	if (len) line[len++] = ' ';
	if (quote) line[len++] = '"';
	memcpy(line + len, arg, strlen(arg));
	len += strlen(arg);
	if (quote) line[len++] = '"';
	line[len] = '\0';
}
}

extern "C" void ra2_set_command_line(int argc, char **argv)
{
	char *line = NULL;
	size_t len = 0;
	Append_Arg(line, len, "gamemd.exe");
	for (int i = 1; i < argc; ++i) Append_Arg(line, len, argv[i]);
	free(Command_Line);
	Command_Line = line;
}

extern "C" LPSTR GetCommandLineA(void)
{
	if (Command_Line == NULL) ra2_set_command_line(*_NSGetArgc(), *_NSGetArgv());
	return Command_Line;
}

extern "C" HANDLE GetCurrentProcess(void) { return PSEUDO_PROCESS; }
extern "C" DWORD GetCurrentProcessId(void) { return (DWORD)getpid(); }

extern "C" HANDLE OpenProcess(DWORD access, BOOL inherit, DWORD pid)
{
	(void)access;
	(void)inherit;
	if (pid == (DWORD)getpid()) return PSEUDO_PROCESS;
	Last_Error = ERROR_INVALID_PARAMETER;
	return NULL;
}

extern "C" BOOL GetExitCodeProcess(HANDLE h, LPDWORD code)
{
	if (h != PSEUDO_PROCESS || code == NULL) return Fail(ERROR_INVALID_HANDLE);
	*code = STILL_ACTIVE;
	return TRUE;
}

extern "C" BOOL TerminateProcess(HANDLE h, UINT code)
{
	if (h != PSEUDO_PROCESS) return Fail(ERROR_INVALID_HANDLE);
	_exit((int)code);
}

extern "C" void ExitProcess(UINT code) { exit((int)code); }
extern "C" DWORD GetPriorityClass(HANDLE h)
{
	(void)h;
	return Priority_Class;
}

extern "C" BOOL SetPriorityClass(HANDLE h, DWORD cls)
{
	(void)h;
	Priority_Class = cls;
	return TRUE;
}

extern "C" BOOL GetProcessAffinityMask(HANDLE h, PDWORD_PTR process, PDWORD_PTR system)
{
	(void)h;
	long n = sysconf(_SC_NPROCESSORS_ONLN);
	if (n < 1) n = 1;
	if (n > 32) n = 32;
	DWORD_PTR mask = (n == 32) ? 0xFFFFFFFFu : ((1u << n) - 1);
	if (process) *process = mask;
	if (system) *system = mask;
	return TRUE;
}

extern "C" BOOL SetProcessAffinityMask(HANDLE h, DWORD_PTR mask)
{
	(void)h;
	return mask != 0;
}

/* Child programs are Windows executables, which cannot run here. */
extern "C" BOOL CreateProcessA(LPCSTR app, LPSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inherit, DWORD flags, LPVOID env, LPCSTR dir, LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi)
{
	(void)app;
	(void)cmd;
	(void)pa;
	(void)ta;
	(void)inherit;
	(void)flags;
	(void)env;
	(void)dir;
	(void)si;
	if (pi) memset(pi, 0, sizeof(*pi));
	return Fail(ERROR_FILE_NOT_FOUND);
}

extern "C" UINT WinExec(LPCSTR cmd, UINT show)
{
	(void)cmd;
	(void)show;
	return ERROR_FILE_NOT_FOUND;
}

extern "C" void GetStartupInfoA(LPSTARTUPINFOA si)
{
	memset(si, 0, sizeof(*si));
	si->cb = sizeof(*si);
	si->hStdInput = Std_File(0);
	si->hStdOutput = Std_File(1);
	si->hStdError = Std_File(2);
}

extern "C" DWORD GetEnvironmentVariableA(LPCSTR name, LPSTR buffer, DWORD size)
{
	const char *v = getenv(name);
	if (v == NULL) {
		Last_Error = 203;
		return 0;
	}
	return Copy_Out(v, buffer, size);
}

extern "C" BOOL SetEnvironmentVariableA(LPCSTR name, LPCSTR value)
{
	int r = value ? setenv(name, value, 1) : unsetenv(name);
	return r == 0 ? TRUE : Fail_Errno();
}

#ifdef RA2_IOS
extern "C" void sys_icache_invalidate(void * start, size_t length);
#endif

extern "C" BOOL FlushInstructionCache(HANDLE h, LPCVOID base, SIZE_T size)
{
	(void)h;
#ifdef RA2_IOS
	if (base) sys_icache_invalidate((void *)base, size);
#else
	if (base) __builtin___clear_cache((char *)base, (char *)base + size);
#endif
	return TRUE;
}

extern "C" BOOL ReadProcessMemory(HANDLE h, LPCVOID base, LPVOID buffer, SIZE_T size, SIZE_T *read)
{
	if (h != PSEUDO_PROCESS) return Fail(ERROR_ACCESS_DENIED);
	memcpy(buffer, base, size);
	if (read) *read = size;
	return TRUE;
}

extern "C" BOOL WriteProcessMemory(HANDLE h, LPVOID base, LPCVOID buffer, SIZE_T size, SIZE_T *written)
{
	if (h != PSEUDO_PROCESS) return Fail(ERROR_ACCESS_DENIED);
	memcpy(base, buffer, size);
	if (written) *written = size;
	return TRUE;
}

/* Modules: no DLLs can be loaded; the program's own module is the only one. */

namespace {
char Module_Marker;
}

extern "C" HMODULE LoadLibraryA(LPCSTR name)
{
	(void)name;
	Last_Error = ERROR_MOD_NOT_FOUND;
	return NULL;
}

extern "C" HMODULE LoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags)
{
	(void)file;
	(void)flags;
	return LoadLibraryA(name);
}

extern "C" BOOL FreeLibrary(HMODULE module)
{
	(void)module;
	return TRUE;
}

extern "C" FARPROC GetProcAddress(HMODULE module, LPCSTR name)
{
	(void)module;
	(void)name;
	Last_Error = ERROR_PROC_NOT_FOUND;
	return NULL;
}

extern "C" HMODULE GetModuleHandleA(LPCSTR name)
{
	if (name == NULL) return (HMODULE)&Module_Marker;
	const char *base = strrchr(name, '\\');
	base = base ? base + 1 : name;
	if (strncasecmp(base, "gamemd", 6) == 0) return (HMODULE)&Module_Marker;
	Last_Error = ERROR_MOD_NOT_FOUND;
	return NULL;
}

/* The module is "gamemd.exe" in the directory the program started in, which holds the game. */
extern "C" DWORD GetModuleFileNameA(HMODULE module, LPSTR buffer, DWORD size)
{
	static char start_dir[PATH_MAX];
	if (module != NULL && module != (HMODULE)&Module_Marker) {
		Last_Error = ERROR_MOD_NOT_FOUND;
		return 0;
	}
	if (start_dir[0] == '\0' && getcwd(start_dir, sizeof(start_dir)) == NULL) strcpy(start_dir, "/");
	char path[PATH_MAX + 16];
	snprintf(path, sizeof(path), "%s%sgamemd.exe", start_dir, strcmp(start_dir, "/") == 0 ? "" : "/");
	if (size == 0) return 0;
	DWORD n = Return_Windows_Path(path, NULL, 0) - 1;
	char tmp[PATH_MAX + 32];
	Return_Windows_Path(path, tmp, sizeof(tmp));
	if (n >= size) {
		memcpy(buffer, tmp, size - 1);
		buffer[size - 1] = '\0';
		Last_Error = ERROR_INSUFFICIENT_BUFFER;
		return size;
	}
	memcpy(buffer, tmp, n + 1);
	return n;
}

extern "C" BOOL DisableThreadLibraryCalls(HMODULE module)
{
	(void)module;
	return TRUE;
}

/* Executable resources are not linked into this build, so none are found. */
extern "C" HRSRC FindResourceA(HMODULE module, LPCSTR name, LPCSTR type)
{
	(void)module;
	(void)name;
	(void)type;
	Last_Error = 1813;
	return NULL;
}

extern "C" HGLOBAL LoadResource(HMODULE module, HRSRC res)
{
	(void)module;
	(void)res;
	return NULL;
}

extern "C" LPVOID LockResource(HGLOBAL data) { return data; }

extern "C" DWORD SizeofResource(HMODULE module, HRSRC res)
{
	(void)module;
	(void)res;
	return 0;
}

extern "C" BOOL FreeResource(HGLOBAL data)
{
	(void)data;
	return FALSE;
}

/* System information */

/* The system reports itself as Windows XP (NT 5.1). */
extern "C" BOOL GetVersionExA(LPOSVERSIONINFOA info)
{
	if (info == NULL || info->dwOSVersionInfoSize < sizeof(OSVERSIONINFOA)) return Fail(ERROR_INSUFFICIENT_BUFFER);
	info->dwMajorVersion = 5;
	info->dwMinorVersion = 1;
	info->dwBuildNumber = 2600;
	info->dwPlatformId = VER_PLATFORM_WIN32_NT;
	snprintf(info->szCSDVersion, sizeof(info->szCSDVersion), "Service Pack 3");
	return TRUE;
}

extern "C" DWORD GetVersion(void) { return (2600u << 16) | (1u << 8) | 5u; }

extern "C" void GetSystemInfo(LPSYSTEM_INFO info)
{
	memset(info, 0, sizeof(*info));
	long n = sysconf(_SC_NPROCESSORS_ONLN);
	if (n < 1) n = 1;
	if (n > 32) n = 32;
	info->wProcessorArchitecture = PROCESSOR_ARCHITECTURE_INTEL;
	info->dwPageSize = (DWORD)Page_Size();
	info->lpMinimumApplicationAddress = (LPVOID)0x10000;
	info->lpMaximumApplicationAddress = (LPVOID)0x7FFEFFFF;
	info->dwActiveProcessorMask = (n == 32) ? 0xFFFFFFFFu : ((1u << n) - 1);
	info->dwNumberOfProcessors = (DWORD)n;
	info->dwProcessorType = PROCESSOR_INTEL_PENTIUM;
	info->dwAllocationGranularity = 0x10000;
	info->wProcessorLevel = 6;
	info->wProcessorRevision = 0;
}

/* The x86 instruction-set extensions are absent; the portable code paths are used. */
extern "C" BOOL IsProcessorFeaturePresent(DWORD feature)
{
	return feature == PF_COMPARE_EXCHANGE_DOUBLE || feature == PF_RDTSC_INSTRUCTION_AVAILABLE;
}

extern "C" BOOL GetComputerNameA(LPSTR buffer, LPDWORD size)
{
	char host[256];
	if (gethostname(host, sizeof(host)) != 0) strcpy(host, "LOCALHOST");
	host[sizeof(host) - 1] = '\0';
	char *dot = strchr(host, '.');
	if (dot) *dot = '\0';
	host[MAX_COMPUTERNAME_LENGTH] = '\0';
	for (char *p = host; *p; ++p) *p = (char)toupper((unsigned char)*p);
	DWORD n = (DWORD)strlen(host);
	if (size == NULL) return Fail(ERROR_INVALID_PARAMETER);
	if (buffer == NULL || *size <= n) {
		*size = n + 1;
		return Fail(ERROR_BUFFER_OVERFLOW);
	}
	memcpy(buffer, host, n + 1);
	*size = n;
	return TRUE;
}

extern "C" void OutputDebugStringA(LPCSTR text)
{
	if (text) fputs(text, stderr);
}

extern "C" void OutputDebugStringW(LPCWSTR text)
{
	if (text == NULL) return;
	char buf[1024];
	int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, buf, sizeof(buf) - 1, NULL, NULL);
	buf[n > 0 ? n : 0] = '\0';
	fputs(buf, stderr);
}

extern "C" BOOL Beep(DWORD freq, DWORD duration)
{
	(void)freq;
	(void)duration;
	return TRUE;
}

extern "C" BOOL MessageBeep(UINT type)
{
	(void)type;
	return TRUE;
}

extern "C" void DebugBreak(void) { raise(SIGTRAP); }

extern "C" BOOL IsDebuggerPresent(void)
{
	struct kinfo_proc info;
	size_t len = sizeof(info);
	int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
	memset(&info, 0, sizeof(info));
	if (sysctl(mib, 4, &info, &len, NULL, 0) != 0) return FALSE;
	return (info.kp_proc.p_flag & P_TRACED) != 0;
}

extern "C" BOOL AllocConsole(void) { return TRUE; }
extern "C" BOOL FreeConsole(void) { return TRUE; }
extern "C" BOOL SetConsoleTitleA(LPCSTR title)
{
	(void)title;
	return TRUE;
}

extern "C" BOOL WriteConsoleA(HANDLE h, const void *buffer, DWORD count, LPDWORD written, LPVOID reserved)
{
	(void)reserved;
	return WriteFile(h, buffer, count, written, NULL);
}

/* Time */

namespace {
ULONGLONG Uptime_100ns(void)
{
	return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 100;
}

long long Days_From_Civil(int y, unsigned m, unsigned d)
{
	y -= m <= 2;
	long long era = (y >= 0 ? y : y - 399) / 400;
	unsigned yoe = (unsigned)(y - era * 400);
	unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + (long long)doe - 719468;
}

void Civil_From_Days(long long z, int &y, unsigned &m, unsigned &d)
{
	z += 719468;
	long long era = (z >= 0 ? z : z - 146096) / 146097;
	unsigned doe = (unsigned)(z - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = (int)yoe + (int)(era * 400);
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;
	d = doy - (153 * mp + 2) / 5 + 1;
	m = mp < 10 ? mp + 3 : mp - 9;
	y += m <= 2;
}

void Fill_SystemTime(const struct tm &t, int ms, LPSYSTEMTIME st)
{
	st->wYear = (WORD)(t.tm_year + 1900);
	st->wMonth = (WORD)(t.tm_mon + 1);
	st->wDayOfWeek = (WORD)t.tm_wday;
	st->wDay = (WORD)t.tm_mday;
	st->wHour = (WORD)t.tm_hour;
	st->wMinute = (WORD)t.tm_min;
	st->wSecond = (WORD)t.tm_sec;
	st->wMilliseconds = (WORD)ms;
}

long Local_Offset_Seconds(time_t when)
{
	struct tm t;
	localtime_r(&when, &t);
	return t.tm_gmtoff;
}
}

extern "C" DWORD GetTickCount(void) { return (DWORD)(Uptime_100ns() / 10000); }
extern "C" ULONGLONG GetTickCount64(void) { return Uptime_100ns() / 10000; }

/* The counter ticks at 10 MHz. */
extern "C" BOOL QueryPerformanceCounter(LARGE_INTEGER *count)
{
	count->QuadPart = (LONGLONG)Uptime_100ns();
	return TRUE;
}

extern "C" BOOL QueryPerformanceFrequency(LARGE_INTEGER *freq)
{
	freq->QuadPart = 10000000;
	return TRUE;
}

extern "C" void GetSystemTime(LPSYSTEMTIME st)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	struct tm t;
	gmtime_r(&tv.tv_sec, &t);
	Fill_SystemTime(t, (int)(tv.tv_usec / 1000), st);
}

extern "C" void GetLocalTime(LPSYSTEMTIME st)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	struct tm t;
	localtime_r(&tv.tv_sec, &t);
	Fill_SystemTime(t, (int)(tv.tv_usec / 1000), st);
}

extern "C" BOOL SetSystemTime(const SYSTEMTIME *st)
{
	(void)st;
	return Fail(ERROR_ACCESS_DENIED);
}

extern "C" BOOL SetLocalTime(const SYSTEMTIME *st)
{
	(void)st;
	return Fail(ERROR_ACCESS_DENIED);
}

extern "C" void GetSystemTimeAsFileTime(LPFILETIME ft)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	Unix_To_FileTime(tv.tv_sec, (long)tv.tv_usec * 1000, ft);
}

extern "C" BOOL SystemTimeToFileTime(const SYSTEMTIME *st, LPFILETIME ft)
{
	if (st->wMonth < 1 || st->wMonth > 12 || st->wDay < 1 || st->wDay > 31 || st->wHour > 23 || st->wMinute > 59 || st->wSecond > 59 || st->wMilliseconds > 999 || st->wYear < 1601) {
		return Fail(ERROR_INVALID_PARAMETER);
	}
	long long days = Days_From_Civil(st->wYear, st->wMonth, st->wDay) - Days_From_Civil(1601, 1, 1);
	ULONGLONG v = (ULONGLONG)days * 864000000000ULL + (ULONGLONG)st->wHour * 36000000000ULL + (ULONGLONG)st->wMinute * 600000000ULL + (ULONGLONG)st->wSecond * 10000000ULL + (ULONGLONG)st->wMilliseconds * 10000ULL;
	ft->dwLowDateTime = (DWORD)v;
	ft->dwHighDateTime = (DWORD)(v >> 32);
	return TRUE;
}

extern "C" BOOL FileTimeToSystemTime(const FILETIME *ft, LPSYSTEMTIME st)
{
	ULONGLONG v = FileTime_Value(ft);
	if (v >> 63) return Fail(ERROR_INVALID_PARAMETER);
	long long days = (long long)(v / 864000000000ULL);
	ULONGLONG rem = v % 864000000000ULL;
	int y;
	unsigned m, d;
	Civil_From_Days(days + Days_From_Civil(1601, 1, 1), y, m, d);
	st->wYear = (WORD)y;
	st->wMonth = (WORD)m;
	st->wDay = (WORD)d;
	st->wDayOfWeek = (WORD)((days + 1) % 7);
	st->wHour = (WORD)(rem / 36000000000ULL);
	st->wMinute = (WORD)(rem / 600000000ULL % 60);
	st->wSecond = (WORD)(rem / 10000000ULL % 60);
	st->wMilliseconds = (WORD)(rem / 10000ULL % 1000);
	return TRUE;
}

extern "C" BOOL FileTimeToLocalFileTime(const FILETIME *ft, LPFILETIME local)
{
	ULONGLONG v = FileTime_Value(ft);
	time_t when = (time_t)((long long)(v - EPOCH_DIFFERENCE) / 10000000LL);
	v += (ULONGLONG)((long long)Local_Offset_Seconds(when) * 10000000LL);
	local->dwLowDateTime = (DWORD)v;
	local->dwHighDateTime = (DWORD)(v >> 32);
	return TRUE;
}

extern "C" BOOL LocalFileTimeToFileTime(const FILETIME *local, LPFILETIME ft)
{
	ULONGLONG v = FileTime_Value(local);
	time_t when = (time_t)((long long)(v - EPOCH_DIFFERENCE) / 10000000LL);
	v -= (ULONGLONG)((long long)Local_Offset_Seconds(when) * 10000000LL);
	ft->dwLowDateTime = (DWORD)v;
	ft->dwHighDateTime = (DWORD)(v >> 32);
	return TRUE;
}

extern "C" LONG CompareFileTime(const FILETIME *a, const FILETIME *b)
{
	ULONGLONG x = FileTime_Value(a), y = FileTime_Value(b);
	return x < y ? -1 : (x > y ? 1 : 0);
}

extern "C" BOOL FileTimeToDosDateTime(const FILETIME *ft, LPWORD date, LPWORD time_out)
{
	SYSTEMTIME st;
	if (!FileTimeToSystemTime(ft, &st) || st.wYear < 1980 || st.wYear > 2107) return Fail(ERROR_INVALID_PARAMETER);
	if (date) *date = (WORD)(((st.wYear - 1980) << 9) | (st.wMonth << 5) | st.wDay);
	if (time_out) *time_out = (WORD)((st.wHour << 11) | (st.wMinute << 5) | (st.wSecond / 2));
	return TRUE;
}

extern "C" BOOL DosDateTimeToFileTime(WORD date, WORD time_in, LPFILETIME ft)
{
	SYSTEMTIME st;
	memset(&st, 0, sizeof(st));
	st.wYear = (WORD)((date >> 9) + 1980);
	st.wMonth = (WORD)((date >> 5) & 15);
	st.wDay = (WORD)(date & 31);
	st.wHour = (WORD)(time_in >> 11);
	st.wMinute = (WORD)((time_in >> 5) & 63);
	st.wSecond = (WORD)((time_in & 31) * 2);
	return SystemTimeToFileTime(&st, ft);
}

extern "C" DWORD GetTimeZoneInformation(LPTIME_ZONE_INFORMATION tz)
{
	memset(tz, 0, sizeof(*tz));
	time_t now = time(NULL);
	struct tm t;
	localtime_r(&now, &t);
	tzset();
	long standard = t.tm_isdst > 0 ? t.tm_gmtoff - 3600 : t.tm_gmtoff;
	tz->Bias = (LONG)(-standard / 60);
	tz->DaylightBias = -60;
	for (int i = 0; i < 31 && tzname[0] && tzname[0][i]; ++i) tz->StandardName[i] = (WCHAR)(unsigned char)tzname[0][i];
	for (int i = 0; i < 31 && tzname[1] && tzname[1][i]; ++i) tz->DaylightName[i] = (WCHAR)(unsigned char)tzname[1][i];
	if (t.tm_isdst < 0) return TIME_ZONE_ID_UNKNOWN;
	return t.tm_isdst > 0 ? TIME_ZONE_ID_DAYLIGHT : TIME_ZONE_ID_STANDARD;
}

namespace {
const char *const Day_Names[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
const char *const Month_Names[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

/* Expands a Windows date or time picture (d, M, y, h, H, m, s, t and quoted text). */
int Format_Picture(const char *picture, const SYSTEMTIME &st, LPSTR out, int size)
{
	char buf[256];
	size_t n = 0;
	for (const char *p = picture; *p && n < sizeof(buf) - 32;) {
		char c = *p;
		int run = 1;
		while (p[run] == c) ++run;
		if (c == '\'') {
			const char *end = strchr(p + 1, '\'');
			size_t len = end ? (size_t)(end - p - 1) : strlen(p + 1);
			if (len > sizeof(buf) - 32 - n) len = sizeof(buf) - 32 - n;
			memcpy(buf + n, p + 1, len);
			n += len;
			p = end ? end + 1 : p + 1 + len;
			continue;
		}
		int h12 = st.wHour % 12 ? st.wHour % 12 : 12;
		switch (c) {
		case 'd':
			if (run >= 4) n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%s", Day_Names[st.wDayOfWeek % 7]);
			else if (run == 3) n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%.3s", Day_Names[st.wDayOfWeek % 7]);
			else n += (size_t)snprintf(buf + n, sizeof(buf) - n, run == 2 ? "%02d" : "%d", st.wDay);
			break;
		case 'M':
			if (run >= 4) n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%s", Month_Names[(st.wMonth + 11) % 12]);
			else if (run == 3) n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%.3s", Month_Names[(st.wMonth + 11) % 12]);
			else n += (size_t)snprintf(buf + n, sizeof(buf) - n, run == 2 ? "%02d" : "%d", st.wMonth);
			break;
		case 'y':
			if (run >= 3) n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%d", st.wYear);
			else n += (size_t)snprintf(buf + n, sizeof(buf) - n, run == 2 ? "%02d" : "%d", st.wYear % 100);
			break;
		case 'h': n += (size_t)snprintf(buf + n, sizeof(buf) - n, run >= 2 ? "%02d" : "%d", h12); break;
		case 'H': n += (size_t)snprintf(buf + n, sizeof(buf) - n, run >= 2 ? "%02d" : "%d", st.wHour); break;
		case 'm': n += (size_t)snprintf(buf + n, sizeof(buf) - n, run >= 2 ? "%02d" : "%d", st.wMinute); break;
		case 's': n += (size_t)snprintf(buf + n, sizeof(buf) - n, run >= 2 ? "%02d" : "%d", st.wSecond); break;
		case 't': n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%.*s", run >= 2 ? 2 : 1, st.wHour < 12 ? "AM" : "PM"); break;
		default:
			for (int i = 0; i < run; ++i) buf[n++] = c;
			break;
		}
		p += run;
	}
	buf[n] = '\0';
	int need = (int)n + 1;
	if (size == 0) return need;
	if (out == NULL || size < need) {
		Last_Error = ERROR_INSUFFICIENT_BUFFER;
		return 0;
	}
	memcpy(out, buf, (size_t)need);
	return need;
}
}

extern "C" int GetTimeFormatA(LCID locale, DWORD flags, const SYSTEMTIME *time_in, LPCSTR picture, LPSTR out, int size)
{
	(void)locale;
	SYSTEMTIME now;
	if (time_in == NULL) {
		GetLocalTime(&now);
		time_in = &now;
	}
	const char *fmt = picture;
	if (fmt == NULL) {
		if (flags & TIME_NOMINUTESORSECONDS) fmt = (flags & TIME_FORCE24HOURFORMAT) ? "HH" : "h tt";
		else if (flags & TIME_NOSECONDS) fmt = (flags & TIME_FORCE24HOURFORMAT) ? "HH:mm" : "h:mm tt";
		else fmt = (flags & TIME_FORCE24HOURFORMAT) ? "HH:mm:ss" : "h:mm:ss tt";
		if ((flags & TIME_NOTIMEMARKER) && !(flags & TIME_FORCE24HOURFORMAT)) fmt = (flags & TIME_NOSECONDS) ? "h:mm" : "h:mm:ss";
	}
	return Format_Picture(fmt, *time_in, out, size);
}

extern "C" int GetDateFormatA(LCID locale, DWORD flags, const SYSTEMTIME *date, LPCSTR picture, LPSTR out, int size)
{
	(void)locale;
	SYSTEMTIME now;
	if (date == NULL) {
		GetLocalTime(&now);
		date = &now;
	}
	const char *fmt = picture ? picture : ((flags & DATE_LONGDATE) ? "dddd, MMMM dd, yyyy" : "M/d/yyyy");
	return Format_Picture(fmt, *date, out, size);
}

/* Profile (INI) files */

namespace {

struct IniFile {
	char **lines;
	int count;
};

/* A bare file name lives in the Windows directory, as on Windows. */
void Ini_Path(LPCSTR name, char *out)
{
	if (strchr(name, '\\') == NULL && strchr(name, '/') == NULL && strchr(name, ':') == NULL) {
		snprintf(out, PATH_MAX, "%s/", Data_Folder("Windows"));
		char resolved[PATH_MAX];
		char tmp[PATH_MAX];
		snprintf(tmp, sizeof(tmp), "%s%s", out, name);
		Resolve(tmp, resolved);
		snprintf(out, PATH_MAX, "%s", resolved);
		return;
	}
	Resolve(name, out);
}

void Ini_Load(LPCSTR name, IniFile &ini)
{
	ini.lines = NULL;
	ini.count = 0;
	char path[PATH_MAX];
	Ini_Path(name, path);
	FILE *f = ::fopen(path, "rb");
	if (f == NULL) return;
	char line[4096];
	while (fgets(line, sizeof(line), f)) {
		size_t n = strlen(line);
		while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
		ini.lines = (char **)realloc(ini.lines, sizeof(char *) * (size_t)(ini.count + 1));
		ini.lines[ini.count++] = strdup(line);
	}
	fclose(f);
}

bool Ini_Save(LPCSTR name, const IniFile &ini)
{
	char path[PATH_MAX];
	Ini_Path(name, path);
	FILE *f = ::fopen(path, "wb");
	if (f == NULL) return false;
	for (int i = 0; i < ini.count; ++i) {
		if (ini.lines[i]) {
			fputs(ini.lines[i], f);
			fputs("\r\n", f);
		}
	}
	fclose(f);
	return true;
}

void Ini_Free(IniFile &ini)
{
	for (int i = 0; i < ini.count; ++i) free(ini.lines[i]);
	free(ini.lines);
	ini.lines = NULL;
	ini.count = 0;
}

void Trim(const char *s, size_t len, char *out, size_t size)
{
	while (len > 0 && isspace((unsigned char)*s)) {
		++s;
		--len;
	}
	while (len > 0 && isspace((unsigned char)s[len - 1])) --len;
	if (len >= size) len = size - 1;
	memcpy(out, s, len);
	out[len] = '\0';
}

/* Returns the section name of a "[name]" line, or false. */
bool Section_Of(const char *line, char *out, size_t size)
{
	const char *p = line;
	while (isspace((unsigned char)*p)) ++p;
	if (*p != '[') return false;
	const char *end = strchr(p, ']');
	if (end == NULL) return false;
	Trim(p + 1, (size_t)(end - p - 1), out, size);
	return true;
}

bool Key_Of(const char *line, char *key, size_t ksize, char *value, size_t vsize)
{
	const char *eq = strchr(line, '=');
	if (eq == NULL) return false;
	const char *p = line;
	while (isspace((unsigned char)*p)) ++p;
	if (*p == ';') return false;
	Trim(line, (size_t)(eq - line), key, ksize);
	if (value) {
		Trim(eq + 1, strlen(eq + 1), value, vsize);
		size_t n = strlen(value);
		if (n >= 2 && ((value[0] == '"' && value[n - 1] == '"') || (value[0] == '\'' && value[n - 1] == '\''))) {
			memmove(value, value + 1, n - 2);
			value[n - 2] = '\0';
		}
	}
	return true;
}

/* Copies a double-NUL-terminated list; returns the count without the last terminator. */
DWORD Copy_List(const char *list, size_t len, LPSTR out, DWORD size)
{
	if (size < 2) {
		if (size == 1) out[0] = '\0';
		return 0;
	}
	if (len + 1 <= size) {
		memcpy(out, list, len);
		out[len] = '\0';
		return (DWORD)len;
	}
	memcpy(out, list, size - 2);
	out[size - 2] = '\0';
	out[size - 1] = '\0';
	return size - 2;
}

}

extern "C" DWORD GetPrivateProfileStringA(LPCSTR app, LPCSTR key, LPCSTR def, LPSTR out, DWORD size, LPCSTR file)
{
	if (out == NULL || size == 0) return 0;
	IniFile ini;
	Ini_Load(file ? file : "win.ini", ini);
	char list[32768];
	size_t len = 0;
	char section[256], k[256], v[4096];
	bool in_section = false;
	bool found = false;
	for (int i = 0; i < ini.count && !found; ++i) {
		const char *line = ini.lines[i];
		if (Section_Of(line, section, sizeof(section))) {
			in_section = app != NULL && strcasecmp(section, app) == 0;
			if (app == NULL && len + strlen(section) + 2 < sizeof(list)) {
				memcpy(list + len, section, strlen(section) + 1);
				len += strlen(section) + 1;
			}
			continue;
		}
		if (!in_section || !Key_Of(line, k, sizeof(k), v, sizeof(v))) continue;
		if (key == NULL) {
			if (len + strlen(k) + 2 < sizeof(list)) {
				memcpy(list + len, k, strlen(k) + 1);
				len += strlen(k) + 1;
			}
		} else if (strcasecmp(k, key) == 0) {
			found = true;
		}
	}
	Ini_Free(ini);
	if (app == NULL || key == NULL) {
		list[len] = '\0';
		return Copy_List(list, len, out, size);
	}
	const char *value = found ? v : (def ? def : "");
	char trimmed[4096];
	if (!found) {
		Trim(value, strlen(value), trimmed, sizeof(trimmed));
		value = trimmed;
	}
	size_t n = strlen(value);
	if (n >= size) n = size - 1;
	memcpy(out, value, n);
	out[n] = '\0';
	return (DWORD)n;
}

extern "C" UINT GetPrivateProfileIntA(LPCSTR app, LPCSTR key, INT def, LPCSTR file)
{
	char buf[64];
	if (GetPrivateProfileStringA(app, key, "", buf, sizeof(buf), file) == 0) return (UINT)def;
	char *end;
	long v = strtol(buf, &end, 10);
	return end == buf ? 0 : (UINT)v;
}

extern "C" BOOL WritePrivateProfileStringA(LPCSTR app, LPCSTR key, LPCSTR value, LPCSTR file)
{
	if (app == NULL) return Fail(ERROR_INVALID_PARAMETER);
	IniFile ini;
	Ini_Load(file ? file : "win.ini", ini);
	char section[256], k[256];
	int sec_start = -1, sec_end = ini.count, key_line = -1;
	for (int i = 0; i < ini.count; ++i) {
		if (Section_Of(ini.lines[i], section, sizeof(section))) {
			if (sec_start >= 0) {
				sec_end = i;
				break;
			}
			if (strcasecmp(section, app) == 0) sec_start = i;
			continue;
		}
		if (sec_start >= 0 && key && key_line < 0 && Key_Of(ini.lines[i], k, sizeof(k), NULL, 0) && strcasecmp(k, key) == 0) key_line = i;
	}
	if (key == NULL) {
		for (int i = sec_start; sec_start >= 0 && i < sec_end; ++i) {
			free(ini.lines[i]);
			ini.lines[i] = NULL;
		}
	} else if (value == NULL) {
		if (key_line >= 0) {
			free(ini.lines[key_line]);
			ini.lines[key_line] = NULL;
		}
	} else {
		size_t n = strlen(key) + strlen(value) + 2;
		char *line = (char *)malloc(n);
		snprintf(line, n, "%s=%s", key, value);
		if (key_line >= 0) {
			free(ini.lines[key_line]);
			ini.lines[key_line] = line;
		} else {
			int insert;
			ini.lines = (char **)realloc(ini.lines, sizeof(char *) * (size_t)(ini.count + 2));
			if (sec_start < 0) {
				size_t hn = strlen(app) + 3;
				char *header = (char *)malloc(hn);
				snprintf(header, hn, "[%s]", app);
				ini.lines[ini.count++] = header;
				insert = ini.count;
			} else {
				insert = sec_end;
				while (insert > sec_start + 1 && ini.lines[insert - 1] && ini.lines[insert - 1][0] == '\0') --insert;
			}
			memmove(ini.lines + insert + 1, ini.lines + insert, sizeof(char *) * (size_t)(ini.count - insert));
			ini.lines[insert] = line;
			++ini.count;
		}
	}
	bool ok = Ini_Save(file ? file : "win.ini", ini);
	Ini_Free(ini);
	return ok ? TRUE : Fail_Errno();
}

extern "C" DWORD GetPrivateProfileSectionA(LPCSTR app, LPSTR out, DWORD size, LPCSTR file)
{
	if (out == NULL || size == 0) return 0;
	IniFile ini;
	Ini_Load(file ? file : "win.ini", ini);
	char list[32768];
	size_t len = 0;
	char section[256];
	bool in_section = false;
	for (int i = 0; i < ini.count; ++i) {
		const char *line = ini.lines[i];
		if (Section_Of(line, section, sizeof(section))) {
			in_section = strcasecmp(section, app) == 0;
			continue;
		}
		if (!in_section) continue;
		char trimmed[4096];
		Trim(line, strlen(line), trimmed, sizeof(trimmed));
		if (trimmed[0] == '\0' || trimmed[0] == ';') continue;
		size_t n = strlen(trimmed);
		if (len + n + 2 >= sizeof(list)) break;
		memcpy(list + len, trimmed, n + 1);
		len += n + 1;
	}
	Ini_Free(ini);
	list[len] = '\0';
	return Copy_List(list, len, out, size);
}

extern "C" DWORD GetProfileStringA(LPCSTR app, LPCSTR key, LPCSTR def, LPSTR out, DWORD size) { return GetPrivateProfileStringA(app, key, def, out, size, "win.ini"); }
extern "C" UINT GetProfileIntA(LPCSTR app, LPCSTR key, INT def) { return GetPrivateProfileIntA(app, key, def, "win.ini"); }
extern "C" BOOL WriteProfileStringA(LPCSTR app, LPCSTR key, LPCSTR value) { return WritePrivateProfileStringA(app, key, value, "win.ini"); }

/* Atoms */

namespace {
enum { MAX_ATOMS = 0x3FFF };
char *Atom_Names[MAX_ATOMS];
int Atom_Refs[MAX_ATOMS];
pthread_mutex_t Atom_Lock = PTHREAD_MUTEX_INITIALIZER;

bool Integer_Atom(LPCSTR s, ATOM &atom)
{
	if ((uintptr_t)s < 0x10000) {
		atom = (ATOM)(uintptr_t)s;
		return true;
	}
	if (s[0] == '#') {
		atom = (ATOM)atoi(s + 1);
		return true;
	}
	return false;
}
}

extern "C" ATOM GlobalFindAtomA(LPCSTR s)
{
	ATOM a;
	if (Integer_Atom(s, a)) return a;
	pthread_mutex_lock(&Atom_Lock);
	for (int i = 0; i < MAX_ATOMS; ++i) {
		if (Atom_Names[i] && strcasecmp(Atom_Names[i], s) == 0) {
			pthread_mutex_unlock(&Atom_Lock);
			return (ATOM)(0xC000 + i);
		}
	}
	pthread_mutex_unlock(&Atom_Lock);
	Last_Error = ERROR_FILE_NOT_FOUND;
	return 0;
}

extern "C" ATOM GlobalAddAtomA(LPCSTR s)
{
	ATOM a;
	if (Integer_Atom(s, a)) return a;
	pthread_mutex_lock(&Atom_Lock);
	int free_slot = -1;
	for (int i = 0; i < MAX_ATOMS; ++i) {
		if (Atom_Names[i] && strcasecmp(Atom_Names[i], s) == 0) {
			++Atom_Refs[i];
			pthread_mutex_unlock(&Atom_Lock);
			return (ATOM)(0xC000 + i);
		}
		if (Atom_Names[i] == NULL && free_slot < 0) free_slot = i;
	}
	if (free_slot >= 0) {
		Atom_Names[free_slot] = strdup(s);
		Atom_Refs[free_slot] = 1;
	}
	pthread_mutex_unlock(&Atom_Lock);
	return free_slot >= 0 ? (ATOM)(0xC000 + free_slot) : 0;
}

extern "C" ATOM GlobalDeleteAtom(ATOM atom)
{
	if (atom < 0xC000) return 0;
	int i = atom - 0xC000;
	pthread_mutex_lock(&Atom_Lock);
	if (Atom_Names[i] && --Atom_Refs[i] <= 0) {
		free(Atom_Names[i]);
		Atom_Names[i] = NULL;
	}
	pthread_mutex_unlock(&Atom_Lock);
	return 0;
}

/* Serial communications: no port can be opened, so every call fails on its handle. */

extern "C" BOOL GetCommState(HANDLE h, LPDCB dcb)
{
	(void)h;
	(void)dcb;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL SetCommState(HANDLE h, LPDCB dcb)
{
	(void)h;
	(void)dcb;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL GetCommTimeouts(HANDLE h, LPCOMMTIMEOUTS t)
{
	(void)h;
	(void)t;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL SetCommTimeouts(HANDLE h, LPCOMMTIMEOUTS t)
{
	(void)h;
	(void)t;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL SetupComm(HANDLE h, DWORD in, DWORD out)
{
	(void)h;
	(void)in;
	(void)out;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL PurgeComm(HANDLE h, DWORD flags)
{
	(void)h;
	(void)flags;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL ClearCommError(HANDLE h, LPDWORD errors, LPCOMSTAT stat)
{
	(void)h;
	if (errors) *errors = 0;
	if (stat) memset(stat, 0, sizeof(*stat));
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL EscapeCommFunction(HANDLE h, DWORD func)
{
	(void)h;
	(void)func;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL GetCommMask(HANDLE h, LPDWORD mask)
{
	(void)h;
	(void)mask;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL SetCommMask(HANDLE h, DWORD mask)
{
	(void)h;
	(void)mask;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL WaitCommEvent(HANDLE h, LPDWORD mask, LPOVERLAPPED ov)
{
	(void)h;
	(void)mask;
	(void)ov;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL GetCommModemStatus(HANDLE h, LPDWORD status)
{
	(void)h;
	if (status) *status = 0;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL GetCommProperties(HANDLE h, LPCOMMPROP prop)
{
	(void)h;
	(void)prop;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL SetCommBreak(HANDLE h)
{
	(void)h;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL ClearCommBreak(HANDLE h)
{
	(void)h;
	return Fail(ERROR_INVALID_HANDLE);
}
extern "C" BOOL TransmitCommChar(HANDLE h, char c)
{
	(void)h;
	(void)c;
	return Fail(ERROR_INVALID_HANDLE);
}

/* Parses the "baud=... parity=... data=... stop=..." and "9600,n,8,1" forms. */
extern "C" BOOL BuildCommDCBA(LPCSTR def, LPDCB dcb)
{
	if (def == NULL || dcb == NULL) return Fail(ERROR_INVALID_PARAMETER);
	const char *p = def;
	if (strncasecmp(p, "COM", 3) == 0) {
		const char *colon = strchr(p, ':');
		p = colon ? colon + 1 : p + strlen(p);
	}
	while (isspace((unsigned char)*p)) ++p;
	if (isdigit((unsigned char)*p)) {
		unsigned baud = 0, data = 8;
		char parity = 'n';
		float stop = 1;
		sscanf(p, "%u , %c , %u , %f", &baud, &parity, &data, &stop);
		dcb->BaudRate = baud;
		dcb->Parity = (BYTE)(parity == 'e' || parity == 'E' ? EVENPARITY : parity == 'o' || parity == 'O' ? ODDPARITY : parity == 'm' || parity == 'M' ? MARKPARITY : parity == 's' || parity == 'S' ? SPACEPARITY : NOPARITY);
		dcb->ByteSize = (BYTE)data;
		dcb->StopBits = (BYTE)(stop >= 2 ? TWOSTOPBITS : stop > 1 ? ONE5STOPBITS : ONESTOPBIT);
		return TRUE;
	}
	char key[32], value[32];
	int used;
	while (sscanf(p, " %31[^= ] = %31s%n", key, value, &used) == 2) {
		if (strcasecmp(key, "baud") == 0) dcb->BaudRate = (DWORD)atoi(value);
		else if (strcasecmp(key, "data") == 0) dcb->ByteSize = (BYTE)atoi(value);
		else if (strcasecmp(key, "stop") == 0) dcb->StopBits = (BYTE)(atof(value) >= 2 ? TWOSTOPBITS : atof(value) > 1 ? ONE5STOPBITS : ONESTOPBIT);
		else if (strcasecmp(key, "parity") == 0) dcb->Parity = (BYTE)(tolower((unsigned char)value[0]) == 'e' ? EVENPARITY : tolower((unsigned char)value[0]) == 'o' ? ODDPARITY : tolower((unsigned char)value[0]) == 'm' ? MARKPARITY : tolower((unsigned char)value[0]) == 's' ? SPACEPARITY : NOPARITY);
		p += used;
	}
	return TRUE;
}

/* Structured exceptions */

namespace {
LPTOP_LEVEL_EXCEPTION_FILTER Exception_Filter;
}

extern "C" LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter)
{
	LPTOP_LEVEL_EXCEPTION_FILTER old = Exception_Filter;
	Exception_Filter = filter;
	return old;
}

extern "C" LONG UnhandledExceptionFilter(struct _EXCEPTION_POINTERS *info)
{
	(void)info;
	return EXCEPTION_CONTINUE_SEARCH;
}

/* The installed filter sees the exception; unless it continues execution, the process aborts. */
extern "C" void RaiseException(DWORD code, DWORD flags, DWORD count, const ULONG_PTR *args)
{
	EXCEPTION_RECORD record;
	CONTEXT context;
	memset(&record, 0, sizeof(record));
	memset(&context, 0, sizeof(context));
	record.ExceptionCode = code;
	record.ExceptionFlags = flags;
	record.NumberParameters = count > EXCEPTION_MAXIMUM_PARAMETERS ? EXCEPTION_MAXIMUM_PARAMETERS : count;
	for (DWORD i = 0; args && i < record.NumberParameters; ++i) record.ExceptionInformation[i] = args[i];
	EXCEPTION_POINTERS pointers = {&record, &context};
	if (Exception_Filter && Exception_Filter(&pointers) == EXCEPTION_CONTINUE_EXECUTION && !(flags & EXCEPTION_NONCONTINUABLE)) return;
	fprintf(stderr, "Unhandled exception 0x%08X\n", (unsigned)code);
	abort();
}

extern "C" BOOL GetThreadContext(HANDLE h, LPCONTEXT context)
{
	(void)h;
	(void)context;
	return Fail(ERROR_NOT_SUPPORTED);
}

extern "C" BOOL SetThreadContext(HANDLE h, const CONTEXT *context)
{
	(void)h;
	(void)context;
	return Fail(ERROR_NOT_SUPPORTED);
}

extern "C" DWORD ra2_exception_code(void) { return 0; }
extern "C" LPEXCEPTION_POINTERS ra2_exception_information(void) { return NULL; }

/* Version resources: executables carry none here. */

extern "C" DWORD GetFileVersionInfoSizeA(LPSTR name, LPDWORD handle)
{
	(void)name;
	if (handle) *handle = 0;
	Last_Error = 1813;
	return 0;
}

extern "C" BOOL GetFileVersionInfoA(LPSTR name, DWORD handle, DWORD len, LPVOID data)
{
	(void)name;
	(void)handle;
	(void)len;
	(void)data;
	return Fail(1813);
}

extern "C" BOOL VerQueryValueA(LPVOID block, LPSTR sub, LPVOID *buffer, UINT *len)
{
	(void)block;
	(void)sub;
	if (buffer) *buffer = NULL;
	if (len) *len = 0;
	return FALSE;
}
