// win32/win_shared.cpp: the paths the file system starts from.
//
// Store VAs (iw5mp_ship, records/names.tsv); the Xbox 360 reference has no Win32 layer.
extern "C" __declspec(dllimport) char *__cdecl _getcwd(char *buffer, int size);

extern char s_sysCwd[256];

// Store 14031D6E0
// The working directory: fs_basepath's default, and so fs_homepath's, where the game reads and writes its files
// (FS_InitFilesystem's dvars, 1403052A0).
const char *Sys_Cwd()
{
	_getcwd(s_sysCwd, 255);
	s_sysCwd[255] = 0;
	return s_sysCwd;
}
