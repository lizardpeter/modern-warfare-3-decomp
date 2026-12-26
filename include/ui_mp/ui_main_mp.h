// ui_mp/ui_main_mp.h, as far as the reconstruction needs it (the Store build's layouts, from its accesses).
#pragma once

#include "qcommon/dvar.h"

struct ScreenPlacement
{
	float scaleVirtualToReal[2];
	float scaleVirtualToFull[2];
};

struct Font_s;
struct menuDef_t;
struct Material;

// uiInfo.uiDC (14890FF80): as far as it is known.
struct UiContext
{
	int localClientNum;
	unsigned char unknown04[0x0C];
	float cursorX;  // +0x10
	float cursorY;  // +0x14
	unsigned char unknown18[0x04];
	int cursorVisible;  // +0x1C
	int paintFull;
	unsigned char unknown24[0x38 - 0x24];
	menuDef_t *Menus[640];  // +0x38
	int menuCount;          // +0x1438
	menuDef_t *menuStack[16];
	int openMenuCount;
	unsigned char unknown14C4[4];
	unsigned char localVars[1];  // start only, passed to the empty UILocalVar_Init stub
};
static_assert(__builtin_offsetof(UiContext, cursorX) == 0x10, "UiContext::cursorX");
static_assert(__builtin_offsetof(UiContext, cursorVisible) == 0x1C, "UiContext::cursorVisible");
static_assert(__builtin_offsetof(UiContext, menuCount) == 0x1438, "UiContext::menuCount");
static_assert(__builtin_offsetof(UiContext, menuStack) == 0x1440, "UiContext::menuStack");
static_assert(__builtin_offsetof(UiContext, openMenuCount) == 0x14C0, "UiContext::openMenuCount");
static_assert(__builtin_offsetof(UiContext, localVars) == 0x14C8, "UiContext::localVars");

void UI_RefreshViewport(int localClientNum);
void UI_DrawBuildNumber(int localClientNum);
int UI_IsFullscreen(int localClientNum);
