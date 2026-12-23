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
