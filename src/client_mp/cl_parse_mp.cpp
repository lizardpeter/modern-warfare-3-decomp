// client_mp/cl_parse_mp.cpp: fields from the client configuration strings.
#include "client_mp/client_mp.h"

#include <stdlib.h>

// 823516A0  client_mp/cl_parse_mp.cpp:1228  Store 1400D3C70
void CL_ServerIdChanged(LocalClientNum_t localClientNum)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	cls.serverId = atoi(CL_GetConfigString(3));
	cl->serverId = cls.serverId;
}
