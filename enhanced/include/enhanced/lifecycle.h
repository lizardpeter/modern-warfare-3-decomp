#pragma once

// Called on DLL_PROCESS_ATTACH, after hybrid address rebasing and under the loader lock.
// Keep this callback lightweight: no engine services, thread waits or DLL loading.
extern "C" void Enhanced_Init();
// Called once on the game thread, immediately after multiplayer Com_Init returns.
extern "C" void Enhanced_OnEngineReady();
