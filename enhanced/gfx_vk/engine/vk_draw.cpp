// Draws (engine.h). To be written: until then nothing is drawn, and the game can't be started with Vulkan
// (records/vulkan.tsv).

#include "engine.h"

void VkConstants_Set(GfxVkStage, u32, const float *, u32) {}
void VkState_SetDepthBias(float, float) {}
void VkState_SetTexture(u32, IDirect3DBaseTexture9 *) { GfxVk_SetError("draws aren't written yet", 1); }
void VkDraw_Indexed(const GfxCmdBufPrimState *, u32, u32) {}
void VkDraw_Up(const GfxCmdBufPrimState *, u32, u32, const void *, u32) {}
