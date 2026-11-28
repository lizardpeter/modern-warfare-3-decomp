#include "enhanced/lifecycle.h"

// DLL-local, main-thread lifecycle latch. It is not an original engine global.
alignas(8) static unsigned long long s_enhancedEngineReadyNotified;

extern "C" void Enhanced_Init()
{
}

extern "C" void Enhanced_OnEngineReady()
{
}

// The input-frame path runs on the game thread. Set the latch before dispatch
// so even a reentrant notification cannot invoke the callback twice.
void Enhanced_NotifyEngineReady()
{
    if (s_enhancedEngineReadyNotified)
        return;
    s_enhancedEngineReadyNotified = 1;
    Enhanced_OnEngineReady();
}
