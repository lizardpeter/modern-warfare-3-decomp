// client/splitscreen.cpp: the Store build supports one local client.
#include "client_mp/client_mp.h"

// 8239CF58  client/splitscreen.cpp:414  Store 1400B4F80
bool CL_IsFirstActiveLocalClient(LocalClientNum_t localClientNum)
{
	return localClientNum == LOCAL_CLIENT_0;
}

// 8239C6A8  client/splitscreen.cpp:1797  Store 1400B4FA0
int CL_IsLocalClientDisconnected(LocalClientNum_t localClientNum)
{
	return clientUIActives[localClientNum].connectionState <= 2;
}

// 8239C8A8  client/splitscreen.cpp:1855  Store 1400B4F20
bool CL_AnyLocalClientStateActive()
{
	for (const clientUIActive_t &client : clientUIActives)
	{
		if (client.connectionState == STORE_CA_ACTIVE)
			return true;
	}
	return false;
}
