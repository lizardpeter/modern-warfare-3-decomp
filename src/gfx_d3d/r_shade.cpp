// gfx_d3d/r_shade.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state.h"
#include "gfx_d3d/r_init.h"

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
	IDirect3DVertexDeclaration9 *vertexDecl = decl ? decl->vertexDecl[vertDeclType] : nullptr;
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
			if (decl->vertexDecl[vertDeclType])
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
				if (pass->vertexDecl->vertexDecl[type])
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
