// qcommon/cmd.h, as far as the reconstruction needs it.
#pragma once

// The command being run and its words (CmdArgs), by how deep commands run commands.
struct CmdArgs
{
	int nesting;
	int localClientNum[8];
	int controllerIndex[8];
	int argc[8];
	const char **argv[8];
};
static_assert(__builtin_offsetof(CmdArgs, argc) == 0x44, "CmdArgs::argc (Store)");
static_assert(__builtin_offsetof(CmdArgs, argv) == 0x68, "CmdArgs::argv (Store)");
extern CmdArgs cmd_args;

struct cmd_function_s
{
	cmd_function_s *next;
	const char *name;
	void (*function)();
};
extern cmd_function_s *cmd_functions;  // Store 144AA8908

// Links the caller's entry, which has to stay, unless the name is taken.
void Cmd_AddCommandInternal(const char *cmdName, void (*function)(), cmd_function_s *allocedCmd);
void Cbuf_AddText(int localClientNum, const char *text);
