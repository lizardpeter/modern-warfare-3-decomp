// enhanced/win32/win_net.cpp: NET_OpenSocks with bounds (P0028; B0019, B0020).
//
// The original (src/win32/win_net.cpp) copies net_socksUsername and net_socksPassword into a 64-byte stack buffer with
// no length check: a long value in the config (both are archived) overflows it into the saved registers and the
// return address when net_socksEnabled is on. Here:
// - each is at most 255 bytes, as RFC 1929 allows; a longer one means no proxy (usingSocks stays 0), nothing sent;
// - the buffer holds the largest request (3 + 255 + 255 bytes); replies are still read 64 bytes at a time;
// - with credentials, the greeting offers "no authentication" and "username/password" ([5, 2, 0, 2], as Quake 3
//   does), where the original sends [5, 2, 2, ?] with the fourth byte unwritten;
// - a failed association request stops (the original reads a reply that can't come), and the association reply
//   must hold the whole IPv4 address and port (10 bytes): the original takes them from a reply of 2 bytes or more,
//   reading the rest from whatever the buffer held before (B0021);
// - on any failure the socket is closed and socks_socket set back to 0, as NET_Config leaves it (the original leaks
//   it until NET_Config runs again).
// Everything else is the original's.
#include "win32/win_net.h"

#include <string.h>

static void NET_SocksFailed(bool error)
{
	if (error)
		WSAGetLastError();
	if (socks_socket != INVALID_SOCKET && socks_socket != 0)
		closesocket(socks_socket);
	socks_socket = 0;
}

// Store 14033C6D0
void NET_OpenSocks(int port)
{
	unsigned char buf[3 + 255 + 255];

	usingSocks = 0;
	size_t ulen = strlen(net_socksUsername->current.string);
	size_t plen = strlen(net_socksPassword->current.string);
	if (ulen > 255 || plen > 255)
		return;  // B0019: more than SOCKS5 can carry
	socks_socket = socket(2, 1, 6);  // AF_INET, SOCK_STREAM, IPPROTO_TCP
	if (socks_socket == INVALID_SOCKET)
		return NET_SocksFailed(true);
	hostent *h = gethostbyname(net_socksServer->current.string);
	if (!h)
		return NET_SocksFailed(true);
	if (h->h_addrtype != 2)
		return NET_SocksFailed(false);
	sockaddr_in address;
	address.sin_family = 2;
	address.sin_addr = *(unsigned int *)h->h_addr_list[0];
	address.sin_port = htons((unsigned short)net_socksPort->current.integer);
	if (connect(socks_socket, &address, 16) == SOCKET_ERROR)
		return NET_SocksFailed(true);

	int len;
	bool rfc1929 = ulen || plen;
	buf[0] = 5;
	if (!rfc1929)
	{
		buf[1] = 1;
		buf[2] = 0;
		len = 3;
	}
	else
	{
		buf[1] = 2;
		buf[2] = 0;  // no authentication
		buf[3] = 2;  // username/password (B0020)
		len = 4;
	}
	if (send(socks_socket, (const char *)buf, len, 0) == SOCKET_ERROR)
		return NET_SocksFailed(true);
	len = recv(socks_socket, (char *)buf, 64, 0);
	if (len == SOCKET_ERROR)
		return NET_SocksFailed(true);
	if (len != 2 || buf[0] != 5)
		return NET_SocksFailed(false);
	if (buf[1])
	{
		if (buf[1] != 2)
			return NET_SocksFailed(false);
		buf[0] = 1;
		buf[1] = (unsigned char)ulen;
		if (ulen)
			memcpy(&buf[2], net_socksUsername->current.string, ulen);
		buf[2 + ulen] = (unsigned char)plen;
		if (plen)
			memcpy(&buf[3 + ulen], net_socksPassword->current.string, plen);
		if (send(socks_socket, (const char *)buf, (int)(3 + ulen + plen), 0) == SOCKET_ERROR)
			return NET_SocksFailed(true);
		len = recv(socks_socket, (char *)buf, 64, 0);
		if (len == SOCKET_ERROR)
			return NET_SocksFailed(true);
		if (len != 2 || buf[0] != 1 || buf[1] != 0)
			return NET_SocksFailed(false);
	}

	// UDP ASSOCIATE from 0.0.0.0:port
	buf[0] = 5;
	buf[1] = 3;
	buf[2] = 0;
	buf[3] = 1;
	*(unsigned int *)&buf[4] = 0;
	*(unsigned short *)&buf[8] = htons((unsigned short)port);
	if (send(socks_socket, (const char *)buf, 10, 0) == SOCKET_ERROR)
		return NET_SocksFailed(true);
	len = recv(socks_socket, (char *)buf, 64, 0);
	if (len == SOCKET_ERROR)
		return NET_SocksFailed(true);
	if (len < 10 || buf[0] != 5 || buf[1] != 0 || buf[3] != 1)
		return NET_SocksFailed(false);
	socksRelayAddr.ip = *(unsigned int *)&buf[4];
	socksRelayAddr.port = *(unsigned short *)&buf[8];
	socksRelayAddr.unknown8 = 0;
	socksRelayAddr.type = 2;
	usingSocks = 1;
}

// -- Packets too long to send (P0043; B0046) ----------------------------------------------------------------------------

#include "universal/q_shared.h"

int BdSendPacket(int length, const unsigned char *data, netadr_t to);            // 140258850
void NetadrToSockadr(const netadr_t *address, sockaddr_in *socketAddress);       // 14030D630
extern "C" __declspec(dllimport) int __stdcall sendto(SOCKET s, const char *buf, int len, int flags, const void *to, int tolen);
extern SOCKET ip_socket;                                                         // 148A8CB58
extern SOCKET data_148A8CD50;                                                    // the socket for types 5 and 6

// Store 14033CD30
// Sends a packet with a checksum after it. The original copies it into 1264 bytes on the stack, whatever its length: a voice
// message or a relayed one that another player made too long wrote over the return address. A packet that doesn't fit is
// dropped here, and counts as sent, as one lost on the way does: false would have the caller blame the connection.
bool Sys_SendPacket(int length, const unsigned char *data, netadr_t to)
{
	if (length < 0 || length > NET_MAX_DATAGRAM - 2)
		return true;
	unsigned char packet[NET_MAX_DATAGRAM];
	memcpy(packet, data, length);
	unsigned int sum = 0;
	for (int i = 0; i + 1 < length; i += 2)
		sum += data[i] << 8 | data[i + 1];
	if (length & 1)
		sum += data[length - 1];
	while (sum >> 16)
		sum = (sum & 0xFFFF) + (sum >> 16);
	packet[length] = static_cast<unsigned char>(~sum >> 8);
	packet[length + 1] = static_cast<unsigned char>(~sum);

	SOCKET s;
	switch (to.type)
	{
	case NA_IP:
		return BdSendPacket(length + 2, packet, to) >= 0;
	case NA_BROADCAST:
		s = ip_socket;
		break;
	case 5:
	case 6:
		s = data_148A8CD50;
		break;
	default:
		Com_Error(ERR_FATAL, "NET_SendPacket: bad address type %i", to.type);
		return false;
	}
	if (!s)
		return false;
	sockaddr_in address;
	NetadrToSockadr(&to, &address);
	return sendto(s, reinterpret_cast<const char *>(packet), length + 2, 0, &address, 16) >= 0;
}
