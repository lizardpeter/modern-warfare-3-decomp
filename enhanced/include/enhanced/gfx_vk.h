#pragma once

// Puts the Vulkan renderer in place when the command line asks for it (enhanced/gfx_vk/engine/install.cpp). On the game's
// only thread, before Com_Init. When it is asked for and can't be put in place, the game ends and says why.
extern "C" void Enhanced_ChooseRenderer(const char *commandLine);
