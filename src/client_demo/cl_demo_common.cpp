// client_demo/cl_demo_common.cpp: Store demo state and configuration.
#include "client_demo/cl_demo.h"

// 827CC3B8  client_demo/cl_demo_common.cpp:889  Store 1400B5740
clientDemoExeModeType CL_Demo_GetExeModeType()
{
	return CLIENT_DEMO_EXE_MODE_SHIP;
}

// 827CC3C0  client_demo/cl_demo_common.cpp:917  Store 1400B63B0
void CL_Demo_SetDemoState(LocalClientNum_t, int state)
{
	cl_demoState = state;
}

// 827CC4A8  client_demo/cl_demo_common.cpp:981  Store 1400B57B0
bool CL_Demo_IsIdle(LocalClientNum_t)
{
	return cl_demoState == 0;
}

// 827CC510  client_demo/cl_demo_common.cpp:993  Store 1400B57D0
bool CL_Demo_IsRecording(LocalClientNum_t)
{
	return cl_demoState == 1;
}

// 827CC568  client_demo/cl_demo_common.cpp:1005  Store 1400B57C0
bool CL_Demo_IsPlaying(LocalClientNum_t)
{
	return cl_demoState == 2;
}

// 827CD070  client_demo/cl_demo_common.cpp:1501  Store 1400B5750
int CL_Demo_GetMaxFps()
{
	return cl_demo_render_fps->current.integer;
}
