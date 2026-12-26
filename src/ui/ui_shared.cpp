// ui/ui_shared.cpp: the Store build's code, as far as it is reconstructed.
#include <string.h>

#include "ui/ui_shared.h"
#include "ui/menudef.h"
#include "ui_mp/ui_main_mp.h"
#include "universal/q_shared.h"

// Store 1402F2B10  ui/ui_shared.cpp
// Copies srcString to destString (at most destSize - 1 characters), replacing each [{directive}] with what
// ProcessStringDirective makes of it. The directive's characters go into a 256-byte buffer with no bound (B0030):
// a longer directive writes past it on the stack. The reference's asserts and its error prints for an empty or
// unterminated directive aren't in the Store build.
void UI_ReplaceDirective(int localClientNum, const char *srcString, char *destString, int destSize)
{
	char directive[256];
	char result[256];
	char *end = destString + destSize;
	char *out = destString;
	char *dir = directive;
	bool inDirective = false;
	end[-1] = 0;
	char c = *srcString;
	for (;;)
	{
		if (!c || out >= end - 1)
		{
			if (out < end)
				*out = 0;
			return;
		}
		if (c == '[' && srcString[1] == '{')
		{
			++srcString;
			dir = directive;
			inDirective = true;
			memset(directive, 0, sizeof(directive));
		}
		else if (c == '}' && srcString[1] == ']')
		{
			++srcString;
			inDirective = false;
			if (dir != directive)
			{
				ProcessStringDirective(localClientNum, directive, result, sizeof(result));
				I_strncpyz(out, result, (int)(destString - out) + destSize);
				while (*out)
					++out;
			}
		}
		else if (inDirective)
			*dir++ = c;
		else
			*out++ = c;
		c = *++srcString;
	}
}

void sub_14001DC20(void *localVars);  // UILocalVar_Init is empty in the Store build

// 825BB7F0  ui/ui_shared.cpp:352  Store 1402EE940
void Menu_Setup(UiContext *dc)
{
	dc->menuCount = 0;
	dc->openMenuCount = 0;
	dc->paintFull = 0;
	sub_14001DC20(dc->localVars);
}

// 825BC7F0  ui/ui_shared.cpp:1084  Store 1402EFA00
int Menus_RemoveFromOpenStack(UiContext *dc, menuDef_t *menu)
{
	for (int i = dc->openMenuCount - 1; i >= 0; --i)
	{
		if (dc->menuStack[i] == menu)
		{
			--dc->openMenuCount;
			for (; i < dc->openMenuCount; ++i)
				dc->menuStack[i] = dc->menuStack[i + 1];
			return 1;
		}
	}
	return 0;
}

// 825BC9B8  ui/ui_shared.cpp:1145  Store 1402EF520
int Menus_MenuIsInStack(UiContext *dc, menuDef_t *menu)
{
	for (int i = dc->openMenuCount - 1; i >= 0; --i)
	{
		if (dc->menuStack[i] == menu)
			return 1;
	}
	return 0;
}

// 825BCA70  ui/ui_shared.cpp:1162  Store 1402EEEE0
menuDef_t *Menus_FindByName(UiContext *dc, const char *name)
{
	for (int i = 0; i < dc->menuCount; ++i)
	{
		if (!I_stricmp(dc->Menus[i]->window.name, name))
			return dc->Menus[i];
	}
	return nullptr;
}

// The Store has a single local client's dynamicFlags word in each window.
enum
{
	WINDOW_HASFOCUS = 2,
	WINDOW_VISIBLE = 4,
};

// 825C6F30  ui/ui_shared.cpp:10366  Store 1402ECB80
menuDef_t *Menu_GetFocused(UiContext *dc)
{
	for (int i = dc->openMenuCount - 1; i >= 0; --i)
	{
		menuDef_t *menu = dc->menuStack[i];
		int flags = menu->window.dynamicFlags;
		if ((flags & WINDOW_VISIBLE) && (flags & WINDOW_HASFOCUS))
			return menu;
	}
	return nullptr;
}

// 825C7028  ui/ui_shared.cpp:10380  Store 1402ECD20
menuDef_t *Menu_GetTopOfStack(UiContext *dc, int offset)
{
	int index = dc->openMenuCount - offset - 1;
	return index < 0 ? nullptr : dc->menuStack[index];
}

// 825C71F8  ui/ui_shared.cpp:10452  Store 1402EE960
int Menus_AnyFullScreenVisible(UiContext *dc)
{
	for (int i = dc->openMenuCount - 1; i >= 0; --i)
	{
		menuDef_t *menu = dc->menuStack[i];
		if ((menu->window.dynamicFlags & WINDOW_VISIBLE) && menu->data->fullScreen)
			return 1;
	}
	return 0;
}

// 825C7608  ui/ui_shared.cpp:10787  Store 1402EC8E0
int Menu_Count(UiContext *dc)
{
	return dc->menuCount;
}
