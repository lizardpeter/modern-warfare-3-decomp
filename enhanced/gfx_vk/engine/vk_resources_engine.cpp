// The textures and buffers behind the engine's Direct3D pointers (engine.h). To be written: until then nothing is made,
// and the game can't be started with Vulkan (records/vulkan.tsv).

#include "engine.h"

static void Unwritten() { GfxVk_SetError("textures and buffers aren't written yet", 0); }

VkTexture *VkTexture_Create(const VkTextureParms *) { Unwritten(); return nullptr; }
bool VkTexture_Write(VkTexture *, u32, u32, u32, u32, u32, u32, u32, u32, const void *, u32, u32) { Unwritten(); return false; }
void VkTexture_AddReference(VkTexture *) {}
void VkTexture_Release(VkTexture *) {}
VkGeometryBuffer *VkGeometryBuffer_Create(u32, bool, bool) { Unwritten(); return nullptr; }
void *VkGeometryBuffer_Lock(VkGeometryBuffer *, u32, u32, u32) { Unwritten(); return nullptr; }
void VkGeometryBuffer_Unlock(VkGeometryBuffer *) {}
void VkGeometryBuffer_Release(VkGeometryBuffer *) {}
u32 vkResourcesWaiting;
void VkResources_Flush(VkCommandBuffer) {}
