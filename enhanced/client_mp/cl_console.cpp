// enhanced/client_mp/cl_console.cpp: an in-game console for a build that has none (P0025).
//
// The Store build was linked without the console: Con_ToggleConsole, the input field, Con_DrawConsole and most of what
// printed to it are gone (the strings aren't in the exe), and nothing reads monkeytoy. The command buffer, the
// commands and the dvars are all still there. This is a new console on top of them, not a reconstruction of the
// reference's client/cl_console.cpp:
// - the key below Escape (scan code 0x29: ` and ~ on a US keyboard, whatever it types elsewhere) opens and closes it;
//   Escape closes it too. While it's open, key presses, typed characters and mouse buttons go to it, not the game, and
//   the mouse doesn't turn the view (enhanced/win32/win_input.cpp); key releases still reach the game, so a key held
//   when it opened is let go;
// - Enter runs the line. A setting's name alone shows its value and default ("com_maxfps is "85""); a setting's name
//   and a value sets it ("set ..." in the command buffer) and shows the result once the buffer has run; anything else
//   goes to the command buffer as typed, with a note if it isn't one of the game's commands (it may still be a server
//   command). A leading / or \ is ignored. clear, cmdlist and dvarlist [prefix] are the console's own;
// - Tab completes a command or setting name (the common part when several match, which it lists); Up and Down go
//   through the last 32 lines; Page Up, Page Down and the mouse wheel scroll the output; Ctrl+V pastes; Ctrl+L
//   clears the output;
// - it's drawn over everything (menus included) on the top half of the screen with the game's console font, from
//   SCR_UpdateFrame's call to UI_RefreshFullscreen, where the reference draws Con_DrawConsole
//   (enhanced/client_mp/cl_scrn_hook.cpp, a call hook: tools/runtime_link.py).
// Everything runs on the main thread: the game's window procedure (Com_EventLoop) and SCR_UpdateFrame.
#include "enhanced/console.h"

#include "client_mp/client_mp.h"
#include "qcommon/dvar.h"

struct Font_s;
struct Material;

// exe functions (records/names.tsv)
void R_AddCmdDrawText(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                      float rotation, const float *color, int style);
void R_AddCmdDrawStretchPic(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                            const float *color, Material *material);
const unsigned char *R_GetCharacterGlyph(Font_s *font, unsigned int letter);
void Cbuf_AddText(int localClientNum, const char *text);
void Dvar_ForEach(void (*callback)(const dvar_t *dvar, void *userData), void *userData);

// qcommon/cmd.cpp's command list (Cmd_AddCommand 14025ECF0 links 0x18-byte entries at its head)
struct cmd_function_s
{
	cmd_function_s *next;
	const char *name;
	void (*function)();
};
extern cmd_function_s *cmd_functions;

#define CON_INPUT_MAX 256
#define CON_LINES 512
#define CON_LINE_CHARS 192
#define CON_HISTORY 32
#define CON_LIST_MAX 48  // names a completion or a list shows before "... and N more"

enum ConLineKind : unsigned char
{
	CON_LINE_TEXT,
	CON_LINE_INPUT,  // an echoed command
	CON_LINE_ERROR,
	CON_LINE_HINT,
};

struct ConLine
{
	unsigned char kind;
	char text[CON_LINE_CHARS];
};

// One struct, so tests/enhanced/test_console.py can find and set every field from the DLL's map.
struct ConsoleState
{
	bool open;
	bool eatChar;  // the toggle key's character (WM_CHAR or WM_DEADCHAR) still to come
	bool greeted;
	unsigned char pendingFrames;
	int inputLen;
	int cursor;
	int historyCount;
	int historyNext;
	int historyPos;  // -1: the line being typed; else how far back in the history
	int lineCount;   // lines ever printed: the newest is lines[(lineCount - 1) % CON_LINES]
	int scroll;      // lines scrolled back from the newest
	const dvar_t *pendingDvar;  // shown once the command buffer has set it
	char input[CON_INPUT_MAX];
	char history[CON_HISTORY][CON_INPUT_MAX];
	ConLine lines[CON_LINES];
};
static ConsoleState s_con;
// the layout tests/enhanced/test_console.py reads and writes
static_assert(__builtin_offsetof(ConsoleState, lineCount) == 24, "ConsoleState::lineCount");
static_assert(__builtin_offsetof(ConsoleState, pendingDvar) == 32, "ConsoleState::pendingDvar");
static_assert(__builtin_offsetof(ConsoleState, input) == 40, "ConsoleState::input");
static_assert(__builtin_offsetof(ConsoleState, lines) == 40 + CON_INPUT_MAX * (1 + CON_HISTORY), "ConsoleState::lines");
static_assert(sizeof(ConLine) == 1 + CON_LINE_CHARS, "ConLine");

static const float s_colorBackground[4] = {0.04f, 0.05f, 0.07f, 0.88f};
static const float s_colorAccent[4] = {0.95f, 0.55f, 0.15f, 1.0f};
static const float s_colorSeparator[4] = {1.0f, 1.0f, 1.0f, 0.12f};
static const float s_colorText[4] = {0.92f, 0.92f, 0.92f, 1.0f};
static const float s_colorInput[4] = {0.6f, 0.78f, 1.0f, 1.0f};
static const float s_colorError[4] = {1.0f, 0.45f, 0.35f, 1.0f};
static const float s_colorHint[4] = {0.62f, 0.62f, 0.62f, 1.0f};

// -- strings (the exe imports no strlen; the DLL brings its own)

static int Con_Length(const char *s)
{
	int n = 0;
	while (s[n])
		++n;
	return n;
}

static char Con_Lower(char c)
{
	return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

static bool Con_SameName(const char *a, const char *b)
{
	for (; *a && Con_Lower(*a) == Con_Lower(*b); ++a, ++b)
		;
	return !*a && !*b;
}

static bool Con_HasPrefix(const char *name, const char *prefix)
{
	for (; *prefix; ++name, ++prefix)
		if (Con_Lower(*name) != Con_Lower(*prefix))
			return false;
	return true;
}

// A bounded string being built.
struct ConText
{
	char s[CON_LINE_CHARS];
	int n;
};

static void Con_Add(ConText *t, const char *s)
{
	while (*s && t->n < CON_LINE_CHARS - 1)
		t->s[t->n++] = *s++;
	t->s[t->n] = 0;
}

static void Con_AddInt(ConText *t, long long v)
{
	char digits[24];
	int n = 0;
	unsigned long long u = v < 0 ? 0ULL - (unsigned long long)v : (unsigned long long)v;
	do
		digits[n++] = (char)('0' + u % 10);
	while (u /= 10);
	if (v < 0)
		digits[n++] = '-';
	char out[24];
	for (int i = 0; i < n; ++i)
		out[i] = digits[n - 1 - i];
	out[n] = 0;
	Con_Add(t, out);
}

// Up to six significant digits, no exponent below a million, trailing zeros dropped (as %g mostly reads).
static void Con_AddFloat(ConText *t, float f)
{
	if (f != f)
	{
		Con_Add(t, "nan");
		return;
	}
	double v = f;
	if (v < 0)
	{
		Con_Add(t, "-");
		v = -v;
	}
	if (v >= 1e15)
	{
		Con_Add(t, "inf");
		return;
	}
	long long whole = (long long)v;
	int decimals = 6;
	for (long long w = whole; w >= 1 && decimals > 0; w /= 10)
		--decimals;
	long long scale = 1;
	for (int i = 0; i < decimals; ++i)
		scale *= 10;
	long long fixed = (long long)(v * (double)scale + 0.5);
	whole = fixed / scale;
	long long frac = fixed % scale;
	Con_AddInt(t, whole);
	if (!frac)
		return;
	char digits[8];
	for (int i = decimals - 1; i >= 0; --i, frac /= 10)
		digits[i] = (char)('0' + frac % 10);
	int last = decimals;
	while (last > 0 && digits[last - 1] == '0')
		--last;
	digits[last] = 0;
	Con_Add(t, ".");
	Con_Add(t, digits);
}

// -- output

static void Con_PrintKind(ConLineKind kind, const char *text)
{
	for (;;)
	{
		ConLine *line = &s_con.lines[s_con.lineCount % CON_LINES];
		int n = 0;
		while (text[n] && text[n] != '\n')
		{
			if (n < CON_LINE_CHARS - 1)
				line->text[n] = text[n];
			++n;
		}
		line->text[n < CON_LINE_CHARS - 1 ? n : CON_LINE_CHARS - 1] = 0;
		line->kind = kind;
		++s_con.lineCount;
		if (s_con.scroll)
			++s_con.scroll;  // keep the lines being read in place
		if (s_con.scroll > CON_LINES - 1)
			s_con.scroll = CON_LINES - 1;
		if (!text[n])
			return;
		text += n + 1;
	}
}

void Con_Print(const char *text)
{
	Con_PrintKind(CON_LINE_TEXT, text);
}

// -- settings

static void Con_AddValue(ConText *t, const dvar_t *dvar, const DvarValue *value)
{
	const unsigned char *raw = (const unsigned char *)dvar;
	switch (dvar->type)
	{
	case 0:  // bool
		Con_Add(t, value->enabled ? "1" : "0");
		break;
	case 1:  // float
	case 2:  // vec2
	case 3:  // vec3
	case 4:  // vec4
	case 9:  // float3_color
	{
		int count = dvar->type == 1 ? 1 : dvar->type == 9 ? 3 : dvar->type;
		for (int i = 0; i < count; ++i)
		{
			if (i)
				Con_Add(t, " ");
			Con_AddFloat(t, value->vector[i]);
		}
		break;
	}
	case 5:  // int
		Con_AddInt(t, value->integer);
		break;
	case 6:  // enum: the index into the domain's strings (+0x40 count, +0x48 strings)
	{
		int count = *(const int *)(raw + 0x40);
		const char *const *strings = *(const char *const *const *)(raw + 0x48);
		if (strings && value->integer >= 0 && value->integer < count && strings[value->integer])
			Con_Add(t, strings[value->integer]);
		else
			Con_AddInt(t, value->integer);
		break;
	}
	case 7:  // string
		Con_Add(t, value->string ? value->string : "");
		break;
	case 8:  // color
		for (int i = 0; i < 4; ++i)
		{
			if (i)
				Con_Add(t, " ");
			Con_AddFloat(t, value->color[i] / 255.0f);
		}
		break;
	default:
		Con_Add(t, "?");
	}
}

// The Store layout's values: current at +0x10, reset (the default) at +0x30.
static const DvarValue *Con_DvarReset(const dvar_t *dvar)
{
	return (const DvarValue *)((const unsigned char *)dvar + 0x30);
}

static void Con_PrintDvar(const dvar_t *dvar)
{
	ConText value = {}, reset = {}, line = {};
	Con_AddValue(&value, dvar, &dvar->current);
	Con_AddValue(&reset, dvar, Con_DvarReset(dvar));
	Con_Add(&line, dvar->name);
	Con_Add(&line, " is \"");
	Con_Add(&line, value.s);
	Con_Add(&line, "\"");
	if (!Con_SameName(value.s, reset.s))
	{
		Con_Add(&line, "  (default \"");
		Con_Add(&line, reset.s);
		Con_Add(&line, "\")");
	}
	Con_PrintKind(CON_LINE_TEXT, line.s);
}

static const cmd_function_s *Con_FindCommand(const char *name)
{
	for (const cmd_function_s *cmd = cmd_functions; cmd; cmd = cmd->next)
		if (cmd->name && Con_SameName(cmd->name, name))
			return cmd;
	return nullptr;
}

// -- lists and completion

struct ConMatches
{
	const char *prefix;
	bool withValues;  // dvarlist: each with its value
	bool print;       // list the matches (else only count them)
	int count;
	int shown;
	char common[CON_INPUT_MAX];  // what every match starts with (the first match's case)
	int commonLen;
};

static void Con_AddMatch(ConMatches *m, const char *name, const dvar_t *dvar)
{
	if (!name || !Con_HasPrefix(name, m->prefix))
		return;
	if (!m->count)
	{
		m->commonLen = 0;
		while (name[m->commonLen] && m->commonLen < CON_INPUT_MAX - 1)
		{
			m->common[m->commonLen] = name[m->commonLen];
			++m->commonLen;
		}
	}
	else
	{
		int n = 0;
		while (n < m->commonLen && name[n] && Con_Lower(name[n]) == Con_Lower(m->common[n]))
			++n;
		m->commonLen = n;
	}
	m->common[m->commonLen] = 0;
	if (++m->count > CON_LIST_MAX || !m->print)
		return;
	++m->shown;
	ConText line = {};
	Con_Add(&line, "  ");
	Con_Add(&line, name);
	if (dvar && m->withValues)
	{
		Con_Add(&line, " \"");
		Con_AddValue(&line, dvar, &dvar->current);
		Con_Add(&line, "\"");
	}
	Con_PrintKind(CON_LINE_HINT, line.s);
}

static void Con_MatchDvar(const dvar_t *dvar, void *userData)
{
	Con_AddMatch((ConMatches *)userData, dvar->name, dvar);
}

static void Con_MatchCommands(ConMatches *m)
{
	for (const cmd_function_s *cmd = cmd_functions; cmd; cmd = cmd->next)
		Con_AddMatch(m, cmd->name, nullptr);
}

static void Con_PrintMore(const ConMatches *m)
{
	if (m->count > m->shown)
	{
		ConText line = {};
		Con_Add(&line, "  ... and ");
		Con_AddInt(&line, m->count - m->shown);
		Con_Add(&line, " more");
		Con_PrintKind(CON_LINE_HINT, line.s);
	}
}

static void Con_SetInput(const char *text)
{
	int n = 0;
	while (text[n] && n < CON_INPUT_MAX - 1)
	{
		s_con.input[n] = text[n];
		++n;
	}
	s_con.input[n] = 0;
	s_con.inputLen = n;
	s_con.cursor = n;
}

// The name at the start of the line, past a leading / or \ and spaces.
static const char *Con_SkipLead(const char *s)
{
	while (*s == ' ' || *s == '/' || *s == '\\')
		++s;
	return s;
}

static void Con_Complete()
{
	const char *name = Con_SkipLead(s_con.input);
	if (!*name || s_con.cursor != s_con.inputLen)
		return;
	for (const char *c = name; *c; ++c)
		if (*c == ' ')
			return;  // names only
	ConMatches m = {};
	m.prefix = name;
	Con_MatchCommands(&m);
	Dvar_ForEach(Con_MatchDvar, &m);
	if (!m.count)
		return;
	if (m.count > 1)
	{
		// again, listing them under the line as typed
		Con_PrintKind(CON_LINE_INPUT, s_con.input);
		ConMatches listed = {};
		listed.prefix = name;
		listed.print = true;
		Con_MatchCommands(&listed);
		Dvar_ForEach(Con_MatchDvar, &listed);
		Con_PrintMore(&listed);
	}
	char completed[CON_INPUT_MAX];
	int n = 0;
	for (int i = 0; i < m.commonLen && n < CON_INPUT_MAX - 2; ++i)
		completed[n++] = m.common[i];
	if (m.count == 1)
		completed[n++] = ' ';
	completed[n] = 0;
	Con_SetInput(completed);
}

static void Con_ListCommands()
{
	int count = 0;
	for (const cmd_function_s *cmd = cmd_functions; cmd; cmd = cmd->next)
		if (cmd->name)
		{
			Con_PrintKind(CON_LINE_HINT, cmd->name);
			++count;
		}
	ConText line = {};
	Con_AddInt(&line, count);
	Con_Add(&line, " commands");
	Con_PrintKind(CON_LINE_TEXT, line.s);
}

static void Con_ListDvars(const char *prefix)
{
	ConMatches m = {};
	m.prefix = prefix;
	m.withValues = true;
	m.print = true;
	Dvar_ForEach(Con_MatchDvar, &m);
	Con_PrintMore(&m);
	ConText line = {};
	Con_AddInt(&line, m.count);
	Con_Add(&line, m.count == 1 ? " setting" : " settings");
	Con_PrintKind(CON_LINE_TEXT, line.s);
}

// -- running a line

static void Con_AddHistory(const char *line)
{
	if (s_con.historyCount)
	{
		const char *last = s_con.history[(s_con.historyNext + CON_HISTORY - 1) % CON_HISTORY];
		int i = 0;
		while (last[i] && last[i] == line[i])
			++i;
		if (!last[i] && !line[i])
			return;  // the same as the last one
	}
	char *slot = s_con.history[s_con.historyNext];
	int n = 0;
	while (line[n] && n < CON_INPUT_MAX - 1)
	{
		slot[n] = line[n];
		++n;
	}
	slot[n] = 0;
	s_con.historyNext = (s_con.historyNext + 1) % CON_HISTORY;
	if (s_con.historyCount < CON_HISTORY)
		++s_con.historyCount;
}

static void Con_Execute()
{
	char line[CON_INPUT_MAX];
	const char *start = Con_SkipLead(s_con.input);
	int n = 0;
	while (start[n] && n < CON_INPUT_MAX - 1)
	{
		line[n] = start[n];
		++n;
	}
	while (n && line[n - 1] == ' ')
		--n;
	line[n] = 0;
	Con_SetInput("");
	s_con.historyPos = -1;
	s_con.scroll = 0;
	if (!n)
		return;
	Con_AddHistory(line);
	ConText echo = {};
	Con_Add(&echo, "] ");
	Con_Add(&echo, line);
	Con_PrintKind(CON_LINE_INPUT, echo.s);

	char name[64];
	int len = 0;
	while (line[len] && line[len] != ' ' && len < (int)sizeof(name) - 1)
	{
		name[len] = line[len];
		++len;
	}
	name[len] = 0;
	const char *args = line + len;
	while (*args == ' ')
		++args;

	if (Con_SameName(name, "clear"))
	{
		s_con.lineCount = 0;
		return;
	}
	if (Con_SameName(name, "cmdlist"))
	{
		Con_ListCommands();
		return;
	}
	if (Con_SameName(name, "dvarlist"))
	{
		Con_ListDvars(args);
		return;
	}

	const dvar_t *dvar = Con_FindCommand(name) ? nullptr : Dvar_FindMalleableVar(name);
	if (dvar)
	{
		if (!*args)
		{
			Con_PrintDvar(dvar);
			return;
		}
		ConText set = {};
		Con_Add(&set, "set ");
		Con_Add(&set, line);
		Con_Add(&set, "\n");
		Cbuf_AddText(0, set.s);
		s_con.pendingDvar = dvar;
		s_con.pendingFrames = 2;  // Com_Frame runs the buffer after the event loop; shown in a later frame
		return;
	}
	ConText cmd = {};
	Con_Add(&cmd, line);
	Con_Add(&cmd, "\n");
	Cbuf_AddText(0, cmd.s);
	if (!Con_FindCommand(name))
	{
		ConText note = {};
		Con_Add(&note, "\"");
		Con_Add(&note, name);
		Con_Add(&note, "\" isn't a command or setting the game knows here (sent anyway)");
		Con_PrintKind(CON_LINE_ERROR, note.s);
	}
}

// -- editing

static void Con_Insert(char c)
{
	if (s_con.inputLen >= CON_INPUT_MAX - 1)
		return;
	for (int i = s_con.inputLen; i > s_con.cursor; --i)
		s_con.input[i] = s_con.input[i - 1];
	s_con.input[s_con.cursor++] = c;
	s_con.input[++s_con.inputLen] = 0;
}

static void Con_Delete(int at, int count)
{
	if (at < 0 || count <= 0 || at + count > s_con.inputLen)
		return;
	for (int i = at; i + count <= s_con.inputLen; ++i)
		s_con.input[i] = s_con.input[i + count];
	s_con.inputLen -= count;
	if (s_con.cursor > at)
		s_con.cursor = s_con.cursor >= at + count ? s_con.cursor - count : at;
}

static void Con_Paste()
{
	if (!OpenClipboard(nullptr))
		return;
	HANDLE data = GetClipboardData(CF_TEXT);
	const char *text = data ? (const char *)GlobalLock(data) : nullptr;
	if (text)
	{
		for (; *text; ++text)
		{
			char c = *text;
			if (c == '\r' || c == '\n' || c == '\t')
				c = ' ';
			if (c >= 32 && c < 127)
				Con_Insert(c);
		}
		GlobalUnlock(data);
	}
	CloseClipboard();
}

static void Con_ShowHistory(int pos)
{
	s_con.historyPos = pos;
	if (pos < 0)
		Con_SetInput("");
	else
		Con_SetInput(s_con.history[(s_con.historyNext + CON_HISTORY - 1 - pos) % CON_HISTORY]);
}

static void Con_Scroll(int lines)
{
	int max = s_con.lineCount < CON_LINES ? s_con.lineCount : CON_LINES;
	s_con.scroll += lines;
	if (s_con.scroll > max - 1)
		s_con.scroll = max - 1;
	if (s_con.scroll < 0)
		s_con.scroll = 0;
}

static void Con_Toggle()
{
	s_con.open = !s_con.open;
	s_con.scroll = 0;
	if (s_con.open && !s_con.greeted)
	{
		s_con.greeted = true;
		Con_PrintKind(CON_LINE_HINT, "Console: type a command, or a setting's name (with a value to set it).");
		Con_PrintKind(CON_LINE_HINT, "Tab completes names; cmdlist and dvarlist [prefix] list them.");
	}
}

static void Con_KeyDown(WPARAM key)
{
	bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
	switch (key)
	{
	case VK_RETURN:
		Con_Execute();
		break;
	case VK_ESCAPE:
		s_con.open = false;
		break;
	case VK_TAB:
		Con_Complete();
		break;
	case VK_BACK:
		if (ctrl)
		{
			int at = s_con.cursor;
			while (at > 0 && s_con.input[at - 1] == ' ')
				--at;
			while (at > 0 && s_con.input[at - 1] != ' ')
				--at;
			Con_Delete(at, s_con.cursor - at);
		}
		else
			Con_Delete(s_con.cursor - 1, 1);
		break;
	case VK_DELETE:
		Con_Delete(s_con.cursor, 1);
		break;
	case VK_LEFT:
		if (s_con.cursor > 0)
			--s_con.cursor;
		break;
	case VK_RIGHT:
		if (s_con.cursor < s_con.inputLen)
			++s_con.cursor;
		break;
	case VK_HOME:
		s_con.cursor = 0;
		break;
	case VK_END:
		s_con.cursor = s_con.inputLen;
		break;
	case VK_UP:
		if (s_con.historyPos + 1 < s_con.historyCount)
			Con_ShowHistory(s_con.historyPos + 1);
		break;
	case VK_DOWN:
		if (s_con.historyPos >= 0)
			Con_ShowHistory(s_con.historyPos - 1);
		break;
	case VK_PRIOR:
		Con_Scroll(8);
		break;
	case VK_NEXT:
		Con_Scroll(-8);
		break;
	case 'V':
		if (ctrl)
			Con_Paste();
		break;
	case 'L':
		if (ctrl)
			s_con.lineCount = 0, s_con.scroll = 0;
		break;
	}
}

// The key below Escape, by its scan code (not extended), so it's the same key on any keyboard layout.
static bool Con_IsToggleKey(LPARAM lParam)
{
	return ((lParam >> 16) & 0x1FF) == 0x29;
}

bool Con_IsOpen()
{
	return s_con.open;
}

bool Con_WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	(void)hWnd;
	switch (msg)
	{
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
		s_con.eatChar = false;  // a character from an earlier key press came first
		if (Con_IsToggleKey(lParam))
		{
			if (!(lParam & (1 << 30)))  // not an auto-repeat
				Con_Toggle();
			s_con.eatChar = true;
			return true;
		}
		if (!s_con.open || msg == WM_SYSKEYDOWN)
			return false;  // Alt+Enter, Alt+Tab and Alt+F4 stay the game's and Windows'
		Con_KeyDown(wParam);
		return true;
	case WM_KEYUP:
	case WM_SYSKEYUP:
		return Con_IsToggleKey(lParam);  // every other release reaches the game
	case WM_CHAR:
	case WM_DEADCHAR:
		if (s_con.eatChar)
		{
			s_con.eatChar = false;
			return true;
		}
		if (!s_con.open)
			return false;
		if (msg == WM_CHAR && wParam >= 32 && wParam < 127)
			Con_Insert((char)wParam);
		return true;
	case WM_MOUSEWHEEL:
		if (!s_con.open)
			return false;
		Con_Scroll(3 * (short)HIWORD(wParam) / WHEEL_DELTA);
		return true;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	case WM_RBUTTONDOWN:
	case WM_RBUTTONDBLCLK:
	case WM_MBUTTONDOWN:
	case WM_MBUTTONDBLCLK:
	case WM_XBUTTONDOWN:
	case WM_XBUTTONDBLCLK:
		return s_con.open;
	}
	return false;
}

// -- drawing

static float Con_TextWidth(Font_s *font, const char *text, int count, float scale)
{
	int width = 0;
	for (int i = 0; i < count && text[i]; ++i)
	{
		const unsigned char *glyph = R_GetCharacterGlyph(font, (unsigned char)text[i]);
		if (glyph)
			width += glyph[4];  // Glyph::dx
	}
	return (float)width * scale;
}

static const float *Con_LineColor(unsigned char kind)
{
	switch (kind)
	{
	case CON_LINE_INPUT:
		return s_colorInput;
	case CON_LINE_ERROR:
		return s_colorError;
	case CON_LINE_HINT:
		return s_colorHint;
	}
	return s_colorText;
}

void Con_DrawConsole(int localClientNum)
{
	(void)localClientNum;
	if (s_con.pendingDvar && !--s_con.pendingFrames)
	{
		Con_PrintDvar(s_con.pendingDvar);
		s_con.pendingDvar = nullptr;
	}
	if (!s_con.open)
		return;
	Font_s *font = cls.consoleFont;
	Material *white = cls.whiteMaterial;
	const float width = (float)cls.displayWidth;
	const float height = (float)cls.displayHeight;
	if (!font || !white || width <= 0.0f || height <= 0.0f)
		return;
	const int pixelHeight = *(const int *)((const char *)font + 8);  // Font_s::pixelHeight
	if (pixelHeight <= 0)
		return;

	float lineHeight = (float)(int)(height / 48.0f);
	if (lineHeight < 14.0f)
		lineHeight = 14.0f;
	const float scale = lineHeight / (float)pixelHeight;
	const float margin = (float)(int)(lineHeight * 0.6f);
	int rows = (int)(height * 0.5f / lineHeight) - 2;  // output lines
	if (rows < 1)
		rows = 1;
	const float consoleHeight = lineHeight * (float)(rows + 2);

	R_AddCmdDrawStretchPic(0.0f, 0.0f, width, consoleHeight, 0.0f, 0.0f, 1.0f, 1.0f, s_colorBackground, white);
	R_AddCmdDrawStretchPic(0.0f, consoleHeight, width, 2.0f, 0.0f, 0.0f, 1.0f, 1.0f, s_colorAccent, white);
	const float inputBaseline = consoleHeight - lineHeight * 0.4f;
	const float separator = consoleHeight - lineHeight * 1.25f;
	R_AddCmdDrawStretchPic(margin, separator, width - 2.0f * margin, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f,
	                       s_colorSeparator, white);

	// the output, newest at the bottom
	const int stored = s_con.lineCount < CON_LINES ? s_con.lineCount : CON_LINES;
	for (int row = 0; row < rows; ++row)
	{
		const int back = s_con.scroll + row;
		if (back >= stored)
			break;
		const ConLine *line = &s_con.lines[(s_con.lineCount - 1 - back) % CON_LINES];
		const float baseline = separator - lineHeight * 0.35f - lineHeight * (float)row;
		R_AddCmdDrawText(line->text, 0x7FFFFFFF, font, margin, baseline, scale, scale, 0.0f,
		                 Con_LineColor(line->kind), 0);
	}
	if (s_con.scroll)
		R_AddCmdDrawText("(scrolled back: Page Down)", 0x7FFFFFFF, font,
		                 width - margin - Con_TextWidth(font, "(scrolled back: Page Down)", 64, scale),
		                 separator - lineHeight * 0.35f, scale, scale, 0.0f, s_colorAccent, 0);

	// the input line and its cursor
	R_AddCmdDrawText(">", 0x7FFFFFFF, font, margin, inputBaseline, scale, scale, 0.0f, s_colorAccent, 0);
	const float inputX = margin + lineHeight;
	R_AddCmdDrawText(s_con.input, 0x7FFFFFFF, font, inputX, inputBaseline, scale, scale, 0.0f, s_colorText, 0);
	if (!((timeGetTime() / 500) & 1))
		R_AddCmdDrawText("_", 0x7FFFFFFF, font, inputX + Con_TextWidth(font, s_con.input, s_con.cursor, scale),
		                 inputBaseline, scale, scale, 0.0f, s_colorAccent, 0);
}
