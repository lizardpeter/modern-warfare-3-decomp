// enhanced/ui/options_menu.cpp: the enhanced build's settings in the game's options (P0049), as black-ops-2-decomp's
// P0024.
//
// OPTIONS > VIDEO gets a last line, ENHANCED OPTIONS, which opens a page of its own: the player's name, the field of view,
// the mouse sensitivity, the frame cap, the frame rate counter and the microphone's mute. In a match as well as in the main
// menu. And LOOK's mouse sensitivity slider sets m_sens: it set `sensitivity`, which turns nothing since P0002.
//
// MW3's menus are data in the fast files (menuDef_t and its items), which the signature check keeps as they are, so this is
// put together in memory from the game's own: the page is ADVANCED VIDEO's background, heading and back button, and each
// line a copy of one of its lines, so fonts, sounds, highlight and keys are the game's. It happens as a menu is
// opened (Menus_Open): the menus are loaded again with each map, and by then the ones to copy are there. A copy
// points into the menus it was made from, so it is made again whenever those are new.
#include <stdlib.h>
#include <string.h>

#include "enhanced/options_menu.h"
#include "qcommon/dvar.h"
#include "ui/menudef.h"
#include "ui_mp/ui_main_mp.h"

extern UiContext g_uiDC;

menuDef_t *Menus_FindByName(UiContext *dc, const char *name);
void Menus_Open(UiContext *dc, menuDef_t *menu, int keepPriority);
float CL_MouseSensitivity();  // registers m_sens
extern const dvar_t *m_sens;
void Dvar_SetFromStringByName(const char *dvarName, const char *string);
int sprintf(char *buffer, const char *format, ...);

namespace
{
struct Choice
{
	float value;
	const char *text;
	const char *name;  // an enum's: the menu sets and compares one by its name
};

// A field writes its text into its dvar with every key, and a number's comes back as the number: "2." is "2" again, so no
// decimals could be typed. The field has a text of its own, and what it says goes to m_sens (OptionsMenu_Frame).
const char kSensitivityText[] = "ui_m_sens";
const dvar_t *s_sensitivityText;
char s_sensitivityTaken[16];  // the text m_sens was last set to, or shows

const Choice kFov[] = {{65, "65"},   {70, "70"},   {75, "75"},   {80, "80"},   {85, "85"},
                       {90, "90"},   {95, "95"},   {100, "100"}, {105, "105"}, {110, "110"},
                       {115, "115"}, {119.262447f, "119 (default)"}, {120, "120"}};
const Choice kMaxFps[] = {{60, "60"},   {75, "75"},   {120, "120"}, {144, "144"}, {165, "165"},
                          {180, "180"}, {240, "240"}, {300, "300"}, {333, "333 (default)"}, {360, "360"},
                          {480, "480"}, {500, "500"}, {1000, "1000"}, {0, "Unlimited"}};
const Choice kDrawFps[] = {{0, "Off", "Off"},
                           {1, "Simple", "Simple"},
                           {2, "With range", "SimpleRanges"},
                           {3, "Detailed", "Verbose"},
                           {4, "Detailed, with position", "Verbose+Viewpos"}};

struct Line
{
	const char *name;   // of its items: which line has the focus
	const char *label;
	const char *dvar;
	itemType_t type;
	const Choice *choices;
	int choiceCount;
	int maxChars;       // of an edit field
};
#define CHOICES(a) a, (int)(sizeof(a) / sizeof(a[0]))
const Line kLines[] = {
	{"enhanced_name", "PLAYER NAME", "name", ITEM_TYPE_EDITFIELD, nullptr, 0, 15},
	{"enhanced_fov", "FIELD OF VIEW", "cg_fovMW2019", ITEM_TYPE_MULTI, CHOICES(kFov), 0},
	{"enhanced_sens", "MOUSE SENSITIVITY", kSensitivityText, ITEM_TYPE_EDITFIELD, nullptr, 0, 8},
	{"enhanced_maxfps", "MAX FPS", "com_maxfps", ITEM_TYPE_MULTI, CHOICES(kMaxFps), 0},
	{"enhanced_drawfps", "FPS COUNTER", "cg_drawFPS", ITEM_TYPE_MULTI, CHOICES(kDrawFps), 0},
	{"enhanced_micmute", "MUTE MICROPHONE", "winvoice_mic_mute", ITEM_TYPE_YESNO, nullptr, 0, 0},
};
const int kLineCount = sizeof(kLines) / sizeof(kLines[0]);
const int kFrameItems = 24;  // the page's background, heading and back button: ADVANCED VIDEO has 14
const int kVideoItems = 80;  // VIDEO has 56

const char kTemplate[] = "feather_smoke";     // ADVANCED VIDEO's line that every line here is a copy of
const char kVideoTemplate[] = "advanced_video";  // VIDEO's last line
const char kVideoLine[] = "enhanced_options";

// Where a line's parts go: what the template's expressions work out (they measure its own label's text)
const float kFirstLine = 34.667f, kLineHeight = 20.0f;
const float kLeft = -64.0f, kWidth = 501.5f;      // the highlight, both columns wide
const float kLabelRight = 212.5f;                 // labels end here, values start at the template's textalignx
const float kFocusBar = 18.0f, kFocusBarHeight = 8.666f;  // the shadow under the line with the focus

struct FocusTest  // a copy of "this line has the focus", for another line's name
{
	Statement_s statement;
	expressionEntry entries[32];
};

struct Page
{
	const char *name, *advanced, *video, *look;
	menuDef_t menu;
	menuData_t data;
	itemDef_t *items[kFrameItems + 3 * kLineCount];
	itemDef_t frame[kFrameItems];
	itemDef_t lines[kLineCount][3];  // value, highlight, label
	FocusTest focus[kLineCount];
	editFieldDef_s fields[kLineCount];
	multiDef_s multis[kLineCount];
	char custom[kLineCount][24];     // a value set elsewhere that isn't one of the choices
	itemDef_t *videoItems[kVideoItems + 2];
	itemDef_t videoLine[2];
	FocusTest videoFocus;
	bool made;
};
Page s_pages[] = {
	{"pc_options_enhanced", "pc_options_advanced_video", "pc_options_video", "pc_options_look"},
	{"pc_options_enhanced_ingame", "pc_options_advanced_video_ingame", "pc_options_video_ingame", "pc_options_look_ingame"},
};

bool Named(const itemDef_t *item, const char *name)
{
	return item->window.name && strcmp(item->window.name, name) == 0;
}

// The value (type != text), highlight and label of the line called `name`: three items in a row, the label last.
int FindLine(const menuDef_t *menu, const char *name, itemType_t type)
{
	for (int i = 0; i < menu->itemCount; ++i)
		if (menu->items[i]->type == type && Named(menu->items[i], name))
			return i;
	return -1;
}

void Place(itemDef_t *item, float x, float y, float w, float h)
{
	rectDef_s *const rects[] = {&item->window.rect, &item->window.rectClient};
	for (rectDef_s *rect : rects)
	{
		rect->x = x;
		rect->y = y;
		rect->w = w;
		rect->h = h;
	}
	item->floatExpressionCount = 0;
	item->floatExpressions = nullptr;
}

bool TestFocusOf(FocusTest *to, const Statement_s *from, const char *oldName, const char *newName)
{
	if (!from || from->numEntries > (int)(sizeof(to->entries) / sizeof(to->entries[0])))
		return false;
	memset(&to->statement, 0, sizeof(to->statement));
	to->statement.numEntries = from->numEntries;
	to->statement.supportingData = from->supportingData;
	to->statement.entries = to->entries;
	bool named = false;
	for (int i = 0; i < from->numEntries; ++i)
	{
		to->entries[i] = from->entries[i];
		expressionEntry &entry = to->entries[i];
		if (entry.type == 1 && entry.dataType == 2 && entry.string && strcmp(entry.string, oldName) == 0)
		{
			entry.string = newName;
			named = true;
		}
	}
	return named;
}

// The choices, and the setting's own value after them when it is none of them.
void SetChoices(Page *page, int index)
{
	const Line &line = kLines[index];
	multiDef_s *const multi = &page->multis[index];
	multi->strDef = line.choices[0].name != nullptr;
	multi->count = line.choiceCount;
	for (int i = 0; i < line.choiceCount; ++i)
	{
		multi->dvarList[i] = line.choices[i].text;
		multi->dvarValue[i] = line.choices[i].value;
		multi->dvarStr[i] = line.choices[i].name;
	}
	if (multi->strDef)
		return;  // an enum is always one of its names
	const dvar_t *const dvar = Dvar_FindMalleableVar(line.dvar);
	if (!dvar)
		return;
	const float value = dvar->type == DVAR_TYPE_FLOAT ? dvar->current.value : (float)dvar->current.integer;
	for (int i = 0; i < line.choiceCount; ++i)
	{
		// the config keeps six digits: 119.262 for the default field of view
		const float off = line.choices[i].value - value;
		if (off > -0.001f && off < 0.001f)
		{
			multi->dvarValue[i] = value;
			return;
		}
	}
	sprintf(page->custom[index], "%g", (double)value);
	multi->dvarList[multi->count] = page->custom[index];
	multi->dvarValue[multi->count++] = value;
}

bool MakePage(Page *page, const menuDef_t *advanced)
{
	const int from = FindLine(advanced, kTemplate, ITEM_TYPE_YESNO);
	if (from < 0 || from + 2 >= advanced->itemCount || !Named(advanced->items[from + 1], kTemplate) ||
	    advanced->items[from + 2]->type != ITEM_TYPE_TEXT)
		return false;
	int first = 0, last = advanced->itemCount - 1;  // the lines, between the page's own items
	while (first < advanced->itemCount && !advanced->items[first]->window.name)
		++first;
	while (last > first && !advanced->items[last]->window.name)
		--last;
	// the last named item is a line's label, or its highlight if labels have no names: the label comes after it
	if (advanced->items[last]->type == ITEM_TYPE_TEXT && !advanced->items[last]->text)
		++last;

	page->menu = *advanced;
	page->data = *advanced->data;
	page->data.cursorItem = -1;
	page->menu.data = &page->data;
	page->menu.window.name = page->name;
	page->menu.window.dynamicFlags = 0;
	page->menu.items = page->items;
	int count = 0, frame = 0;
	for (int i = 0; i < advanced->itemCount; ++i)
	{
		if (i == first)
			for (int n = 0; n < kLineCount; ++n)
				for (int part = 0; part < 3; ++part)
					page->items[count++] = &page->lines[n][part];
		if (i >= first && i <= last)
			continue;
		const itemDef_t *const item = advanced->items[i];
		// ADVANCED VIDEO's thin lines between its groups of settings
		if (i < first && item->window.rectClient.h == 4.0f)
			continue;
		if (frame == kFrameItems)
			return false;
		itemDef_t *const copy = &page->frame[frame++];
		*copy = *item;
		copy->parent = &page->menu;
		if (i < first && copy->textExp && copy->fontEnum == 9)  // the heading
		{
			copy->textExp = nullptr;
			copy->text = "ENHANCED OPTIONS";
		}
		page->items[count++] = copy;
	}
	page->menu.itemCount = count;

	for (int n = 0; n < kLineCount; ++n)
	{
		const Line &line = kLines[n];
		const float y = kFirstLine + kLineHeight * n;
		itemDef_t *const parts = page->lines[n];
		for (int part = 0; part < 3; ++part)
		{
			parts[part] = *advanced->items[from + part];
			parts[part].parent = &page->menu;
			parts[part].window.name = line.name;
		}
		itemDef_t &value = parts[0], &focus = parts[1], &label = parts[2];
		Place(&value, kLeft, y, kWidth, kLineHeight);
		value.type = value.dataType = line.type;
		value.dvar = line.dvar;
		if (line.type == ITEM_TYPE_MULTI)
		{
			value.typeData.multi = &page->multis[n];
			SetChoices(page, n);
		}
		else if (line.type == ITEM_TYPE_EDITFIELD)
		{
			page->fields[n] = {-1.0f, -1.0f, -1.0f, 0.0f, line.maxChars, 0, line.maxChars, 0};
			value.typeData.editField = &page->fields[n];
			value.action = nullptr;  // the click starts the typing
			value.text = " ";        // with none, the value is drawn as the text too
			value.textalignx -= 10.0f;  // what the game leaves after the text (and pc_rename's field takes off again)
		}
		Place(&focus, kLeft, y + kFocusBar, kWidth, kFocusBarHeight);
		if (!TestFocusOf(&page->focus[n], focus.visibleExp, kTemplate, line.name))
			return false;
		focus.visibleExp = &page->focus[n].statement;
		Place(&label, kLabelRight - kWidth, y, kWidth, kLineHeight);
		label.window.name = nullptr;
		label.text = line.label;
	}
	return true;
}

const MenuEventHandlerSet *OpenAction(const Page *page)
{
	static MenuEventHandler s_play = {"\"play\" \"mouse_click\" ; ", EVENT_UNCONDITIONAL};
	static MenuEventHandler s_open[2] = {{"\"open\" \"pc_options_enhanced\" ; ", EVENT_UNCONDITIONAL},
	                                     {"\"open\" \"pc_options_enhanced_ingame\" ; ", EVENT_UNCONDITIONAL}};
	static MenuEventHandler *s_events[2][2] = {{&s_play, &s_open[0]}, {&s_play, &s_open[1]}};
	static MenuEventHandlerSet s_sets[2] = {{2, s_events[0]}, {2, s_events[1]}};
	return &s_sets[page - s_pages];
}

// VIDEO's last line again, under it.
bool AddVideoLine(Page *page, menuDef_t *video)
{
	const int from = FindLine(video, kVideoTemplate, ITEM_TYPE_BUTTON);
	if (from < 0 || from + 1 >= video->itemCount || video->itemCount > kVideoItems)
		return false;
	itemDef_t &button = page->videoLine[0], &focus = page->videoLine[1];
	button = *video->items[from];
	focus = *video->items[from + 1];
	const rectDef_s at = button.window.rectClient;
	Place(&button, at.x, at.y + kLineHeight, at.w, at.h);
	button.window.name = kVideoLine;
	button.text = "ENHANCED OPTIONS";
	button.action = const_cast<MenuEventHandlerSet *>(OpenAction(page));
	Place(&focus, at.x, at.y + kLineHeight + kFocusBar, at.w, kFocusBarHeight);
	if (!TestFocusOf(&page->videoFocus, focus.visibleExp, kVideoTemplate, kVideoLine))
		return false;
	focus.visibleExp = &page->videoFocus.statement;
	int count = 0;
	for (int i = 0; i < video->itemCount; ++i)
	{
		page->videoItems[count++] = video->items[i];
		if (i == from + 1)
		{
			page->videoItems[count++] = &button;
			page->videoItems[count++] = &focus;
		}
	}
	video->items = page->videoItems;
	video->itemCount = count;
	return true;
}

void ShowSensitivity()
{
	sprintf(s_sensitivityTaken, "%g", (double)CL_MouseSensitivity());
	if (!s_sensitivityText)
		s_sensitivityText = Dvar_RegisterString(kSensitivityText, "", 0, "The enhanced options' text for m_sens");
	Dvar_SetFromStringByName(kSensitivityText, s_sensitivityTaken);
}

void Prepare(Page *page)
{
	menuDef_t *const video = Menus_FindByName(&g_uiDC, page->video);
	menuDef_t *const advanced = Menus_FindByName(&g_uiDC, page->advanced);
	if (!video || !advanced)
		return;
	if (video->items != page->videoItems)  // new: loaded since the last time
	{
		page->made = MakePage(page, advanced);
		if (page->made)
			page->made = AddVideoLine(page, video);
	}
	if (page->made && !Menus_FindByName(&g_uiDC, page->name) &&
	    g_uiDC.menuCount < (int)(sizeof(g_uiDC.Menus) / sizeof(g_uiDC.Menus[0])))
		g_uiDC.Menus[g_uiDC.menuCount++] = &page->menu;
}

void PrepareLook(const Page *page)
{
	static editFieldDef_s s_range = {0.1f, 10.0f, 0.1f, 0.0f, 0, 0, 0, 0};
	CL_MouseSensitivity();
	menuDef_t *const look = Menus_FindByName(&g_uiDC, page->look);
	for (int i = 0; look && i < look->itemCount; ++i)
	{
		itemDef_t *const item = look->items[i];
		if (item->type == ITEM_TYPE_SLIDER && item->dvar && strcmp(item->dvar, "sensitivity") == 0)
		{
			item->dvar = "m_sens";
			item->typeData.editField = &s_range;
		}
	}
}
}  // namespace

void OptionsMenu_Frame()
{
	if (!s_sensitivityText || strcmp(s_sensitivityText->current.string, s_sensitivityTaken) == 0)
		return;
	const char *const text = s_sensitivityText->current.string;
	int n = 0;
	for (; text[n] && n < (int)sizeof(s_sensitivityTaken) - 1; ++n)
		s_sensitivityTaken[n] = text[n];
	s_sensitivityTaken[n] = 0;
	const float value = (float)atof(text);
	if (value >= 0.01f && value <= 100.0f)  // m_sens's range; an empty or unfinished text changes nothing
		Dvar_SetFloat(m_sens, value);
}

// The exe's five calls of Menus_Open (1402EF550): call hooks, tools/runtime_link.py.
extern "C" void Enhanced_Menus_Open(UiContext *dc, menuDef_t *menu, int keepPriority)
{
	const char *const name = menu->window.name;
	for (Page &page : s_pages)
	{
		if (menu == &page.menu)
		{
			const menuDef_t *const video = Menus_FindByName(&g_uiDC, page.video);
			if (!page.made || !video || video->items != page.videoItems)
				return;  // the menus it was made from are gone, and VIDEO hasn't been opened since
			for (int n = 0; n < kLineCount; ++n)
				if (kLines[n].type == ITEM_TYPE_MULTI)
					SetChoices(&page, n);
			ShowSensitivity();
		}
		else if (name && strcmp(name, page.video) == 0)
			Prepare(&page);
		else if (name && strcmp(name, page.look) == 0)
			PrepareLook(&page);
	}
	Menus_Open(dc, menu, keepPriority);
}
