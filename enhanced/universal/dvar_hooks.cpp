// enhanced/universal/dvar_hooks.cpp: the enhanced defaults and the player's field of view kept (P0026; B0016, B0017).
//
// Two call hooks (tools/runtime_link.py CALL_HOOKS); the functions around them keep their own code:
// - Com_ExecStartupConfigs (Store 14026C100) puts "exec default_mp.cfg" in the command buffer, then the player's
//   config_mp.cfg. default_mp.cfg runs default_mp_gamesettings.cfg, whose "set cg_fovscale 1" writes out the original
//   default over the enhanced one. The enhanced defaults are set again right after it, before the player's config.
// - The server command that sets client dvars (CG_SetClientDvarFromServer, inlined in the Store's server command
//   parser 1400A58E0: the name checked against its list of 63 CRC-32s, then Dvar_SetFromStringByName at 1400A6639)
//   no longer sets cg_fov or cg_fovScale: the end of every match sets cg_fovScale for each player.
// Built with unwind tables (a Com_Error longjmp may unwind through either).

void Cbuf_AddText(int localClientNum, const char *text);
void Dvar_SetFromStringByName(const char *dvarName, const char *string);
const char *Dvar_EnhancedDefaultCommands();
bool Dvar_IsPlayerOnlySetting(const char *dvarName);

extern "C" void Enhanced_ExecDefaultConfigs(int localClientNum, const char *text)
{
	Cbuf_AddText(localClientNum, text);
	Cbuf_AddText(localClientNum, Dvar_EnhancedDefaultCommands());
}

extern "C" void Enhanced_SetClientDvarFromServer(const char *dvarName, const char *string)
{
	if (Dvar_IsPlayerOnlySetting(dvarName))
		return;
	Dvar_SetFromStringByName(dvarName, string);
}
