// The textures and buffers behind the engine's Direct3D pointers (engine.h). To be written: until then nothing is made,
// and the game can't be started with Vulkan (records/vulkan.tsv).

#include "engine.h"

// A number each, so that the linker doesn't make one function of them all, which the tests couldn't tell apart.
static void Unwritten(int which) { GfxVk_SetError("textures and buffers aren't written yet", which); }

VkTexture *VkTexture_Create(const VkTextureParms *) { Unwritten(1); return nullptr; }
bool VkTexture_Write(VkTexture *, u32, u32, u32, u32, u32, u32, u32, u32, const void *, u32, u32) { Unwritten(2); return false; }
void VkTexture_AddReference(VkTexture *) { Unwritten(3); }
void VkTexture_Release(VkTexture *) { Unwritten(4); }
VkGeometryBuffer *VkGeometryBuffer_Create(u32, bool, bool) { Unwritten(5); return nullptr; }
void *VkGeometryBuffer_Lock(VkGeometryBuffer *, u32, u32, u32) { Unwritten(6); return nullptr; }
void VkGeometryBuffer_Unlock(VkGeometryBuffer *) { Unwritten(7); }
void VkGeometryBuffer_Release(VkGeometryBuffer *) { Unwritten(8); }
u32 vkResourcesWaiting;
void VkResources_Flush(VkCommandBuffer) { Unwritten(9); }
