// enhanced/DW/bd_platform_socket.cpp: DemonWare's platform sockets, official hosts unreachable, the local
// DemonWare reachable (docs/online.md).
#include "enhanced/local_demonware.h"

struct BdSocketAddress
{
	unsigned char address[0x80];
	unsigned short family;
};
static_assert(__builtin_offsetof(BdSocketAddress, family) == 0x80);

extern "C" __declspec(dllimport) int __stdcall connect(unsigned long long, const void *, int);
extern "C" __declspec(dllimport) int __stdcall sendto(unsigned long long, const char *, int, int, const void *, int);
extern "C" __declspec(dllimport) unsigned short __stdcall htons(unsigned short);
extern "C" __declspec(dllimport) int __stdcall WSAGetLastError();

// 1404148F0: the auth, lobby and NAT traversal (STUN) host names resolve to the local DemonWare on 127.0.0.1, as
// the original writes an address (the IPv4 address only); every other name finds nothing (0), as an unknown host
// does.
extern "C" unsigned BdGetHostByName(const char *name, BdSocketAddress *out, unsigned max)
{
	if (!max || !out || !LocalDemonWare::IsServiceHost(name) || !LocalDemonWare::Start())
		return 0;
	*reinterpret_cast<unsigned *>(out->address) = LocalDemonWare::kLoopback;
	LocalDemonWare::Trace("resolve %s: 127.0.0.1", name);
	return 1;
}

// bdPlatformSocket's send statistics (IPv4: the datagram plus 28 bytes of IP and UDP headers)
extern unsigned long long s_bdBytesSent;
extern unsigned long long s_bdPacketsSent;

// 140414D00: datagrams reach only the local DemonWare's discovery port on 127.0.0.1 (bdNet's address and NAT type
// discovery, enhanced/DW/local_stun.cpp), sent as the original sends IPv4; every other destination gets the
// original's network-failure result (-5) before Winsock.
extern "C" int BdSendTo(int socket, const BdSocketAddress *destination, unsigned short port, const char *data,
                        int size)
{
	if (socket == -1)
		return -10;
	if (destination->family != 2)
		return destination->family == 23 ? -5 : -1;
	if (*reinterpret_cast<const unsigned *>(destination->address) != LocalDemonWare::kLoopback || !port ||
	    port != LocalDemonWare::DiscoveryPort())
		return -5;
	struct
	{
		unsigned short family, port;
		unsigned address;
		unsigned char zero[8];
	} to = {2, htons(port), LocalDemonWare::kLoopback, {}};
	const int sent = sendto((unsigned long long)(long long)socket, data, size, 0, &to, sizeof(to));
	if (sent >= 0)
	{
		s_bdBytesSent += (long long)(sent + 0x1c);
		++s_bdPacketsSent;
		return sent;
	}
	switch (WSAGetLastError())
	{
	case 0x2714:
		return -8;
	case 0x2726:
	case 0x2737:
	case 0x273F:
	case 0x2741:
		return -7;
	case 0x2733:
		return -2;
	case 0x2738:
		return -6;
	case 0x2742:
	case 0x2743:
	case 0x2745:
	case 0x2746:
	case 0x274C:
	case 0x2751:
		return -5;
	default:
		return -1;
	}
}

// 140449870: only the lobby address the resolver handed out connects, to the local DemonWare's own port; the
// original's connect and its error mapping otherwise (non-blocking: would-block is -2).
extern "C" int BdConnectStream(int socket, const unsigned *address, unsigned short port)
{
	if (!address || *address != LocalDemonWare::kLoopback || port != LocalDemonWare::kLobbyPort ||
	    !LocalDemonWare::LobbyPort())
		return -5;
	struct
	{
		unsigned short family, port;
		unsigned address;
		unsigned char zero[8];
	} to = {2, htons(LocalDemonWare::LobbyPort()), LocalDemonWare::kLoopback, {}};
	if (connect((unsigned long long)(long long)socket, &to, sizeof(to)) >= 0)
		return 1;
	switch (WSAGetLastError())
	{
	case 0x2714:
		return -8;
	case 0x2726:
		return -9;
	case 0x2733:
		return -2;
	case 0x2738:
		return -6;
	case 0x2742:
	case 0x2743:
	case 0x2745:
	case 0x2746:
	case 0x274C:
	case 0x2751:
		return -5;
	default:
		return -1;
	}
}
