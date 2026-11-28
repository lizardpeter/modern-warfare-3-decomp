// bdNetStartParams as the Store build lays it out (x64, 2024 DemonWare): the TU1 Xbox 360 reference's fields
// (analysis/iw5mp_xenon/pdb/types.h) plus the host name lookup and UPnP configurations the Store's bdNet added
// (bdNetImpl::start, 14040F470, copies each).
#pragma once

struct BdString
{
	char *text;  // refcounted; the header sits 0x18 bytes before the text
};

template <typename T> struct BdArray
{
	T *data;
	unsigned capacity;
	unsigned size;
};

struct BdGetHostByNameConfig
{
	float timeout;
};

struct BdUPnPConfig
{
	float discoveryTimeout;
	float responseTimeout;
	float connectTimeout;
	unsigned runMode;
	unsigned discoveryRetries;
	bool disabled;
	unsigned char gatewayAddr[0x84];  // bdInetAddr
};

struct BdNetStartParams
{
	bool onlineGame;
	unsigned short gamePort;
	void *socket;
	BdArray<BdString> natTravHosts;
	unsigned short natTravPort;
	BdArray<void> localAddresses;  // bdInetAddr, 0x84 bytes each
	BdGetHostByNameConfig dnsConfig;
	BdUPnPConfig upnpConfig;
	bool useAnyIP;
};

static_assert(__builtin_offsetof(BdNetStartParams, natTravHosts) == 0x10);
static_assert(__builtin_offsetof(BdNetStartParams, natTravPort) == 0x20);
static_assert(__builtin_offsetof(BdNetStartParams, localAddresses) == 0x28);
static_assert(__builtin_offsetof(BdNetStartParams, dnsConfig) == 0x38);
static_assert(__builtin_offsetof(BdNetStartParams, upnpConfig) == 0x3C);
static_assert(__builtin_offsetof(BdNetStartParams, upnpConfig) + __builtin_offsetof(BdUPnPConfig, disabled) == 0x50);
static_assert(__builtin_offsetof(BdNetStartParams, useAnyIP) == 0xD8);
static_assert(sizeof(BdNetStartParams) == 0xE0);

extern "C" BdGetHostByNameConfig *BdInitGetHostByNameConfig(BdGetHostByNameConfig *config);
extern "C" BdUPnPConfig *BdInitUPnPConfig(BdUPnPConfig *config);
extern "C" BdString *BdInitStringFromCString(BdString *string, const char *text);
extern "C" void BdDestroyString(BdString *string);
extern "C" void BdAppendNatTravHost(BdArray<BdString> *hosts, const BdString *host);
extern "C" BdNetStartParams *BdInitNetStartParams(BdNetStartParams *params);
void BdInitNetStartParamsImpl(BdNetStartParams *params);
