// ui_mp/ui_main_mp.cpp: the menus' per-frame refresh.
//
// Each function: the reference VA (iw5mp_xenon) and original line from its PDB, then the Store VA (iw5mp_ship,
// records/names.tsv). The Store build is the behaviour reproduced.
#include "ui_mp/ui_main_mp.h"
#include "ui/ui_shared.h"
#include "client_mp/client_mp.h"

extern UiContext g_uiDC;                    // uiInfo.uiDC
extern int g_clientConnectionState;         // clientUIActives[0].connectionState (0: disconnected)
extern int g_uiActiveMenu;
extern const dvar_t *ui_buildSize;
extern const dvar_t *ui_buildLocation;
extern const dvar_t *ui_smallFont;
extern const dvar_t *ui_bigFont;
extern const dvar_t *ui_extraBigFont;
extern Font_s *g_uiBigFont, *g_uiSmallFont, *g_uiTextFont, *g_uiExtraBigFont;  // sharedUiInfo.assets
extern Material *g_uiCursorMaterial;
extern const float g_buildNumberColor[4];

void Menu_PaintAll(UiContext *dc);
unsigned char sub_1400B4EF0();  // CL_AllLocalClientsDisconnected
const ScreenPlacement *ScrPlace_GetActivePlacement(int localClientNum);
float sub_1400B48F0();          // the HUD's splitscreen scale (cg_hudSplitscreenScale)
int getBuildNumberAsInt();
const char *va(const char *format, ...);
void UI_DrawText(const ScreenPlacement *placement, const char *text, int maxChars, Font_s *font, float x, float y,
                 int horzAlign, int vertAlign, float scale, const float *color, int style);
void UI_DrawHandlePic(const ScreenPlacement *placement, float x, float y, float w, float h, int horzAlign,
                      int vertAlign, const float *color, Material *material);
bool Dvar_GetBool(const char *dvarName);
unsigned char sub_1400C42A0(int localClientNum);
bool Key_IsCatcherActive(int localClientNum, int mask);
void Key_RemoveCatcher(int localClientNum, int andMask);
void sub_14001DC20(int localClientNum);  // UI_KeyboardUpdate: nothing to do on PC

// 825A66C8  ui_mp/ui_main_mp.cpp:1059  (inlined in the Store build, at 1402FC8F5)
// The build number ("2.0.3": the short version and the build) in the menus, in the font closest to ui_buildSize.
void UI_DrawBuildNumber(int localClientNum)
{
	const float size = ui_buildSize->current.value;
	const float x = ui_buildLocation->current.vector[0];
	const float y = ui_buildLocation->current.vector[1];
	const ScreenPlacement *placement = ScrPlace_GetActivePlacement(localClientNum);
	const float scale = sub_1400B48F0() * size * placement->scaleVirtualToReal[1];
	// as the original compares (a NaN scale takes the text or big font)
	Font_s *font;
	if (ui_smallFont->current.value >= scale)
		font = g_uiSmallFont;
	else if (scale >= ui_extraBigFont->current.value)
		font = g_uiExtraBigFont;
	else
		font = scale >= ui_bigFont->current.value ? g_uiBigFont : g_uiTextFont;
	const char *text = va("%s.%i", "2.0", getBuildNumberAsInt());
	UI_DrawText(ScrPlace_GetActivePlacement(localClientNum), text, 64, font, x, y, 3, 0, size,
	            g_buildNumberColor, 0);
}

// 825B3730  ui_mp/ui_main_mp.cpp:1080  Store 1402FC8B0
// The open menus, the build number while disconnected, and the menu cursor; drops the UI key catcher when no menu
// has the focus.
void UI_RefreshViewport(int localClientNum)
{
	if (Menu_Count(&g_uiDC) > 0)
	{
		Menu_PaintAll(&g_uiDC);
		if (sub_1400B4EF0() && !g_clientConnectionState)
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

// 825AAA80  ui_mp/ui_main_mp.cpp:8155  Store 1402F9A30
uiMenuCommand_t UI_GetActiveMenu(LocalClientNum_t)
{
	return (uiMenuCommand_t)g_uiActiveMenu;
}

// 825AB9B8  ui_mp/ui_main_mp.cpp:8628  Store 1402FAF20
int UI_IsFullscreen(int localClientNum)
{
	(void)localClientNum;
	return Menus_AnyFullScreenVisible(&g_uiDC);
}
