// bdNetStartParams::bdNetStartParams (Store 140410970; DemonWare/bdNet/bdNetStartParams.cpp in the reference).
#include "DW/bd_net_start.h"

// 140410970  DemonWare/bdNet/bdNetStartParams.cpp
void BdInitNetStartParamsImpl(BdNetStartParams *params)
{
	params->onlineGame = false;
	params->gamePort = 3074;
	params->socket = nullptr;
	params->natTravHosts = {};
	params->localAddresses = {};
	BdInitGetHostByNameConfig(&params->dnsConfig);
	BdInitUPnPConfig(&params->upnpConfig);
	params->useAnyIP = true;
	static const char *const hosts[] = {
		"stun.us.demonware.net", "stun.eu.demonware.net", "stun.jp.demonware.net", "stun.au.demonware.net",
	};
	for (const char *name : hosts)
	{
		BdString host;
		BdInitStringFromCString(&host, name);
		BdAppendNatTravHost(&params->natTravHosts, &host);
		BdDestroyString(&host);
	}
	params->natTravPort = 3074;
}

extern "C" BdNetStartParams *BdInitNetStartParams(BdNetStartParams *params)
{
	BdInitNetStartParamsImpl(params);
	return params;
}
