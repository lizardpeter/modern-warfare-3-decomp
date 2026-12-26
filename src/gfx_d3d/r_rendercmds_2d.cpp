// gfx_d3d/r_rendercmds.cpp: the Store front end's 2D commands. The back end
// walks this buffer using each header's byteCount, including text and padding.
#include "gfx_d3d/r_rendercmds_2d.h"
#include "gfx_d3d/r_draw_staticmodel.h"
#include "universal/com_math.h"
#include <string.h>

// 827668D8  gfx_d3d/r_rendercmds.cpp:1415  inlined in the Store
template <class T>
static T *R_GetCommandBuffer(GfxRenderCommand id, int byteCount = sizeof(T))
{
	GfxCmdArray *list = s_cmdList;
	int available = data_144440B8C - list->usedTotal;
	// Only critical commands can consume the reserved 8 KiB. Once used,
	// those bytes no longer count against the noncritical budget.
	if (id >= RC_FIRST_NONCRITICAL)
		available += list->usedCritical - 0x2000;
	if (available < byteCount)
	{
		list->lastCmd = nullptr;
		return nullptr;
	}
	if (id < RC_FIRST_NONCRITICAL)
		list->usedCritical += byteCount;
	GfxCmdHeader *header = (GfxCmdHeader *)(list->cmds + list->usedTotal);
	list->usedTotal += byteCount;
	list->lastCmd = header;
	header->id = (unsigned short)id;
	header->byteCount = (unsigned short)byteCount;
	return (T *)header;
}

// 82766DB0  gfx_d3d/r_rendercmds.cpp:1484  Store 1401F4790
void R_BeginDisplayCmdList2D()
{
	data_144440B80->viewInfo[data_144440B80->viewInfoIndex].displayCmds = s_cmdList->cmds + s_cmdList->usedTotal;
}

// 82767108  gfx_d3d/r_rendercmds.cpp:1577  Store 1401F4500
void R_AddCmdEndOfList()
{
	R_GetCommandBuffer<GfxCmdHeader>(RC_END_OF_LIST);
}

// 82767640  gfx_d3d/r_rendercmds.cpp:1870  Store 1401F4710
GfxViewParms *R_AllocViewParms()
{
	GfxBackEndData *data = (GfxBackEndData *)data_144440B80;
	return &data->viewParms[data->viewParmCount++];
}

static bool CanDraw2D(const Material *material)
{
	const MaterialTechniqueSet *set = material->techniqueSet->remappedTechniqueSet;
	return (!set->techniques[9] && !set->techniques[5]) || Material_IsDefault(material);
}

static void DrawStretchPic(GfxRenderCommand id, float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                           float angle, const float *color, Material *material)
{
	if (!material)
		material = data_144431AD8;
	if (id != RC_STRETCH_PIC_ROTATE_XY && (!CanDraw2D(material) || (material->stateFlags & 0x10)))
		material = data_144431AD8;
	GfxCmdStretchPic *cmd = R_GetCommandBuffer<GfxCmdStretchPic>(id);
	if (!cmd)
		return;
	cmd->material = material;
	cmd->x = x;
	cmd->y = y;
	cmd->w = w;
	cmd->h = h;
	cmd->s0 = s0;
	cmd->t0 = t0;
	cmd->s1 = s1;
	cmd->t1 = t1;
	R_ConvertColorToBytes(color, cmd->color);
	if (id == RC_STRETCH_PIC_ROTATE_XY)
		cmd->rotation = AngleNormalize360(angle);
}

// 82767710  gfx_d3d/r_rendercmds.cpp:1889  Store 1401F3CA0
void R_AddCmdDrawStretchPic(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                            const float *color, Material *material)
{
	DrawStretchPic(RC_STRETCH_PIC, x, y, w, h, s0, t0, s1, t1, 0, color, material);
}

// 82767898  gfx_d3d/r_rendercmds.cpp:1927  Store 1401F3DF0
void R_AddCmdDrawStretchPicFlipST(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                                  const float *color, Material *material)
{
	DrawStretchPic(RC_STRETCH_PIC_FLIP_ST, x, y, w, h, s0, t0, s1, t1, 0, color, material);
}

// 82767A20  gfx_d3d/r_rendercmds.cpp:1965  Store 1401F4050
void R_AddCmdDrawStretchPicRotateXY(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                                    float angle, const float *color, Material *material)
{
	DrawStretchPic(RC_STRETCH_PIC_ROTATE_XY, x, y, w, h, s0, t0, s1, t1, angle, color, material);
}

// 82767AF0  gfx_d3d/r_rendercmds.cpp:1988  Store 1401F3F40
void R_AddCmdDrawStretchPicRotateST(float x, float y, float w, float h, float centerS, float centerT,
                                    float scaleFinalS, float scaleFinalT, float minS, float maxS, float minT,
                                    float maxT, float angle, const float *color, Material *material)
{
	GfxCmdStretchPicRotateST *cmd = R_GetCommandBuffer<GfxCmdStretchPicRotateST>(RC_STRETCH_PIC_ROTATE_ST);
	if (!cmd)
		return;
	cmd->material = material ? material : data_144431AD8;
	cmd->x = x;
	cmd->y = y;
	cmd->w = w;
	cmd->h = h;
	cmd->centerS = centerS;
	cmd->centerT = centerT;
	cmd->scaleFinalS = scaleFinalS;
	cmd->scaleFinalT = scaleFinalT;
	cmd->minS = minS;
	cmd->maxS = maxS;
	cmd->minT = minT;
	cmd->maxT = maxT;
	R_ConvertColorToBytes(color, cmd->color);
	cmd->rotation = AngleNormalize360(angle);
}

static int TextFlags(int style, bool console)
{
	switch (style)
	{
	case 3: return 4;
	case 6: return 0xC;
	case 128: return 1;
	case 132: return 5;
	case 7: return 0x400;
	case 8: return 0xC00;
	case 9: return console ? 0 : 0x1000;
	case 10: return console ? 0 : 0x2000;
	default: return 0;
	}
}

static GfxCmdDrawText2D *AllocTextCmd(int length, Font_s *font, float x, float y, float xScale, float yScale,
                                      float rotation, const float *color, int maxChars, int style, bool console)
{
	// The base record includes four bytes for the start of the text and terminator.
	int byteCount = (sizeof(GfxCmdDrawText2D) + length) & ~3;
	GfxCmdDrawText2D *cmd = R_GetCommandBuffer<GfxCmdDrawText2D>(RC_DRAW_TEXT_2D, byteCount);
	if (cmd)
	{
		cmd->x = x;
		cmd->y = y;
		cmd->rotation = rotation;
		cmd->font = font;
		cmd->xScale = xScale;
		cmd->yScale = yScale;
		R_ConvertColorToBytes(color, cmd->color);
		cmd->maxChars = maxChars;
		cmd->renderFlags = TextFlags(style, console);
	}
	return cmd;
}

// 82767C50  gfx_d3d/r_rendercmds.cpp:2036  Store 1401F3460
GfxCmdDrawText2D *AddBaseDrawTextCmd(const char *text, int maxChars, Font_s *font, float x, float y, float xScale,
                                    float yScale, float rotation, const float *color, int style, int cursorPos,
                                    char cursorLetter)
{
	if (!*text && cursorPos < 0)
		return nullptr;
	int length = (int)strlen(text);
	GfxCmdDrawText2D *cmd = AllocTextCmd(length, font, x, y, xScale, yScale, rotation, color, maxChars, style, false);
	if (!cmd)
		return nullptr;
	if (cursorPos >= 0)
	{
		cmd->renderFlags |= 2;
		cmd->cursorPos = cursorPos;
		cmd->cursorLetter = cursorLetter;
	}
	memcpy(cmd->text, text, length);
	cmd->text[length] = 0;
	return cmd;
}

// 82767E78  gfx_d3d/r_rendercmds.cpp:2100  Store 1401F42B0
void R_AddCmdDrawTextWithCursor(const char *text, int maxChars, Font_s *font, float x, float y, float xScale,
                                float yScale, float rotation, const float *color, int style, int cursorPos, char cursorLetter)
{
	AddBaseDrawTextCmd(text, maxChars, font, x, y, xScale, yScale, rotation, color, style, cursorPos, cursorLetter);
}

// 82767EB8  gfx_d3d/r_rendercmds.cpp:2106  inlined in the Store
static void SetDrawText2DGlowParms(GfxCmdDrawText2D *cmd, const float *color, const float *glow)
{
	if (glow && glow[3] != 0.0f)
	{
		cmd->renderFlags |= 0x30;
		float scaled[4] = {glow[0] * 0.1f, glow[1] * 0.1f, glow[2] * 0.1f, color[3] * glow[3]};
		R_ConvertColorToBytes(scaled, cmd->glowForceColor);
	}
}

// 82767F68  gfx_d3d/r_rendercmds.cpp:2125  inlined in the Store
static void SetDrawText2DPulseFXParms(GfxCmdDrawText2D *cmd, Material *material, Material *glowMaterial, int birthTime,
                                      int letterTime, int decayStart, int decayDuration)
{
	if (material && glowMaterial && birthTime)
	{
		cmd->renderFlags |= 0xC0;
		cmd->fxBirthTime = birthTime;
		cmd->fxLetterTime = letterTime;
		cmd->fxDecayStartTime = decayStart;
		cmd->fxDecayDuration = decayDuration;
		cmd->fxMaterial = material;
		cmd->fxMaterialGlow = glowMaterial;
		cmd->padding = 0;
	}
}

static bool CheckFXMaterial(Material *material, const char *text)
{
	if (!material)
		material = data_144431AD8;
	if (CanDraw2D(material))
		return true;
	R_WarnOncePerFrame(0x3C, material->name, text);
	return false;
}

// 82767FD0  gfx_d3d/r_rendercmds.cpp:2148  Store 1401F4130
void R_AddCmdDrawText(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                      float rotation, const float *color, int style)
{
	AddBaseDrawTextCmd(text, maxChars, font, x, y, xScale, yScale, rotation, color, style, -1, 0);
}

// 827681B8  gfx_d3d/r_rendercmds.cpp:2154  Store 1401F41A0
void R_AddCmdDrawTextSubtitle(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                             float rotation, const float *color, int style, const float *glow, bool cinematic)
{
	GfxCmdDrawText2D *cmd = AddBaseDrawTextCmd(text, maxChars, font, x, y, xScale, yScale, rotation, color, style, -1, 0);
	if (cmd)
	{
		cmd->renderFlags |= cinematic ? 0x300 : 0x100;
		SetDrawText2DGlowParms(cmd, color, glow);
	}
}

// 827683D8  gfx_d3d/r_rendercmds.cpp:2169  Store 1401F42C0
void R_AddCmdDrawTextWithEffects(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                                float rotation, const float *color, int style, const float *glow, Material *fxMaterial,
                                Material *fxMaterialGlow, int birthTime, int letterTime, int decayStart, int decayDuration)
{
	if (!CheckFXMaterial(fxMaterial, text) || !CheckFXMaterial(fxMaterialGlow, text))
		return;
	GfxCmdDrawText2D *cmd = AddBaseDrawTextCmd(text, maxChars, font, x, y, xScale, yScale, rotation, color, style, -1, 0);
	if (cmd)
	{
		SetDrawText2DGlowParms(cmd, color, glow);
		SetDrawText2DPulseFXParms(cmd, fxMaterial, fxMaterialGlow, birthTime, letterTime, decayStart, decayDuration);
	}
}

// 82768910  gfx_d3d/r_rendercmds.cpp:2256  Store 1401F32D0
GfxCmdDrawText2D *AddBaseDrawConsoleTextCmd(const char *pool, int poolSize, int firstChar, int count, Font_s *font,
                                           float x, float y, float xScale, float yScale, const float *color, int style)
{
	if (!count)
		return nullptr;
	GfxCmdDrawText2D *cmd = AllocTextCmd(count, font, x, y, xScale, yScale, 0, color, 0x7FFFFFFF, style, true);
	if (!cmd)
		return nullptr;
	int remaining = poolSize - firstChar;
	if (remaining < count)
	{
		memcpy(cmd->text, pool + firstChar, remaining);
		memcpy(cmd->text + remaining, pool, count - remaining);
	}
	else
		memcpy(cmd->text, pool + firstChar, count);
	cmd->text[count] = 0;
	return cmd;
}

// 82768AA8  gfx_d3d/r_rendercmds.cpp:2303  Store 1401F3800
void R_AddCmdDrawConsoleText(const char *pool, int poolSize, int firstChar, int count, Font_s *font, float x, float y,
                             float xScale, float yScale, const float *color, int style)
{
	AddBaseDrawConsoleTextCmd(pool, poolSize, firstChar, count, font, x, y, xScale, yScale, color, style);
}

// 82768AD8  gfx_d3d/r_rendercmds.cpp:2309  Store 1401F3A40
void R_AddCmdDrawConsoleTextSubtitle(const char *pool, int poolSize, int firstChar, int count, Font_s *font, float x, float y,
                                     float xScale, float yScale, const float *color, int style, const float *glow)
{
	GfxCmdDrawText2D *cmd = AddBaseDrawConsoleTextCmd(pool, poolSize, firstChar, count, font, x, y, xScale, yScale, color, style);
	if (cmd)
	{
		cmd->renderFlags |= 0x100;
		SetDrawText2DGlowParms(cmd, color, glow);
	}
}

// 82768B30  gfx_d3d/r_rendercmds.cpp:2322  Store 1401F3810
void R_AddCmdDrawConsoleTextPulseFX(const char *pool, int poolSize, int firstChar, int count, Font_s *font, float x, float y,
                                    float xScale, float yScale, const float *color, int style, const float *glow,
                                    int birthTime, int letterTime, int decayStart, int decayDuration,
                                    Material *fxMaterial, Material *fxMaterialGlow)
{
	if (!CheckFXMaterial(fxMaterial, pool) || !CheckFXMaterial(fxMaterialGlow, pool))
		return;
	GfxCmdDrawText2D *cmd = AddBaseDrawConsoleTextCmd(pool, poolSize, firstChar, count, font, x, y, xScale, yScale, color, style);
	if (cmd)
	{
		SetDrawText2DGlowParms(cmd, color, glow);
		SetDrawText2DPulseFXParms(cmd, fxMaterial, fxMaterialGlow, birthTime, letterTime, decayStart, decayDuration);
	}
}

// 82768D38  gfx_d3d/r_rendercmds.cpp:2353  Store 1401F3B40
void R_AddCmdDrawQuadPic(const float (*verts)[2], const float *color, Material *material)
{
	GfxCmdDrawQuadPic *cmd = R_GetCommandBuffer<GfxCmdDrawQuadPic>(RC_DRAW_QUAD_PIC);
	if (!cmd)
		return;
	cmd->material = material ? material : data_144431AD8;
	memcpy(cmd->verts, verts, sizeof(cmd->verts));
	R_ConvertColorToBytes(color, cmd->color);
}

// 82768DE0  gfx_d3d/r_rendercmds.cpp:2370  Store 1401F3BE0
void R_AddCmdDrawQuadPicST(const float (*verts)[2], float s0, float t0, float s1, float t1, const float *color, Material *material)
{
	GfxCmdDrawQuadPicST *cmd = R_GetCommandBuffer<GfxCmdDrawQuadPicST>(RC_DRAW_QUAD_PIC_ST);
	if (!cmd)
		return;
	cmd->material = material ? material : data_144431AD8;
	memcpy(cmd->verts, verts, sizeof(cmd->verts));
	cmd->s0 = s0;
	cmd->t0 = t0;
	cmd->s1 = s1;
	cmd->t1 = t1;
	R_ConvertColorToBytes(color, cmd->color);
}

// The Store's critical save, clear and scissor setters dereference the
// reserved record unconditionally. End-of-list and clear-scissor do not.
struct GfxCmdSetScissor
{
	GfxCmdHeader header;
	GfxViewport viewport;
};

// 827691B0  gfx_d3d/r_rendercmds.cpp:2492  Store 1401F46B0
void R_AddCmdSetScissorRect(int x, int y, int width, int height)
{
	GfxCmdSetScissor *cmd = R_GetCommandBuffer<GfxCmdSetScissor>(RC_SET_SCISSOR);
	cmd->viewport = {x, y, width, height};
}

// 827692D8  gfx_d3d/r_rendercmds.cpp:2512  Store 1401F3750
void R_AddCmdClearScissorRect()
{
	R_GetCommandBuffer<GfxCmdHeader>(RC_CLEAR_SCISSOR);
}

struct GfxCmdClearScreen
{
	GfxCmdHeader header;
	unsigned char whichToClear, stencil;
	float depth;
	float color[4];
};

// 82769C30  gfx_d3d/r_rendercmds.cpp:2908  Store 1401F3790
void R_AddCmdClearScreen(int which, const float *color, float depth, unsigned char stencil)
{
	GfxCmdClearScreen *cmd = R_GetCommandBuffer<GfxCmdClearScreen>(RC_CLEAR_SCREEN);
	cmd->depth = depth;
	cmd->whichToClear = (unsigned char)which;
	cmd->stencil = stencil;
	memcpy(cmd->color, color, sizeof(cmd->color));
}

struct GfxCmdSaveScreen
{
	GfxCmdHeader header;
	int screenTimerId;
};

// 82769DC0  gfx_d3d/r_rendercmds.cpp:2929  Store 1401F4590
void R_AddCmdSaveScreen(int screenTimerId)
{
	GfxCmdSaveScreen *cmd = R_GetCommandBuffer<GfxCmdSaveScreen>(RC_SAVE_SCREEN);
	cmd->screenTimerId = screenTimerId;
}

struct GfxCmdSaveScreenSection
{
	GfxCmdHeader header;
	float s0, t0, ds, dt;
	int screenTimerId;
};

// 82769E50  gfx_d3d/r_rendercmds.cpp:2954  Store 1401F45E0
void R_AddCmdSaveScreenSection(float s0, float t0, float ds, float dt, int screenTimerId)
{
	GfxCmdSaveScreenSection *cmd = R_GetCommandBuffer<GfxCmdSaveScreenSection>(RC_SAVE_SCREEN_SECTION);
	cmd->s0 = s0;
	cmd->t0 = t0;
	cmd->ds = ds;
	cmd->dt = dt;
	cmd->screenTimerId = screenTimerId;
}

struct GfxCmdBlendSavedScreenBlurred
{
	GfxCmdHeader header;
	int fadeMsec;
	float s0, t0, ds, dt;
	int screenTimerId;
};

// 82769F10  gfx_d3d/r_rendercmds.cpp:2977  Store 1401F3650
void R_AddCmdBlendSavedScreenShockBlurred(int fadeMsec, float s0, float t0, float ds, float dt, int screenTimerId)
{
	if (fadeMsec <= 0)
		return;
	auto *cmd = R_GetCommandBuffer<GfxCmdBlendSavedScreenBlurred>(RC_BLEND_SAVED_SCREEN_BLURRED);
	if (cmd)
	{
		cmd->fadeMsec = fadeMsec;
		cmd->s0 = s0;
		cmd->t0 = t0;
		cmd->ds = ds;
		cmd->dt = dt;
		cmd->screenTimerId = screenTimerId;
	}
}

struct GfxCmdBlendSavedScreenFlashed
{
	GfxCmdHeader header;
	bool replace;
	float intensityWhiteout, intensityScreengrab;
	float s0, t0, ds, dt;
};

// 82769FD0  gfx_d3d/r_rendercmds.cpp:3014  Store 1401F36D0
void R_AddCmdBlendSavedScreenShockFlashed(float whiteout, float screengrab, float s0, float t0, float ds, float dt)
{
	auto *cmd = R_GetCommandBuffer<GfxCmdBlendSavedScreenFlashed>(RC_BLEND_SAVED_SCREEN_FLASHED);
	if (cmd)
	{
		cmd->replace = false;
		cmd->intensityWhiteout = whiteout;
		cmd->intensityScreengrab = screengrab;
		cmd->s0 = s0;
		cmd->t0 = t0;
		cmd->ds = ds;
		cmd->dt = dt;
	}
}

struct GfxCmdSetCodeConstant
{
	GfxCmdHeader header;
	unsigned int constant;
	float value[4];
};

// 8276A5C0  gfx_d3d/r_rendercmds.cpp:3250  Store 1401F4640
void R_AddCmdSetCodeConstant(unsigned int constant, float x, float y, float z, float w)
{
	auto *cmd = R_GetCommandBuffer<GfxCmdSetCodeConstant>(RC_SET_CODE_CONSTANT);
	if (cmd)
	{
		cmd->constant = constant;
		cmd->value[0] = x;
		cmd->value[1] = y;
		cmd->value[2] = z;
		cmd->value[3] = w;
	}
}

struct GfxCmdProjectionSet
{
	GfxCmdHeader header;
	int projection;
};

// 8276A670  gfx_d3d/r_rendercmds.cpp:3280  Store 1401F4540
void R_AddCmdProjectionSet2D()
{
	if (auto *cmd = R_GetCommandBuffer<GfxCmdProjectionSet>(RC_PROJECTION_SET))
		cmd->projection = 0;
}

// 8276AD20  gfx_d3d/r_rendercmds.cpp:3404  Store 1401F3620
int RB_IsInRemoteScreenUpdate()
{
	return data_14442F44A;
}

// 8276AD80  gfx_d3d/r_rendercmds.cpp:3431  Store 1401F4740
bool R_AnySunHasShadowMap(const GfxBackEndData *data)
{
	for (unsigned int light = 1; light <= data_144431BB0->lastSunPrimaryLightIndex; ++light)
		if (data->sceneLightHasShadowMap[light >> 5] & (1u << (light & 31)))
			return true;
	return false;
}
