// win32/win_net.cpp: the PC network layer (Store build), in progress.
#include "win32/win_net.h"

#include <string.h>

// Store 14033C6D0. Connects to net_socksServer:net_socksPort over TCP, negotiates SOCKS5 (RFC 1928) with no
// authentication, or username/password (RFC 1929) when either dvar is set, and asks for a UDP association for `port`;
// on success the relay's address is in socksRelayAddr and usingSocks is set. Quake 3's NET_OpenSocks with its
// messages left out (the Store build keeps only the WSAGetLastError calls). The original's flaws, kept:
// - username and password are copied into the 64-byte stack buffer with no length check (B0019);
// - with credentials, the method request is [5, 2, 2, ?]: the second method byte is never written and goes out as
//   whatever was on the stack (B0020);
// - a failed send of the association request is noted and then ignored, and the socket is never closed on failure;
// - the association reply needs only 2 bytes: the relay's address and port are read from the buffer whatever the
//   reply's length (B0021).
void NET_OpenSocks(int port)
{
	unsigned char buf[64];

	usingSocks = 0;
	socks_socket = socket(2, 1, 6);  // AF_INET, SOCK_STREAM, IPPROTO_TCP
	if (socks_socket == INVALID_SOCKET)
	{
		WSAGetLastError();
		return;
	}
	hostent *h = gethostbyname(net_socksServer->current.string);
	if (!h)
	{
		WSAGetLastError();
		return;
	}
	if (h->h_addrtype != 2)
		return;
	sockaddr_in address;
	address.sin_family = 2;
	address.sin_addr = *(unsigned int *)h->h_addr_list[0];
	address.sin_port = htons((unsigned short)net_socksPort->current.integer);
	if (connect(socks_socket, &address, 16) == SOCKET_ERROR)
	{
		WSAGetLastError();
		return;
	}

	int len;
	bool rfc1929 = *net_socksUsername->current.string || *net_socksPassword->current.string;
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
		buf[2] = 2;  // B0020: buf[3] is never written
		len = 4;
	}
	if (send(socks_socket, (const char *)buf, len, 0) == SOCKET_ERROR)
	{
		WSAGetLastError();
		return;
	}
	len = recv(socks_socket, (char *)buf, 64, 0);
	if (len == SOCKET_ERROR)
	{
		WSAGetLastError();
		return;
	}
	if (len != 2 || buf[0] != 5)
		return;
	if (buf[1])
	{
		if (buf[1] != 2)
			return;
		size_t ulen = strlen(net_socksUsername->current.string);
		size_t plen = strlen(net_socksPassword->current.string);
		buf[0] = 1;
		buf[1] = (unsigned char)ulen;
		if (ulen)
			memcpy(&buf[2], net_socksUsername->current.string, ulen);  // B0019
		buf[2 + ulen] = (unsigned char)plen;
		if (plen)
			memcpy(&buf[3 + ulen], net_socksPassword->current.string, plen);
		if (send(socks_socket, (const char *)buf, (int)(3 + ulen + plen), 0) == SOCKET_ERROR)
		{
			WSAGetLastError();
			return;
		}
		len = recv(socks_socket, (char *)buf, 64, 0);
		if (len == SOCKET_ERROR)
		{
			WSAGetLastError();
			return;
		}
		if (len != 2 || buf[0] != 1 || buf[1] != 0)
			return;
	}

	// UDP ASSOCIATE from 0.0.0.0:port
	buf[0] = 5;
	buf[1] = 3;
	buf[2] = 0;
	buf[3] = 1;
	*(unsigned int *)&buf[4] = 0;
	*(unsigned short *)&buf[8] = htons((unsigned short)port);
	if (send(socks_socket, (const char *)buf, 10, 0) == SOCKET_ERROR)
		WSAGetLastError();
	len = recv(socks_socket, (char *)buf, 64, 0);
	if (len == SOCKET_ERROR)
	{
		WSAGetLastError();
		return;
	}
	if (len < 2 || buf[0] != 5 || buf[1] != 0 || buf[3] != 1)
		return;
	socksRelayAddr.ip = *(unsigned int *)&buf[4];
	socksRelayAddr.port = *(unsigned short *)&buf[8];
	socksRelayAddr.unknown8 = 0;
	socksRelayAddr.type = 2;
	usingSocks = 1;
}
