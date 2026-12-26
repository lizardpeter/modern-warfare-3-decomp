// The front end's 2D command stream. Records start on four-byte boundaries
// even on x64. Preserve the padding before pointer fields within each record.
#pragma once

#include "gfx_d3d/rb_backend.h"

struct Font_s;
struct GfxCmdArray
{
	unsigned char *cmds;
	int usedTotal;
	int usedCritical;
	GfxCmdHeader *lastCmd;
};
static_assert(sizeof(GfxCmdArray) == 0x18 && __builtin_offsetof(GfxCmdArray, lastCmd) == 0x10, "GfxCmdArray (Store)");

enum GfxRenderCommand
{
	RC_END_OF_LIST = 0,
	RC_SAVE_SCREEN = 3,
	RC_SAVE_SCREEN_SECTION = 4,
	RC_CLEAR_SCREEN = 5,
	RC_SET_SCISSOR = 7,
	RC_CLEAR_SCISSOR = 8,
	RC_FIRST_NONCRITICAL = 9,
	RC_STRETCH_PIC = 9,
	RC_STRETCH_PIC_FLIP_ST = 10,
	RC_STRETCH_PIC_ROTATE_XY = 11,
	RC_STRETCH_PIC_ROTATE_ST = 12,
	RC_DRAW_QUAD_PIC = 14,
	RC_DRAW_QUAD_PIC_ST = 15,
	RC_DRAW_TEXT_2D = 17,
	RC_BLEND_SAVED_SCREEN_BLURRED = 19,
	RC_BLEND_SAVED_SCREEN_FLASHED = 20,
	RC_SET_CODE_CONSTANT = 24,
	RC_PROJECTION_SET = 25,
};

#pragma pack(push, 4)
struct GfxCmdDrawText2D
{
	GfxCmdHeader header;
	float x, y, rotation;
	Font_s *font;
	float xScale, yScale;
	unsigned char color[4];
	int maxChars;
	int renderFlags;
	int cursorPos;
	char cursorLetter;
	char pad31[3];
	unsigned char glowForceColor[4];
	int fxBirthTime, fxLetterTime, fxDecayStartTime, fxDecayDuration;
	const Material *fxMaterial;
	const Material *fxMaterialGlow;
	float padding;
	char text[3];
};

struct GfxCmdStretchPic
{
	GfxCmdHeader header;
	char pad[4];
	const Material *material;
	float x, y, w, h;
	float s0, t0, s1, t1;
	unsigned char color[4];
	float rotation; // written only for RC_STRETCH_PIC_ROTATE_XY
};

struct GfxCmdStretchPicRotateST
{
	GfxCmdHeader header;
	char pad[4];
	const Material *material;
	float x, y, w, h;
	float centerS, centerT, scaleFinalS, scaleFinalT;
	float minS, maxS, minT, maxT;
	unsigned char color[4];
	float rotation;
};

struct GfxCmdDrawQuadPic
{
	GfxCmdHeader header;
	char pad[4];
	const Material *material;
	float verts[4][2];
	unsigned char color[4];
	char pad34[4];
};

struct GfxCmdDrawQuadPicST
{
	GfxCmdHeader header;
	char pad[4];
	const Material *material;
	float verts[4][2];
	float s0, t0, s1, t1;
	unsigned char color[4];
	char pad44[4];
};
#pragma pack(pop)

static_assert(sizeof(GfxCmdDrawText2D) == 0x60 && __builtin_offsetof(GfxCmdDrawText2D, text) == 0x5C, "Store text");
static_assert(__builtin_offsetof(GfxCmdDrawText2D, glowForceColor) == 0x34, "Store text glow");
static_assert(sizeof(GfxCmdStretchPic) == 0x38 && sizeof(GfxCmdStretchPicRotateST) == 0x48, "Store stretch");
static_assert(sizeof(GfxCmdDrawQuadPic) == 0x38 && sizeof(GfxCmdDrawQuadPicST) == 0x48, "Store quad");

extern Material *data_144431AD8; // rgp.whiteMaterial
extern int data_144440B8C;      // bytes available to one command list
extern GfxCmdArray *s_cmdList;

void R_ConvertColorToBytes(const float *color, unsigned char *bytes);
bool Material_IsDefault(const Material *material);
Material *Material_RegisterHandle(const char *name, int imageTrack);

void R_BeginDisplayCmdList2D();
void R_AddCmdEndOfList();
GfxViewParms *R_AllocViewParms();
void R_AddCmdDrawStretchPic(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                            const float *color, Material *material);
void R_AddCmdDrawStretchPicFlipST(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                                  const float *color, Material *material);
void R_AddCmdDrawStretchPicRotateXY(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                                    float angle, const float *color, Material *material);
void R_AddCmdDrawStretchPicRotateST(float x, float y, float w, float h, float centerS, float centerT,
                                    float scaleFinalS, float scaleFinalT, float minS, float maxS, float minT,
                                    float maxT, float angle, const float *color, Material *material);
GfxCmdDrawText2D *AddBaseDrawTextCmd(const char *text, int maxChars, Font_s *font, float x, float y, float xScale,
                                    float yScale, float rotation, const float *color, int style, int cursorPos,
                                    char cursorLetter);
void R_AddCmdDrawTextWithCursor(const char *text, int maxChars, Font_s *font, float x, float y, float xScale,
                                float yScale, float rotation, const float *color, int style, int cursorPos, char cursorLetter);
void R_AddCmdDrawText(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                      float rotation, const float *color, int style);
void R_AddCmdDrawTextSubtitle(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                             float rotation, const float *color, int style, const float *glow, bool cinematic);
void R_AddCmdDrawTextWithEffects(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                                float rotation, const float *color, int style, const float *glow, Material *fxMaterial,
                                Material *fxMaterialGlow, int birthTime, int letterTime, int decayStart, int decayDuration);
GfxCmdDrawText2D *AddBaseDrawConsoleTextCmd(const char *pool, int poolSize, int firstChar, int count, Font_s *font,
                                           float x, float y, float xScale, float yScale, const float *color, int style);
void R_AddCmdDrawConsoleText(const char *pool, int poolSize, int firstChar, int count, Font_s *font, float x, float y,
                             float xScale, float yScale, const float *color, int style);
void R_AddCmdDrawConsoleTextSubtitle(const char *pool, int poolSize, int firstChar, int count, Font_s *font, float x, float y,
                                     float xScale, float yScale, const float *color, int style, const float *glow);
void R_AddCmdDrawConsoleTextPulseFX(const char *pool, int poolSize, int firstChar, int count, Font_s *font, float x, float y,
                                    float xScale, float yScale, const float *color, int style, const float *glow,
                                    int birthTime, int letterTime, int decayStart, int decayDuration,
                                    Material *fxMaterial, Material *fxMaterialGlow);
void R_AddCmdDrawQuadPic(const float (*verts)[2], const float *color, Material *material);
void R_AddCmdDrawQuadPicST(const float (*verts)[2], float s0, float t0, float s1, float t1, const float *color, Material *material);
void R_AddCmdSetScissorRect(int x, int y, int width, int height);
void R_AddCmdClearScissorRect();
void R_AddCmdClearScreen(int which, const float *color, float depth, unsigned char stencil);
void R_AddCmdSaveScreen(int screenTimerId);
void R_AddCmdSaveScreenSection(float s0, float t0, float ds, float dt, int screenTimerId);
void R_AddCmdBlendSavedScreenShockBlurred(int fadeMsec, float s0, float t0, float ds, float dt, int screenTimerId);
void R_AddCmdBlendSavedScreenShockFlashed(float whiteout, float screengrab, float s0, float t0, float ds, float dt);
void R_AddCmdSetCodeConstant(unsigned int constant, float x, float y, float z, float w);
void R_AddCmdProjectionSet2D();
int RB_IsInRemoteScreenUpdate();
bool R_AnySunHasShadowMap(const GfxBackEndData *data);
