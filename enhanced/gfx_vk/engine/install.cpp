// Putting the Vulkan renderer in place of the Direct3D 9 one (engine.h, docs/vulkan.md "The seam").
//
// The exe's functions that call Direct3D are pointed at Vulkan's versions by the same 14-byte jump the loader writes for
// the enhanced build's other replacements (runtime/loader), but from the DLL and only when Vulkan is asked for: a game
// started without it runs the exe's own Direct3D code untouched.

#include <windows.h>

#include <string.h>

#include "engine.h"
#include "enhanced/gfx_vk.h"
#include "vk_platform.h"

struct Redirect
{
	unsigned long long rva;
	const void *target;
	unsigned char prologue[16];  // the exe function's first bytes
};
struct Redirects
{
	unsigned long long count;
	Redirect entries[1];
};
extern "C" const unsigned long long iw5_vulkan_missing;  // how many replacements are still to be written
extern "C" const Redirects iw5_vulkan_redirects;  // tools/runtime_link.py makes it from records/vulkan.tsv

enum { JUMP_SIZE = 14 };  // jmp qword ptr [rip+0], then the address

// Where R_RegisterDvars (Store 1401D7120) makes r_displayMode 0, "fullscreen", 1, "windowed (no border)" (bugs.tsv B0056):
// 1401D724B: CMP dword ptr [RAX + 0x10],EBP (0); JNZ 1401D725B. Always taken, the setting is what the player chose.
enum { FULLSCREEN_TEST = 0x1D724B, FULLSCREEN_JUMP = 3 };
static const unsigned char s_fullscreenTest[5] = {0x39, 0x68, 0x10, 0x75, 0x0B};

bool VkRenderer_Requested(const char *commandLine)
{
	// "+set r_vulkan 1", however it is spaced; the last one counts, as with any setting
	bool requested = false;
	for (const char *at = commandLine; at && (at = strstr(at, "r_vulkan")); )
	{
		at += 8;
		if (*at != ' ' && *at != '\t' && *at != '"')
			continue;
		while (*at == ' ' || *at == '\t' || *at == '"')
			at++;
		requested = *at == '1';
	}
	return requested;
}

bool VkRenderer_Install()
{
	if (iw5_vulkan_missing)
	{
		// functions left on Direct3D would call methods of Vulkan's objects
		GfxVk_SetError("the Vulkan renderer isn't finished in this build; parts missing", (int)iw5_vulkan_missing);
		return false;
	}
	unsigned char *exe = (unsigned char *)GetModuleHandleA(nullptr);
	const Redirects *table = &iw5_vulkan_redirects;
	for (unsigned long long i = 0; i < table->count; i++)
	{
		if (memcmp(exe + table->entries[i].rva, table->entries[i].prologue, 16))
		{
			GfxVk_SetError("a function to replace isn't the one the table was made for", (int)table->entries[i].rva);
			return false;
		}
	}
	if (memcmp(exe + FULLSCREEN_TEST, s_fullscreenTest, sizeof(s_fullscreenTest)))
	{
		GfxVk_SetError("the display mode's test isn't where it was", FULLSCREEN_TEST);
		return false;
	}
	unsigned char *jump = exe + FULLSCREEN_TEST + FULLSCREEN_JUMP;
	DWORD protection;
	if (!VirtualProtect(jump, 1, PAGE_EXECUTE_READWRITE, &protection))
	{
		GfxVk_SetError("the display mode's test can't be changed", (int)GetLastError());
		return false;
	}
	*jump = 0xEB;  // JMP
	VirtualProtect(jump, 1, protection, &protection);
	FlushInstructionCache(GetCurrentProcess(), jump, 1);
	for (unsigned long long i = 0; i < table->count; i++)
	{
		unsigned char *code = exe + table->entries[i].rva;
		DWORD old;
		if (!VirtualProtect(code, JUMP_SIZE, PAGE_EXECUTE_READWRITE, &old))
		{
			// some are replaced and some aren't: the game can't go on
			GfxVk_SetError("a function to replace can't be written", (int)GetLastError());
			TerminateProcess(GetCurrentProcess(), 1);
		}
		static const unsigned char jump[6] = {0xFF, 0x25, 0, 0, 0, 0};
		memcpy(code, jump, 6);
		memcpy(code + 6, &table->entries[i].target, 8);
		VirtualProtect(code, JUMP_SIZE, old, &old);
		FlushInstructionCache(GetCurrentProcess(), code, JUMP_SIZE);
	}
	return true;
}

extern "C" void Enhanced_ChooseRenderer(const char *commandLine)
{
	if (!VkRenderer_Requested(commandLine) || VkRenderer_Install())
		return;
	MessageBoxA(nullptr, gfxVk.error, "Modern Warfare 3: Vulkan", MB_ICONERROR);
	TerminateProcess(GetCurrentProcess(), 1);
}
