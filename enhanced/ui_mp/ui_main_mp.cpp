// enhanced/ui_mp/ui_main_mp.cpp: the menus without the build number in the corner (P0019).
//
// The original draws "2.0.3" (the short version and the build) in the bottom right of every menu while
// disconnected. As black-ops-2-decomp's P0017 (ui_drawBuildNumber off by default), it is drawn only with
// ui_drawBuildNumber set: archived, default off, registered the first time a menu is drawn (a value the config set
// before that is kept). Everything else is the original's (src/ui_mp/ui_main_mp.cpp).
#include "ui_mp/ui_main_mp.h"

extern UiContext g_uiDC;
extern int g_clientConnectionState;
extern int g_uiActiveMenu;
extern Material *g_uiCursorMaterial;

int Menu_Count(UiContext *dc);
void Menu_PaintAll(UiContext *dc);
menuDef_t *Menu_GetFocused(UiContext *dc);
unsigned char sub_1400B4EF0();
const ScreenPlacement *ScrPlace_GetActivePlacement(int localClientNum);
void UI_DrawHandlePic(const ScreenPlacement *placement, float x, float y, float w, float h, int horzAlign,
                      int vertAlign, const float *color, Material *material);
bool Dvar_GetBool(const char *dvarName);
unsigned char sub_1400C42A0(int localClientNum);
bool Key_IsCatcherActive(int localClientNum, int mask);
void Key_RemoveCatcher(int localClientNum, int andMask);
void sub_14001DC20(int localClientNum);

static const dvar_t *ui_drawBuildNumber;

static bool UI_ShouldDrawBuildNumber()
{
	if (!ui_drawBuildNumber)
		ui_drawBuildNumber = Dvar_RegisterBool("ui_drawBuildNumber", false, DVAR_ARCHIVE,
		                                       "Draw the build number in the menus");
	return ui_drawBuildNumber->current.enabled;
}

// Store 1402FC8B0
void UI_RefreshViewport(int localClientNum)
{
	if (Menu_Count(&g_uiDC) > 0)
	{
		Menu_PaintAll(&g_uiDC);
		if (sub_1400B4EF0() && !g_clientConnectionState && UI_ShouldDrawBuildNumber())
			UI_DrawBuildNumber(localClientNum);
		if (g_uiDC.cursorVisible && !Dvar_GetBool("cl_bypassMouseInput") &&
		    (g_uiActiveMenu != 6 || sub_1400C42A0(localClientNum)) && Key_IsCatcherActive(localClientNum, 0x10))
		{
			const ScreenPlacement *placement = ScrPlace_GetActivePlacement(localClientNum);
			const float w = placement->scaleVirtualToReal[0] * 32.0f / placement->scaleVirtualToFull[0];
			const float h = placement->scaleVirtualToReal[1] * 32.0f / placement->scaleVirtualToFull[1];
			UI_DrawHandlePic(placement, g_uiDC.cursorX - w * 0.5f, g_uiDC.cursorY - h * 0.5f, w, h, 4, 4, nullptr,
			                 g_uiCursorMaterial);
		}
	}
	if (!Menu_GetFocused(&g_uiDC) && Key_IsCatcherActive(localClientNum, 0x10))
		Key_RemoveCatcher(localClientNum, ~0x10);
	sub_14001DC20(g_uiDC.localClientNum);
}
