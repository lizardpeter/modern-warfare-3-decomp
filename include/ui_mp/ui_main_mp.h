// ui_mp/ui_main_mp.h, as far as the reconstruction needs it (the Store build's layouts, from its accesses).
#pragma once

#include "qcommon/dvar.h"

struct ScreenPlacement
{
	float scaleVirtualToReal[2];
	float scaleVirtualToFull[2];
};

struct Font_s;
struct Material;

// uiInfo.uiDC (14890FF80): only the fields UI_RefreshViewport reads.
struct UiContext
{
	int localClientNum;
	unsigned char unknown04[0x0C];
	float cursorX;  // +0x10
	float cursorY;  // +0x14
	unsigned char unknown18[0x04];
	int cursorVisible;  // +0x1C
};
static_assert(__builtin_offsetof(UiContext, cursorX) == 0x10, "UiContext::cursorX");
static_assert(__builtin_offsetof(UiContext, cursorVisible) == 0x1C, "UiContext::cursorVisible");

void UI_RefreshViewport(int localClientNum);
void UI_DrawBuildNumber(int localClientNum);
