// win32/win_net.cpp: the PC network layer's SOCKS5 proxy (Store layout).
#pragma once

#include "qcommon/dvar.h"

// Winsock, as the Store exe imports it (ws2_32 by ordinal)
typedef unsigned long long SOCKET;
#define INVALID_SOCKET (~(SOCKET)0)
#define SOCKET_ERROR (-1)

struct hostent
{
	char *h_name;
	char **h_aliases;
	short h_addrtype;
	short h_length;
	char **h_addr_list;
};
static_assert(__builtin_offsetof(hostent, h_addrtype) == 0x10 && __builtin_offsetof(hostent, h_addr_list) == 0x18,
              "hostent (x64)");

struct sockaddr_in
{
	short sin_family;
	unsigned short sin_port;
	unsigned int sin_addr;
	char sin_zero[8];
};

extern "C" __declspec(dllimport) SOCKET __stdcall socket(int af, int type, int protocol);
extern "C" __declspec(dllimport) hostent *__stdcall gethostbyname(const char *name);
extern "C" __declspec(dllimport) unsigned short __stdcall htons(unsigned short hostshort);
extern "C" __declspec(dllimport) int __stdcall connect(SOCKET s, const void *name, int namelen);
extern "C" __declspec(dllimport) int __stdcall send(SOCKET s, const char *buf, int len, int flags);
extern "C" __declspec(dllimport) int __stdcall recv(SOCKET s, char *buf, int len, int flags);
extern "C" __declspec(dllimport) int __stdcall WSAGetLastError(void);

// The relay address the SOCKS5 server gave for UDP (netadr_t's first 16 bytes as the Store build writes them)
struct SocksRelayAddr
{
	unsigned short type;  // 2: NA_IP
	unsigned short port;  // network order
	unsigned int ip;      // network order
	unsigned long long unknown8;
};

extern const dvar_t *net_socksEnabled;
extern const dvar_t *net_socksServer;
extern const dvar_t *net_socksPort;
extern const dvar_t *net_socksUsername;
extern const dvar_t *net_socksPassword;
extern int usingSocks;
extern SOCKET socks_socket;
extern SocksRelayAddr socksRelayAddr;

void NET_OpenSocks(int port);

extern "C" __declspec(dllimport) int __stdcall closesocket(SOCKET s);
