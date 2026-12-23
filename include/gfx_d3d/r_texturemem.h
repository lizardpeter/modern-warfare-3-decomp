// gfx_d3d/r_texturemem.h: how much memory the video card has (PC only; the original file's name isn't known).
#pragma once

#include <windows.h>

extern HMODULE data_144861C38;             // ddraw.dll, while it is asked
extern unsigned int data_144861C30;        // the most R_AvailableTextureMemory has said
extern const unsigned char data_140499B70[16];  // IID_IDirectDraw7

unsigned int sub_140208C30(GUID *guid);
unsigned int sub_140208AF0(GUID *guid, const char *name);
int __stdcall sub_140208910(GUID *guid, char *description, char *name, void *context, HMONITOR monitor);
int __stdcall sub_140208940(GUID *guid, char *description, char *name, void *context, HMONITOR monitor);
unsigned int R_AvailableTextureMemory();
unsigned int sub_1402088E0();
