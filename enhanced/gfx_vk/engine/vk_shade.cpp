// Vulkan's versions of gfx_d3d/r_shade.cpp's functions (engine.h): a pass's shaders, state and arguments, and the batch and
// warm-up draws. The engine's record of what each constant register holds works as before; the registers themselves are
// vk_draw.cpp's.

#include <string.h>

#include "vk_latch.h"
#include "vk_setters.h"
#include "universal/q_shared.h"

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

static inline void SetVertexConstantFromCode(GfxCmdBufContext context, const MaterialShaderArgument *arg)
{
	if (R_VertexConstantUpToDate(context, arg))
		return;
	unsigned int index = arg->u.codeConst.index;
	const unsigned int firstRow = arg->u.codeConst.firstRow, rowCount = arg->u.codeConst.rowCount;
	if (index < 0x54)
		VkConstants_Set(GFXVK_VS, arg->dest, context.source->consts[index], rowCount);
	else
		VkConstants_SetMatrix(arg->dest, R_GetCodeMatrix(context.source, index, firstRow), rowCount,
			VkLatch_MatrixKind(context.source, index, firstRow, rowCount));
}

// For R_SetVertexShaderConstantFromCode (Store 1401FC720).
extern "C" void Vk_R_SetVertexShaderConstantFromCode(GfxCmdBufContext context, const MaterialShaderArgument *arg)
{
	SetVertexConstantFromCode(context, arg);
}

// For R_SetPassVertexShaderStableArguments (Store 1401FC290). Past the material and sampler arguments, the code constants.
extern "C" void Vk_R_SetPassVertexShaderStableArguments(GfxCmdBufContext context, unsigned int argCount,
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
		SetVertexConstantFromCode(context, arg);
		if (!--argCount)
			return;
		++arg;
	}
}

// For R_SetupPassPerPrimArgs (Store 1401FC9F0).
extern "C" void Vk_R_SetupPassPerPrimArgs(GfxCmdBufContext context)
{
	const MaterialPass *pass = context.state->pass;
	unsigned int argCount = pass->perPrimArgCount;
	if (!argCount)
		return;
	for (const MaterialShaderArgument *arg = pass->args; arg->type == MTL_ARG_CODE_VERTEX_CONST; ++arg)
	{
		SetVertexConstantFromCode(context, arg);
		if (!--argCount)
			return;
	}
}

// For R_SetPassShaderObjectArguments (Store 1401FBEA0).
extern "C" void Vk_R_SetPassShaderObjectArguments(GfxCmdBufContext context, unsigned int argCount, const MaterialShaderArgument *arg)
{
	while (arg->type == MTL_ARG_CODE_VERTEX_CONST)
	{
		SetVertexConstantFromCode(context, arg);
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

// For R_SetPassPixelShaderStableArguments (Store 1401FBD00). Past the vertex arguments: code constants not yet at their version, then
// material constants (in table order) and literals, which leave their registers' record unknown.
extern "C" void Vk_R_SetPassPixelShaderStableArguments(GfxCmdBufContext context, unsigned int argCount,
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
			VkConstants_Set(GFXVK_PS, arg->dest, context.source->consts[index], routing >> 24);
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
		VkConstants_Set(GFXVK_PS, arg->dest, constant->literal, 1);
		++arg;
		if (!--argCount)
			return;
		type = arg->type;
	}
	while (type == MTL_ARG_LITERAL_PIXEL_CONST)
	{
		state->pixelShaderConstState[arg->dest] = ~0ull;
		VkConstants_Set(GFXVK_PS, arg->dest, arg->u.literalConst, 1);
		++arg;
		if (!--argCount)
			return;
		type = arg->type;
	}
}

// For R_SetPixelShader (Store 1401FC430).
extern "C" void Vk_R_SetPixelShader(GfxCmdBufState *state, const MaterialPixelShader *pixelShader)
{
	state->pixelShader = pixelShader;
}

// For R_SetVertexShader (Store 1401FC6E0).
extern "C" void Vk_R_SetVertexShader(GfxCmdBufState *state, const MaterialVertexShader *vertexShader)
{
	state->vertexShader = vertexShader;
}

// R_SetVertexShaderConstantFromLiteral (r_state.h:755)
static inline void R_SetVertexShaderConstantFromLiteral(GfxCmdBufState *state, unsigned int dest, const float *literal)
{
	state->vertexShaderConstState[dest] = ~0ull;
	VkConstants_Set(GFXVK_VS, dest, literal, 1);
}

// For R_SetPassShaderStableArguments (Store 1401FC080). Up to the pixel constants: material and literal vertex constants, material
// samplers, code vertex constants, code images.
extern "C" void Vk_R_SetPassShaderStableArguments(GfxCmdBufContext context, unsigned int argCount, const MaterialShaderArgument *arg)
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

// For R_UpdateVertexDecl (Store 1401FCBC0). A vertex type the declaration has nothing for is fatal.
extern "C" void Vk_R_UpdateVertexDecl(GfxCmdBufState *state)
{
	const MaterialPass *pass = state->pass;
	const MaterialVertexDeclaration *decl = pass->vertexDecl;
	const MaterialVertexShader *vertexShader = pass->vertexShader;
	IDirect3DVertexDeclaration9 *vertexDecl = decl ? decl->routing.decl[state->prim.vertDeclType] : nullptr;
	state->prim.vertexDecl = vertexDecl;
	if (!vertexDecl)
		Com_Error(ERR_FATAL, "Vertex type %i doesn't have the information used by shader %s in material %s\n",
			state->prim.vertDeclType, vertexShader->name, state->material->name);
	state->vertexShader = vertexShader;
}

// For R_SetupPass (Store 1401FC840).
extern "C" void Vk_R_SetupPass(GfxCmdBufContext context, unsigned int passIndex)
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
	state->pixelShader = pass->pixelShader;
	if (pass->stableArgCount)
		R_SetPassShaderStableArguments(context, pass->stableArgCount,
			&pass->args[pass->perPrimArgCount + pass->perObjArgCount]);
}

// Sets the vertex declaration of a declaration type and draws one triangle of zeroed vertices (the warm-up's draw).
static void WarmupDraw(GfxCmdBufState *state, const MaterialVertexDeclaration *decl, int vertDeclType)
{
	state->prim.vertDeclType = vertDeclType;
	state->prim.vertexDecl = decl->routing.decl[vertDeclType];
	alignas(16) unsigned char vertices[0x90] = {};
	VkDraw_Up(&state->prim, 4, 1, vertices, 0x30);  // D3DPT_TRIANGLELIST
}

// For sub_1401BC4A0 (Store 1401BC4A0). Draws a triangle of nothing with each pass of a technique, with every
// vertex type it will be drawn with, so its shaders are compiled before they are needed. The state words are whatever is in
// force, as in the original, so the pipelines made here aren't yet the ones the materials will ask for.
extern "C" unsigned int Vk_sub_1401BC4A0(const MaterialTechnique *technique, int techType)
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
				WarmupDraw(state, decl, vertDeclType);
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
					WarmupDraw(state, pass->vertexDecl, type);
					drawn += 1;
				}
			}
		}
		state->prim.vertDeclType = 0;
	}
	return drawn;
}

// For RB_EndTessSurface (Store 1401B81F0). What has been gathered (2D and debug geometry), with every pass of the technique.
extern "C" void Vk_RB_EndTessSurface()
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
		VkSetOneStream(&gfxCmdBufState.prim, (IDirect3DVertexBuffer9 *)data_14419D1A8->buffer, offset, 0x20);
		R_SetupPassPerObjectArgs(context);
		R_SetupPassPerPrimArgs(context);
		VkDrawTriangles(&gfxCmdBufState.prim, &args);
	}
	data_14418F0C8 = 0;
	data_14418F0CC = 0;
}
