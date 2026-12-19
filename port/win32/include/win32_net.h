// SPDX-License-Identifier: MIT
// Winsock 1.1, IPX/SPX (wsipx, wsnwlink, nspapi), SNMP extension types and volume ioctls.
#pragma once

// The C library's byte-order macros would hide the Winsock functions below.
#undef htons
#undef ntohs
#undef htonl
#undef ntohl

typedef UINT_PTR SOCKET;

#define INVALID_SOCKET ((SOCKET)(~0))
#define SOCKET_ERROR (-1)

// The Winsock fd_set is a counted list of sockets; defining _FD_SET keeps the C library's
// bitmask fd_set out of every translation unit that includes a system header later.
#ifdef _FD_SET
#error "a system header declared fd_set before win32_net.h"
#endif
#define _FD_SET
#ifndef FD_SETSIZE
#define FD_SETSIZE 64
#endif

typedef struct fd_set {
	UINT fd_count;
	SOCKET fd_array[FD_SETSIZE];
} fd_set, *PFD_SET, FAR *LPFD_SET;

int WINAPI __WSAFDIsSet(SOCKET s, fd_set FAR *set);

#define FD_CLR(fd, set) do { \
	fd_set FAR *_fd_s = (fd_set FAR *)(set); \
	for (UINT _fd_i = 0; _fd_i < _fd_s->fd_count; _fd_i++) { \
		if (_fd_s->fd_array[_fd_i] == (SOCKET)(fd)) { \
			while (_fd_i + 1 < _fd_s->fd_count) { \
				_fd_s->fd_array[_fd_i] = _fd_s->fd_array[_fd_i + 1]; \
				_fd_i++; \
			} \
			_fd_s->fd_count--; \
			break; \
		} \
	} \
} while (0)
#define FD_SET(fd, set) do { \
	fd_set FAR *_fd_s = (fd_set FAR *)(set); \
	UINT _fd_i; \
	for (_fd_i = 0; _fd_i < _fd_s->fd_count; _fd_i++) { \
		if (_fd_s->fd_array[_fd_i] == (SOCKET)(fd)) break; \
	} \
	if (_fd_i == _fd_s->fd_count && _fd_s->fd_count < FD_SETSIZE) { \
		_fd_s->fd_array[_fd_s->fd_count++] = (SOCKET)(fd); \
	} \
} while (0)
#define FD_ZERO(set) (((fd_set FAR *)(set))->fd_count = 0)
#define FD_ISSET(fd, set) __WSAFDIsSet((SOCKET)(fd), (fd_set FAR *)(set))

// The C library's struct timeval; select reads tv_sec and tv_usec from it.
struct timeval;

#define WSADESCRIPTION_LEN 256
#define WSASYS_STATUS_LEN 128

typedef struct WSAData {
	WORD wVersion;
	WORD wHighVersion;
	char szDescription[WSADESCRIPTION_LEN + 1];
	char szSystemStatus[WSASYS_STATUS_LEN + 1];
	unsigned short iMaxSockets;
	unsigned short iMaxUdpDg;
	char FAR *lpVendorInfo;
} WSADATA, *LPWSADATA;

struct in_addr {
	union {
		struct { UCHAR s_b1, s_b2, s_b3, s_b4; } S_un_b;
		struct { USHORT s_w1, s_w2; } S_un_w;
		ULONG S_addr;
	} S_un;
};
#define s_addr S_un.S_addr
#define s_host S_un.S_un_b.s_b2
#define s_net S_un.S_un_b.s_b1
#define s_imp S_un.S_un_w.s_w2
#define s_impno S_un.S_un_b.s_b4
#define s_lh S_un.S_un_b.s_b3
typedef struct in_addr IN_ADDR, *PIN_ADDR, FAR *LPIN_ADDR;

struct sockaddr {
	USHORT sa_family;
	char sa_data[14];
};
typedef struct sockaddr SOCKADDR, *PSOCKADDR, FAR *LPSOCKADDR;

struct sockaddr_in {
	short sin_family;
	USHORT sin_port;
	struct in_addr sin_addr;
	char sin_zero[8];
};
typedef struct sockaddr_in SOCKADDR_IN, *PSOCKADDR_IN, FAR *LPSOCKADDR_IN;

struct hostent {
	char FAR *h_name;
	char FAR * FAR *h_aliases;
	short h_addrtype;
	short h_length;
	char FAR * FAR *h_addr_list;
};
#define h_addr h_addr_list[0]
typedef struct hostent HOSTENT, *PHOSTENT, FAR *LPHOSTENT;

struct linger {
	USHORT l_onoff;
	USHORT l_linger;
};
typedef struct linger LINGER, *PLINGER, FAR *LPLINGER;

#define MAXGETHOSTSTRUCT 1024

#define AF_UNSPEC 0
#define AF_INET 2
#define AF_IPX 6
#define AF_NS 6
#define PF_UNSPEC AF_UNSPEC
#define PF_INET AF_INET
#define PF_IPX AF_IPX
#define PF_NS AF_NS

#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_RAW 3
#define SOCK_SEQPACKET 5

#define IPPROTO_IP 0
#define IPPROTO_ICMP 1
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17

#define INADDR_ANY ((ULONG)0x00000000)
#define INADDR_LOOPBACK 0x7f000001
#define INADDR_BROADCAST ((ULONG)0xffffffff)
#define INADDR_NONE 0xffffffff

#define SOL_SOCKET 0xffff
#define SO_DEBUG 0x0001
#define SO_ACCEPTCONN 0x0002
#define SO_REUSEADDR 0x0004
#define SO_KEEPALIVE 0x0008
#define SO_DONTROUTE 0x0010
#define SO_BROADCAST 0x0020
#define SO_USELOOPBACK 0x0040
#define SO_LINGER 0x0080
#define SO_OOBINLINE 0x0100
#define SO_DONTLINGER ((int)(~SO_LINGER))
#define SO_SNDBUF 0x1001
#define SO_RCVBUF 0x1002
#define SO_SNDLOWAT 0x1003
#define SO_RCVLOWAT 0x1004
#define SO_SNDTIMEO 0x1005
#define SO_RCVTIMEO 0x1006
#define SO_ERROR 0x1007
#define SO_TYPE 0x1008

#define SD_RECEIVE 0
#define SD_SEND 1
#define SD_BOTH 2
#define TCP_NODELAY 0x0001

#define MSG_OOB 0x1
#define MSG_PEEK 0x2
#define MSG_DONTROUTE 0x4

#define SOMAXCONN 5

#define IOCPARM_MASK 0x7f
#define IOC_VOID 0x20000000
#define IOC_OUT 0x40000000
#define IOC_IN 0x80000000
#define _IOR_WS(x, y, t) (IOC_OUT | (((long)sizeof(t) & IOCPARM_MASK) << 16) | ((x) << 8) | (y))
#define _IOW_WS(x, y, t) (IOC_IN | (((long)sizeof(t) & IOCPARM_MASK) << 16) | ((x) << 8) | (y))
#define FIONREAD ((long)_IOR_WS('f', 127, ULONG))
#define FIONBIO ((long)_IOW_WS('f', 126, ULONG))
#define FIOASYNC ((long)_IOW_WS('f', 125, ULONG))

#define FD_READ 0x01
#define FD_WRITE 0x02
#define FD_OOB 0x04
#define FD_ACCEPT 0x08
#define FD_CONNECT 0x10
#define FD_CLOSE 0x20

#define WSAMAKEASYNCREPLY(buflen, error) MAKELONG(buflen, error)
#define WSAMAKESELECTREPLY(event, error) MAKELONG(event, error)
#define WSAGETASYNCBUFLEN(lParam) LOWORD(lParam)
#define WSAGETASYNCERROR(lParam) HIWORD(lParam)
#define WSAGETSELECTEVENT(lParam) LOWORD(lParam)
#define WSAGETSELECTERROR(lParam) HIWORD(lParam)

#define WSABASEERR 10000
#define WSAEINTR (WSABASEERR + 4)
#define WSAEBADF (WSABASEERR + 9)
#define WSAEACCES (WSABASEERR + 13)
#define WSAEFAULT (WSABASEERR + 14)
#define WSAEINVAL (WSABASEERR + 22)
#define WSAEMFILE (WSABASEERR + 24)
#define WSAEWOULDBLOCK (WSABASEERR + 35)
#define WSAEINPROGRESS (WSABASEERR + 36)
#define WSAEALREADY (WSABASEERR + 37)
#define WSAENOTSOCK (WSABASEERR + 38)
#define WSAEDESTADDRREQ (WSABASEERR + 39)
#define WSAEMSGSIZE (WSABASEERR + 40)
#define WSAEPROTOTYPE (WSABASEERR + 41)
#define WSAENOPROTOOPT (WSABASEERR + 42)
#define WSAEPROTONOSUPPORT (WSABASEERR + 43)
#define WSAESOCKTNOSUPPORT (WSABASEERR + 44)
#define WSAEOPNOTSUPP (WSABASEERR + 45)
#define WSAEPFNOSUPPORT (WSABASEERR + 46)
#define WSAEAFNOSUPPORT (WSABASEERR + 47)
#define WSAEADDRINUSE (WSABASEERR + 48)
#define WSAEADDRNOTAVAIL (WSABASEERR + 49)
#define WSAENETDOWN (WSABASEERR + 50)
#define WSAENETUNREACH (WSABASEERR + 51)
#define WSAENETRESET (WSABASEERR + 52)
#define WSAECONNABORTED (WSABASEERR + 53)
#define WSAECONNRESET (WSABASEERR + 54)
#define WSAENOBUFS (WSABASEERR + 55)
#define WSAEISCONN (WSABASEERR + 56)
#define WSAENOTCONN (WSABASEERR + 57)
#define WSAESHUTDOWN (WSABASEERR + 58)
#define WSAETOOMANYREFS (WSABASEERR + 59)
#define WSAETIMEDOUT (WSABASEERR + 60)
#define WSAECONNREFUSED (WSABASEERR + 61)
#define WSAELOOP (WSABASEERR + 62)
#define WSAENAMETOOLONG (WSABASEERR + 63)
#define WSAEHOSTDOWN (WSABASEERR + 64)
#define WSAEHOSTUNREACH (WSABASEERR + 65)
#define WSAENOTEMPTY (WSABASEERR + 66)
#define WSAEPROCLIM (WSABASEERR + 67)
#define WSAEUSERS (WSABASEERR + 68)
#define WSAEDQUOT (WSABASEERR + 69)
#define WSAESTALE (WSABASEERR + 70)
#define WSAEREMOTE (WSABASEERR + 71)
#define WSASYSNOTREADY (WSABASEERR + 91)
#define WSAVERNOTSUPPORTED (WSABASEERR + 92)
#define WSANOTINITIALISED (WSABASEERR + 93)
#define WSAEDISCON (WSABASEERR + 101)
#define WSAHOST_NOT_FOUND (WSABASEERR + 1001)
#define WSATRY_AGAIN (WSABASEERR + 1002)
#define WSANO_RECOVERY (WSABASEERR + 1003)
#define WSANO_DATA (WSABASEERR + 1004)
#define WSANO_ADDRESS WSANO_DATA

int WINAPI WSAStartup(WORD version, LPWSADATA data);
int WINAPI WSACleanup(void);
int WINAPI WSAGetLastError(void);
void WINAPI WSASetLastError(int error);
int WINAPI WSAAsyncSelect(SOCKET s, HWND window, UINT message, LONG events);
HANDLE WINAPI WSAAsyncGetHostByName(HWND window, UINT message, const char FAR *name, char FAR *buf, int buflen);
int WINAPI WSACancelAsyncRequest(HANDLE request);

SOCKET WINAPI socket(int af, int type, int protocol);
int WINAPI bind(SOCKET s, const struct sockaddr FAR *addr, int namelen);
int WINAPI connect(SOCKET s, const struct sockaddr FAR *name, int namelen);
int WINAPI listen(SOCKET s, int backlog);
SOCKET WINAPI accept(SOCKET s, struct sockaddr FAR *addr, int FAR *addrlen);
int WINAPI send(SOCKET s, const char FAR *buf, int len, int flags);
int WINAPI recv(SOCKET s, char FAR *buf, int len, int flags);
int WINAPI sendto(SOCKET s, const char FAR *buf, int len, int flags, const struct sockaddr FAR *to, int tolen);
int WINAPI recvfrom(SOCKET s, char FAR *buf, int len, int flags, struct sockaddr FAR *from, int FAR *fromlen);
int WINAPI closesocket(SOCKET s);
int WINAPI shutdown(SOCKET s, int how);
int WINAPI ioctlsocket(SOCKET s, long cmd, ULONG FAR *argp);
int WINAPI setsockopt(SOCKET s, int level, int optname, const char FAR *optval, int optlen);
int WINAPI getsockopt(SOCKET s, int level, int optname, char FAR *optval, int FAR *optlen);
int WINAPI select(int nfds, fd_set FAR *readfds, fd_set FAR *writefds, fd_set FAR *exceptfds, const struct timeval FAR *timeout);
int WINAPI getsockname(SOCKET s, struct sockaddr FAR *name, int FAR *namelen);
int WINAPI getpeername(SOCKET s, struct sockaddr FAR *name, int FAR *namelen);
struct hostent FAR *WINAPI gethostbyname(const char FAR *name);
struct hostent FAR *WINAPI gethostbyaddr(const char FAR *addr, int len, int type);
int WINAPI gethostname(char FAR *name, int namelen);
ULONG WINAPI inet_addr(const char FAR *cp);
char FAR *WINAPI inet_ntoa(struct in_addr in);

static inline USHORT htons(USHORT v) { return (USHORT)((v >> 8) | (v << 8)); }
static inline USHORT ntohs(USHORT v) { return (USHORT)((v >> 8) | (v << 8)); }
static inline ULONG htonl(ULONG v) { return __builtin_bswap32(v); }
static inline ULONG ntohl(ULONG v) { return __builtin_bswap32(v); }

#ifndef RA2_DECL_SOCKET_NOTIFY
#define RA2_DECL_SOCKET_NOTIFY
// RA2_Poll_Sockets checks every WSAAsyncSelect socket without blocking and passes each ready
// event, and each finished WSAAsyncGetHostByName, to the installed hook.
void RA2_Set_Socket_Notify(void (*fn)(HWND window, UINT message, WPARAM wparam, LPARAM lparam));
void RA2_Poll_Sockets(void);
#endif

/*
** IPX/SPX (wsipx.h, wsnwlink.h, nspapi.h)
*/

typedef struct sockaddr_ipx {
	short sa_family;
	char sa_netnum[4];
	char sa_nodenum[6];
	unsigned short sa_socket;
} SOCKADDR_IPX, *PSOCKADDR_IPX, FAR *LPSOCKADDR_IPX;

#define NSPROTO_IPX 1000
#define NSPROTO_SPX 1256
#define NSPROTO_SPXII 1257

#define IPX_PTYPE 0x4000
#define IPX_FILTERPTYPE 0x4001
#define IPX_DSTYPE 0x4002
#define IPX_STOPFILTERPTYPE 0x4003
#define IPX_EXTENDED_ADDRESS 0x4004
#define IPX_RECVHDR 0x4005
#define IPX_MAXSIZE 0x4006
#define IPX_ADDRESS 0x4007
#define IPX_GETNETINFO 0x4008
#define IPX_GETNETINFO_NORIP 0x4009
#define IPX_SPXGETCONNECTIONSTATUS 0x400B
#define IPX_ADDRESS_NOTIFY 0x400C
#define IPX_MAX_ADAPTER_NUM 0x400D
#define IPX_RERIPNETNUMBER 0x400E
#define IPX_RECEIVE_BROADCAST 0x400F
#define IPX_IMMEDIATESPXACK 0x4010

typedef struct _IPX_ADDRESS_DATA {
	INT adapternum;
	UCHAR netnum[4];
	UCHAR nodenum[6];
	UCHAR wan;
	UCHAR status;
	INT maxpkt;
	ULONG linkspeed;
} IPX_ADDRESS_DATA, *PIPX_ADDRESS_DATA;

#define NS_DEFAULT 0
#define NS_SAP 1
#define NS_NDS 2
#define NS_TCPIP_LOCAL 10
#define NS_TCPIP_HOSTS 11
#define NS_DNS 12

/*
** SNMP extension agent types (snmp.h)
*/

typedef LONG AsnInteger32;
typedef AsnInteger32 AsnInteger;
typedef ULONG AsnUnsigned32;
typedef ULONG AsnCounter32;
typedef AsnCounter32 AsnCounter;
typedef ULONG AsnGauge32;
typedef AsnGauge32 AsnGauge;
typedef ULONG AsnTimeticks;
typedef struct { DWORD LowPart; DWORD HighPart; } AsnCounter64;

typedef struct {
	BYTE *stream;
	UINT length;
	BOOL dynamic;
} AsnOctetString;
typedef AsnOctetString AsnBits;
typedef AsnOctetString AsnSequence;
typedef AsnOctetString AsnIPAddress;
typedef AsnOctetString AsnNetworkAddress;
typedef AsnOctetString AsnDisplayString;
typedef AsnOctetString AsnOpaque;

typedef struct {
	UINT idLength;
	UINT *ids;
} AsnObjectIdentifier;
typedef AsnObjectIdentifier AsnObjectName;

typedef struct {
	BYTE asnType;
	union {
		AsnInteger32 number;
		AsnUnsigned32 unsigned32;
		AsnCounter64 counter64;
		AsnOctetString string;
		AsnBits bits;
		AsnObjectIdentifier object;
		AsnSequence sequence;
		AsnIPAddress address;
		AsnCounter32 counter;
		AsnGauge32 gauge;
		AsnTimeticks ticks;
		AsnOpaque arbitrary;
	} asnValue;
} AsnAny;
typedef AsnAny AsnObjectSyntax;

typedef struct {
	AsnObjectName name;
	AsnObjectSyntax value;
} SnmpVarBind;

typedef struct {
	SnmpVarBind *list;
	UINT len;
} SnmpVarBindList;

#define ASN_UNIVERSAL 0x00
#define ASN_APPLICATION 0x40
#define ASN_CONTEXT 0x80
#define ASN_PRIVATE 0xC0
#define ASN_PRIMITIVE 0x00
#define ASN_CONSTRUCTOR 0x20

#define SNMP_PDU_GET (ASN_CONTEXT | ASN_CONSTRUCTOR | 0x0)
#define SNMP_PDU_GETNEXT (ASN_CONTEXT | ASN_CONSTRUCTOR | 0x1)
#define SNMP_PDU_RESPONSE (ASN_CONTEXT | ASN_CONSTRUCTOR | 0x2)
#define SNMP_PDU_SET (ASN_CONTEXT | ASN_CONSTRUCTOR | 0x3)

#define SNMPAPI INT
#define SNMP_FUNC_TYPE WINAPI

/*
** Volume and storage ioctls (winioctl.h)
*/

#ifndef CTL_CODE
#define CTL_CODE(type, function, method, access) (((type) << 16) | ((access) << 14) | ((function) << 2) | (method))
#endif
#ifndef METHOD_BUFFERED
#define METHOD_BUFFERED 0
#endif
#ifndef FILE_ANY_ACCESS
#define FILE_ANY_ACCESS 0
#endif
#ifndef FILE_READ_ACCESS
#define FILE_READ_ACCESS 0x0001
#endif
#ifndef FILE_DEVICE_FILE_SYSTEM
#define FILE_DEVICE_FILE_SYSTEM 0x00000009
#endif
#ifndef FILE_DEVICE_MASS_STORAGE
#define FILE_DEVICE_MASS_STORAGE 0x0000002d
#endif
#define IOCTL_STORAGE_BASE FILE_DEVICE_MASS_STORAGE

#define FSCTL_LOCK_VOLUME CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 6, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define FSCTL_UNLOCK_VOLUME CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 7, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define FSCTL_DISMOUNT_VOLUME CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 8, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_STORAGE_MEDIA_REMOVAL CTL_CODE(IOCTL_STORAGE_BASE, 0x0201, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_STORAGE_EJECT_MEDIA CTL_CODE(IOCTL_STORAGE_BASE, 0x0202, METHOD_BUFFERED, FILE_READ_ACCESS)

typedef struct _PREVENT_MEDIA_REMOVAL {
	UCHAR PreventMediaRemoval;
} PREVENT_MEDIA_REMOVAL, *PPREVENT_MEDIA_REMOVAL;
