// SPDX-License-Identifier: MIT
// Winsock 1.1 on BSD sockets. A SOCKET is the file descriptor; errors map errno to WSAE* codes.
#include <windows.h>
#include <winsock.h>
#include <wsipx.h>
#include <pthread.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

// The macOS socket API, declared under private names because the Windows declarations own the
// public ones in every translation unit of this build.
namespace bsd {

struct sockaddr {
	uint8_t sa_len;
	uint8_t sa_family;
	char sa_data[14];
};

struct sockaddr_in {
	uint8_t sin_len;
	uint8_t sin_family;
	uint16_t sin_port;
	uint32_t sin_addr;
	char sin_zero[8];
};

struct hostent {
	char *h_name;
	char **h_aliases;
	int h_addrtype;
	int h_length;
	char **h_addr_list;
};

struct linger {
	int l_onoff;
	int l_linger;
};

struct timeval {
	long tv_sec;
	int tv_usec;
};

enum { FDSET_BITS = 1024 };

struct fd_set {
	uint32_t bits[FDSET_BITS / 32];
};

inline void fd_zero(fd_set &set) { memset(&set, 0, sizeof(set)); }
inline void fd_add(int fd, fd_set &set) { set.bits[fd / 32] |= 1u << (fd % 32); }
inline bool fd_has(int fd, const fd_set &set) { return (set.bits[fd / 32] >> (fd % 32)) & 1u; }

typedef uint32_t socklen_t;

extern "C" {
int socket(int, int, int) __asm__("_socket");
int bind(int, const sockaddr *, socklen_t) __asm__("_bind");
int connect(int, const sockaddr *, socklen_t) __asm__("_connect");
int listen(int, int) __asm__("_listen");
int accept(int, sockaddr *, socklen_t *) __asm__("_accept");
ssize_t send(int, const void *, size_t, int) __asm__("_send");
ssize_t recv(int, void *, size_t, int) __asm__("_recv");
ssize_t sendto(int, const void *, size_t, int, const sockaddr *, socklen_t) __asm__("_sendto");
ssize_t recvfrom(int, void *, size_t, int, sockaddr *, socklen_t *) __asm__("_recvfrom");
int close(int) __asm__("_close");
int shutdown(int, int) __asm__("_shutdown");
int ioctl(int, unsigned long, ...) __asm__("_ioctl");
int setsockopt(int, int, int, const void *, socklen_t) __asm__("_setsockopt");
int getsockopt(int, int, int, void *, socklen_t *) __asm__("_getsockopt");
int getsockname(int, sockaddr *, socklen_t *) __asm__("_getsockname");
int getpeername(int, sockaddr *, socklen_t *) __asm__("_getpeername");
int select(int, fd_set *, fd_set *, fd_set *, timeval *) __asm__("_select");
hostent *gethostbyname(const char *) __asm__("_gethostbyname");
hostent *gethostbyaddr(const void *, socklen_t, int) __asm__("_gethostbyaddr");
int gethostname(char *, size_t) __asm__("_gethostname");
}

struct ifaddrs {
	ifaddrs *ifa_next;
	char *ifa_name;
	unsigned int ifa_flags;
	sockaddr *ifa_addr;
	sockaddr *ifa_netmask;
	sockaddr *ifa_dstaddr;
	void *ifa_data;
};

extern "C" {
int getifaddrs(ifaddrs **) __asm__("_getifaddrs");
void freeifaddrs(ifaddrs *) __asm__("_freeifaddrs");
}

const unsigned int BSD_IFF_UP = 0x1;
const unsigned int BSD_IFF_BROADCAST = 0x2;
const unsigned int BSD_IFF_LOOPBACK = 0x8;

const int BSD_AF_INET = 2;
const int BSD_SOL_SOCKET = 0xffff;
const int BSD_SO_LINGER = 0x0080;
const int BSD_SO_SNDTIMEO = 0x1005;
const int BSD_SO_RCVTIMEO = 0x1006;
const unsigned long BSD_FIONBIO = 0x8004667eUL;
const unsigned long BSD_FIONREAD = 0x4004667fUL;
const int BSD_MSG_OOB = 0x1;
const int BSD_MSG_PEEK = 0x2;
const int BSD_MSG_DONTROUTE = 0x4;

}

namespace {

thread_local int LastError;
int StartupCount;
void (*Notify)(HWND, UINT, WPARAM, LPARAM);
pthread_mutex_t NetLock = PTHREAD_MUTEX_INITIALIZER;

struct AsyncSocket {
	SOCKET s;
	HWND window;
	UINT message;
	LONG events;
	bool write_armed;
	bool read_pending;
	bool connect_pending;
	AsyncSocket *next;
};
AsyncSocket *AsyncList;

struct HostRequest {
	HANDLE handle;
	HWND window;
	UINT message;
	int length;
	int error;
	HostRequest *next;
};
HostRequest *HostRequests;
uintptr_t NextRequest = 1;

void Lock(void)
{
	pthread_mutex_lock(&NetLock);
}

void Unlock(void)
{
	pthread_mutex_unlock(&NetLock);
}

int Map_Errno(int e)
{
	switch (e) {
		case EINTR: return WSAEINTR;
		case EBADF: return WSAENOTSOCK;
		case EACCES: return WSAEACCES;
		case EFAULT: return WSAEFAULT;
		case EINVAL: return WSAEINVAL;
		case EMFILE: return WSAEMFILE;
		case EPIPE: return WSAESHUTDOWN;
		default: break;
	}
	if (e >= 35 && e <= 71) return WSABASEERR + e;
	return WSAEINVAL;
}

int Fail(int error)
{
	LastError = error;
	return SOCKET_ERROR;
}

int Fail_Errno(void)
{
	return Fail(Map_Errno(errno));
}

bool Valid(SOCKET s)
{
	return s != INVALID_SOCKET && s <= 0x7fffffff;
}

AsyncSocket *Find_Async(SOCKET s)
{
	for (AsyncSocket *a = AsyncList; a != NULL; a = a->next) {
		if (a->s == s) return a;
	}
	return NULL;
}

void Remove_Async(SOCKET s)
{
	for (AsyncSocket **p = &AsyncList; *p != NULL; p = &(*p)->next) {
		if ((*p)->s == s) {
			AsyncSocket *dead = *p;
			*p = dead->next;
			delete dead;
			return;
		}
	}
}

void Note_Read(SOCKET s)
{
	Lock();
	if (AsyncSocket *a = Find_Async(s)) a->read_pending = false;
	Unlock();
}

void Note_Would_Block_Write(SOCKET s)
{
	Lock();
	if (AsyncSocket *a = Find_Async(s)) a->write_armed = true;
	Unlock();
}

// Converts a Windows address to the macOS layout; only AF_INET exists on this platform.
bool To_BSD(const struct sockaddr *in, int inlen, bsd::sockaddr_in &out, int &error)
{
	if (in == NULL || inlen < (int)sizeof(struct sockaddr_in)) {
		error = WSAEFAULT;
		return false;
	}
	if (in->sa_family != AF_INET) {
		error = WSAEAFNOSUPPORT;
		return false;
	}
	const struct sockaddr_in *win = (const struct sockaddr_in *)in;
	memset(&out, 0, sizeof(out));
	out.sin_len = sizeof(out);
	out.sin_family = bsd::BSD_AF_INET;
	out.sin_port = win->sin_port;
	out.sin_addr = win->sin_addr.S_un.S_addr;
	return true;
}

void From_BSD(const bsd::sockaddr_in &in, struct sockaddr *out, int *outlen)
{
	if (out == NULL || outlen == NULL) return;
	struct sockaddr_in win;
	memset(&win, 0, sizeof(win));
	win.sin_family = AF_INET;
	win.sin_port = in.sin_port;
	win.sin_addr.S_un.S_addr = in.sin_addr;
	int n = *outlen < (int)sizeof(win) ? *outlen : (int)sizeof(win);
	if (n > 0) memcpy(out, &win, n);
	*outlen = sizeof(win);
}

int Map_Flags(int flags)
{
	int out = 0;
	if (flags & MSG_OOB) out |= bsd::BSD_MSG_OOB;
	if (flags & MSG_PEEK) out |= bsd::BSD_MSG_PEEK;
	if (flags & MSG_DONTROUTE) out |= bsd::BSD_MSG_DONTROUTE;
	return out;
}

// Copies a resolver result into one Windows HOSTENT laid out inside buf.
int Pack_Host(const bsd::hostent *h, char *buf, int buflen)
{
	int naddr = 0;
	while (h->h_addr_list && h->h_addr_list[naddr]) naddr++;
	int namelen = h->h_name ? (int)strlen(h->h_name) + 1 : 1;
	size_t need = sizeof(struct hostent) + sizeof(char *) * (naddr + 2) + (size_t)naddr * 4 + namelen;
	if ((size_t)buflen < need) return -1;

	struct hostent *out = (struct hostent *)buf;
	char **aliases = (char **)(out + 1);
	char **addrs = aliases + 1;
	char *data = (char *)(addrs + naddr + 1);
	aliases[0] = NULL;
	for (int i = 0; i < naddr; i++) {
		memcpy(data, h->h_addr_list[i], 4);
		addrs[i] = data;
		data += 4;
	}
	addrs[naddr] = NULL;
	memcpy(data, h->h_name ? h->h_name : "", namelen);
	out->h_name = data;
	out->h_aliases = aliases;
	out->h_addrtype = AF_INET;
	out->h_length = 4;
	out->h_addr_list = addrs;
	return (int)need;
}

char HostBuffer[MAXGETHOSTSTRUCT];

}

int WINAPI WSAStartup(WORD version, LPWSADATA data)
{
	if (data == NULL) return WSAEFAULT;
	if (LOBYTE(version) < 1) return WSAVERNOTSUPPORTED;
	memset(data, 0, sizeof(*data));
	data->wVersion = MAKEWORD(1, 1);
	data->wHighVersion = MAKEWORD(1, 1);
	strcpy(data->szDescription, "BSD sockets");
	strcpy(data->szSystemStatus, "Running");
	data->iMaxSockets = 1024;
	data->iMaxUdpDg = 65467;
	StartupCount++;
	return 0;
}

int WINAPI WSACleanup(void)
{
	if (StartupCount == 0) return Fail(WSANOTINITIALISED);
	StartupCount--;
	return 0;
}

int WINAPI WSAGetLastError(void)
{
	return LastError;
}

void WINAPI WSASetLastError(int error)
{
	LastError = error;
}

void RA2_Set_Socket_Notify(void (*fn)(HWND window, UINT message, WPARAM wparam, LPARAM lparam))
{
	Notify = fn;
}

int WINAPI WSAAsyncSelect(SOCKET s, HWND window, UINT message, LONG events)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	Lock();
	if (events == 0 || window == NULL) {
		Remove_Async(s);
		Unlock();
		return 0;
	}
	AsyncSocket *a = Find_Async(s);
	if (a == NULL) {
		a = new AsyncSocket();
		a->s = s;
		a->next = AsyncList;
		AsyncList = a;
	}
	a->window = window;
	a->message = message;
	a->events = events;
	a->write_armed = true;
	a->read_pending = false;
	Unlock();

	int on = 1;
	if (bsd::ioctl((int)s, bsd::BSD_FIONBIO, &on) != 0) return Fail_Errno();
	return 0;
}

HANDLE WINAPI WSAAsyncGetHostByName(HWND window, UINT message, const char FAR *name, char FAR *buf, int buflen)
{
	if (name == NULL || buf == NULL) {
		LastError = WSAEFAULT;
		return NULL;
	}
	HostRequest *r = new HostRequest();
	r->window = window;
	r->message = message;
	bsd::hostent *h = bsd::gethostbyname(name);
	if (h == NULL || h->h_addrtype != bsd::BSD_AF_INET) {
		r->error = WSAHOST_NOT_FOUND;
	} else {
		r->length = Pack_Host(h, buf, buflen);
		if (r->length < 0) {
			r->length = 0;
			r->error = WSAENOBUFS;
		}
	}
	Lock();
	r->handle = (HANDLE)NextRequest++;
	r->next = HostRequests;
	HostRequests = r;
	HANDLE handle = r->handle;
	Unlock();
	return handle;
}

int WINAPI WSACancelAsyncRequest(HANDLE request)
{
	Lock();
	for (HostRequest **p = &HostRequests; *p != NULL; p = &(*p)->next) {
		if ((*p)->handle == request) {
			HostRequest *dead = *p;
			*p = dead->next;
			delete dead;
			Unlock();
			return 0;
		}
	}
	Unlock();
	return Fail(WSAEINVAL);
}

void RA2_Poll_Sockets(void)
{
	struct Pending { HWND window; UINT message; WPARAM wparam; LPARAM lparam; };
	Pending events[256];
	int count = 0;

	Lock();
	while (HostRequests != NULL && count < 256) {
		HostRequest *r = HostRequests;
		HostRequests = r->next;
		events[count++] = { r->window, r->message, (WPARAM)r->handle, (LPARAM)WSAMAKEASYNCREPLY(r->length, r->error) };
		delete r;
	}

	for (AsyncSocket *a = AsyncList; a != NULL && count < 254; a = a->next) {
		if (a->s >= bsd::FDSET_BITS) continue;
		bsd::fd_set rd, wr;
		bsd::fd_zero(rd);
		bsd::fd_zero(wr);
		bool want_read = (a->events & (FD_READ | FD_ACCEPT | FD_CLOSE)) && !a->read_pending;
		bool want_write = (a->events & (FD_WRITE | FD_CONNECT)) && a->write_armed;
		if (!want_read && !want_write) continue;
		if (want_read) bsd::fd_add((int)a->s, rd);
		if (want_write) bsd::fd_add((int)a->s, wr);
		bsd::timeval zero = { 0, 0 };
		if (bsd::select((int)a->s + 1, &rd, &wr, NULL, &zero) <= 0) continue;

		if (want_read && bsd::fd_has((int)a->s, rd)) {
			LONG ev = (a->events & FD_ACCEPT) ? FD_ACCEPT : FD_READ;
			if ((a->events & FD_CLOSE) && ev == FD_READ) {
				char probe;
				if (bsd::recv((int)a->s, &probe, 1, bsd::BSD_MSG_PEEK) == 0) ev = FD_CLOSE;
			}
			if (a->events & ev) {
				a->read_pending = true;
				events[count++] = { a->window, a->message, (WPARAM)a->s, (LPARAM)WSAMAKESELECTREPLY(ev, 0) };
			}
		}
		if (want_write && bsd::fd_has((int)a->s, wr)) {
			a->write_armed = false;
			if (a->connect_pending && (a->events & FD_CONNECT)) {
				a->connect_pending = false;
				events[count++] = { a->window, a->message, (WPARAM)a->s, (LPARAM)WSAMAKESELECTREPLY(FD_CONNECT, 0) };
			}
			if (a->events & FD_WRITE) {
				events[count++] = { a->window, a->message, (WPARAM)a->s, (LPARAM)WSAMAKESELECTREPLY(FD_WRITE, 0) };
			}
		}
	}
	Unlock();

	if (Notify == NULL) return;
	for (int i = 0; i < count; i++) {
		Notify(events[i].window, events[i].message, events[i].wparam, events[i].lparam);
	}
}

SOCKET WINAPI socket(int af, int type, int protocol)
{
	if (af != AF_INET) {
		LastError = WSAEAFNOSUPPORT;
		return INVALID_SOCKET;
	}
	int fd = bsd::socket(bsd::BSD_AF_INET, type, protocol);
	if (fd < 0) {
		Fail_Errno();
		return INVALID_SOCKET;
	}
	return (SOCKET)fd;
}

int WINAPI bind(SOCKET s, const struct sockaddr FAR *addr, int namelen)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	bsd::sockaddr_in a;
	int error;
	if (!To_BSD(addr, namelen, a, error)) return Fail(error);
	if (bsd::bind((int)s, (const bsd::sockaddr *)&a, sizeof(a)) != 0) return Fail_Errno();
	return 0;
}

int WINAPI connect(SOCKET s, const struct sockaddr FAR *name, int namelen)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	bsd::sockaddr_in a;
	int error;
	if (!To_BSD(name, namelen, a, error)) return Fail(error);
	if (bsd::connect((int)s, (const bsd::sockaddr *)&a, sizeof(a)) != 0) {
		int e = errno;
		if (e == EINPROGRESS) {
			Lock();
			if (AsyncSocket *as = Find_Async(s)) {
				as->connect_pending = true;
				as->write_armed = true;
			}
			Unlock();
			return Fail(WSAEWOULDBLOCK);
		}
		return Fail(Map_Errno(e));
	}
	return 0;
}

int WINAPI listen(SOCKET s, int backlog)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	if (bsd::listen((int)s, backlog) != 0) return Fail_Errno();
	return 0;
}

SOCKET WINAPI accept(SOCKET s, struct sockaddr FAR *addr, int FAR *addrlen)
{
	if (!Valid(s)) {
		LastError = WSAENOTSOCK;
		return INVALID_SOCKET;
	}
	bsd::sockaddr_in a;
	bsd::socklen_t len = sizeof(a);
	Note_Read(s);
	int fd = bsd::accept((int)s, (bsd::sockaddr *)&a, &len);
	if (fd < 0) {
		Fail_Errno();
		return INVALID_SOCKET;
	}
	From_BSD(a, addr, addrlen);
	return (SOCKET)fd;
}

int WINAPI send(SOCKET s, const char FAR *buf, int len, int flags)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	ssize_t n = bsd::send((int)s, buf, len, Map_Flags(flags));
	if (n < 0) {
		if (errno == EWOULDBLOCK) Note_Would_Block_Write(s);
		return Fail_Errno();
	}
	return (int)n;
}

int WINAPI recv(SOCKET s, char FAR *buf, int len, int flags)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	Note_Read(s);
	ssize_t n = bsd::recv((int)s, buf, len, Map_Flags(flags));
	if (n < 0) return Fail_Errno();
	return (int)n;
}

int WINAPI sendto(SOCKET s, const char FAR *buf, int len, int flags, const struct sockaddr FAR *to, int tolen)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	bsd::sockaddr_in a;
	int error;
	if (!To_BSD(to, tolen, a, error)) return Fail(error);
	ssize_t n = bsd::sendto((int)s, buf, len, Map_Flags(flags), (const bsd::sockaddr *)&a, sizeof(a));
	if (n < 0) {
		if (errno == EWOULDBLOCK) Note_Would_Block_Write(s);
		return Fail_Errno();
	}
	return (int)n;
}

int WINAPI recvfrom(SOCKET s, char FAR *buf, int len, int flags, struct sockaddr FAR *from, int FAR *fromlen)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	bsd::sockaddr_in a;
	bsd::socklen_t alen = sizeof(a);
	memset(&a, 0, sizeof(a));
	Note_Read(s);
	ssize_t n = bsd::recvfrom((int)s, buf, len, Map_Flags(flags), (bsd::sockaddr *)&a, &alen);
	if (n < 0) {
		int e = errno;
		return Fail(e == EMSGSIZE ? WSAEMSGSIZE : Map_Errno(e));
	}
	From_BSD(a, from, fromlen);
	return (int)n;
}

int WINAPI closesocket(SOCKET s)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	Lock();
	Remove_Async(s);
	Unlock();
	if (bsd::close((int)s) != 0) return Fail_Errno();
	return 0;
}

int WINAPI shutdown(SOCKET s, int how)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	if (bsd::shutdown((int)s, how) != 0) return Fail_Errno();
	return 0;
}

int WINAPI ioctlsocket(SOCKET s, long cmd, ULONG FAR *argp)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	if (argp == NULL) return Fail(WSAEFAULT);
	int value = (int)*argp;
	if ((unsigned int)cmd == (unsigned int)FIONBIO) {
		if (bsd::ioctl((int)s, bsd::BSD_FIONBIO, &value) != 0) return Fail_Errno();
		return 0;
	}
	if ((unsigned int)cmd == (unsigned int)FIONREAD) {
		if (bsd::ioctl((int)s, bsd::BSD_FIONREAD, &value) != 0) return Fail_Errno();
		*argp = (ULONG)value;
		return 0;
	}
	return Fail(WSAEINVAL);
}

int WINAPI setsockopt(SOCKET s, int level, int optname, const char FAR *optval, int optlen)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	if (optval == NULL) return Fail(WSAEFAULT);
	if (level == SOL_SOCKET && optname == SO_LINGER) {
		if (optlen < (int)sizeof(struct linger)) return Fail(WSAEFAULT);
		const struct linger *win = (const struct linger *)optval;
		bsd::linger l = { win->l_onoff, win->l_linger };
		if (bsd::setsockopt((int)s, bsd::BSD_SOL_SOCKET, bsd::BSD_SO_LINGER, &l, sizeof(l)) != 0) return Fail_Errno();
		return 0;
	}
	if (level == SOL_SOCKET && optname == SO_DONTLINGER) {
		if (optlen < (int)sizeof(int)) return Fail(WSAEFAULT);
		int on = 0;
		memcpy(&on, optval, sizeof(on));
		bsd::linger l = { on ? 0 : 1, 0 };
		if (bsd::setsockopt((int)s, bsd::BSD_SOL_SOCKET, bsd::BSD_SO_LINGER, &l, sizeof(l)) != 0) return Fail_Errno();
		return 0;
	}
	if (level == SOL_SOCKET && (optname == SO_SNDTIMEO || optname == SO_RCVTIMEO)) {
		if (optlen < (int)sizeof(DWORD)) return Fail(WSAEFAULT);
		DWORD ms;
		memcpy(&ms, optval, sizeof(ms));
		bsd::timeval tv = { (long)(ms / 1000), (int)((ms % 1000) * 1000) };
		int name = optname == SO_SNDTIMEO ? bsd::BSD_SO_SNDTIMEO : bsd::BSD_SO_RCVTIMEO;
		if (bsd::setsockopt((int)s, bsd::BSD_SOL_SOCKET, name, &tv, sizeof(tv)) != 0) return Fail_Errno();
		return 0;
	}
	if (level == SOL_SOCKET && optname == SO_ERROR) return 0;
	if (level != SOL_SOCKET && level != IPPROTO_TCP && level != IPPROTO_IP && level != IPPROTO_UDP) {
		return Fail(WSAENOPROTOOPT);
	}
	int value = 0;
	memcpy(&value, optval, optlen < (int)sizeof(value) ? optlen : (int)sizeof(value));
	if (bsd::setsockopt((int)s, level, optname, &value, sizeof(value)) != 0) return Fail_Errno();
	return 0;
}

int WINAPI getsockopt(SOCKET s, int level, int optname, char FAR *optval, int FAR *optlen)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	if (optval == NULL || optlen == NULL) return Fail(WSAEFAULT);
	if (level == SOL_SOCKET && optname == SO_LINGER) {
		if (*optlen < (int)sizeof(struct linger)) return Fail(WSAEFAULT);
		bsd::linger l;
		bsd::socklen_t len = sizeof(l);
		if (bsd::getsockopt((int)s, bsd::BSD_SOL_SOCKET, bsd::BSD_SO_LINGER, &l, &len) != 0) return Fail_Errno();
		struct linger *win = (struct linger *)optval;
		win->l_onoff = (USHORT)l.l_onoff;
		win->l_linger = (USHORT)l.l_linger;
		*optlen = sizeof(struct linger);
		return 0;
	}
	if (level != SOL_SOCKET && level != IPPROTO_TCP && level != IPPROTO_IP && level != IPPROTO_UDP) {
		return Fail(WSAENOPROTOOPT);
	}
	if (level == SOL_SOCKET && (optname == SO_SNDTIMEO || optname == SO_RCVTIMEO)) {
		if (*optlen < (int)sizeof(DWORD)) return Fail(WSAEFAULT);
		bsd::timeval tv;
		bsd::socklen_t len = sizeof(tv);
		int name = optname == SO_SNDTIMEO ? bsd::BSD_SO_SNDTIMEO : bsd::BSD_SO_RCVTIMEO;
		if (bsd::getsockopt((int)s, bsd::BSD_SOL_SOCKET, name, &tv, &len) != 0) return Fail_Errno();
		DWORD ms = (DWORD)(tv.tv_sec * 1000 + tv.tv_usec / 1000);
		memcpy(optval, &ms, sizeof(ms));
		*optlen = sizeof(ms);
		return 0;
	}
	int value = 0;
	bsd::socklen_t len = sizeof(value);
	if (bsd::getsockopt((int)s, level, optname, &value, &len) != 0) return Fail_Errno();
	if (level == SOL_SOCKET && optname == SO_ERROR && value != 0) value = Map_Errno(value);
	int n = *optlen < (int)sizeof(value) ? *optlen : (int)sizeof(value);
	memcpy(optval, &value, n);
	*optlen = n;
	return 0;
}

int WINAPI __WSAFDIsSet(SOCKET s, fd_set FAR *set)
{
	if (set == NULL) return 0;
	for (UINT i = 0; i < set->fd_count; i++) {
		if (set->fd_array[i] == s) return 1;
	}
	return 0;
}

// Converts one Winsock socket list to a descriptor bitmask; false when a socket cannot be used.
static bool Fill_Mask(const fd_set *in, bsd::fd_set &out, int &maxfd)
{
	bsd::fd_zero(out);
	if (in == NULL) return true;
	for (UINT i = 0; i < in->fd_count; i++) {
		SOCKET s = in->fd_array[i];
		if (!Valid(s) || s >= bsd::FDSET_BITS) return false;
		bsd::fd_add((int)s, out);
		if ((int)s > maxfd) maxfd = (int)s;
	}
	return true;
}

// Keeps only the sockets the bitmask reports ready and returns how many stayed.
static int Keep_Ready(fd_set *set, const bsd::fd_set &ready)
{
	if (set == NULL) return 0;
	UINT kept = 0;
	for (UINT i = 0; i < set->fd_count; i++) {
		if (bsd::fd_has((int)set->fd_array[i], ready)) set->fd_array[kept++] = set->fd_array[i];
	}
	set->fd_count = kept;
	return (int)kept;
}

int WINAPI select(int, fd_set FAR *readfds, fd_set FAR *writefds, fd_set FAR *exceptfds, const struct timeval FAR *timeout)
{
	UINT total = (readfds ? readfds->fd_count : 0) + (writefds ? writefds->fd_count : 0) + (exceptfds ? exceptfds->fd_count : 0);
	if (total == 0) return Fail(WSAEINVAL);
	bsd::fd_set rd, wr, ex;
	int maxfd = -1;
	if (!Fill_Mask(readfds, rd, maxfd) || !Fill_Mask(writefds, wr, maxfd) || !Fill_Mask(exceptfds, ex, maxfd)) {
		return Fail(WSAENOTSOCK);
	}
	bsd::timeval tv;
	bsd::timeval *wait = NULL;
	if (timeout != NULL) {
		tv.tv_sec = (long)timeout->tv_sec;
		tv.tv_usec = (int)timeout->tv_usec;
		wait = &tv;
	}
	int n = bsd::select(maxfd + 1, readfds ? &rd : NULL, writefds ? &wr : NULL, exceptfds ? &ex : NULL, wait);
	if (n < 0) return Fail_Errno();
	if (n == 0) {
		if (readfds) readfds->fd_count = 0;
		if (writefds) writefds->fd_count = 0;
		if (exceptfds) exceptfds->fd_count = 0;
		return 0;
	}
	return Keep_Ready(readfds, rd) + Keep_Ready(writefds, wr) + Keep_Ready(exceptfds, ex);
}

int WINAPI getsockname(SOCKET s, struct sockaddr FAR *name, int FAR *namelen)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	bsd::sockaddr_in a;
	bsd::socklen_t len = sizeof(a);
	if (bsd::getsockname((int)s, (bsd::sockaddr *)&a, &len) != 0) return Fail_Errno();
	From_BSD(a, name, namelen);
	return 0;
}

int WINAPI getpeername(SOCKET s, struct sockaddr FAR *name, int FAR *namelen)
{
	if (!Valid(s)) return Fail(WSAENOTSOCK);
	bsd::sockaddr_in a;
	bsd::socklen_t len = sizeof(a);
	if (bsd::getpeername((int)s, (bsd::sockaddr *)&a, &len) != 0) return Fail_Errno();
	From_BSD(a, name, namelen);
	return 0;
}

struct hostent FAR *WINAPI gethostbyname(const char FAR *name)
{
	if (name == NULL) {
		LastError = WSAEFAULT;
		return NULL;
	}
	bsd::hostent *h = bsd::gethostbyname(name);
	if (h == NULL || h->h_addrtype != bsd::BSD_AF_INET) {
		LastError = WSAHOST_NOT_FOUND;
		return NULL;
	}
	if (Pack_Host(h, HostBuffer, sizeof(HostBuffer)) < 0) {
		LastError = WSANO_RECOVERY;
		return NULL;
	}
	return (struct hostent *)HostBuffer;
}

struct hostent FAR *WINAPI gethostbyaddr(const char FAR *addr, int len, int type)
{
	if (addr == NULL || type != AF_INET || len < 4) {
		LastError = WSAEAFNOSUPPORT;
		return NULL;
	}
	bsd::hostent *h = bsd::gethostbyaddr(addr, 4, bsd::BSD_AF_INET);
	if (h == NULL) {
		LastError = WSAHOST_NOT_FOUND;
		return NULL;
	}
	if (Pack_Host(h, HostBuffer, sizeof(HostBuffer)) < 0) {
		LastError = WSANO_RECOVERY;
		return NULL;
	}
	return (struct hostent *)HostBuffer;
}

int WINAPI gethostname(char FAR *name, int namelen)
{
	if (name == NULL || namelen <= 0) return Fail(WSAEFAULT);
	if (bsd::gethostname(name, (size_t)namelen) != 0) return Fail(WSAEFAULT);
	name[namelen - 1] = '\0';
	return 0;
}

ULONG WINAPI inet_addr(const char FAR *cp)
{
	if (cp == NULL) return INADDR_NONE;
	unsigned long part[4];
	int parts = 0;
	const char *p = cp;
	while (parts < 4) {
		if (*p < '0' || *p > '9') return INADDR_NONE;
		char *end;
		part[parts++] = strtoul(p, &end, 0);
		p = end;
		if (*p == '.') {
			p++;
			continue;
		}
		break;
	}
	while (*p == ' ' || *p == '\t') p++;
	if (*p != '\0') return INADDR_NONE;

	unsigned long value;
	switch (parts) {
		case 1: value = part[0]; break;
		case 2:
			if (part[0] > 0xff || part[1] > 0xffffff) return INADDR_NONE;
			value = (part[0] << 24) | part[1];
			break;
		case 3:
			if (part[0] > 0xff || part[1] > 0xff || part[2] > 0xffff) return INADDR_NONE;
			value = (part[0] << 24) | (part[1] << 16) | part[2];
			break;
		default:
			if (part[0] > 0xff || part[1] > 0xff || part[2] > 0xff || part[3] > 0xff) return INADDR_NONE;
			value = (part[0] << 24) | (part[1] << 16) | (part[2] << 8) | part[3];
			break;
	}
	if (value > 0xffffffffUL) return INADDR_NONE;
	return htonl((ULONG)value);
}

char FAR *WINAPI inet_ntoa(struct in_addr in)
{
	static thread_local char text[16];
	snprintf(text, sizeof(text), "%u.%u.%u.%u", in.S_un.S_un_b.s_b1, in.S_un.S_un_b.s_b2, in.S_un.S_un_b.s_b3, in.S_un.S_un_b.s_b4);
	return text;
}

// The machine's own IPv4 address and netmask on each local network, in network byte order.
int RA2_Local_Networks(unsigned int *addresses, unsigned int *masks, int count)
{
	bsd::ifaddrs *list = NULL;
	if (bsd::getifaddrs(&list) != 0) return 0;
	int found = 0;
	for (bsd::ifaddrs *i = list; i != NULL && found < count; i = i->ifa_next) {
		if (i->ifa_addr == NULL || i->ifa_netmask == NULL || i->ifa_addr->sa_family != bsd::BSD_AF_INET) continue;
		if (!(i->ifa_flags & bsd::BSD_IFF_UP) || !(i->ifa_flags & bsd::BSD_IFF_BROADCAST) || (i->ifa_flags & bsd::BSD_IFF_LOOPBACK)) continue;
		addresses[found] = ((const bsd::sockaddr_in *)i->ifa_addr)->sin_addr;
		masks[found] = ((const bsd::sockaddr_in *)i->ifa_netmask)->sin_addr;
		found++;
	}
	bsd::freeifaddrs(list);
	return found;
}
