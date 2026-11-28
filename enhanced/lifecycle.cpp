#include "enhanced/lifecycle.h"
#include "gdk_store_result.h"

extern "C" void Enhanced_Init()
{
}

extern "C" void Enhanced_OnEngineReady()
{
    s_gdkStoreLicenseActive = 1;
}
