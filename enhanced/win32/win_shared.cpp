// enhanced/win32/win_shared.cpp: the game's files in the game's own folder (P0020).
//
// fs_basepath, and with it fs_homepath (where the game writes players2\: config_mp.cfg, profiles, mpdata, ...),
// default to the working directory (FS_InitFilesystem, 1403052A0). The Store starts the game in its folder, but a
// shortcut or command line elsewhere would put the player's files there. Here the working directory the file system
// starts from is the folder of iw5mp_ship.exe (Sys_DefaultInstallPath, 14031D720), as everything the enhanced build
// writes (players\, players2\demonware\, iw5_enhanced.log) already is. Nothing is ever written to AppData or any
// other folder of the user's.
extern char s_sysCwd[256];
const char *Sys_DefaultInstallPath();

// Store 14031D6E0
const char *Sys_Cwd()
{
	const char *folder = Sys_DefaultInstallPath();
	int i = 0;
	for (; i < 255 && folder[i]; ++i)
		s_sysCwd[i] = folder[i];
	s_sysCwd[i] = 0;
	s_sysCwd[255] = 0;
	return s_sysCwd;
}
