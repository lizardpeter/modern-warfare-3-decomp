// ui/ui_shared.h, as far as the reconstruction needs it.
#pragma once

// Expands the [{directive}] markers in a localized string (key bindings and the like) into dest (destSize bytes).
void UI_ReplaceDirective(int localClientNum, const char *srcString, char *destString, int destSize);
void ProcessStringDirective(int localClientNum, const char *directive, char *result, int resultSize);
