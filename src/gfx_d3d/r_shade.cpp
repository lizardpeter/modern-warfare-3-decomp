// gfx_d3d/r_shade.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state.h"
#include "gfx_d3d/r_init.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"

#include <string.h>

// Whether a vertex register holds this code constant or matrix at its current version; if not, records it (a matrix
// also marks the registers of its other rows unknown). R_IsShaderConstantUpToDate and R_IsShaderMatrixUpToDate.
static inline bool R_VertexConstantUpToDate(GfxCmdBufContext context, const MaterialShaderArgument *arg)
{
	unsigned int index = arg->u.codeConst.index;
	unsigned int routing = index | arg->u.codeConst.firstRow << 16 | (unsigned int)arg->u.codeConst.rowCount << 24;
	unsigned long long *cache = &context.state->vertexShaderConstState[arg->dest];
	if (index < 0x54)
	{
		unsigned long long version = (unsigned long long)context.source->constVersions[index] << 32 | routing;
		if (*cache == version)
			return true;
		*cache = version;
		return false;
	}
	unsigned long long version = (unsigned long long)context.source->matrixVersions[(int)(index - 0x54) >> 2] << 32 | routing;
	if (*cache == version)
		return true;
	*cache = version;
	for (unsigned int rows = arg->u.codeConst.rowCount; --rows;)
		*++cache = ~0ull;
	return false;
}

static inline void R_SetVertexConstantFromCodeInline(GfxCmdBufContext context, const MaterialShaderArgument *arg)
{
	if (R_VertexConstantUpToDate(context, arg))
		return;
	unsigned int index = arg->u.codeConst.index;
	const float *data = index < 0x54 ? context.source->consts[index]
		: R_GetCodeMatrix(context.source, index, arg->u.codeConst.firstRow);
	IDirect3DDevice9 *device = context.state->prim.device;
	device->lpVtbl->SetVertexShaderConstantF(device, arg->dest, data, arg->u.codeConst.rowCount);
}

// Store 1401FC720  gfx_d3d/r_shade.cpp:123
void R_SetVertexShaderConstantFromCode(GfxCmdBufContext context, const MaterialShaderArgument *arg)
{
	R_SetVertexConstantFromCodeInline(context, arg);
}

// Store 1401FC290  gfx_d3d/r_shade.cpp:330
// The stable code vertex constants: past the material and sampler arguments, the code constants.
void R_SetPassVertexShaderStableArguments(GfxCmdBufContext context, unsigned int argCount,
	const MaterialShaderArgument *arg)
{
	while (arg->type < MTL_ARG_CODE_VERTEX_CONST)
	{
		++arg;
		if (!--argCount)
			return;
	}
	while (arg->type == MTL_ARG_CODE_VERTEX_CONST)
	{
		R_SetVertexConstantFromCodeInline(context, arg);
		if (!--argCount)
			return;
		++arg;
	}
}

// Store 1401FC9B0  gfx_d3d/r_shade.cpp
void R_SetupPassPerObjectArgs(GfxCmdBufContext context)
{
	const MaterialPass *pass = context.state->pass;
	if (pass->perObjArgCount)
		R_SetPassShaderObjectArguments(context, pass->perObjArgCount, &pass->args[pass->perPrimArgCount]);
}

// Store 1401FC9F0  gfx_d3d/r_shade.cpp:260 (R_SetPassShaderPrimArguments, r_shade.cpp:200, inlined: code vertex
// constants only)
void R_SetupPassPerPrimArgs(GfxCmdBufContext context)
{
	const MaterialPass *pass = context.state->pass;
	unsigned int argCount = pass->perPrimArgCount;
	if (!argCount)
		return;
	for (const MaterialShaderArgument *arg = pass->args; arg->type == MTL_ARG_CODE_VERTEX_CONST; ++arg)
	{
		R_SetVertexConstantFromCodeInline(context, arg);
		if (!--argCount)
			return;
	}
}

// Store 1401FBEA0  gfx_d3d/r_shade.cpp:215
// A pass's per-object arguments: code vertex constants, then code images (an image the frame hasn't set is an error).
void R_SetPassShaderObjectArguments(GfxCmdBufContext context, unsigned int argCount, const MaterialShaderArgument *arg)
{
	while (arg->type == MTL_ARG_CODE_VERTEX_CONST)
	{
		R_SetVertexConstantFromCodeInline(context, arg);
		++arg;
		if (!--argCount)
			return;
	}
	if (arg->type != MTL_ARG_CODE_PIXEL_SAMPLER)
		return;
	GfxCmdBufSourceState *source = context.source;
	do
	{
		unsigned char samplerState;
		const GfxImage *image = R_GetTextureFromCode(source, arg->u.nameHash, &samplerState);
		if (!image)
			R_TextureFromCodeError(source, arg->u.nameHash);
		R_SetSampler(context, arg->dest, samplerState, image);
		++arg;
	} while (--argCount && arg->type == MTL_ARG_CODE_PIXEL_SAMPLER);
}

// Store 1401FBD00  gfx_d3d/r_shade.cpp (PC only: IW4 PC's R_SetPassPixelShaderStableArguments, which the Xbox 360
// reference folds into R_SetPassShaderStableArguments)
// Sets a pass's stable pixel shader constants: past the vertex arguments, code constants (skipped when the register
// already holds that constant at its current version), then material constants by name hash (searched from where the
// last one was found, so they're in table order), then literals. The last two mark their registers as unknown.
void R_SetPassPixelShaderStableArguments(GfxCmdBufContext context, unsigned int argCount,
	const MaterialShaderArgument *arg)
{
	GfxCmdBufState *state = context.state;
	const Material *material = state->material;
	unsigned short type = arg->type;
	while (type < MTL_ARG_CODE_PIXEL_CONST)
	{
		++arg;
		if (!--argCount)
			return;
		type = arg->type;
	}
	while (type == MTL_ARG_CODE_PIXEL_CONST)
	{
		unsigned int index = arg->u.codeConst.index;
		unsigned int routing = index | arg->u.codeConst.firstRow << 16 | (unsigned int)arg->u.codeConst.rowCount << 24;
		unsigned long long version = (unsigned long long)context.source->constVersions[index] << 32 | routing;
		if (context.state->pixelShaderConstState[arg->dest] != version)
		{
			context.state->pixelShaderConstState[arg->dest] = version;
			IDirect3DDevice9 *device = context.state->prim.device;
			device->lpVtbl->SetPixelShaderConstantF(device, arg->dest, context.source->consts[index], routing >> 24);
		}
		++arg;
		if (!--argCount)
			return;
		type = arg->type;
	}
	const MaterialConstantDef *constant = material->constantTable;
	while (type == MTL_ARG_MATERIAL_PIXEL_CONST)
	{
		while (constant->nameHash != arg->u.nameHash)
			++constant;
		state->pixelShaderConstState[arg->dest] = ~0ull;
		state->prim.device->lpVtbl->SetPixelShaderConstantF(state->prim.device, arg->dest, constant->literal, 1);
		++arg;
		if (!--argCount)
			return;
		type = arg->type;
	}
	while (type == MTL_ARG_LITERAL_PIXEL_CONST)
	{
		state->pixelShaderConstState[arg->dest] = ~0ull;
		state->prim.device->lpVtbl->SetPixelShaderConstantF(state->prim.device, arg->dest, arg->u.literalConst, 1);
		++arg;
		if (!--argCount)
			return;
		type = arg->type;
	}
}

// Store 1401FC960  gfx_d3d/r_shade.cpp (PC only, IW4 PC's R_SetupPassCriticalPixelShaderArgs)
void R_SetupPassCriticalPixelShaderArgs(GfxCmdBufContext context)
{
	const MaterialPass *pass = context.state->pass;
	if (pass->stableArgCount)
		R_SetPassPixelShaderStableArguments(context, pass->stableArgCount,
			&pass->args[pass->perPrimArgCount + pass->perObjArgCount]);
}

// Store 1401FC430  gfx_d3d/r_shade.cpp:1097
void R_SetPixelShader(GfxCmdBufState *state, const MaterialPixelShader *pixelShader)
{
	if (state->pixelShader == pixelShader)
		return;
	IDirect3DDevice9 *device = state->prim.device;
	device->lpVtbl->SetPixelShader(device, pixelShader ? pixelShader->ps : nullptr);
	state->pixelShader = pixelShader;
}

// Store 1401FC6E0  gfx_d3d/r_shade.cpp:1114
void R_SetVertexShader(GfxCmdBufState *state, const MaterialVertexShader *vertexShader)
{
	if (state->vertexShader == vertexShader)
		return;
	IDirect3DDevice9 *device = state->prim.device;
	device->lpVtbl->SetVertexShader(device, vertexShader->vs);
	state->vertexShader = vertexShader;
}

// Sets the vertex declaration of a declaration type and draws one triangle of zeroed vertices (the warm-up's draw).
static void R_WarmupDraw(GfxCmdBufState *state, const MaterialVertexDeclaration *decl, int vertDeclType)
{
	state->prim.vertDeclType = vertDeclType;
	IDirect3DVertexDeclaration9 *vertexDecl = decl ? decl->routing.decl[vertDeclType] : nullptr;
	if (state->prim.vertexDecl != vertexDecl)
	{
		state->prim.device->lpVtbl->SetVertexDeclaration(state->prim.device, vertexDecl);
		state->prim.vertexDecl = vertexDecl;
	}
	alignas(16) unsigned char vertices[0x90] = {};
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->DrawPrimitiveUP(device, 4, 1, vertices, 0x30);  // D3DPT_TRIANGLELIST
}

// Store 1401BC4A0  gfx_d3d (PC only)
// Draws a dummy triangle with each pass of a technique, so the driver creates its shaders and states before they're
// needed: binds the pass's shaders, a placeholder image to every sampler argument, and draws with the vertex
// declaration the technique will use: type 2 for "lm_" techniques; for "lp_", "lprobe_" and "effect_" ones, type 15
// for technique types 25-40 and 1 otherwise; for the rest, each of types 0, 1, 2 and 15 the pass has. Returns the
// number of triangles drawn.
unsigned int sub_1401BC4A0(const MaterialTechnique *technique, int techType)
{
	int vertDeclType;
	if (!strncmp(technique->name, "lm_", 3))
		vertDeclType = 2;
	else if (!strncmp(technique->name, "lp_", 3) || !strncmp(technique->name, "lprobe_", 7)
		|| !strncmp(technique->name, "effect_", 7))
		vertDeclType = (unsigned int)(techType - 25) <= 15 ? 15 : 1;
	else
		vertDeclType = 0;

	unsigned int drawn = 0;
	for (unsigned int passIndex = 0; passIndex < technique->passCount; ++passIndex)
	{
		const MaterialPass *pass = &technique->passArray[passIndex];
		R_SetVertexShader(gfxCmdBufContext.state, pass->vertexShader);
		R_SetPixelShader(gfxCmdBufContext.state, pass->pixelShader);
		unsigned int argCount = pass->perPrimArgCount + pass->perObjArgCount + pass->stableArgCount;
		for (unsigned int argIndex = 0; argIndex < argCount; ++argIndex)
		{
			const MaterialShaderArgument *arg = &pass->args[argIndex];
			unsigned int samplerIndex;
			const GfxImage *image;
			if (arg->type == MTL_ARG_MATERIAL_VERTEX_SAMPLER)
			{
				samplerIndex = arg->dest | 0x80000000;
				image = data_144431A90;
			}
			else if (arg->type == MTL_ARG_MATERIAL_PIXEL_SAMPLER)
			{
				samplerIndex = arg->dest;
				image = data_144431A90;
			}
			else if (arg->type == MTL_ARG_CODE_PIXEL_SAMPLER)
			{
				samplerIndex = arg->dest;
				if (arg->u.nameHash == 3)
					image = data_144431A98;
				else if (arg->u.nameHash == 0x1A)
					image = data_144431AA0;
				else
					image = data_144431A90;
			}
			else
			{
				continue;
			}
			GfxCmdBufContext context = gfxCmdBufContext;
			R_SetSampler(context, samplerIndex, 10, image);
		}

		GfxCmdBufState *state = gfxCmdBufContext.state;
		const MaterialVertexDeclaration *decl = pass->vertexDecl;
		if (vertDeclType)
		{
			if (decl->routing.decl[vertDeclType])
			{
				R_WarmupDraw(state, decl, vertDeclType);
				drawn += 1;
			}
		}
		else
		{
			static const int s_types[4] = {0, 1, 2, 15};
			for (int type : s_types)
			{
				if (pass->vertexDecl->routing.decl[type])
				{
					R_WarmupDraw(state, pass->vertexDecl, type);
					drawn += 1;
				}
			}
		}
		state->prim.vertDeclType = 0;
	}
	return drawn;
}

// Store 1401FC480  gfx_d3d/r_shade.cpp:721 (R_OverrideImage, r_shade.cpp:602, inlined)
// Binds a material texture to a sampler: finds its definition by name hash from texDef on (the material's textures
// are in argument order), uploads a water texture whose time is stale, keeps vertex samplers off anisotropic and
// trilinear filtering, and applies the debug overrides (gray colour maps, no detail or normal maps, gray specular).
// Returns the definition, where the next search starts.
const MaterialTextureDef *R_SetSamplerFromMaterial(SamplerType samplerType, GfxCmdBufContext context,
	const MaterialShaderArgument *arg, const MaterialTextureDef *texDef)
{
	while (texDef->nameHash != arg->u.nameHash)
		++texDef;
	const GfxImage *image;
	if (texDef->semantic == 11)  // TS_WATER_MAP
	{
		water_t *water = texDef->u.water;
		image = water->image;
		float floatTime = r_drawWater->current.enabled ? context.source->sceneFloatTime : data_144432618;
		if (water->floatTime != floatTime)
		{
			water->floatTime = floatTime;
			R_UploadWaterTexture(&water, floatTime);
		}
	}
	else
	{
		image = texDef->u.image;
	}
	unsigned char samplerState = texDef->samplerState;
	if (samplerType == VERTEX_SAMPLER && (samplerState & 7) >= 3)
		samplerState = (samplerState & 0xFA) | 2;
	if (data_14443249C && context.source->useTextureOverrides && image->mapType == 3)
	{
		switch (texDef->semantic)
		{
		case 2:  // TS_COLOR_MAP
			if (data_144432504 != 1)
				image = R_OverrideGrayscaleImage(data_144432504, r_colorMap);
			break;
		case 3:  // TS_DETAIL_MAP
			if (r_detailMap->current.integer == 0)
				image = data_144431AA8;
			break;
		case 5:  // TS_NORMAL_MAP
			if (r_normalMap->current.integer == 0)
				image = data_144431AB0;
			break;
		case 8:  // TS_SPECULAR_MAP
			if (r_specularMap->current.integer != 1)
				image = R_OverrideGrayscaleImage(r_specularMap->current.integer, r_specularMap);
			break;
		}
	}
	R_SetSampler(context, (samplerType == VERTEX_SAMPLER ? 0x80000000u : 0u) | arg->dest, samplerState, image);
	return texDef;
}

// R_SetVertexShaderConstantFromLiteral (r_state.h:755)
static inline void R_SetVertexShaderConstantFromLiteral(GfxCmdBufState *state, unsigned int dest, const float *literal)
{
	state->vertexShaderConstState[dest] = ~0ull;
	state->prim.device->lpVtbl->SetVertexShaderConstantF(state->prim.device, dest, literal, 1);
}

// Store 1401FC080  gfx_d3d/r_shade.cpp:779
// A pass's stable arguments up to the pixel constants (R_SetPassPixelShaderStableArguments does those): material and
// literal vertex constants, material vertex then pixel samplers (each search restarting at the texture table), code
// vertex constants, code images.
void R_SetPassShaderStableArguments(GfxCmdBufContext context, unsigned int argCount, const MaterialShaderArgument *arg)
{
	GfxCmdBufState *state = context.state;
	const Material *material = state->material;
	const MaterialConstantDef *constant = material->constantTable;
	while (arg->type == MTL_ARG_MATERIAL_VERTEX_CONST)
	{
		while (constant->nameHash != arg->u.nameHash)
			++constant;
		R_SetVertexShaderConstantFromLiteral(state, arg->dest, constant->literal);
		++arg;
		if (!--argCount)
			return;
	}
	while (arg->type == MTL_ARG_LITERAL_VERTEX_CONST)
	{
		R_SetVertexShaderConstantFromLiteral(state, arg->dest, arg->u.literalConst);
		++arg;
		if (!--argCount)
			return;
	}
	const MaterialTextureDef *texDef = material->textureTable;
	if (arg->type == MTL_ARG_MATERIAL_VERTEX_SAMPLER)
	{
		do
		{
			texDef = R_SetSamplerFromMaterial(VERTEX_SAMPLER, context, arg, texDef);
			++arg;
			if (!--argCount)
				return;
		} while (arg->type == MTL_ARG_MATERIAL_VERTEX_SAMPLER);
		texDef = material->textureTable;
	}
	while (arg->type == MTL_ARG_MATERIAL_PIXEL_SAMPLER)
	{
		texDef = R_SetSamplerFromMaterial(PIXEL_SAMPLER, context, arg, texDef);
		++arg;
		if (!--argCount)
			return;
	}
	while (arg->type == MTL_ARG_CODE_VERTEX_CONST)
	{
		R_SetVertexShaderConstantFromCode(context, arg);
		++arg;
		if (!--argCount)
			return;
	}
	if (arg->type != MTL_ARG_CODE_PIXEL_SAMPLER)
		return;
	GfxCmdBufSourceState *source = context.source;
	do
	{
		unsigned char samplerState;
		const GfxImage *image = R_GetTextureFromCode(source, arg->u.nameHash, &samplerState);
		if (!image)
			R_TextureFromCodeError(source, arg->u.nameHash);
		R_SetSampler(context, arg->dest, samplerState, image);
		++arg;
	} while (--argCount && arg->type == MTL_ARG_CODE_PIXEL_SAMPLER);
}

// Store 1401FCBC0  gfx_d3d/r_shade.cpp:1185
// The pass's vertex declaration for the current vertex type (fatal when the type lacks one) and its vertex shader.
void R_UpdateVertexDecl(GfxCmdBufState *state)
{
	const MaterialPass *pass = state->pass;
	const MaterialVertexDeclaration *decl = pass->vertexDecl;
	const MaterialVertexShader *vertexShader = pass->vertexShader;
	IDirect3DVertexDeclaration9 *vertexDecl = decl ? decl->routing.decl[state->prim.vertDeclType] : nullptr;
	if (state->prim.vertexDecl != vertexDecl)
	{
		state->prim.device->lpVtbl->SetVertexDeclaration(state->prim.device, vertexDecl);
		state->prim.vertexDecl = vertexDecl;
		decl = pass->vertexDecl;
	}
	if (!decl->routing.decl[state->prim.vertDeclType])
		Com_Error(ERR_FATAL, "Vertex type %i doesn't have the information used by shader %s in material %s\n",
			state->prim.vertDeclType, vertexShader->name, state->material->name);
	if (state->vertexShader != vertexShader)
	{
		state->prim.device->lpVtbl->SetVertexShader(state->prim.device, vertexShader->vs);
		state->vertexShader = vertexShader;
	}
}

// Store 1401FC840  gfx_d3d/r_shade.cpp:1258
// Makes a pass of the current technique current: its state bits (each word changed only when it differs from the one
// last requested), its pixel shader, and its stable arguments.
void R_SetupPass(GfxCmdBufContext context, unsigned int passIndex)
{
	GfxCmdBufState *state = context.state;
	const MaterialPass *pass = &state->technique->passArray[passIndex];
	state->pass = pass;
	state->passIndex = passIndex;
	const GfxStateBits *stateBits =
		&state->material->stateBitsTable[state->material->stateBitsEntry[state->techType] + passIndex];
	unsigned int bits0 = stateBits->loadBits[0];
	unsigned int bits1 = stateBits->loadBits[1];
	if (bits0 != state->refStateBits[0])
	{
		R_ChangeState_0(state, bits0);
		state->refStateBits[0] = bits0;
	}
	if (bits1 != state->refStateBits[1])
	{
		R_ChangeState_1(state, bits1);
		state->refStateBits[1] = bits1;
	}
	const MaterialPixelShader *pixelShader = pass->pixelShader;
	if (state->pixelShader != pixelShader)
	{
		state->prim.device->lpVtbl->SetPixelShader(state->prim.device, pixelShader ? pixelShader->ps : nullptr);
		state->pixelShader = pixelShader;
	}
	if (pass->stableArgCount)
		R_SetPassShaderStableArguments(context, pass->stableArgCount,
			&pass->args[pass->perPrimArgCount + pass->perObjArgCount]);
}

// Store 1401B81F0  gfx_d3d/rb_shade.cpp:592 (RB_EndSurfacePrologue and RB_DrawTessSurface inlined)
// Draws what's been tessellated this batch (2D and debug geometry) with every pass of the current technique, from
// the dynamic index and vertex buffers, then empties the batch.
void RB_EndTessSurface()
{
	if (gfxCmdBufSourceState.viewportIsDirty)
	{
		GfxViewport viewport;
		R_GetViewport(&gfxCmdBufSourceState, &viewport);
		R_SetViewport(&gfxCmdBufState, &viewport);
		R_UpdateViewport(&gfxCmdBufSourceState, &viewport);
	}
	GfxDrawPrimArgs args;
	args.vertexCount = data_14418F0CC;
	args.triCount = data_14418F0C8 / 3;
	args.baseIndex = R_SetIndexData(&gfxCmdBufState.prim, data_143F8F0C0, args.triCount);
	const MaterialTechnique *technique = gfxCmdBufState.technique;
	if (data_14419D1A8->total < data_14419D1A8->used + data_14418F0CC * 0x20)
		data_14419D1A8->used = 0;
	int offset = R_SetVertexData(&gfxCmdBufState, data_143F64780, data_14418F0CC, 0x20);
	for (unsigned int passIndex = 0; passIndex < technique->passCount; ++passIndex)
	{
		GfxCmdBufContext context;
		context.source = &gfxCmdBufSourceState;
		context.state = &gfxCmdBufState;
		R_SetupPass(context, passIndex);
		R_UpdateVertexDecl(&gfxCmdBufState);
		R_SetupPassCriticalPixelShaderArgs(context);
		R_SetStreamSourceInline(&gfxCmdBufState.prim, (IDirect3DVertexBuffer9 *)data_14419D1A8->buffer, offset, 0x20);
		R_SetupPassPerObjectArgs(context);
		R_SetupPassPerPrimArgs(context);
		R_DrawIndexedPrimitive(&gfxCmdBufState.prim, &args);
	}
	data_14418F0C8 = 0;
	data_14418F0CC = 0;
}
