// gfx_d3d/r_shade.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state.h"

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
