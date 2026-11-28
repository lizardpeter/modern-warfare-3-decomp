#pragma once

// Called on DLL_PROCESS_ATTACH, after hybrid address rebasing and under the loader lock.
// Keep this callback lightweight: no engine services, thread waits or DLL loading.
extern "C" void Enhanced_Init();
// Called once on the game thread, at the first initialized client input frame.
// This is a client/window readiness milestone, not a guarantee Com_Init has returned.
extern "C" void Enhanced_OnEngineReady();

// Internal one-shot dispatcher used by the client frame path.
void Enhanced_NotifyEngineReady();
