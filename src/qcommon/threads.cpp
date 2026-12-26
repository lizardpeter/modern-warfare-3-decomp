#include <windows.h>
#include "qcommon/threads.h"

// 82519440  qcommon/threads.cpp:243  Store 140289470
void Sys_Sleep(int milliseconds)
{
	Sleep(milliseconds);
}

extern unsigned int g_cpuCount;
extern DWORD data_144B91290[11];
extern volatile int g_databaseStopServer;
extern volatile int g_suspendThreads;
extern volatile int g_serverContextOwnership;
extern volatile int g_mainThreadRequestServerOwnership;
extern HANDLE allowServerNetworkEvent;
extern DWORD g_networkOverrideThread;
extern HANDLE serverNetworkCompletedEvent;
extern HANDLE wakeDatabaseEvent;
extern HANDLE databaseCompletedEvent;
extern HANDLE resumedDatabaseEvent;
extern volatile int databaseCompletedEvent2;
extern HANDLE data_144B913F0;
extern HANDLE data_144B91400;
extern HANDLE data_144B91408;
extern HANDLE data_144B91410;
extern HANDLE data_144B91418;
extern volatile long g_renderWaitCount;
extern struct GfxBackEndData *volatile smpData;

// 82519630  qcommon/threads.cpp:301  Store 140288F30
unsigned int Sys_GetCpuCount()
{
	return g_cpuCount;
}

// 8251A890  qcommon/threads.cpp:2053  Store 1402891F0
bool Sys_IsMainThread()
{
	return GetCurrentThreadId() == data_144B91290[0];
}

// 8251A7B0  qcommon/threads.cpp:2025  Store 140289240
bool Sys_IsRenderThread()
{
	return GetCurrentThreadId() == data_144B91290[1];
}

// 8251A370  qcommon/threads.cpp:1536  Store 140289280
bool Sys_IsServerThread()
{
	return GetCurrentThreadId() == data_144B91290[4];
}

// 8251BF70  qcommon/threads.cpp:857  Store 140288D60
void Sys_CheckSuspendThread()
{
	if (g_suspendThreads)
		for (;;)
			Sleep(1);
}

// 82519FC0  qcommon/threads.cpp:1366  Store 140289260
int Sys_IsRendererReady2()
{
	return __atomic_load_n(&g_renderWaitCount, __ATOMIC_RELAXED) < 2;
}

// 82519FA8  qcommon/threads.cpp:1360  Store 140289270
int Sys_IsRendererReady()
{
	return smpData == nullptr;
}

// 82519E30  qcommon/threads.cpp:1299  Store 140289350
void *Sys_RendererSleep()
{
	return __atomic_exchange_n(&smpData, nullptr, __ATOMIC_SEQ_CST);
}

// 8251C2C8  qcommon/threads.cpp:1384  Store 140289CE0
void Sys_WakeRenderer(void *data)
{
	__atomic_fetch_add(&g_renderWaitCount, 1, __ATOMIC_SEQ_CST);
	smpData = static_cast<GfxBackEndData *>(data);
	SetEvent(data_144B91418);
	SetEvent(data_144B91410);
}

// 8251C238  qcommon/threads.cpp:1314  Store 140289330
void Sys_RenderCompleted()
{
	SetEvent(data_144B91410);
	__atomic_fetch_sub(&g_renderWaitCount, 1, __ATOMIC_SEQ_CST);
}

// 8251A040  qcommon/threads.cpp:1415  Store 140289310
void Sys_NotifyRenderer()
{
	SetEvent(data_144B91418);
}

// 8251C468  qcommon/threads.cpp:2228  Store 140288CF0
int Sys_CheckBackendEvent()
{
	Sys_CheckSuspendThread();
	return WaitForSingleObject(data_144B91418, 0) == WAIT_OBJECT_0;
}

// 8251C4A8  qcommon/threads.cpp:2237  Store 140289A00
void Sys_WaitBackendEvent()
{
	do
	{
		Sys_CheckSuspendThread();
	} while (WaitForSingleObject(data_144B91418, 10) != WAIT_OBJECT_0);
}

// 8251AA10  qcommon/threads.cpp:2108  Store 140289B60
int Sys_WaitForWorkerCmd()
{
	return WaitForSingleObject(data_144B91410, 1) == WAIT_OBJECT_0;
}

// 8251AA48  qcommon/threads.cpp:2119  Store 140289460
void Sys_SetWorkerCmdEvent()
{
	SetEvent(data_144B91410);
}

// 8251AA58  qcommon/threads.cpp:2130  Store 1402893A0
void Sys_ResetWorkerCmdEvent()
{
	ResetEvent(data_144B91410);
}

// 8251AE10  qcommon/threads.cpp:2338  Store 140289320
void Sys_ReleaseThreadOwnership()
{
	SetEvent(data_144B91400);
}

// 8251A6D0  qcommon/threads.cpp:1976  Store 140289210
int Sys_IsMainThreadReady()
{
	return WaitForSingleObject(data_144B91400, 0) == WAIT_OBJECT_0;
}

// 8251A678  qcommon/threads.cpp:1964  Store 140288EB0
int Sys_FinishRenderer()
{
	return WaitForSingleObject(data_144B91400, 0) != WAIT_OBJECT_0;
}

// 82519E60  qcommon/threads.cpp:1338  Store 140288EE0. Keep the Vulkan hook name for Sys_FrontEndSleep.
void sub_140288EE0()
{
	WaitForSingleObject(data_144B91408, INFINITE);
	ResetEvent(data_144B91400);
	SetEvent(data_144B91418);
	WaitForSingleObject(data_144B913F0, INFINITE);
}

// 8251A708  qcommon/threads.cpp:1996  Store 140289770
void Sys_StopRenderer()
{
	ResetEvent(data_144B91408);
	SetEvent(data_144B913F0);
}

// 8251A7A0  qcommon/threads.cpp:2014  Store 140289760
void Sys_StartRenderer()
{
	SetEvent(data_144B91408);
}

// Store 140289AD0
void sub_140289AD0()
{
	WaitForSingleObject(data_144B91400, INFINITE);
}

// 82519BA0  qcommon/threads.cpp:1107  Store 140289130
void Sys_InitServerEvents()
{
	g_mainThreadRequestServerOwnership = 1;
	SetEvent(allowServerNetworkEvent);
	SetEvent(serverNetworkCompletedEvent);
	g_networkOverrideThread = 0;
}

// 8251A0A8  qcommon/threads.cpp:1431  Store 140289480
void Sys_SleepServer()
{
	g_mainThreadRequestServerOwnership = 1;
}

// 8251A178  qcommon/threads.cpp:1460  Store 140289D20
void Sys_WakeServer()
{
	g_mainThreadRequestServerOwnership = 0;
	int expected = 2;
	__atomic_compare_exchange_n(&g_serverContextOwnership, &expected, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

// Store 140289D40
void sub_140289D40()
{
	g_mainThreadRequestServerOwnership = 0;
}

// 8251B588  qcommon/threads.cpp:2697  Store 140289400
void Sys_SetServerAllowNetworkEvent()
{
	SetEvent(allowServerNetworkEvent);
}

// 8251B598  qcommon/threads.cpp:2703  Store 140289360
void Sys_ResetServerAllowNetworkEvent()
{
	ResetEvent(allowServerNetworkEvent);
}

// 8251B760  qcommon/threads.cpp:2748  Store 1402899E0
void Sys_WaitAllowServerNetworkLoop()
{
	WaitForSingleObject(allowServerNetworkEvent, INFINITE);
}

// 8251B5A8  qcommon/threads.cpp:2709  Store 140289410
void Sys_SetServerNetworkCompletedEvent()
{
	g_networkOverrideThread = 0;
	SetEvent(serverNetworkCompletedEvent);
}

// 8251B650  qcommon/threads.cpp:2726  Store 140289370
void Sys_ResetServerNetworkCompletedEvent()
{
	g_networkOverrideThread = GetCurrentThreadId();
	ResetEvent(serverNetworkCompletedEvent);
}

// 8251B7F8  qcommon/threads.cpp:2755  Store 140289BD0
void Sys_WaitServerNetworkCompleted()
{
	WaitForSingleObject(serverNetworkCompletedEvent, INFINITE);
}

// 8251A618  qcommon/threads.cpp:1897  Store 140289300
void Sys_NotifyDatabase()
{
	SetEvent(wakeDatabaseEvent);
}

// 8251A3E0  qcommon/threads.cpp:1744  Store 140289750
void Sys_StartDatabase()
{
	ResetEvent(wakeDatabaseEvent);
}

// 8251A488  qcommon/threads.cpp:1780  Store 140289BF0
void Sys_WaitStartDatabase()
{
	WaitForSingleObject(wakeDatabaseEvent, INFINITE);
}

// 82519BF8  qcommon/threads.cpp:1219  Store 140289A50
void Sys_WaitDatabaseThread()
{
	WaitForSingleObject(resumedDatabaseEvent, INFINITE);
}

// 8251A5D0  qcommon/threads.cpp:1871  Store 140288D30
int Sys_CheckDatabase()
{
	return WaitForSingleObject(databaseCompletedEvent, 0) == WAIT_OBJECT_0;
}

// 8251A608  qcommon/threads.cpp:1884  Store 140289CD0
void Sys_WakeDatabase()
{
	ResetEvent(databaseCompletedEvent);
}

// 8251A3F0  qcommon/threads.cpp:1755  Store 140288E50
void Sys_DatabaseCompleted()
{
	g_databaseStopServer = 1;
	while (g_serverContextOwnership == 1)
		Sleep(1);
	SetEvent(databaseCompletedEvent);
}

// 8251A628  qcommon/threads.cpp:1910  Store 140288E30
void Sys_DatabaseCompleted2()
{
	g_databaseStopServer = 0;
	databaseCompletedEvent2 = 1;
}

// 8251A650  qcommon/threads.cpp:1932  Store 1402891E0
int Sys_IsDatabaseReady2()
{
	return databaseCompletedEvent2;
}

// 8251A660  qcommon/threads.cpp:1949  Store 140289CC0
void Sys_WakeDatabase2()
{
	databaseCompletedEvent2 = 0;
}

extern "C" unsigned int _tls_index;
extern void *data_144B91130[11][4];
extern void (*data_144B912D0[11])(unsigned int);
extern HANDLE data_144B91330[11];
extern int data_144B91388[11];
extern HANDLE data_144B913D8;
extern const char *data_1405686F0[11];
void SetThreadName(DWORD threadId, const char *name);
void Com_InitThreadData(int context);
unsigned int Sys_Milliseconds();

static void **Sys_ThreadValues()
{
	unsigned char **slots;
	__asm__ volatile("movq %%gs:0x58, %0" : "=r"(slots));
	return *reinterpret_cast<void ***>(slots[_tls_index] + 0x20);
}

// 8251A9B0  qcommon/threads.cpp:2089  Store 140288F40
void *Sys_GetValue(int key)
{
	return Sys_ThreadValues()[key];
}

// 8251A950  qcommon/threads.cpp:2074  Store 140289430
void Sys_SetValue(int key, void *value)
{
	Sys_ThreadValues()[key] = value;
}

// 82519940  qcommon/threads.cpp:986  Store 140289930
DWORD WINAPI Sys_ThreadMain(void *parameter)
{
	unsigned char **slots;
	__asm__ volatile("movq %%gs:0x58, %0" : "=r"(slots));
	const unsigned int context = (unsigned int)(unsigned long long)parameter;
	SetThreadName(0xffffffff, data_1405686F0[context]);
	*reinterpret_cast<void ***>(slots[_tls_index] + 0x20) = data_144B91130[context];
	Com_InitThreadData(context);
	data_144B912D0[context](context);
	return 0;
}

// 825199F0  qcommon/threads.cpp:1012  Store 140288D90
void Sys_CreateThread(void (*entry)(unsigned int), unsigned int context)
{
	data_144B912D0[context] = entry;
	data_144B91330[context] = CreateThread(nullptr, 0, Sys_ThreadMain, (void *)(unsigned long long)context,
	                                     CREATE_SUSPENDED, &data_144B91290[context]);
	SetThreadName(data_144B91290[context], data_1405686F0[context]);
	data_144B91388[context] = -1;
}

// 82519D50  qcommon/threads.cpp:1272  Store 140289890
void Sys_SuspendThread(unsigned int context)
{
	SuspendThread(data_144B91330[context]);
}

// 82519DC0  qcommon/threads.cpp:1284  Store 1402893B0
void Sys_ResumeThread(unsigned int context)
{
	ResumeThread(data_144B91330[context]);
}

static bool Sys_StartThread(void (*entry)(unsigned int), unsigned int context, int priority)
{
	Sys_CreateThread(entry, context);
	if (!data_144B91330[context])
		return false;
	if (priority)
		SetThreadPriority(data_144B91330[context], priority);
	Sys_ResumeThread(context);
	return true;
}

// 8251BFF8  qcommon/threads.cpp:1076  Store 140289590
bool Sys_SpawnRenderThread(void (*entry)(unsigned int))
{
	data_144B913F0 = CreateEventA(nullptr, 0, 0, nullptr);
	data_144B91400 = CreateEventA(nullptr, 1, 0, nullptr);
	data_144B91408 = CreateEventA(nullptr, 1, 1, nullptr);
	data_144B91418 = CreateEventA(nullptr, 0, 0, nullptr);
	return Sys_StartThread(entry, 1, 0);
}

// 82519CB8  qcommon/threads.cpp:1239  Store 140289720
bool Sys_SpawnWorkerThread(void (*entry)(unsigned int), unsigned int index)
{
	Sys_CreateThread(entry, index + 2);
	return data_144B91330[index + 2] != nullptr;
}

// 8251C0C0  qcommon/threads.cpp:1132  Store 140289630
bool Sys_SpawnServerThread(void (*entry)(unsigned int))
{
	allowServerNetworkEvent = CreateEventA(nullptr, 1, 1, nullptr);
	serverNetworkCompletedEvent = CreateEventA(nullptr, 1, 1, nullptr);
	return Sys_StartThread(entry, 4, 1);
}

// 8251B490  qcommon/threads.cpp:2562  Store 140289490
bool Sys_SpawnCinematicsThread(void (*entry)(unsigned int))
{
	return Sys_StartThread(entry, 5, 0);
}

// 8251C188  qcommon/threads.cpp:1174  Store 1402894C0
bool Sys_SpawnDatabaseThread(void (*entry)(unsigned int))
{
	wakeDatabaseEvent = CreateEventA(nullptr, 1, 0, nullptr);
	databaseCompletedEvent = CreateEventA(nullptr, 1, 1, nullptr);
	resumedDatabaseEvent = CreateEventA(nullptr, 1, 1, nullptr);
	return Sys_StartThread(entry, 6, -1);
}

// 8251B090  qcommon/threads.cpp:2406  Store 1402896B0
bool Sys_SpawnStreamThread(void (*entry)(unsigned int))
{
	data_144B913D8 = CreateEventA(nullptr, 1, 0, nullptr);
	return Sys_StartThread(entry, 7, 2);
}

// 8251B510  qcommon/threads.cpp:2673  Store 140289560
bool Sys_SpawnMjpegThread(void (*entry)(unsigned int))
{
	return Sys_StartThread(entry, 10, 0);
}

// 82519C58  qcommon/threads.cpp:1226  Store 140288F70
void Sys_InitCmdEvents()
{
	data_144B91410 = CreateEventA(nullptr, 1, 0, nullptr);
}

// 8251A5C0  qcommon/threads.cpp:1849  Store 1402898B0
void Sys_SyncDatabase()
{
	WaitForSingleObject(databaseCompletedEvent, INFINITE);
}

// 8251A0B8  qcommon/threads.cpp:1442  Store 140289B90
int Sys_WaitServer()
{
	int expected = 0;
	__atomic_compare_exchange_n(&g_serverContextOwnership, &expected, 2, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
	if (expected != 1)
		return 1;
	Sleep(1);
	return 0;
}

// 8251A210  qcommon/threads.cpp:1495  Store 140289C10
int Sys_WaitStartServer(int timeout)
{
	unsigned int start = timeout ? Sys_Milliseconds() : 0;
	do
	{
		if (!g_mainThreadRequestServerOwnership && !g_databaseStopServer)
		{
			int expected = 0;
			__atomic_compare_exchange_n(&g_serverContextOwnership, &expected, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
			if (expected != 2 && !g_mainThreadRequestServerOwnership && !g_databaseStopServer)
				return 1;
		}
		int expected = 1;
		__atomic_compare_exchange_n(&g_serverContextOwnership, &expected, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
		if (!timeout)
			break;
		Sleep(1);
	} while ((int)(Sys_Milliseconds() - start) < timeout);
	return 0;
}
