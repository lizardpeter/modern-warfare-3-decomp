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

// Load_GfxImage 1400F82C0: 0x28 bytes, the name at +0x20, the texture at +0 (1400F88C0: a load definition).
// The 360's GfxImage holds a D3D texture inline and is 0x70. The fields between carry the 360's names in the 360's
// order; read from loaded images, cardMemory[0] and [1] equal the texture data's size and width/height/depth are
// the image's (256 x 512 x 1 for banana_boxes). No loader reads them; the texture creation (1401DB500) is what to
// read next to confirm the rest.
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
