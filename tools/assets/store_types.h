// The Store's own layouts for the types whose x64 layout differs from the Xbox 360 PDB's (tools/assets/layout.py
// reads this file after analysis/iw5mp_xenon/pdb/types.h; a type here replaces the PDB's). Offsets are the Store's
// (x64), each from the iw5mp_ship loader cited above the type: the loader's header size, where it follows each
// pointer and what count it multiplies. Field names are the Xbox 360 PDB's where the field exists there; a field the
// Store has and the 360 does not is named after what the Store's code does with it, and said so. Bytes no loader
// or code reads are left out (the views show them as gaps).
//
// The format is the PDB dump's (types.h), so layout.py parses both the same way.

// ---- materials ---------------------------------------------------------------------------------------------------

// Load_MaterialInfo 1400FAF70: 0x20 bytes, the name at +0. The rest as the 360 (drawSurf is 8 bytes).
struct MaterialInfo { /* Size=0x20 */
  /* 0x0000 */ const char* name;
  /* 0x0008 */ unsigned char gameFlags;
  /* 0x0009 */ unsigned char sortKey;
  /* 0x000a */ unsigned char textureAtlasRowCount;
  /* 0x000b */ unsigned char textureAtlasColumnCount;
  /* 0x0010 */ GfxDrawSurf drawSurf;
  /* 0x0018 */ uint32_t surfaceTypeBits;
};

// Load_Material 1400FAB90: 0x80 bytes; info at +0 (1400FAF70); the technique set at +0x60 (1400FB540); textureCount
// at +0x56 x 0x10 bytes at +0x68; constantCount at +0x57 x 0x20 at +0x70 (aligned 16); stateBitsCount at +0x58 x 8
// at +0x78. stateBitsEntry fills +0x20 to +0x56: one per technique, 54 (the technique set's count below). The 360's
// materialType, layerCount and subMaterials are not in the Store's.
struct Material { /* Size=0x80 */
  /* 0x0000 */ MaterialInfo info;
  /* 0x0020 */ unsigned char stateBitsEntry[54];
  /* 0x0056 */ unsigned char textureCount;
  /* 0x0057 */ unsigned char constantCount;
  /* 0x0058 */ unsigned char stateBitsCount;
  /* 0x0059 */ unsigned char stateFlags;
  /* 0x005a */ unsigned char cameraRegion;
  /* 0x0060 */ MaterialTechniqueSet* techniqueSet;
  /* 0x0068 */ MaterialTextureDef* textureTable;
  /* 0x0070 */ MaterialConstantDef* constantTable;
  /* 0x0078 */ GfxStateBits* stateBitsTable;
};

// 1400FAB90's texture loop: 0x10 bytes each; semantic (+7) 11 is a water map (Load_water_t 140105D30, then 140209180),
// anything else an image (Load_GfxImagePtr 1400F8370) at +8.
struct MaterialTextureDef { /* Size=0x10 */
  /* 0x0000 */ uint32_t nameHash;
  /* 0x0004 */ char nameStart;
  /* 0x0005 */ char nameEnd;
  /* 0x0006 */ unsigned char samplerState;
  /* 0x0007 */ unsigned char semantic;
  /* 0x0008 */ MaterialTextureDefInfo u;
};

// Load_MaterialTechniqueSet 1400FB420: 0x1C8 bytes, the name at +0, then 54 technique pointers from +0x18 (0x1B0
// bytes), each loaded by 1400FB340. remappedTechniqueSet is not followed by the loader.
struct MaterialTechniqueSet { /* Size=0x1c8 */
  /* 0x0000 */ const char* name;
  /* 0x0008 */ unsigned char worldVertFormat;
  /* 0x0010 */ MaterialTechniqueSet* remappedTechniqueSet;
  /* 0x0018 */ MaterialTechnique* techniques[54];
};

// 1400FB340: 0x10 bytes, then passCount (+0xA) passes of 0x28 (1400FAFF0), then the name (+0). The passes are a
// separate allocation following the header (view.py reads passCount of them).
struct MaterialTechnique { /* Size=0x10 */
  /* 0x0000 */ const char* name;
  /* 0x0008 */ uint16_t flags;
  /* 0x000a */ uint16_t passCount;
  /* 0x0010 */ MaterialPass passArray[1];
};

// 1400FAFF0: 0x28 bytes; the vertex declaration (1400FB6C0), vertex shader (1400FB8B0) and pixel shader (1400FB280)
// at +0, +8, +0x10; perPrimArgCount + perObjArgCount + stableArgCount (+0x18, +0x19, +0x1A) arguments of 0x10 at +0x20.
// The 360's vertexShaderArray and precompiledIndex are not in the Store's.
struct MaterialPass { /* Size=0x28 */
  /* 0x0000 */ MaterialVertexDeclaration* vertexDecl;
  /* 0x0008 */ MaterialVertexShader* vertexShader;
  /* 0x0010 */ MaterialPixelShader* pixelShader;
  /* 0x0018 */ unsigned char perPrimArgCount;
  /* 0x0019 */ unsigned char perObjArgCount;
  /* 0x001a */ unsigned char stableArgCount;
  /* 0x001b */ unsigned char customSamplerFlags;
  /* 0x0020 */ MaterialShaderArgument* args;
};

// 1400FAFF0's argument loop: 0x10 bytes; type (+0) 1 or 8 has a 0x10-byte literal at +8.
struct MaterialShaderArgument { /* Size=0x10 */
  /* 0x0000 */ uint16_t type;
  /* 0x0002 */ uint16_t dest;
  /* 0x0008 */ MaterialArgumentDef u;
};

// ---- images ------------------------------------------------------------------------------------------------------

// Load_GfxImage 1400F82C0: 0x28 bytes, the name at +0x20, the texture at +0 (1400F88C0: a load definition, which
// Load_Texture's creation 1401DB500 clears once used; load.py keeps its data, docs/assets/images.md). The 360's
// GfxImage holds a D3D texture inline and is 0x70. What the texture code does with the fields (1401DB500, 1401DC1E0,
// 1401DCF90, 1401DB440): mapType 3 a 2D image, 4 a 3D one, 5 a cube map; category 3 is read from images/<name>.iwi,
// 1 and 2 carry their data in the zone; width, height and depth are the image's size; cardMemory[0] and [1] the
// texture data's size. The bytes at +0xB (flags: 2 no picmip, 4 no data to create) and +0xC (the picmip level) are
// runtime, left out.
struct GfxImage { /* Size=0x28 */
  /* 0x0000 */ GfxImageLoadDef* texture;
  /* 0x0008 */ unsigned char mapType;
  /* 0x0009 */ unsigned char semantic;
  /* 0x000a */ unsigned char category;
  /* 0x0010 */ uint32_t cardMemory[2];
  /* 0x0018 */ uint16_t width;
  /* 0x001a */ uint16_t height;
  /* 0x001c */ uint16_t depth;
  /* 0x0020 */ const char* name;
};

// 1400F88C0: 0x10 bytes, then resourceSize (+0xC) bytes of texture data; 1401DB500 creates the texture from it.
struct GfxImageLoadDef { /* Size=0x10 */
  /* 0x0000 */ unsigned char levelCount;
  /* 0x0004 */ int32_t flags;
  /* 0x0008 */ int32_t format;
  /* 0x000c */ int32_t resourceSize;
};

// ---- models ------------------------------------------------------------------------------------------------------

// Load_XModelSurfs 140102C50: 0x30 bytes, the name at +0, numsurfs (+0x10) surfaces of 0x58 at +8 (140102F40).
struct XModelSurfs { /* Size=0x30 */
  /* 0x0000 */ const char* name;
  /* 0x0008 */ XSurface* surfs;
  /* 0x0010 */ uint16_t numsurfs;
  /* 0x0014 */ int32_t partBits[6];
};

// 140102F40: 0x58 bytes each. The byte at +6 is set to the loading zone's index (14010F390); vertInfo at +0x18
// (140103280); vertCount (+2) vertices of 0x20 at +0x28 into block 6 (aligned 16); vertListCount (+0x30) rigid lists
// of 0x10 at +0x38; triCount (+4) triangles of 6 bytes at +0x10 into block 7 (aligned 16). The 360's D3D buffers and
// quantizeScale are not in the Store's.
struct XSurface { /* Size=0x58 */
  /* 0x0000 */ unsigned char tileMode;
  /* 0x0001 */ unsigned char flags;
  /* 0x0002 */ uint16_t vertCount;
  /* 0x0004 */ uint16_t triCount;
  /* 0x0006 */ unsigned char zoneHandle;
  /* 0x0010 */ uint16_t* triIndices;
  /* 0x0018 */ XSurfaceVertexInfo vertInfo;
  /* 0x0028 */ GfxPackedVertex* verts0;
  /* 0x0030 */ uint32_t vertListCount;
  /* 0x0038 */ XRigidVertList* vertList;
  /* 0x0040 */ int32_t partBits[6];
};

// 140103280: 0x10 bytes; (vertCount[0] + 3 vertCount[1] + 5 vertCount[2] + 7 vertCount[3]) u16s at +8.
struct XSurfaceVertexInfo { /* Size=0x10 */
  /* 0x0000 */ int16_t vertCount[4];
  /* 0x0008 */ uint16_t* vertsBlend;
};

// 140102F40's rigid list loop: 0x10 bytes, the collision tree at +8 (1401031D0).
struct XRigidVertList { /* Size=0x10 */
  /* 0x0000 */ uint16_t boneOffset;
  /* 0x0002 */ uint16_t vertCount;
  /* 0x0004 */ uint16_t triOffset;
  /* 0x0006 */ uint16_t triCount;
  /* 0x0008 */ XSurfaceCollisionTree* collisionTree;
};

// 1401031D0: 0x38 bytes; nodeCount (+0x18) nodes of 0x10 at +0x20 (aligned 16), leafCount (+0x28) u16 leaves at +0x30.
struct XSurfaceCollisionTree { /* Size=0x38 */
  /* 0x0000 */ float trans[3];
  /* 0x000c */ float scale[3];
  /* 0x0018 */ uint32_t nodeCount;
  /* 0x0020 */ XSurfaceCollisionNode* nodes;
  /* 0x0028 */ uint32_t leafCount;
  /* 0x0030 */ XSurfaceCollisionLeaf* leafs;
};

// ---- sounds ------------------------------------------------------------------------------------------------------

// Load_SoundFile (1401059D0's +0x28, then 1400FCD40): 0x18 bytes; type (+0) 1 is a loaded sound (Load_LoadedSoundPtr
// 1400FA650) at +8, anything else a streamed sound, 0x10 bytes at +8 (1400FD280).
struct SoundFile { /* Size=0x18 */
  /* 0x0000 */ unsigned char type;
  /* 0x0001 */ unsigned char exists;
  /* 0x0008 */ SoundFileRef u;
};

union SoundFileRef { /* Size=0x10 */
  /* 0x0000 */ LoadedSound* loadSnd;
  /* 0x0000 */ StreamedSound streamSnd;
};

// 1400FD280: two strings (the 360's StreamFileName holds a file index and a packed name instead).
struct StreamedSound { /* Size=0x10 */
  /* 0x0000 */ const char* dir;
  /* 0x0008 */ const char* name;
};

// Load_SpeakerMap 1400FCDC0: 0x40 bytes, the name at +8, then two rows of two channel maps from +0x10 (1400FCE90).
struct SpeakerMap { /* Size=0x40 */
  /* 0x0000 */ bool isDefault;
  /* 0x0008 */ const char* name;
  /* 0x0010 */ XAUDIOCHANNELMAP channelMaps[2][2];
};

// 1400FCE90: 0xC bytes each, packed to 4: EntryCount (+0) entries of 8 bytes at +4.
struct XAUDIOCHANNELMAP { /* Size=0xc */
  /* 0x0000 */ unsigned char EntryCount;
  /* 0x0004 */ XAUDIOCHANNELMAPENTRY* paEntries;
};

// Load_LoadedSound 1400FA5B0: 0x40 bytes, the name at +0, then 0x38 bytes from +8 (Load_SndData 140102530): data of
// +0x20 bytes at +0x38, which 1403597E0 then copies into the sound system's own buffer. The 360's XaSound is not the
// Store's. The bytes from +8 read as a WAVEFORMATEX's first 0x10 (format tag, channels, rate, bytes per second, block
// align, bits per sample: on loaded sounds, 1, 1, 22050, 44100, 2, 16), so they carry the WAVEFORMATEX names; no
// Store symbol names them. +0x1C is 0x2C on every loaded sound measured so far, and no code is known to read it.
struct LoadedSound { /* Size=0x40 */
  /* 0x0000 */ const char* name;
  /* 0x0008 */ uint16_t wFormatTag;
  /* 0x000a */ uint16_t nChannels;
  /* 0x000c */ uint32_t nSamplesPerSec;
  /* 0x0010 */ uint32_t nAvgBytesPerSec;
  /* 0x0014 */ uint16_t nBlockAlign;
  /* 0x0016 */ uint16_t wBitsPerSample;
  /* 0x001c */ uint32_t unknown1C;
  /* 0x0020 */ uint32_t dataLen;
  /* 0x0038 */ unsigned char* data;
};

// Load_XModel 1401025F0: 0x1A0 bytes, the name at +0; numBones (+8) bone names at +0x28 (script strings,
// 1400FC9A0); numBones - numRootBones (+9) parents (1 byte) at +0x30, quaternions (8 bytes) at +0x38 and
// translations (0xC bytes) at +0x40; numBones partClassification bytes at +0x48 and base matrices (0x20) at +0x50;
// numsurfs (+0xA) material handles at +0x58 (1400FAE70); four LOD infos of 0x38 from +0x60 (each one's surfaces by
// 140102D10, then 140110CE0 copies partBits and surfs from them); numCollSurfs (+0x150) collision surfaces of 0x30
// at +0x148; numBones bone infos of 0x1C at +0x158; the phys preset (1400FC580) at +0x188 and phys collmap
// (1400FC3D0) at +0x190. Between bounds (+0x164) and physPreset nothing is read by the loader.
struct XModel { /* Size=0x1a0 */
  /* 0x0000 */ const char* name;
  /* 0x0008 */ unsigned char numBones;
  /* 0x0009 */ unsigned char numRootBones;
  /* 0x000a */ unsigned char numsurfs;
  /* 0x000c */ float scale;
  /* 0x0010 */ uint32_t noScalePartBits[6];
  /* 0x0028 */ uint16_t* boneNames;
  /* 0x0030 */ unsigned char* parentList;
  /* 0x0038 */ int16_t* quats;
  /* 0x0040 */ float* trans;
  /* 0x0048 */ unsigned char* partClassification;
  /* 0x0050 */ DObjAnimMat* baseMat;
  /* 0x0058 */ Material** materialHandles;
  /* 0x0060 */ XModelLodInfo lodInfo[4];
  /* 0x0140 */ char maxLoadedLod;
  /* 0x0141 */ char numLods;
  /* 0x0142 */ char collLod;
  /* 0x0143 */ unsigned char flags;
  /* 0x0148 */ XModelCollSurf_s* collSurfs;
  /* 0x0150 */ int32_t numCollSurfs;
  /* 0x0154 */ int32_t contents;
  /* 0x0158 */ XBoneInfo* boneInfo;
  /* 0x0160 */ float radius;
  /* 0x0164 */ Bounds bounds;
  /* 0x0188 */ PhysPreset* physPreset;
  /* 0x0190 */ PhysCollmap* physCollmap;
};

// Load_XModel's LOD loop: 0x38 bytes each, the surfaces asset at +8 (140102D10). 140110CE0 copies the surfaces
// asset's partBits (+0x14) to +0x10 and its surfs (+8) to +0x28; numLods (XModel +0x141) of them are used (the
// game's 14010EDB0 sums numsurfs over them). The 8 bytes at +0x30 are not read by the loader.
struct XModelLodInfo { /* Size=0x38 */
  /* 0x0000 */ float dist;
  /* 0x0004 */ uint16_t numsurfs;
  /* 0x0006 */ uint16_t surfIndex;
  /* 0x0008 */ XModelSurfs* modelSurfs;
  /* 0x0010 */ int32_t partBits[6];
  /* 0x0028 */ XSurface* surfs;
};

// Load_XModel's collision loop: 0x30 bytes; numCollTris (+8) triangles of 0x30 at +0. The 360's has no triangles.
// The two fields are named for what the loader does with them.
struct XModelCollSurf_s { /* Size=0x30 */
  /* 0x0000 */ XModelCollTri_s* collTris;
  /* 0x0008 */ int32_t numCollTris;
  /* 0x000c */ Bounds bounds;
  /* 0x0024 */ int32_t boneIdx;
  /* 0x0028 */ int32_t contents;
  /* 0x002c */ int32_t surfFlags;
};

// 0x30 bytes each (Load_XModel); three planes of four floats. Not in the 360's PDB; named for their layout.
struct XModelCollTri_s { /* Size=0x30 */
  /* 0x0000 */ float plane[4];
  /* 0x0010 */ float svec[4];
  /* 0x0020 */ float tvec[4];
};

// ---- the world (gfx_map) -----------------------------------------------------------------------------------------

// Load_GfxWorld 1400F89A0: 0x3C8 bytes. The pointers it follows, in the 360's order with the 360's names: skies
// (count +0x1C, 0x20 each) at +0x20; dpvsPlanes (1400F9560) at +0x40; cellCount (dpvsPlanes' first field, +0x40)
// aabbTreeCounts at +0x60, aabbTrees (8 each, 1400F81A0) at +0x68 and cells (0x48 each, 1400F8020) at +0x70; draw
// (1400F9B10, 0xA8 bytes: the 360's is larger) at +0x78; lightGrid (1400F85E0) at +0x120; modelCount (+0x178) models
// of 0x3C at +0x180; materialMemoryCount (+0x1A4) entries of 0x10 at +0x1A8; sun (0x70) at +0x1B0; outdoorImage at
// +0x260; the runtime (block 2) visibility arrays from +0x268 to +0x2A0; primaryLightCount (+0x2C) shadow geometries
// of 0x18 at +0x2A8 and light regions of 0x10 at +0x2B0; dpvs (1400F9670, 0xA8 bytes) at +0x2B8; dpvsDyn (1400F92A0)
// at +0x360; heroOnlyLightCount (+0x3B4) lights of 0x44 at +0x3B8.
struct GfxWorld { /* Size=0x3c8 */
  /* 0x0000 */ const char* name;
  /* 0x0008 */ const char* baseName;
  /* 0x0010 */ int32_t planeCount;
  /* 0x0014 */ int32_t nodeCount;
  /* 0x0018 */ uint32_t surfaceCount;
  /* 0x001c */ int32_t skyCount;
  /* 0x0020 */ GfxSky* skies;
  /* 0x0028 */ uint32_t lastSunPrimaryLightIndex;
  /* 0x002c */ uint32_t primaryLightCount;
  /* 0x0030 */ uint32_t sortKeyLitDecal;
  /* 0x0034 */ uint32_t sortKeyEffectDecal;
  /* 0x0038 */ uint32_t sortKeyEffectAuto;
  /* 0x003c */ uint32_t sortKeyDistortion;
  /* 0x0040 */ GfxWorldDpvsPlanes dpvsPlanes;
  /* 0x0060 */ GfxCellTreeCount* aabbTreeCounts;
  /* 0x0068 */ GfxCellTree* aabbTrees;
  /* 0x0070 */ GfxCell* cells;
  /* 0x0078 */ GfxWorldDraw draw;
  /* 0x0120 */ GfxLightGrid lightGrid;
  /* 0x0178 */ int32_t modelCount;
  /* 0x0180 */ GfxBrushModel* models;
  /* 0x0188 */ Bounds bounds;
  /* 0x01a0 */ uint32_t checksum;
  /* 0x01a4 */ int32_t materialMemoryCount;
  /* 0x01a8 */ MaterialMemory* materialMemory;
  /* 0x01b0 */ sunflare_t sun;
  /* 0x0220 */ float outdoorLookupMatrix[4][4];
  /* 0x0260 */ GfxImage* outdoorImage;
  /* 0x0268 */ uint32_t* cellCasterBits;
  /* 0x0270 */ uint32_t* cellHasSunLitSurfsBits;
  /* 0x0278 */ GfxSceneDynModel* sceneDynModel;
  /* 0x0280 */ GfxSceneDynBrush* sceneDynBrush;
  /* 0x0288 */ uint32_t* primaryLightEntityShadowVis;
  /* 0x0290 */ uint32_t* primaryLightDynEntShadowVis[2];
  /* 0x02a0 */ unsigned char* nonSunPrimaryLightForModelDynEnt;
  /* 0x02a8 */ GfxShadowGeometry* shadowGeom;
  /* 0x02b0 */ GfxLightRegion* lightRegion;
  /* 0x02b8 */ GfxWorldDpvsStatic dpvs;
  /* 0x0360 */ GfxWorldDpvsDynamic dpvsDyn;
  /* 0x03b0 */ uint32_t mapVtxChecksum;
  /* 0x03b4 */ uint32_t heroOnlyLightCount;
  /* 0x03b8 */ GfxHeroOnlyLight* heroOnlyLights;
  /* 0x03c0 */ unsigned char fogTypesAllowed;
};

// 1400F9B10: 0xA8 bytes. reflectionProbeCount (+0) probes (image pointers) at +8, origins (0xC) at +0x10 and runtime
// textures (8) at +0x18; reflectionProbeReferenceCount (+0x20) origins (0xC) at +0x28 and references (1 byte) at
// +0x30; lightmapCount (+0x38) lightmaps (0x10: two image pointers) at +0x40, runtime textures at +0x48 and +0x50;
// the override images at +0x58 and +0x60; vertexCount (+0x68) vertices of 0x2C in vd (+0x70, 1400F9F90);
// vertexLayerDataSize (+0x80) bytes in vld (+0x88, 1400FA030); indexCount (+0x98) indices at +0xA0. The 360's
// inline D3D index buffer is not in the Store's.
struct GfxWorldDraw { /* Size=0xa8 */
  /* 0x0000 */ uint32_t reflectionProbeCount;
  /* 0x0008 */ GfxImage** reflectionProbes;
  /* 0x0010 */ GfxReflectionProbe* reflectionProbeOrigins;
  /* 0x0018 */ GfxTexture* reflectionProbeTextures;
  /* 0x0020 */ uint32_t reflectionProbeReferenceCount;
  /* 0x0028 */ GfxReflectionProbeReferenceOrigin* reflectionProbeReferenceOrigins;
  /* 0x0030 */ GfxReflectionProbeReference* reflectionProbeReferences;
  /* 0x0038 */ int32_t lightmapCount;
  /* 0x0040 */ GfxLightmapArray* lightmaps;
  /* 0x0048 */ GfxTexture* lightmapPrimaryTextures;
  /* 0x0050 */ GfxTexture* lightmapSecondaryTextures;
  /* 0x0058 */ GfxImage* lightmapOverridePrimary;
  /* 0x0060 */ GfxImage* lightmapOverrideSecondary;
  /* 0x0068 */ uint32_t vertexCount;
  /* 0x0070 */ GfxWorldVertexData vd;
  /* 0x0080 */ uint32_t vertexLayerDataSize;
  /* 0x0088 */ GfxWorldVertexLayerData vld;
  /* 0x0098 */ uint32_t indexCount;
  /* 0x00a0 */ uint16_t* indices;
};

// 1400F9F90: 0x10 bytes; vertexCount x 0x2C bytes at +0, then +8 receives the vertex buffer (1401C1EE0; null with
// no renderer).
struct GfxWorldVertexData { /* Size=0x10 */
  /* 0x0000 */ GfxWorldVertex* vertices;
  /* 0x0008 */ void* worldVb;
};

// 1400FA030: 0x10 bytes; vertexLayerDataSize bytes at +0, then +8 receives the vertex buffer.
struct GfxWorldVertexLayerData { /* Size=0x10 */
  /* 0x0000 */ unsigned char* data;
  /* 0x0008 */ void* layerVb;
};

// 1400F9670: 0xA8 bytes. smodelCount (+0) bytes in each of smodelVisData[3] (+0x38, runtime); staticSurfaceCount (+4)
// in each of surfaceVisData[3] (+0x50, runtime); staticSurfaceCount + the u32 at +8 sorted indices (u16) at +0x68;
// smodelCount instances (0x24) at +0x70; the world's surfaceCount surfaces (0x20, the material at +0x10) at +0x78 and
// bounds (0x18) at +0x80; smodelCount draw instances (0x58, the model at +0x38) at +0x88; the world's surfaceCount
// draw surfaces (8, runtime) at +0x90; the u32 at +0x30 cast flags (4, runtime) at +0x98. The u32 at +8 is not in
// the 360's: named for its use, a second surface count for the sorted index list.
struct GfxWorldDpvsStatic { /* Size=0xa8 */
  /* 0x0000 */ uint32_t smodelCount;
  /* 0x0004 */ uint32_t staticSurfaceCount;
  /* 0x0008 */ uint32_t staticSurfaceCountExtra;
  /* 0x000c */ uint32_t litOpaqueSurfsBegin;
  /* 0x0010 */ uint32_t litOpaqueSurfsEnd;
  /* 0x0014 */ uint32_t litTransSurfsBegin;
  /* 0x0018 */ uint32_t litTransSurfsEnd;
  /* 0x001c */ uint32_t shadowCasterSurfsBegin;
  /* 0x0020 */ uint32_t shadowCasterSurfsEnd;
  /* 0x0024 */ uint32_t emissiveSurfsBegin;
  /* 0x0028 */ uint32_t emissiveSurfsEnd;
  /* 0x002c */ uint32_t smodelVisDataCount;
  /* 0x0030 */ uint32_t surfaceVisDataCount;
  /* 0x0038 */ unsigned char* smodelVisData[3];
  /* 0x0050 */ unsigned char* surfaceVisData[3];
  /* 0x0068 */ uint16_t* sortedSurfIndex;
  /* 0x0070 */ GfxStaticModelInst* smodelInsts;
  /* 0x0078 */ GfxSurface* surfaces;
  /* 0x0080 */ GfxSurfaceBounds* surfacesBounds;
  /* 0x0088 */ GfxStaticModelDrawInst* smodelDrawInsts;
  /* 0x0090 */ GfxDrawSurf* surfaceMaterials;
  /* 0x0098 */ uint32_t* surfaceCastsSunShadow;
  /* 0x00a0 */ int32_t usageCount;
};

// 1400F9670's draw instance loop: 0x58 bytes, the model at +0x38 (Load_XModelPtr 140102A90). Read from mp_seatown's
// 4,099: the placement is origin, three full axis vectors and scale (0x34 bytes; the 360 packs the axes), then after
// the model the 360's fields in the 360's order (cullDist 1531, reflectionProbeIndex 7, primaryLightIndex 1,
// groundLighting a colour). +0x4C to +0x58 were zero on all read and are left out.
struct GfxStaticModelDrawInst { /* Size=0x58 */
  /* 0x0000 */ GfxPackedPlacement placement;
  /* 0x0038 */ XModel* model;
  /* 0x0040 */ uint16_t cullDist;
  /* 0x0042 */ uint16_t lightingHandle;
  /* 0x0044 */ unsigned char reflectionProbeIndex;
  /* 0x0045 */ unsigned char primaryLightIndex;
  /* 0x0046 */ unsigned char flags;
  /* 0x0047 */ unsigned char firstMtlSkinIndex;
  /* 0x0048 */ GfxColor groundLighting;
};

struct GfxPackedPlacement { /* Size=0x34 */
  /* 0x0000 */ float origin[3];
  /* 0x000c */ float axis[3][3];
  /* 0x0030 */ float scale;
};

// 1400F81A0: a cell's trees, 0x38 bytes each; smodelIndexCount (+0x22) u16 indexes at +0x28. Two u16s more than the
// 360's before smodelIndexCount, which no loader reads: named for their position.
struct GfxAabbTree { /* Size=0x38 */
  /* 0x0000 */ Bounds bounds;
  /* 0x0018 */ uint16_t childCount;
  /* 0x001a */ uint16_t surfaceCount;
  /* 0x001c */ uint16_t startSurfIndex;
  /* 0x001e */ uint16_t unknown1E;
  /* 0x0020 */ uint16_t unknown20;
  /* 0x0022 */ uint16_t smodelIndexCount;
  /* 0x0028 */ uint16_t* smodelIndexes;
  /* 0x0030 */ int32_t childrenOffset;
};

// Load_GfxWorld's model loop: 0x3C bytes each and no pointers (the 360's is 0x38). The u16 after startSurfIndex is
// the Store's; named for its position.
struct GfxBrushModel { /* Size=0x3c */
  /* 0x0000 */ GfxBrushModelWritable writable;
  /* 0x0018 */ Bounds bounds;
  /* 0x0030 */ float radius;
  /* 0x0034 */ uint16_t surfaceCount;
  /* 0x0036 */ uint16_t startSurfIndex;
  /* 0x0038 */ uint16_t unknown38;
};

// ---- effects -----------------------------------------------------------------------------------------------------

// Load_FxGlassSystem 1400F7580: defCount (+8) definitions of 0x30, each with materials at +0x18 and +0x20 (Load_
// MaterialHandle) and the phys preset at +0x28 (1400FC580); the 360's two invHighMipRadius floats are not in it.
struct FxGlassDef { /* Size=0x30 */
  /* 0x0000 */ float halfThickness;
  /* 0x0004 */ float texVecs[2][2];
  /* 0x0014 */ GfxColor color;
  /* 0x0018 */ Material* material;
  /* 0x0020 */ Material* materialShattered;
  /* 0x0028 */ PhysPreset* physPreset;
};

// 1400F7580: pieceLimit (+0xC) x 0x30 bytes in block 2 (runtime: the zone holds none of it). The 360's fields at the
// offsets 8-byte physics handles would give; nothing in a zone shows them.
struct FxGlassPieceDynamics { /* Size=0x30 */
  /* 0x0000 */ int32_t fallTime;
  /* 0x0008 */ void* physObjId;
  /* 0x0010 */ void* physJointId;
  /* 0x0018 */ float vel[3];
  /* 0x0024 */ float avel[3];
};

// ---- menus -------------------------------------------------------------------------------------------------------

// Load_menuDef_t 140105220: 200 bytes; data at +0 (140104BA0), the window (0xB0, 140105E40) at +8, itemCount (+0xB8)
// item pointers at +0xC0 (140104280 each).
struct menuDef_t { /* Size=0xc8 */
  /* 0x0000 */ menuData_t* data;
  /* 0x0008 */ windowDef_t window;
  /* 0x00b8 */ int32_t itemCount;
  /* 0x00c0 */ itemDef_t** items;
};

// 140105E40: 0xB0 bytes, the name at +0, group at +0x30, background at +0xA8 (Load_MaterialHandle). That leaves room
// for one dynamicFlags word where the 360 has four; the rest in the 360's order.
struct windowDef_t { /* Size=0xb0 */
  /* 0x0000 */ const char* name;
  /* 0x0008 */ rectDef_s rect;
  /* 0x001c */ rectDef_s rectClient;
  /* 0x0030 */ const char* group;
  /* 0x0038 */ int32_t style;
  /* 0x003c */ int32_t border;
  /* 0x0040 */ int32_t ownerDraw;
  /* 0x0044 */ int32_t ownerDrawFlags;
  /* 0x0048 */ float borderSize;
  /* 0x004c */ int32_t staticFlags;
  /* 0x0050 */ int32_t dynamicFlags[1];
  /* 0x0054 */ int32_t nextTime;
  /* 0x0058 */ float foreColor[4];
  /* 0x0068 */ float backColor[4];
  /* 0x0078 */ float borderColor[4];
  /* 0x0088 */ float outlineColor[4];
  /* 0x0098 */ float disableColor[4];
  /* 0x00a8 */ Material* background;
};

// 1400F9670: the world's surfaceCount x 0x18 bytes: the bounds only (the 360's adds mip radii; 0x20).
struct GfxSurfaceBounds { /* Size=0x18 */
  /* 0x0000 */ Bounds bounds;
};

// 140104BA0: 0x120 bytes. Event handler sets (1400FB970) at +0x18 to +0x38, onKey (1400FA250) at +0x40, visibleExp
// (a Statement_s, 1400FCF50) at +0x48, two strings at +0x50 and +0x58, seven expressions from +0x70 to +0xA0, and the
// expression data (1400F6AA0) at +0x110. That leaves one cursorItem and one of each transition where the 360 keeps
// four (one per splitscreen player): the rest in the 360's order.
struct menuData_t { /* Size=0x120 */
  /* 0x0000 */ int32_t fullScreen;
  /* 0x0004 */ int32_t fadeCycle;
  /* 0x0008 */ float fadeClamp;
  /* 0x000c */ float fadeAmount;
  /* 0x0010 */ float fadeInAmount;
  /* 0x0014 */ float blurRadius;
  /* 0x0018 */ MenuEventHandlerSet* onOpen;
  /* 0x0020 */ MenuEventHandlerSet* onCloseRequest;
  /* 0x0028 */ MenuEventHandlerSet* onClose;
  /* 0x0030 */ MenuEventHandlerSet* onESC;
  /* 0x0038 */ MenuEventHandlerSet* onFocusDueToClose;
  /* 0x0040 */ ItemKeyHandler* onKey;
  /* 0x0048 */ Statement_s* visibleExp;
  /* 0x0050 */ const char* allowedBinding;
  /* 0x0058 */ const char* soundName;
  /* 0x0060 */ float focusColor[4];
  /* 0x0070 */ Statement_s* rectXExp;
  /* 0x0078 */ Statement_s* rectYExp;
  /* 0x0080 */ Statement_s* rectWExp;
  /* 0x0088 */ Statement_s* rectHExp;
  /* 0x0090 */ Statement_s* openSoundExp;
  /* 0x0098 */ Statement_s* closeSoundExp;
  /* 0x00a0 */ Statement_s* soundLoopExp;
  /* 0x00a8 */ int32_t cursorItem[1];
  /* 0x00ac */ menuTransition scaleTransition[1];
  /* 0x00c4 */ menuTransition alphaTransition[1];
  /* 0x00dc */ menuTransition xTransition[1];
  /* 0x00f4 */ menuTransition yTransition[1];
  /* 0x0110 */ ExpressionSupportingData* expressionData;
  /* 0x0118 */ unsigned char priority;
};

// 140104280: 0x1F8 bytes. The window (140105E40) at +0, text at +0xF0, nine event handler sets from +0x108 to
// +0x148, dvar and dvarTest at +0x150/+0x158, onKey (1400FA250) at +0x160, enableDvar and localVar at +0x168/+0x170,
// focusSound (140105830) at +0x180, typeData (140104130, chosen by type at +0xC4) at +0x190, floatExpressionCount
// (+0x198) expressions of 0x10 at +0x1A0, four expressions from +0x1A8 to +0x1C0 and textAlignYExp at +0x1F0. That
// leaves one textRect and one cursorPos where the 360 keeps four: the rest in the 360's order.
struct itemDef_t { /* Size=0x1f8 */
  /* 0x0000 */ windowDef_t window;
  /* 0x00b0 */ rectDef_s textRect[1];
  /* 0x00c4 */ int32_t type;
  /* 0x00c8 */ int32_t dataType;
  /* 0x00cc */ int32_t alignment;
  /* 0x00d0 */ int32_t fontEnum;
  /* 0x00d4 */ int32_t textAlignMode;
  /* 0x00d8 */ float textalignx;
  /* 0x00dc */ float textaligny;
  /* 0x00e0 */ float textscale;
  /* 0x00e4 */ int32_t textStyle;
  /* 0x00e8 */ int32_t gameMsgWindowIndex;
  /* 0x00ec */ int32_t gameMsgWindowMode;
  /* 0x00f0 */ const char* text;
  /* 0x00f8 */ int32_t itemFlags;
  /* 0x0100 */ menuDef_t* parent;
  /* 0x0108 */ MenuEventHandlerSet* mouseEnterText;
  /* 0x0110 */ MenuEventHandlerSet* mouseExitText;
  /* 0x0118 */ MenuEventHandlerSet* mouseEnter;
  /* 0x0120 */ MenuEventHandlerSet* mouseExit;
  /* 0x0128 */ MenuEventHandlerSet* action;
  /* 0x0130 */ MenuEventHandlerSet* accept;
  /* 0x0138 */ MenuEventHandlerSet* onFocus;
  /* 0x0140 */ MenuEventHandlerSet* hasFocus;
  /* 0x0148 */ MenuEventHandlerSet* leaveFocus;
  /* 0x0150 */ const char* dvar;
  /* 0x0158 */ const char* dvarTest;
  /* 0x0160 */ ItemKeyHandler* onKey;
  /* 0x0168 */ const char* enableDvar;
  /* 0x0170 */ const char* localVar;
  /* 0x0178 */ int32_t dvarFlags;
  /* 0x0180 */ snd_alias_list_t* focusSound;
  /* 0x0188 */ float special;
  /* 0x018c */ int32_t cursorPos[1];
  /* 0x0190 */ itemDefData_t typeData;
  /* 0x0198 */ int32_t floatExpressionCount;
  /* 0x01a0 */ ItemFloatExpression* floatExpressions;
  /* 0x01a8 */ Statement_s* visibleExp;
  /* 0x01b0 */ Statement_s* disabledExp;
  /* 0x01b8 */ Statement_s* textExp;
  /* 0x01c0 */ Statement_s* materialExp;
  /* 0x01c8 */ float glowColor[4];
  /* 0x01d8 */ bool decayActive;
  /* 0x01dc */ int32_t fxBirthTime;
  /* 0x01e0 */ int32_t fxLetterTime;
  /* 0x01e4 */ int32_t fxDecayStartTime;
  /* 0x01e8 */ int32_t fxDecayDuration;
  /* 0x01ec */ int32_t lastSoundPlayedTime;
  /* 0x01f0 */ Statement_s* textAlignYExp;
};

// 140104AB0: 0x1D8 bytes; onDoubleClick (1400FB970) at +0x1A0, selectIcon (Load_MaterialHandle) at +0x1C8,
// elementHeightExp (1400FCF50) at +0x1D0. One startPos and one endPos where the 360 keeps four; the rest in order.
struct listBoxDef_s { /* Size=0x1d8 */
  /* 0x0000 */ int32_t startPos[1];
  /* 0x0004 */ int32_t endPos[1];
  /* 0x0008 */ int32_t drawPadding;
  /* 0x000c */ float elementWidth;
  /* 0x0010 */ float elementHeight;
  /* 0x0014 */ int32_t elementStyle;
  /* 0x0018 */ int32_t numColumns;
  /* 0x001c */ columnInfo_s columnInfo[16];
  /* 0x01a0 */ MenuEventHandlerSet* onDoubleClick;
  /* 0x01a8 */ int32_t notselectable;
  /* 0x01ac */ int32_t noScrollBars;
  /* 0x01b0 */ int32_t usePaging;
  /* 0x01b4 */ float selectBorder[4];
  /* 0x01c8 */ Material* selectIcon;
  /* 0x01d0 */ Statement_s* elementHeightExp;
};
