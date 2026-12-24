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

// Where a packet goes: 24 bytes, passed by address in the Store build.
enum netadrtype_t
{
	NA_BOT = 0,
	NA_BAD = 1,
	NA_LOOPBACK = 2,
	NA_BROADCAST = 3,
	NA_IP = 4,
};
struct netadr_t
{
	int type;
	unsigned char ip[4];
	unsigned short port;
	unsigned short unknownA;
	int unknownC;
	long long unknown10;
};
static_assert(sizeof(netadr_t) == 24, "netadr_t (Store)");

enum
{
	NET_MAX_DATAGRAM = 1262,  // the longest packet BdSendPacket (140258850) takes; Sys_SendPacket's own buffer holds 1264
	NET_MAX_MESSAGE = NET_MAX_DATAGRAM - 4 - 2,  // less the out-of-band mark before a message and the checksum after it
};

bool Sys_SendPacket(int length, const unsigned char *data, netadr_t to);
