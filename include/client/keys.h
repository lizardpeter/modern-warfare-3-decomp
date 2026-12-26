// client/cl_keys.cpp: key names and bindings (Store layout).
#pragma once

struct keyname_t
{
	const char *name;
	int keynum;
};

extern keyname_t keynames[];  // terminated by a null name

int Key_StringToKeynum(const char *str);

// Store keys have the three integers of the Xbox KeyState and no bindingCheat pointer.
struct KeyState
{
	int down;
	int repeats;
	int binding;
};

enum LocSelInputState
{
	LOC_SEL_INPUT_NONE,
	LOC_SEL_INPUT_CONFIRM,
	LOC_SEL_INPUT_CANCEL,
};

struct PlayerKeyState
{
	char unknown0[0x11C];
	int overstrikeMode;
	int anyKeyDown;
	KeyState keys[256];
	LocSelInputState locSelInputState;
};
static_assert(sizeof(PlayerKeyState) == 0xD28, "PlayerKeyState");
static_assert(__builtin_offsetof(PlayerKeyState, keys) == 0x124, "PlayerKeyState::keys");
static_assert(__builtin_offsetof(PlayerKeyState, locSelInputState) == 0xD24, "PlayerKeyState::locSelInputState");
extern PlayerKeyState playerKeys[1];

int Key_GetOverstrikeMode(int localClientNum);
void Key_SetOverstrikeMode(int localClientNum, int state);
int Key_IsDown(int localClientNum, int keynum);
const char *Key_KeynumToString(int keynum, int translate);
void Key_SetBinding(int localClientNum, int keynum, int binding);
int Key_GetBindingForCmd(const char *cmd);
int Key_GetBinding(int localClientNum, int keynum);
int Key_GetCommandAssignmentInternal(int localClientNum, const char *cmd, int *keys, int controller);
int Key_GetCommandAssignment(int localClientNum, const char *cmd, int *keys);
void Key_ClearStates_Internal(int localClientNum, bool exceptTriggers);
void Key_ClearStates(int localClientNum);
void Key_Shutdown();
bool Key_IsCatcherActive(int localClientNum, int mask);
void Key_AddCatcher(int localClientNum, int mask);
void Key_RemoveCatcher(int localClientNum, int andMask);
void Key_SetCatcher(int localClientNum, int mask);
