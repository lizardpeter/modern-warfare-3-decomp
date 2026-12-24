#include "enhanced/lifecycle.h"
#include "enhanced/unlock_all.h"
#include "gdk/gdk_player.h"

extern "C" void Enhanced_Init()
{
}

extern "C" void Enhanced_OnEngineReady()
{
    s_gdkStoreLicenseActive = 1;
    UnlockAll_Init();
}
