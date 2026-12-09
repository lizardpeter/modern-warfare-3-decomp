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
