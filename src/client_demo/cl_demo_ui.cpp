// client_demo/cl_demo_ui.cpp: demo film segments.
#include "client_demo/cl_demo.h"

// 827DFA70  client_demo/cl_demo_ui.cpp:698  Store 1400C3EF0
int CL_Demo_GetSegmentCount()
{
	return CL_Demo_IsPlaybackMemoryAllocated() ? CL_Demo_GetPlaybackData()->segmentCount : 0;
}
