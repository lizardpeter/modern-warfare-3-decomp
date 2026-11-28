// enhanced/DW/local_stun.cpp: the local DemonWare's address and NAT type discovery (docs/online.md, "Local
// DemonWare").
//
// bdNet started online (Live_ControllerFrame, once logged on) asks its NAT traversal hosts (mw3-stun.*) for the
// game's public address (bdIPDiscoveryClient) and NAT type (bdNATTypeDiscoveryClient) before it reports itself
// ready; online play, the PLAY menu included, waits for that (140338740 needs bdNet's state 4 or 6). The service
// answers both on loopback UDP:
//
// - IP discovery: request 0x1E, version 2 (u16). Reply 0x1F, version 2, the sender's address (4 bytes, network
//   order) and port (u16, host order), from the port the request went to (the client checks the reply's sender
//   against the server it asked, 1403E43C0).
// - NAT type discovery: request 0x14, version 2, test (u8: 0 test 1, 3 test 2, 2 test 3). Reply 0x15, version 2,
//   the sender's address and port, then the service's own address and port. Test 2 is answered from a second port:
//   a reply from the same address on another port is an open NAT (14041E4F0), which is what loopback is.
//
// Packing as the client's (de)serializers read it: bdBytePacker, little-endian, no padding (140427F50, 140428020,
// 140427C60, 140427D70).
#include "enhanced/local_demonware.h"

#include <windows.h>

typedef u64 SOCKET;
struct sockaddr_in4
{
	unsigned short family;
	unsigned short port;
	u32 address;
	u8 zero[8];
};
extern "C" __declspec(dllimport) SOCKET __stdcall socket(int, int, int);
extern "C" __declspec(dllimport) int __stdcall bind(SOCKET, const void *, int);
extern "C" __declspec(dllimport) int __stdcall getsockname(SOCKET, void *, int *);
extern "C" __declspec(dllimport) int __stdcall recvfrom(SOCKET, char *, int, int, void *, int *);
extern "C" __declspec(dllimport) int __stdcall sendto(SOCKET, const char *, int, int, const void *, int);
extern "C" __declspec(dllimport) int __stdcall closesocket(SOCKET);
extern "C" __declspec(dllimport) unsigned short __stdcall ntohs(unsigned short);
extern "C" __declspec(dllimport) int __stdcall WSAGetLastError();

namespace
{
constexpr SOCKET kInvalidSocket = ~SOCKET(0);
constexpr u8 kIpDiscovery = 0x1E, kIpDiscoveryReply = 0x1F;
constexpr u8 kNatDiscovery = 0x14, kNatDiscoveryReply = 0x15;
constexpr u8 kNatTest2 = 3;  // bdNATTypeDiscoveryClient::sendForTest2 (14041EFB0)
constexpr unsigned short kVersion = 2;

SOCKET s_primary = kInvalidSocket, s_secondary = kInvalidSocket;
unsigned short s_primaryPort, s_secondaryPort;

bool Open(SOCKET &s, unsigned short &port)
{
	s = socket(2, 2, 17);  // AF_INET, SOCK_DGRAM, IPPROTO_UDP
	sockaddr_in4 at = {};
	at.family = 2;
	at.address = LocalDemonWare::kLoopback;  // loopback only
	int size = sizeof(at);
	if (s == kInvalidSocket || bind(s, &at, sizeof(at)) != 0 || getsockname(s, &at, &size) != 0)
	{
		if (s != kInvalidSocket)
			closesocket(s);
		s = kInvalidSocket;
		return false;
	}
	port = ntohs(at.port);
	return true;
}

u8 *PutAddress(u8 *p, u32 address, unsigned short port)
{
	for (int i = 0; i < 4; ++i)
		*p++ = static_cast<u8>(address >> (8 * i));  // as stored: network order
	*p++ = static_cast<u8>(port);
	*p++ = static_cast<u8>(port >> 8);
	return p;
}

u8 *PutHeader(u8 *p, u8 type)
{
	*p++ = type;
	*p++ = static_cast<u8>(kVersion);
	*p++ = static_cast<u8>(kVersion >> 8);
	return p;
}

DWORD WINAPI DiscoveryThread(void *)
{
	bool tracedIp = false, tracedNat = false;
	for (;;)
	{
		u8 in[64];
		sockaddr_in4 from = {};
		int fromSize = sizeof(from);
		const int n = recvfrom(s_primary, reinterpret_cast<char *>(in), sizeof(in), 0, &from, &fromSize);
		if (n < 0)
		{
			// a previous reply's ICMP port-unreachable (WSAECONNRESET) or a short buffer: keep serving
			const int error = WSAGetLastError();
			if (error != 0x2746 && error != 0x2738)
			{
				LocalDemonWare::Trace("stun: receive failed (%u)", (u32)error);
				Sleep(100);
			}
			continue;
		}
		if (n < 3 || fromSize < (int)sizeof(from) || from.family != 2)
			continue;
		const unsigned short senderPort = ntohs(from.port);
		u8 out[32], *p = out;
		SOCKET via = s_primary;
		if (in[0] == kIpDiscovery)
		{
			p = PutHeader(p, kIpDiscoveryReply);
			p = PutAddress(p, from.address, senderPort);
			if (!tracedIp)
				LocalDemonWare::Trace("stun: IP discovery from port %u", senderPort);
			tracedIp = true;
		}
		else if (in[0] == kNatDiscovery && n >= 4)
		{
			p = PutHeader(p, kNatDiscoveryReply);
			p = PutAddress(p, from.address, senderPort);
			p = PutAddress(p, LocalDemonWare::kLoopback, s_primaryPort);
			if (in[3] == kNatTest2)
				via = s_secondary;
			if (!tracedNat && in[3] == kNatTest2)
				LocalDemonWare::Trace("stun: NAT type discovery test 2 from port %u: open", senderPort);
			tracedNat = tracedNat || in[3] == kNatTest2;
		}
		else
			continue;
		sendto(via, reinterpret_cast<const char *>(out), (int)(p - out), 0, &from, sizeof(from));
	}
}
}  // namespace

namespace LocalDemonWare
{
bool StartDiscovery()
{
	if (!Open(s_primary, s_primaryPort) || !Open(s_secondary, s_secondaryPort))
	{
		Trace("could not open the discovery sockets (%u)", (u32)WSAGetLastError());
		if (s_primary != kInvalidSocket)
			closesocket(s_primary);
		s_primary = kInvalidSocket;
		s_primaryPort = s_secondaryPort = 0;
		return false;
	}
	CloseHandle(CreateThread(nullptr, 0, DiscoveryThread, nullptr, 0, nullptr));
	Trace("local DemonWare: discovery on 127.0.0.1:%u (second port %u)", s_primaryPort, s_secondaryPort);
	return true;
}

unsigned short DiscoveryPort()
{
	return s_primaryPort;
}
}  // namespace LocalDemonWare
