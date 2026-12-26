// ui/menudef.h: the menus as the fast files load them (Store layouts: docs/assets/layouts.md, tools/assets/store_types.h).
#pragma once

struct Material;
struct itemDef_t;

struct rectDef_s
{
	float x, y, w, h;
	unsigned char horzAlign, vertAlign, pad[2];
};

struct windowDef_t
{
	const char *name;
	rectDef_s rect;        // on the screen; the game works it out from rectClient
	rectDef_s rectClient;  // as the menu gives it
	const char *group;
	int style, border, ownerDraw, ownerDrawFlags;
	float borderSize;
	int staticFlags, dynamicFlags, nextTime;
	float foreColor[4], backColor[4], borderColor[4], outlineColor[4], disableColor[4];
	Material *background;
};
static_assert(sizeof(windowDef_t) == 0xB0 && __builtin_offsetof(windowDef_t, background) == 0xA8, "windowDef_t");

enum MenuEventType : unsigned char
{
	EVENT_UNCONDITIONAL = 0,  // eventData is a script
};

struct MenuEventHandler
{
	const void *eventData;
	unsigned char eventType;
};
struct MenuEventHandlerSet
{
	int eventHandlerCount;
	MenuEventHandler **eventHandlers;
};
static_assert(sizeof(MenuEventHandler) == 0x10 && sizeof(MenuEventHandlerSet) == 0x10, "MenuEventHandler");

struct expressionEntry
{
	int type;      // 0 an operator, 1 an operand
	int pad;
	int dataType;  // the operator, or the operand's type: 0 int, 1 float, 2 string, 3 a function
	int pad2;
	union
	{
		int intVal;
		float floatVal;
		const char *string;
	};
};
struct Statement_s
{
	int numEntries;
	expressionEntry *entries;
	void *supportingData;
	unsigned char persistentState[0x68];  // the last result and when it was worked out
};
static_assert(sizeof(expressionEntry) == 0x18 && sizeof(Statement_s) == 0x80, "Statement_s");

struct editFieldDef_s
{
	float minVal, maxVal, stepVal, range;
	int maxChars, maxCharsGotoNext, maxPaintChars, paintOffset;
};
struct multiDef_s
{
	const char *dvarList[32];  // what is shown
	const char *dvarStr[32];   // the value, with strDef
	float dvarValue[32];       // the value, without
	int count, strDef;
};
static_assert(sizeof(multiDef_s) == 0x288, "multiDef_s");

enum itemType_t : int
{
	ITEM_TYPE_TEXT = 0,
	ITEM_TYPE_BUTTON = 1,
	ITEM_TYPE_EDITFIELD = 4,
	ITEM_TYPE_SLIDER = 10,
	ITEM_TYPE_YESNO = 11,
	ITEM_TYPE_MULTI = 12,
};

struct menuDef_t;
struct itemDef_t
{
	windowDef_t window;
	rectDef_s textRect;
	int type, dataType, alignment, fontEnum, textAlignMode;
	float textalignx, textaligny, textscale;
	int textStyle, gameMsgWindowIndex, gameMsgWindowMode;
	const char *text;
	int itemFlags;
	menuDef_t *parent;
	MenuEventHandlerSet *mouseEnterText, *mouseExitText, *mouseEnter, *mouseExit, *action, *accept, *onFocus, *hasFocus,
	    *leaveFocus;
	const char *dvar, *dvarTest;
	void *onKey;
	const char *enableDvar, *localVar;
	int dvarFlags;
	void *focusSound;
	float special;
	int cursorPos;
	union
	{
		editFieldDef_s *editField;
		multiDef_s *multi;
		void *data;
	} typeData;
	int floatExpressionCount;
	void *floatExpressions;
	Statement_s *visibleExp, *disabledExp, *textExp, *materialExp;
	float glowColor[4];
	bool decayActive;
	int fxBirthTime, fxLetterTime, fxDecayStartTime, fxDecayDuration, lastSoundPlayedTime;
	Statement_s *textAlignYExp;
};
static_assert(sizeof(itemDef_t) == 0x1F8 && __builtin_offsetof(itemDef_t, type) == 0xC4 &&
              __builtin_offsetof(itemDef_t, text) == 0xF0 && __builtin_offsetof(itemDef_t, action) == 0x128 &&
              __builtin_offsetof(itemDef_t, dvar) == 0x150 && __builtin_offsetof(itemDef_t, typeData) == 0x190 &&
              __builtin_offsetof(itemDef_t, visibleExp) == 0x1A8 && __builtin_offsetof(itemDef_t, textAlignYExp) == 0x1F0,
              "itemDef_t");

struct menuDef_t
{
	struct menuData_t *data;
	windowDef_t window;
	int itemCount;
	itemDef_t **items;
};
static_assert(sizeof(menuDef_t) == 0xC8 && __builtin_offsetof(menuDef_t, items) == 0xC0, "menuDef_t");

struct menuData_t
{
	int fullScreen;
	unsigned char unknown04[0xA8 - 4];
	int cursorItem;
	unsigned char unknownAC[0x74];
};
static_assert(sizeof(menuData_t) == 0x120, "menuData_t");
static_assert(__builtin_offsetof(menuDef_t, window.dynamicFlags) == 0x58, "menuDef_t::window.dynamicFlags");
