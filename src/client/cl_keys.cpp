// client/cl_keys.cpp: key names and bindings, in progress.
#include "client/keys.h"

#include <ctype.h>
#include <string.h>

#include "client_mp/client_mp.h"

#include "universal/q_shared.h"

extern const char *g_bindCommands[91];
extern keyname_t keynames_localized[];
extern const char *frenchNumberKeysMap[10];
extern char keynumString[5];
extern "C" unsigned int _tls_index;

int SEH_GetCurrentLanguage();
void sub_14043AB58();  // Store CRT's __dyn_tls_on_demand_init
int sub_1400A4530(int localClientNum);
void CL_Demo_HandleInput(int localClientNum, int key, int down);
void CL_ExecBinding(int localClientNum, int binding, int key);
void UI_KeyEvent(int localClientNum, int key, int down);

// 8233DC90  client/cl_keys.cpp:1484  Store 1400AF7E0
int Key_GetOverstrikeMode(int localClientNum)
{
	return playerKeys[localClientNum].overstrikeMode;
}

// 8233DCA8  client/cl_keys.cpp:1490  Store 1400AFA80
void Key_SetOverstrikeMode(int localClientNum, int state)
{
	playerKeys[localClientNum].overstrikeMode = state;
}

// 8233DCC0  client/cl_keys.cpp:1496  Store 1400AF810
int Key_IsDown(int localClientNum, int keynum)
{
	return keynum == -1 ? 0 : playerKeys[localClientNum].keys[keynum].down;
}

// Store 1400AFAC0. A key's number from its name: a single character is its own number, "0x" and two lower-case hex
// digits a number up to 0xFF, else a name in keynames (any case); -1 for none. The single character is a signed
// char, so one from 0x80 up comes back negative (B0022): bind, bind_swap and unbind then index the bindings with it.
int Key_StringToKeynum(const char *str)
{
	if (!str || !str[0])
		return -1;
	if (!str[1])
		return str[0];  // B0022: sign-extended
	if (str[0] == '0' && str[1] == 'x' && strlen(str) == 4)
	{
		int n1 = str[2];
		if (I_isdigit(n1))
			n1 = (n1 - '0') * 16;
		else if ((unsigned int)(n1 - 'a') < 6)
			n1 = (n1 - 'a' + 10) * 16;
		else
			n1 = 0;
		int n2 = str[3];
		if (I_isdigit(n2))
			return n1 + n2 - '0';
		if ((unsigned int)(n2 - 'a') < 6)
			return n1 + n2 - 'a' + 10;
		return n1;
	}
	for (keyname_t *kn = keynames; kn->name; ++kn)
		if (!I_stricmp(str, kn->name))
			return kn->keynum;
	return -1;
}

// 8233DE90  client/cl_keys.cpp:1592  Store 1400AF840
const char *Key_KeynumToString(int keynum, int translate)
{
	if (keynum == -1)
		return "<KEY NOT FOUND>";
	if ((unsigned int)keynum > 255)
		return "<OUT OF RANGE>";
	if (translate && SEH_GetCurrentLanguage() == 1 && keynum >= '0' && keynum <= '9')
		return frenchNumberKeysMap[keynum - '0'];

	if (keynum >= '!' && keynum <= '~' && keynum != '"')
	{
		keynumString[0] = (char)toupper(keynum);
		keynumString[1] = 0;
		if (keynum != ';' || translate)
			return keynumString;
	}
	for (keyname_t *kn = translate ? keynames_localized : keynames; kn->name; ++kn)
		if (keynum == kn->keynum)
			return kn->name;

	const char *hex = "0123456789abcdef";
	keynumString[0] = '0';
	keynumString[1] = 'x';
	keynumString[2] = hex[keynum >> 4];
	keynumString[3] = hex[keynum & 15];
	keynumString[4] = 0;
	return keynumString;
}

// 8233E0B8  client/cl_keys.cpp:1685  Store 1400AF9A0
void Key_SetBinding(int localClientNum, int keynum, int binding)
{
	if (keynum == -1)
		return;
	playerKeys[localClientNum].keys[keynum].binding = binding;

	// Store dvar_modifiedFlags (also used by Dvar_RegisterFloat), after the CRT's lazy TLS initializer.
	unsigned char **tlsArray;
	__asm__ volatile("movq %%gs:0x58, %0" : "=r"(tlsArray));
	unsigned int index = _tls_index;
	if (!tlsArray[index][0x40])
		sub_14043AB58();
	*(unsigned int *)(tlsArray[index] + 0x28) |= DVAR_ARCHIVE;
}

// 8233E120  client/cl_keys.cpp:1706  Store 1400AF6E0
int Key_GetBindingForCmd(const char *cmd)
{
	for (int i = 0; i < 91; ++i)
		if (!I_stricmp(cmd, g_bindCommands[i]))
			return i;
	return 0;
}

// 8233E230  client/cl_keys.cpp:1732  Store 1400AF6C0
int Key_GetBinding(int localClientNum, int keynum)
{
	return playerKeys[localClientNum].keys[keynum].binding;
}

// 8233E2C0  client/cl_keys.cpp:1740  Store 1400AF750
// The Store searches only numbered bindings. Return at most the first two keys in key number order.
int Key_GetCommandAssignmentInternal(int localClientNum, const char *cmd, int *keys, int)
{
	keys[0] = keys[1] = -1;
	int binding = Key_GetBindingForCmd(cmd);
	if (!binding)
		return 0;
	int count = 0;
	for (int i = 0; i < 256; ++i)
	{
		if (playerKeys[localClientNum].keys[i].binding == binding)
		{
			keys[count++] = i;
			if (count == 2)
				break;
		}
	}
	return count;
}

// 8233E438  client/cl_keys.cpp:1807  Store 1400AF740
int Key_GetCommandAssignment(int localClientNum, const char *cmd, int *keys)
{
	return Key_GetCommandAssignmentInternal(localClientNum, cmd, keys, 0);
}

// 8233EFE0  client/cl_keys.cpp:2742  Store 1400AF5A0
// The PC loop has no trigger exceptions. Key release is inlined, including the demo and UI notifications.
void Key_ClearStates_Internal(int localClientNum, bool)
{
	PlayerKeyState *state = &playerKeys[localClientNum];
	state->anyKeyDown = 0;
	for (int i = 0; i < 256; ++i)
	{
		KeyState *key = &state->keys[i];
		if (key->down)
		{
			key->down = key->repeats = 0;
			if (--state->anyKeyDown < 0)
				state->anyKeyDown = 0;
			state->locSelInputState = LOC_SEL_INPUT_NONE;
			if (clientUIActives[0].cgameInitialized)
				sub_1400A4530(localClientNum);
			if (!(clientUIActives[0].keyCatchers & 1))
				CL_Demo_HandleInput(localClientNum, i, 0);
			if (key->binding < 75 && (key->binding & 1))
				CL_ExecBinding(localClientNum, key->binding + 1, i);
			if ((clientUIActives[0].keyCatchers & KEYCATCH_UI) && cls.uiStarted)
				UI_KeyEvent(localClientNum, i, 0);
		}
		key->down = key->repeats = 0;
	}
}

// 8233F090  client/cl_keys.cpp:2770  Store 1400AF590
void Key_ClearStates(int localClientNum)
{
	Key_ClearStates_Internal(localClientNum, false);
}

// 8233F240  client/cl_keys.cpp:2854  Store 1400AFAA0
void Key_Shutdown()
{
	for (KeyState &key : playerKeys[0].keys)
		key.binding = 0;
}

// 8233F2A8  client/cl_keys.cpp:2876  Store 1400AF800
bool Key_IsCatcherActive(int, int mask)
{
	return (clientUIActives[0].keyCatchers & mask) != 0;
}

// 8233F328  client/cl_keys.cpp:2885  Store 1400AF4F0
void Key_AddCatcher(int, int mask)
{
	clientUIActives[0].keyCatchers |= mask;
}

// 8233F3A8  client/cl_keys.cpp:2894  Store 1400AF970
void Key_RemoveCatcher(int, int andMask)
{
	clientUIActive_t *ui = &clientUIActives[0];
	ui->keyCatchers &= andMask;
	ui->displayHUDWithKeycatchUI = (ui->keyCatchers & KEYCATCH_UI) && ui->displayHUDWithKeycatchUI;
}

// 8233F470  client/cl_keys.cpp:2909  Store 1400AFA20
// Keep the console catcher even if the requested mask omits it.
void Key_SetCatcher(int, int mask)
{
	clientUIActive_t *ui = &clientUIActives[0];
	ui->keyCatchers = mask | (ui->keyCatchers & 1);
	ui->displayHUDWithKeycatchUI = (ui->keyCatchers & KEYCATCH_UI) && ui->displayHUDWithKeycatchUI;
}
