// ui/ui_shared.h, as far as the reconstruction needs it.
#pragma once

// Expands the [{directive}] markers in a localized string (key bindings and the like) into dest (destSize bytes).
void UI_ReplaceDirective(int localClientNum, const char *srcString, char *destString, int destSize);
void ProcessStringDirective(int localClientNum, const char *directive, char *result, int resultSize);

struct menuDef_t;
struct UiContext;
void Menu_Setup(UiContext *dc);
int Menus_RemoveFromOpenStack(UiContext *dc, menuDef_t *menu);
int Menus_MenuIsInStack(UiContext *dc, menuDef_t *menu);
menuDef_t *Menus_FindByName(UiContext *dc, const char *name);
menuDef_t *Menu_GetFocused(UiContext *dc);
menuDef_t *Menu_GetTopOfStack(UiContext *dc, int offset);
int Menus_AnyFullScreenVisible(UiContext *dc);
int Menu_Count(UiContext *dc);
