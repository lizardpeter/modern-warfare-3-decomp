// Direct3D 9 shader bytecode to SPIR-V (sm3_spirv.h; docs/shaders.md has the design).
//
// Two passes over the tokens. The first reads every instruction, checks it (known opcode, length, registers that exist
// and may be used there, flow control that nests) and notes what the program uses; the second writes the SPIR-V, one
// instruction at a time, and can take everything the first checked for granted. Registers are module-scope variables,
// so a subroutine sees them as Direct3D's do; the driver's compiler turns them into values.

#include <string.h>

#include "sm3_spirv.h"
#include "vk_platform.h"

typedef u32 Id;

// ---- Direct3D 9 bytecode (d3d9types.h, d3d9caps.h) ---------------------------------------------------------
enum RegisterType : u8
{
	REG_TEMP = 0,
	REG_INPUT = 1,       // v#
	REG_CONST = 2,       // c#
	REG_ADDR = 3,        // a0 in a vertex shader
	REG_TEXTURE = 3,     // t# in a pixel shader before 3.0
	REG_RASTOUT = 4,     // oPos, oFog, oPts (vertex, before 3.0)
	REG_ATTROUT = 5,     // oD0, oD1 (likewise)
	REG_OUTPUT = 6,      // oT# before 3.0, o# in 3.0
	REG_CONSTINT = 7,    // i#
	REG_COLOROUT = 8,    // oC#
	REG_DEPTHOUT = 9,    // oDepth
	REG_SAMPLER = 10,    // s#
	REG_CONSTBOOL = 14,  // b#
	REG_LOOP = 15,       // aL
	REG_MISC = 17,       // vPos, vFace
	REG_LABEL = 18,      // l#
	REG_PREDICATE = 19,  // p0
};

enum Opcode : u16
{
	OP_NOP = 0, OP_MOV = 1, OP_ADD = 2, OP_SUB = 3, OP_MAD = 4, OP_MUL = 5, OP_RCP = 6, OP_RSQ = 7, OP_DP3 = 8,
	OP_DP4 = 9, OP_MIN = 10, OP_MAX = 11, OP_SLT = 12, OP_SGE = 13, OP_EXP = 14, OP_LOG = 15, OP_LIT = 16,
	OP_DST = 17, OP_LRP = 18, OP_FRC = 19, OP_M4X4 = 20, OP_M4X3 = 21, OP_M3X4 = 22, OP_M3X3 = 23, OP_M3X2 = 24,
	OP_CALL = 25, OP_CALLNZ = 26, OP_LOOP = 27, OP_RET = 28, OP_ENDLOOP = 29, OP_LABEL = 30, OP_DCL = 31,
	OP_POW = 32, OP_CRS = 33, OP_SGN = 34, OP_ABS = 35, OP_NRM = 36, OP_SINCOS = 37, OP_REP = 38, OP_ENDREP = 39,
	OP_IF = 40, OP_IFC = 41, OP_ELSE = 42, OP_ENDIF = 43, OP_BREAK = 44, OP_BREAKC = 45, OP_MOVA = 46,
	OP_DEFB = 47, OP_DEFI = 48, OP_TEXKILL = 65, OP_TEX = 66, OP_EXPP = 78, OP_LOGP = 79, OP_DEF = 81, OP_CMP = 88,
	OP_DP2ADD = 90, OP_DSX = 91, OP_DSY = 92, OP_TEXLDD = 93, OP_SETP = 94, OP_TEXLDL = 95, OP_BREAKP = 96,
	OP_COMMENT = 0xFFFE, OP_END = 0xFFFF,
};

enum SourceModifier : u8
{
	SRC_NONE = 0, SRC_NEG = 1, SRC_ABS = 11, SRC_ABSNEG = 12, SRC_NOT = 13,
};

enum Usage : u8  // D3DDECLUSAGE
{
	USAGE_POSITION = 0, USAGE_BLENDWEIGHT = 1, USAGE_BLENDINDICES = 2, USAGE_NORMAL = 3, USAGE_PSIZE = 4,
	USAGE_TEXCOORD = 5, USAGE_TANGENT = 6, USAGE_BINORMAL = 7, USAGE_COLOR = 10, USAGE_FOG = 11, USAGE_DEPTH = 12,
};

// What an instruction is made of. Flow control, declarations and constants are read by their own code.
enum : u8 { VS = 1, PS = 2, BOTH = 3 };
struct OpcodeInfo
{
	u16 opcode;
	u8 stages;
	u8 minMajor;     // the first shader model that has it
	u8 destination;  // 1: it has one
	u8 sources;
};

static const OpcodeInfo s_opcodes[] = {
	{OP_NOP, BOTH, 2, 0, 0}, {OP_MOV, BOTH, 2, 1, 1}, {OP_ADD, BOTH, 2, 1, 2}, {OP_SUB, BOTH, 2, 1, 2},
	{OP_MAD, BOTH, 2, 1, 3}, {OP_MUL, BOTH, 2, 1, 2}, {OP_RCP, BOTH, 2, 1, 1}, {OP_RSQ, BOTH, 2, 1, 1},
	{OP_DP3, BOTH, 2, 1, 2}, {OP_DP4, BOTH, 2, 1, 2}, {OP_MIN, BOTH, 2, 1, 2}, {OP_MAX, BOTH, 2, 1, 2},
	{OP_SLT, VS, 2, 1, 2}, {OP_SGE, VS, 2, 1, 2}, {OP_EXP, BOTH, 2, 1, 1}, {OP_LOG, BOTH, 2, 1, 1},
	{OP_LIT, VS, 2, 1, 1}, {OP_DST, VS, 2, 1, 2}, {OP_LRP, BOTH, 2, 1, 3}, {OP_FRC, BOTH, 2, 1, 1},
	{OP_M4X4, BOTH, 2, 1, 2}, {OP_M4X3, BOTH, 2, 1, 2}, {OP_M3X4, BOTH, 2, 1, 2}, {OP_M3X3, BOTH, 2, 1, 2},
	{OP_M3X2, BOTH, 2, 1, 2}, {OP_CALL, BOTH, 2, 0, 1}, {OP_CALLNZ, BOTH, 2, 0, 2}, {OP_LOOP, BOTH, 2, 0, 2},
	{OP_RET, BOTH, 2, 0, 0}, {OP_ENDLOOP, BOTH, 2, 0, 0}, {OP_LABEL, BOTH, 2, 0, 1}, {OP_POW, BOTH, 2, 1, 2},
	{OP_CRS, BOTH, 2, 1, 2}, {OP_SGN, VS, 2, 1, 3}, {OP_ABS, BOTH, 2, 1, 1}, {OP_NRM, BOTH, 2, 1, 1},
	{OP_SINCOS, BOTH, 2, 1, 3}, {OP_REP, BOTH, 2, 0, 1}, {OP_ENDREP, BOTH, 2, 0, 0}, {OP_IF, BOTH, 2, 0, 1},
	{OP_IFC, BOTH, 2, 0, 2}, {OP_ELSE, BOTH, 2, 0, 0}, {OP_ENDIF, BOTH, 2, 0, 0}, {OP_BREAK, BOTH, 2, 0, 0},
	{OP_BREAKC, BOTH, 2, 0, 2}, {OP_MOVA, VS, 2, 1, 1}, {OP_TEXKILL, PS, 2, 1, 0}, {OP_TEX, PS, 2, 1, 2},
	{OP_EXPP, BOTH, 2, 1, 1}, {OP_LOGP, BOTH, 2, 1, 1}, {OP_CMP, PS, 2, 1, 3}, {OP_DP2ADD, PS, 2, 1, 3},
	{OP_DSX, PS, 2, 1, 1}, {OP_DSY, PS, 2, 1, 1}, {OP_TEXLDD, PS, 2, 1, 4}, {OP_SETP, BOTH, 2, 1, 2},
	{OP_TEXLDL, BOTH, 3, 1, 2}, {OP_BREAKP, BOTH, 2, 0, 1},
};

struct Register
{
	RegisterType type;
	u16 index;
	SourceModifier modifier;
	u8 swizzle[4];
	bool relative;             // index + a0.<component> or aL
	bool relativeToLoop;       // aL
	u8 relativeComponent;
};

struct Instruction
{
	u16 opcode;
	u8 control;                // bits 16-23: comparison, texld kind
	bool predicated;
	Register predicate;        // its swizzle and "not"
	bool hasDestination;
	Register destination;
	u8 mask;                   // written components, bit 0: x
	bool saturate;
	bool centroid;
	u32 sourceCount;
	Register source[4];
	const u32 *operands;       // the parameter tokens (declarations and constants)
};

// ---- SPIR-V ------------------------------------------------------------------------------------------------
enum
{
	SpvMagic = 0x07230203, SpvVersion16 = 0x00010600,
	SpvExtension = 10, SpvExtInstImport = 11, SpvExtInst = 12, SpvMemoryModel = 14, SpvEntryPoint = 15,
	SpvExecutionMode = 16, SpvCapability = 17, SpvTypeVoid = 19, SpvTypeBool = 20, SpvTypeInt = 21, SpvTypeFloat = 22,
	SpvTypeVector = 23, SpvTypeImage = 25, SpvTypeSampler = 26, SpvTypeSampledImage = 27, SpvTypeArray = 28,
	SpvTypeStruct = 30, SpvTypePointer = 32, SpvTypeFunction = 33, SpvConstantTrue = 41, SpvConstantFalse = 42,
	SpvConstant = 43, SpvConstantComposite = 44, SpvConstantNull = 46, SpvSpecConstant = 50, SpvFunction = 54,
	SpvFunctionEnd = 56, SpvFunctionCall = 57, SpvVariable = 59, SpvLoad = 61, SpvStore = 62, SpvAccessChain = 65,
	SpvDecorate = 71, SpvMemberDecorate = 72, SpvVectorShuffle = 79, SpvCompositeConstruct = 80,
	SpvCompositeExtract = 81, SpvCompositeInsert = 82, SpvSampledImageOp = 86, SpvImageSampleImplicitLod = 87, SpvImageSampleExplicitLod = 88,
	SpvImageSampleDrefImplicitLod = 89, SpvImageSampleDrefExplicitLod = 90, SpvConvertFToS = 110, SpvConvertUToF = 112,
	SpvFNegate = 127, SpvIAdd = 128, SpvFAdd = 129, SpvFSub = 131, SpvIMul = 132, SpvFMul = 133, SpvFDiv = 136,
	SpvVectorTimesScalar = 142, SpvDot = 148, SpvAny = 154, SpvLogicalNotEqual = 165, SpvLogicalOr = 166,
	SpvLogicalAnd = 167, SpvLogicalNot = 168, SpvSelect = 169, SpvIEqual = 170, SpvINotEqual = 171,
	SpvULessThan = 176, SpvSLessThan = 177, SpvFOrdEqual = 180, SpvFUnordNotEqual = 183, SpvFOrdLessThan = 184,
	SpvFOrdGreaterThan = 186, SpvFOrdLessThanEqual = 188, SpvFOrdGreaterThanEqual = 190, SpvBitwiseAnd = 199,
	SpvDPdx = 207, SpvDPdy = 208, SpvPhi = 245, SpvLoopMerge = 246, SpvSelectionMerge = 247, SpvLabel = 248,
	SpvBranch = 249, SpvBranchConditional = 250, SpvReturn = 253, SpvDemoteToHelperInvocation = 5380,

	SpvStorageUniformConstant = 0, SpvStorageInput = 1, SpvStorageUniform = 2, SpvStorageOutput = 3,
	SpvStoragePrivate = 6,

	SpvDecorationSpecId = 1, SpvDecorationBlock = 2, SpvDecorationArrayStride = 6, SpvDecorationBuiltIn = 11,
	SpvDecorationCentroid = 16, SpvDecorationInvariant = 18, SpvDecorationNonWritable = 24, SpvDecorationLocation = 30,
	SpvDecorationBinding = 33, SpvDecorationDescriptorSet = 34, SpvDecorationOffset = 35, SpvDecorationNoContraction = 42,

	SpvBuiltInPosition = 0, SpvBuiltInPointSize = 1, SpvBuiltInFragCoord = 15, SpvBuiltInFrontFacing = 17,
	SpvBuiltInFragDepth = 22, SpvBuiltInInstanceIndex = 43,

	SpvCapabilityShader = 1, SpvCapabilityDenormFlushToZero = 4465,
	SpvCapabilitySignedZeroInfNanPreserve = 4466, SpvCapabilityDemote = 5379,
	SpvModeOriginUpperLeft = 7, SpvModeDepthReplacing = 12, SpvModeDenormFlushToZero = 4460,
	SpvModeSignedZeroInfNanPreserve = 4461,

	SpvDim2D = 1, SpvDim3D = 2, SpvDimCube = 3,
	SpvImageBias = 1, SpvImageLod = 2, SpvImageGrad = 4,

	GlslRoundEven = 2, GlslFAbs = 4, GlslFloor = 8, GlslSin = 13, GlslCos = 14, GlslPow = 26, GlslExp2 = 29,
	GlslLog2 = 30, GlslInverseSqrt = 32, GlslNMin = 79, GlslNMax = 80, GlslNClamp = 81,
};

enum
{
	MAX_TOKENS = 1 << 20,          // far above any real program (the longest here is 5.7 KB)
	MAX_WORDS = 1 << 24,           // SPIR-V words a section may take before the program is refused
	MAX_FLOW = 64,                 // nested if, loop and rep: Direct3D allows 24 of each kind
	MAX_LABELS = 2048,
	MAX_VARIABLES = 512,
	MAX_CONSTANTS = 1024,
	TEMPS = 32,
	FLOAT_MAX_BITS = 0x7F7FFFFF,
};

struct WordBuffer
{
	u32 *words;
	u32 count, capacity;
};

enum ValueKind { VALUE_FLOAT, VALUE_INT, VALUE_BOOL };

enum FlowKind : u8 { FLOW_IF, FLOW_ELSE, FLOW_LOOP, FLOW_REP };
struct Flow
{
	FlowKind kind;
	Id merge, elseLabel, header, continueLabel;
	Id counter;                    // loops: the iteration variable
	Id outerLoopRegister, step;    // loop: aL as it was, and what each iteration adds
};

// One declared (or, before 3.0, implied) piece of a v# or o# register: these components carry this semantic.
struct Piece
{
	RegisterType type;
	u8 reg;
	GfxVkSm3Semantic semantic;
	bool centroid;
	bool saturate;                 // oD0 and oD1 are clamped before 3.0
	Id variable;
};

struct GlobalConstant
{
	Id type, id;
	u32 bits;
};

static u32 AsBits(float value)
{
	u32 bits;
	memcpy(&bits, &value, 4);
	return bits;
}

u8 GfxVkSm3_AttributeLocation(u32 usage, u32 usageIndex)
{
	// every semantic the game's vertex declarations have (s_streamDestInfo, Store 1404998A0), then the usual others
	static const u8 table[16][2] = {{USAGE_POSITION, 0}, {USAGE_NORMAL, 0}, {USAGE_COLOR, 0}, {USAGE_COLOR, 1},
		{USAGE_DEPTH, 0}, {USAGE_TEXCOORD, 0}, {USAGE_TEXCOORD, 1}, {USAGE_TEXCOORD, 2}, {USAGE_TEXCOORD, 3},
		{USAGE_TEXCOORD, 4}, {USAGE_TEXCOORD, 5}, {USAGE_TEXCOORD, 6}, {USAGE_TEXCOORD, 7}, {USAGE_TANGENT, 0},
		{USAGE_BLENDWEIGHT, 0}, {USAGE_BLENDINDICES, 0}};
	for (u32 i = 0; i < 16; i++)
		if (table[i][0] == usage && table[i][1] == usageIndex)
			return (u8)i;
	return 0xFF;
}

u8 GfxVkSm3_VaryingLocation(u32 usage, u32 usageIndex)
{
	if (usage == USAGE_TEXCOORD && usageIndex < 8)
		return (u8)usageIndex;
	if (usage == USAGE_COLOR && usageIndex < 2)
		return (u8)(8 + usageIndex);
	if (usage == USAGE_FOG && !usageIndex)
		return 10;
	if (usage == USAGE_NORMAL && !usageIndex)
		return 11;
	if (usage == USAGE_TANGENT && !usageIndex)
		return 12;
	if (usage == USAGE_BINORMAL && !usageIndex)
		return 13;
	return 0xFF;
}

static u32 CountBits(u32 mask)
{
	u32 count = 0;
	for (; mask; mask &= mask - 1)
		count++;
	return count;
}

class Converter
{
public:
	const u32 *tokens;
	u32 tokenCount;
	GfxVkSm3Options options;
	GfxVkSm3Shader *out;

	bool Run();
	void FreeBuffers();

private:
	// reading
	bool Fail(const char *why);
	bool ReadVersion();
	const OpcodeInfo *Info(u16 opcode);
	bool ReadRegister(u32 token, Register *reg);
	bool ReadRelative(Register *reg, u32 *at, u32 end);
	bool ReadSource(Register *reg, u32 *at, u32 end);
	bool ReadInstruction(Instruction *in);
	bool CheckDestination(const Instruction *in);
	bool CheckSource(const Instruction *in, u32 which);
	bool CheckReplicate(const Register *reg);
	bool CheckOperands(const Instruction *in);
	bool ScanDeclaration(const Instruction *in);
	bool ScanConstant(const Instruction *in);
	bool ScanFlow(const Instruction *in);
	bool ScanRegisters(const Instruction *in);
	bool AddPiece(RegisterType type, u32 reg, u32 usage, u32 usageIndex, u32 mask, bool centroid, bool saturate);
	bool Scan();
	bool Describe();

	// writing words
	bool Append(WordBuffer *buffer, u32 word);
	template <typename... W> void Emit(WordBuffer *buffer, u32 opcode, W... words);
	template <typename... W> Id Value(u32 opcode, Id type, W... operands);
	template <typename... W> Id Glsl(u32 function, Id type, W... operands);
	Id NewId() { return nextId++; }

	// types, constants, variables
	template <typename... W> Id Type(u32 opcode, W... words);
	Id FloatType(u32 components);
	Id BoolType(u32 components);
	Id IntType() { return Type(SpvTypeInt, 32, 1); }
	Id UintType() { return Type(SpvTypeInt, 32, 0); }
	Id ScalarConstant(Id type, u32 bits);
	Id Float(float value, u32 components = 1);
	Id FloatBits(u32 bits, u32 components = 1);
	Id Int(int value) { return ScalarConstant(IntType(), (u32)value); }
	Id Uint(u32 value) { return ScalarConstant(UintType(), value); }
	Id Float4(const u32 *bits);
	Id Null(Id type);
	Id SpecConstant(u32 id, u32 value);
	Id Variable(u32 storage, Id type);
	Id Interface(u32 storage, Id type, u32 decoration, u32 value);
	Id Array(Id element, u32 length);
	Id VectorType(ValueKind kind, u32 components);
	Id Resource(Id type, u32 storage, u32 binding);
	Id FloatRegister(Id index);
	Id IntRegister(u32 index, u32 component);

	// registers
	Id RegisterPointer(const Register *reg);
	Id Private(Id *variable, Id type);
	Id Load(Id type, Id variable) { return Value(SpvLoad, type, variable); }
	void Store(Id variable, Id value) { Emit(&code, SpvStore, variable, value); }
	Id RelativeIndex(const Register *reg);
	Id InRange(Id index, u32 count);
	Id LoadConstant(const Register *reg);
	Id LoadRegister(const Register *reg);
	Id Shuffle(Id vector, const u8 *components, u32 count);
	Id Extract(Id vector, u32 component);
	Id Source(const Register *reg, u32 mask);
	Id Scalar(const Register *reg) { return Source(reg, 1); }
	void Write(const Instruction *in, Id value, ValueKind kind = VALUE_FLOAT);
	Id Condition(const Register *reg);
	Id PredicateMask(const Instruction *in, u32 mask);

	// arithmetic
	bool PlainProduct(const Register *a, const Register *b, u32 mask);
	void ZeroRule(Id *a, Id *b, u32 components);
	Id Multiply(Id a, Id b, u32 components, bool plain);
	Id Dot(Id a, Id b, u32 components, bool plain);
	Id Compare(u32 control, Id a, Id b, u32 components);
	Id Reciprocal(Id x);
	Id ReciprocalSquareRoot(Id x);
	Id Logarithm(Id x);
	Id Splat(Id scalar, u32 components);
	Id Saturate(Id value, u32 components);

	void ConvertArithmetic(const Instruction *in);
	Id ConvertMatrix(const Instruction *in);
	Id ConvertLit(const Instruction *in);
	Id Pick(const Id *parts, u32 mask);
	void ConvertTexture(const Instruction *in);
	Id Sample(u32 slot, Id coordinate, Id reference, u32 operand, Id value, Id value2);
	void ConvertKill(const Instruction *in);
	void Demote(Id condition);

	// flow
	void Label(Id id) { Emit(&code, SpvLabel, id); }
	void Branch(Id target) { Emit(&code, SpvBranch, target); }
	void BeginFunction(Id function);
	void BeginIf(Id condition);
	void BeginLoop(const Instruction *in);
	void EndLoop();
	void Break(Id condition);
	void ConvertFlow(const Instruction *in);
	bool Generate();
	void LoadInputs();
	void FinishVertex();
	void FinishPixel();
	bool Assemble();

	u32 position;                  // the token being read
	bool pixel;
	u8 major, minor;
	bool failed;

	// what the first pass found
	bool relativeInput, relativeOutput;
	bool usesInts, usesBools;
	u32 definedFloats[GFXVK_SM3_FLOAT_CONSTANTS / 32];
	u32 floatValues[GFXVK_SM3_FLOAT_CONSTANTS][4];
	u16 definedInts, definedBools, boolValues;
	u32 intValues[16][4];
	u16 declaredInputs, declaredOutputs;  // v# and o# (3.0)
	u16 usedSamplers, declaredSamplers;
	u32 pieceCount;
	Piece pieces[GFXVK_SM3_MAX_IO];
	bool labelDefined[MAX_LABELS];
	u32 functionCount;             // subroutines begun so far: 0 in the main program
	u32 calledAt[MAX_LABELS];      // the token of a call of it, or 0
	bool afterReturn;              // between a ret and the next label
	u32 flowDepth;
	Flow flow[MAX_FLOW];

	// the module
	WordBuffer decorations, globals, code;
	Id nextId;
	Id glsl;
	u32 variableCount;
	Id variables[MAX_VARIABLES];
	u32 constantCount;
	GlobalConstant constants[MAX_CONSTANTS];
	Id functions[MAX_LABELS];
	Id floatTypes[5], boolTypes[5];
	Id floatBlock, intBlock;
	Id instanceIndex;              // options.constantCopies
	Id temps[TEMPS], inputs[16], textures[8], outputs[12], attributes[2], raster[3], colors[4], misc[2];
	Id inputArray, outputArray;    // v# or o# when the program addresses them relatively
	Id address, loopRegister, predicateRegister, depth;
	Id samplerVariable[16], imageVariable[16], shadowVariable[16];
	Id depthTextures;              // the specialization constant
};

// ---- errors ------------------------------------------------------------------------------------------------
bool Converter::Fail(const char *why)
{
	if (failed)
		return false;
	failed = true;
	char *text = out->error;
	const char *const end = text + sizeof(out->error) - 1;
	for (const char *s = "token "; *s; s++)
		*text++ = *s;
	char digits[12];
	u32 count = 0, value = position;
	do
	{
		digits[count++] = (char)('0' + value % 10);
		value /= 10;
	} while (value);
	while (count)
		*text++ = digits[--count];
	*text++ = ':';
	*text++ = ' ';
	while (*why && text < end)
		*text++ = *why++;
	*text = 0;
	return false;
}

// ---- reading -----------------------------------------------------------------------------------------------
bool Converter::ReadVersion()
{
	if (!tokenCount)
		return Fail("no tokens");
	const u32 version = tokens[0];
	if (version >> 16 != 0xFFFE && version >> 16 != 0xFFFF)
		return Fail("not a Direct3D 9 shader: no version token");
	pixel = version >> 16 == 0xFFFF;
	major = (u8)(version >> 8);
	minor = (u8)version;
	// 2.1 is ps_2_x and vs_2_x. The software-only versions (minor 0xFF) allow thousands of constants; no hardware ran
	// them.
	if (!(major == 2 && minor <= 1) && !(major == 3 && minor == 0))
		return Fail("unsupported shader version (2.0, 2.x and 3.0 are converted)");
	out->stage = pixel ? GFXVK_PS : GFXVK_VS;
	out->major = major;
	out->minor = minor;
	return true;
}

const OpcodeInfo *Converter::Info(u16 opcode)
{
	for (u32 i = 0; i < sizeof(s_opcodes) / sizeof(s_opcodes[0]); i++)
		if (s_opcodes[i].opcode == opcode)
			return &s_opcodes[i];
	return nullptr;
}

// The fields a source and a destination token share: the register and whether it is addressed relatively. Whether that
// register exists is checked here, so every index used later is in range.
bool Converter::ReadRegister(u32 token, Register *reg)
{
	if (!(token >> 31))
		return Fail("a parameter token without its top bit");
	const u32 type = (token >> 28 & 7) | (token >> 8 & 0x18);
	const u32 index = token & 0x7FF;
	u32 limit = 0;  // registers of this type in this kind of shader; 0: it has none
	switch (type)
	{
	case REG_TEMP: limit = TEMPS; break;
	case REG_INPUT: limit = !pixel ? 16 : major >= 3 ? 10 : 2; break;
	case REG_CONST: limit = pixel ? 224 : 256; break;
	case REG_ADDR: limit = !pixel ? 1 : major < 3 ? 8 : 0; break;
	case REG_RASTOUT: limit = !pixel && major < 3 ? 3 : 0; break;
	case REG_ATTROUT: limit = !pixel && major < 3 ? 2 : 0; break;
	case REG_OUTPUT: limit = pixel ? 0 : major < 3 ? 8 : 12; break;
	case REG_CONSTINT: case REG_CONSTBOOL: limit = 16; break;
	case REG_COLOROUT: limit = pixel ? 4 : 0; break;
	case REG_DEPTHOUT: limit = pixel ? 1 : 0; break;
	case REG_SAMPLER: limit = pixel ? 16 : major >= 3 ? 4 : 0; break;
	case REG_LOOP: limit = 1; break;
	case REG_MISC: limit = pixel && major >= 3 ? 2 : 0; break;
	case REG_LABEL: limit = MAX_LABELS; break;
	case REG_PREDICATE: limit = 1; break;
	default: break;
	}
	if (index >= limit)
		return Fail(limit ? "a register number past the last one" : "a register type this shader doesn't have");
	reg->type = (RegisterType)type;
	reg->index = (u16)index;
	reg->modifier = SRC_NONE;
	reg->relative = token >> 13 & 1;
	return true;
}

// From shader model 2 on, a relative operand is followed by the register it is relative to.
bool Converter::ReadRelative(Register *reg, u32 *at, u32 end)
{
	if (!reg->relative)
		return true;
	const bool allowed = reg->type == REG_CONST ? !pixel
		: major >= 3 && (reg->type == REG_INPUT || (reg->type == REG_OUTPUT && !pixel));
	if (!allowed)
		return Fail("relative addressing of a register that doesn't have it");
	if (*at >= end)
		return Fail("a relative operand without its address register");
	const u32 token = tokens[(*at)++];
	Register base;
	if (!ReadRegister(token, &base))
		return false;
	reg->relativeToLoop = base.type == REG_LOOP;
	if (base.relative || (!reg->relativeToLoop && (pixel || base.type != REG_ADDR)))
		return Fail("addressing relative to something other than a0 or aL");
	reg->relativeComponent = token >> 16 & 3;
	return true;
}

bool Converter::ReadSource(Register *reg, u32 *at, u32 end)
{
	if (*at >= end)
		return Fail("an instruction shorter than its operands");
	const u32 token = tokens[(*at)++];
	if (!ReadRegister(token, reg))
		return false;
	for (u32 i = 0; i < 4; i++)
		reg->swizzle[i] = token >> (16 + 2 * i) & 3;
	reg->modifier = (SourceModifier)(token >> 24 & 0xF);
	switch (reg->modifier)
	{
	case SRC_NONE: case SRC_NEG: case SRC_ABS: case SRC_ABSNEG:
		break;
	case SRC_NOT:
		if (reg->type != REG_PREDICATE && reg->type != REG_CONSTBOOL)
			return Fail("'not' on something other than a predicate or a boolean");
		break;
	default:  // _bias, _bx2, 1-, _x2, _dz, _dw
		return Fail("a source modifier only shader model 1 has");
	}
	return ReadRelative(reg, at, end);
}

// Reads the instruction at `position` and checks its shape. `position` stays on it: the caller moves past.
bool Converter::ReadInstruction(Instruction *in)
{
	memset(in, 0, sizeof(*in));
	const u32 token = tokens[position];
	in->opcode = (u16)token;
	if (token >> 31 || token >> 30 & 1)
		return Fail("an instruction token was expected");
	in->control = (u8)(token >> 16);
	in->predicated = token >> 28 & 1;
	const u32 length = token >> 24 & 0xF;
	if (length >= tokenCount - position)
		return Fail("an instruction runs past the end of the program");
	u32 at = position + 1;
	const u32 end = at + length;
	in->operands = tokens + at;
	if (in->opcode == OP_DCL || in->opcode == OP_DEF || in->opcode == OP_DEFI || in->opcode == OP_DEFB)
	{
		const u32 expected = in->opcode == OP_DCL || in->opcode == OP_DEFB ? 2 : 5;
		if (length != expected || in->predicated)
			return Fail("a declaration of the wrong length");
		return true;
	}
	const OpcodeInfo *info = Info(in->opcode);
	if (!info)
		return Fail("an opcode shader models 2 and 3 don't have");
	if (!(info->stages & (pixel ? PS : VS)) || major < info->minMajor)
		return Fail("an instruction this kind of shader doesn't have");
	in->hasDestination = info->destination;
	if (in->hasDestination)
	{
		if (at >= end)
			return Fail("an instruction shorter than its operands");
		const u32 dst = tokens[at++];
		if (!ReadRegister(dst, &in->destination))
			return false;
		in->mask = dst >> 16 & 0xF;
		in->saturate = dst >> 20 & 1;  // bit 21, partial precision, is a hint: everything runs at full precision
		in->centroid = dst >> 22 & 1;
		if (dst >> 24 & 0xF)
			return Fail("a result shift: only shader model 1 has it");
		if (!in->mask)
			return Fail("a destination that writes no component");
		for (u32 i = 0; i < 4; i++)
			in->destination.swizzle[i] = (u8)i;  // texkill reads its destination
		if (!ReadRelative(&in->destination, &at, end))
			return false;
	}
	if (in->predicated)
	{
		if (!in->hasDestination)
			return Fail("a predicate on flow control");
		if (!ReadSource(&in->predicate, &at, end))
			return false;
		if (in->predicate.type != REG_PREDICATE)
			return Fail("an instruction predicated on something other than p0");
	}
	in->sourceCount = info->sources;
	if (in->opcode == OP_SINCOS && major >= 3)
		in->sourceCount = 1;  // shader model 2 passes two constants its expansion needed
	for (u32 i = 0; i < in->sourceCount; i++)
		if (!ReadSource(&in->source[i], &at, end))
			return false;
	if (at != end)
		return Fail("an instruction longer than its operands");
	return CheckOperands(in);
}

bool Converter::CheckReplicate(const Register *reg)
{
	for (u32 i = 1; i < 4; i++)
		if (reg->swizzle[i] != reg->swizzle[0])
			return Fail("a scalar operand must replicate one component");
	return true;
}

bool Converter::CheckDestination(const Instruction *in)
{
	const RegisterType type = in->destination.type;
	switch (in->opcode)
	{
	case OP_SETP:
		return type == REG_PREDICATE || Fail("setp writes only p0");
	case OP_MOVA:
		return type == REG_ADDR || Fail("mova writes only a0");
	case OP_TEXKILL:
		return type == REG_TEMP || type == REG_INPUT || (type == REG_TEXTURE && major < 3)
			|| Fail("texkill of a register it can't read");
	case OP_NRM: case OP_CRS: case OP_M4X3: case OP_M3X3: case OP_M3X2: case OP_SINCOS:
		if ((in->opcode == OP_SINCOS && in->mask & ~3u) || (in->opcode == OP_CRS && in->mask & ~7u)
			|| ((in->opcode == OP_M4X3 || in->opcode == OP_M3X3) && in->mask & ~7u)
			|| (in->opcode == OP_M3X2 && in->mask & ~3u))
			return Fail("a write mask this instruction can't fill");
		break;
	default:
		break;
	}
	switch (type)
	{
	case REG_TEMP: case REG_RASTOUT: case REG_ATTROUT: case REG_OUTPUT: case REG_COLOROUT: case REG_DEPTHOUT:
		return true;
	default:
		return Fail("a register that can't be written");
	}
}

bool Converter::CheckSource(const Instruction *in, u32 which)
{
	const Register *reg = &in->source[which];
	bool ok = false;
	switch (in->opcode)
	{
	case OP_CALL: case OP_LABEL:
		ok = reg->type == REG_LABEL;
		break;
	case OP_CALLNZ:
		ok = which == 0 ? reg->type == REG_LABEL : reg->type == REG_CONSTBOOL || reg->type == REG_PREDICATE;
		break;
	case OP_LOOP:
		ok = which == 0 ? reg->type == REG_LOOP : reg->type == REG_CONSTINT;
		break;
	case OP_REP:
		ok = reg->type == REG_CONSTINT;
		break;
	case OP_IF:
		ok = reg->type == REG_CONSTBOOL || reg->type == REG_PREDICATE;
		break;
	case OP_BREAKP:
		ok = reg->type == REG_PREDICATE;
		break;
	case OP_TEX: case OP_TEXLDL: case OP_TEXLDD:
		if (which == 1)
		{
			ok = reg->type == REG_SAMPLER && reg->modifier == SRC_NONE;
			break;
		}
		[[fallthrough]];
	default:
		ok = reg->type == REG_TEMP || reg->type == REG_INPUT || reg->type == REG_CONST || reg->type == REG_MISC
			|| (reg->type == REG_TEXTURE && pixel);
		break;
	}
	return ok || Fail("an operand of the wrong register type");
}

bool Converter::CheckOperands(const Instruction *in)
{
	if (in->hasDestination && !CheckDestination(in))
		return false;
	for (u32 i = 0; i < in->sourceCount; i++)
		if (!CheckSource(in, i))
			return false;
	switch (in->opcode)
	{
	case OP_RCP: case OP_RSQ: case OP_EXP: case OP_LOG: case OP_EXPP: case OP_LOGP: case OP_SINCOS: case OP_BREAKP:
		return CheckReplicate(&in->source[0]);
	case OP_POW:
		return CheckReplicate(&in->source[0]) && CheckReplicate(&in->source[1]);
	case OP_DP2ADD:
		return CheckReplicate(&in->source[2]);
	case OP_IF:
		return in->source[0].type != REG_PREDICATE || CheckReplicate(&in->source[0]);
	case OP_CALLNZ:
		return in->source[1].type != REG_PREDICATE || CheckReplicate(&in->source[1]);
	case OP_IFC: case OP_BREAKC:
		if (!CheckReplicate(&in->source[0]) || !CheckReplicate(&in->source[1]))
			return false;
		[[fallthrough]];
	case OP_SETP:
		return (in->control >= 1 && in->control <= 6) || Fail("a comparison that doesn't exist");
	case OP_TEX:
		return in->control <= 2 || Fail("a texld that is neither plain, projected nor biased");
	case OP_M4X4: case OP_M4X3: case OP_M3X4: case OP_M3X3: case OP_M3X2:
	{
		const u32 rows = in->opcode == OP_M4X4 || in->opcode == OP_M3X4 ? 4 : in->opcode == OP_M3X2 ? 2 : 3;
		const Register *matrix = &in->source[1];
		const u32 limit = matrix->type == REG_CONST ? (pixel ? 224 : 256) : matrix->type == REG_TEMP ? TEMPS : 0;
		return matrix->index + rows <= limit || Fail("a matrix past the last register");
	}
	default:
		return true;
	}
}

// ---- the first pass ----------------------------------------------------------------------------------------
bool Converter::AddPiece(RegisterType type, u32 reg, u32 usage, u32 usageIndex, u32 mask, bool centroid, bool saturate)
{
	for (u32 i = 0; i < pieceCount; i++)
	{
		Piece *p = &pieces[i];
		if (p->type == type && p->reg == reg && p->semantic.usage == usage && p->semantic.usageIndex == usageIndex)
		{
			if (major >= 3)
				return Fail("a register declared twice with the same semantic");
			p->semantic.mask |= (u8)mask;
			return true;
		}
	}
	if (pieceCount == GFXVK_SM3_MAX_IO)
		return Fail("too many inputs or outputs");
	u8 location;
	if (!pixel && type == REG_INPUT)
		location = GfxVkSm3_AttributeLocation(usage, usageIndex);
	else if (!pixel && ((usage == USAGE_POSITION && !usageIndex) || (usage == USAGE_PSIZE && !usageIndex)))
		location = 0xFF;
	else
		location = GfxVkSm3_VaryingLocation(usage, usageIndex);
	const bool builtIn = !pixel && type != REG_INPUT && (usage == USAGE_POSITION || usage == USAGE_PSIZE) && !usageIndex;
	if (location == 0xFF && !builtIn)
		return Fail("a semantic with no location (GfxVkSm3_AttributeLocation, GfxVkSm3_VaryingLocation)");
	Piece *p = &pieces[pieceCount++];
	p->type = type;
	p->reg = (u8)reg;
	p->semantic.usage = (u8)usage;
	p->semantic.usageIndex = (u8)usageIndex;
	p->semantic.mask = (u8)mask;
	p->semantic.location = location;
	p->centroid = centroid;
	p->saturate = saturate;
	return true;
}

bool Converter::ScanDeclaration(const Instruction *in)
{
	const u32 declaration = in->operands[0];
	const u32 token = in->operands[1];
	Register reg;
	if (!(declaration >> 31))
		return Fail("a parameter token without its top bit");
	if (!ReadRegister(token, &reg))
		return false;
	const u32 mask = token >> 16 & 0xF;
	const bool centroid = token >> 22 & 1;
	const u32 usage = declaration & 0x1F, usageIndex = declaration >> 16 & 0xF;
	if (reg.relative)
		return Fail("a declaration of a relative register");
	if (functionCount || flowDepth)
		return Fail("a declaration inside a subroutine or flow control");
	switch (reg.type)
	{
	case REG_SAMPLER:
	{
		const u32 type = declaration >> 27 & 0xF;  // D3DSAMPLER_TEXTURE_TYPE
		if (declaredSamplers >> reg.index & 1)
			return Fail("a sampler declared twice");
		if (type < 2 || type > 4)
			return Fail("a sampler that is neither 2D, cube nor volume");
		out->samplerTypes[reg.index] = type == 2 ? VK_IMAGE_VIEW_TYPE_2D : type == 3 ? VK_IMAGE_VIEW_TYPE_CUBE
			: VK_IMAGE_VIEW_TYPE_3D;
		declaredSamplers |= (u16)(1 << reg.index);
		return true;
	}
	case REG_MISC:  // vPos, vFace
		return true;
	case REG_INPUT: case REG_OUTPUT:
	{
		if (!mask)
			return Fail("a declaration of no component");
		if (pixel && major < 3)  // before 3.0, v0 and v1 are the vertex shader's oD0 and oD1
			return AddPiece(REG_INPUT, reg.index, USAGE_COLOR, reg.index, 0xF, centroid, false);
		if (reg.type == REG_OUTPUT && major < 3)
			return Fail("a declaration of an output before shader model 3");
		// several semantics may share a register when their components don't overlap
		for (u32 i = 0; i < pieceCount; i++)
			if (pieces[i].type == reg.type && pieces[i].reg == reg.index && pieces[i].semantic.mask & mask)
				return Fail("two declarations of the same component");
		if (reg.type == REG_INPUT)
			declaredInputs |= (u16)(1 << reg.index);
		else
			declaredOutputs |= (u16)(1 << reg.index);
		return AddPiece(reg.type, reg.index, usage, usageIndex, mask, centroid, false);
	}
	case REG_TEXTURE:
		if (pixel)  // t#, before 3.0: the vertex shader's oT#
			return AddPiece(REG_TEXTURE, reg.index, USAGE_TEXCOORD, reg.index, 0xF, centroid, false);
		return Fail("a declaration of a0");
	default:
		return Fail("a declaration of a register that has none");
	}
}

bool Converter::ScanConstant(const Instruction *in)
{
	Register reg;
	if (!ReadRegister(in->operands[0], &reg))
		return false;
	if (functionCount || flowDepth)
		return Fail("a constant defined inside a subroutine or flow control");
	const RegisterType wanted = in->opcode == OP_DEF ? REG_CONST : in->opcode == OP_DEFI ? REG_CONSTINT : REG_CONSTBOOL;
	if (reg.type != wanted || reg.relative)
		return Fail("a constant definition for another type of register");
	if (in->opcode == OP_DEF)
	{
		definedFloats[reg.index / 32] |= 1u << (reg.index % 32);
		memcpy(floatValues[reg.index], in->operands + 1, 16);
	}
	else if (in->opcode == OP_DEFI)
	{
		definedInts |= (u16)(1 << reg.index);
		memcpy(intValues[reg.index], in->operands + 1, 16);
	}
	else
	{
		definedBools |= (u16)(1 << reg.index);
		if (in->operands[1])
			boolValues |= (u16)(1 << reg.index);
	}
	return true;
}

// Checks that flow control nests, that breaks are inside loops, and that subroutines are called only from code before
// them: Direct3D's rule, which also rules out the recursion SPIR-V forbids.
bool Converter::ScanFlow(const Instruction *in)
{
	const FlowKind top = flowDepth ? flow[flowDepth - 1].kind : FLOW_IF;
	switch (in->opcode)
	{
	case OP_IF: case OP_IFC: case OP_LOOP: case OP_REP:
		if (flowDepth == MAX_FLOW)
			return Fail("flow control nested too deeply");
		flow[flowDepth++].kind = in->opcode == OP_LOOP ? FLOW_LOOP : in->opcode == OP_REP ? FLOW_REP : FLOW_IF;
		return true;
	case OP_ELSE:
		if (!flowDepth || top != FLOW_IF)
			return Fail("else without if");
		flow[flowDepth - 1].kind = FLOW_ELSE;
		return true;
	case OP_ENDIF:
		if (!flowDepth || (top != FLOW_IF && top != FLOW_ELSE))
			return Fail("endif without if");
		flowDepth--;
		return true;
	case OP_ENDLOOP: case OP_ENDREP:
		if (!flowDepth || top != (in->opcode == OP_ENDLOOP ? FLOW_LOOP : FLOW_REP))
			return Fail("the end of a loop that isn't open");
		flowDepth--;
		return true;
	case OP_BREAK: case OP_BREAKC: case OP_BREAKP:
		for (u32 i = 0; i < flowDepth; i++)
			if (flow[i].kind == FLOW_LOOP || flow[i].kind == FLOW_REP)
				return true;
		return Fail("a break outside a loop");
	case OP_RET:
		if (flowDepth)
			return Fail("a ret inside flow control");
		afterReturn = true;
		return true;
	case OP_LABEL:
	{
		const u32 label = in->source[0].index;
		if (!afterReturn)
			return Fail("a label that doesn't follow a ret");
		if (labelDefined[label])
			return Fail("a label defined twice");
		labelDefined[label] = true;
		functionCount++;
		afterReturn = false;
		return true;
	}
	case OP_CALL: case OP_CALLNZ:
	{
		const u32 label = in->source[0].index;
		if (labelDefined[label])
			return Fail("a call of a subroutine that is not after the call");
		calledAt[label] = position;
		return true;
	}
	default:
		return true;
	}
}

bool Converter::ScanRegisters(const Instruction *in)
{
	if (in->hasDestination && in->opcode != OP_TEXKILL)
	{
		const Register *reg = &in->destination;
		if (reg->type == REG_OUTPUT && major >= 3)
		{
			relativeOutput |= reg->relative;
			if (!reg->relative && !(declaredOutputs >> reg->index & 1))
				return Fail("an output that isn't declared");
		}
		else if (reg->type == REG_OUTPUT && !AddPiece(REG_OUTPUT, reg->index, USAGE_TEXCOORD, reg->index, in->mask, false, false))
			return false;
		else if (reg->type == REG_ATTROUT && !AddPiece(REG_ATTROUT, reg->index, USAGE_COLOR, reg->index, in->mask, false, true))
			return false;
		else if (reg->type == REG_RASTOUT)
		{
			static const u8 usages[3] = {USAGE_POSITION, USAGE_FOG, USAGE_PSIZE};
			if (!AddPiece(REG_RASTOUT, reg->index, usages[reg->index], 0, reg->index ? 1 : in->mask, false, false))
				return false;
		}
		else if (reg->type == REG_COLOROUT)
			out->colorOutputs |= (u8)(1 << reg->index);
		else if (reg->type == REG_DEPTHOUT)
			out->writesDepth = true;
	}
	if (in->opcode == OP_TEXKILL)
		out->kills = true;
	const bool matrix = in->opcode >= OP_M4X4 && in->opcode <= OP_M3X2;
	for (u32 i = 0; i < in->sourceCount + (in->opcode == OP_TEXKILL); i++)
	{
		const Register *reg = in->opcode == OP_TEXKILL ? &in->destination : &in->source[i];
		switch (reg->type)
		{
		case REG_INPUT:
			relativeInput |= reg->relative;
			if (major >= 3 && !reg->relative && !(declaredInputs >> reg->index & 1))
				return Fail("an input that isn't declared");
			break;
		case REG_CONST:
			if (reg->relative)
			{
				out->floatConstantsRelative = true;
				break;
			}
			for (u32 row = 0; row < (matrix && i == 1 ? (in->opcode == OP_M3X2 ? 2u
				: in->opcode == OP_M4X4 || in->opcode == OP_M3X4 ? 4u : 3u) : 1u); row++)
				out->floatConstants[(reg->index + row) / 32] |= 1u << ((reg->index + row) % 32);
			break;
		case REG_CONSTINT:
			out->intConstants |= (u16)(1 << reg->index);
			break;
		case REG_CONSTBOOL:
			out->boolConstants |= (u16)(1 << reg->index);
			break;
		case REG_SAMPLER:
			if (!(declaredSamplers >> reg->index & 1))
				return Fail("a sampler that isn't declared");
			usedSamplers |= (u16)(1 << reg->index);
			break;
		case REG_MISC:
			if (reg->index)
				out->readsFace = true;
			else
				out->readsPosition = true;
			break;
		default:
			break;
		}
	}
	return true;
}

bool Converter::Scan()
{
	if (!ReadVersion())
		return false;
	bool ended = false;
	for (position = 1; position < tokenCount;)
	{
		const u32 token = tokens[position];
		if (token == OP_END)
		{
			ended = true;
			break;
		}
		if ((token & 0xFFFF) == OP_COMMENT)
		{
			const u32 length = token >> 16 & 0x7FFF;
			if (token >> 31 || length >= tokenCount - position)
				return Fail("a comment runs past the end of the program");
			position += 1 + length;
			continue;
		}
		Instruction in;
		if (!ReadInstruction(&in))
			return false;
		if (afterReturn && in.opcode != OP_LABEL && in.opcode != OP_NOP)
			return Fail("code after a ret that is not in a subroutine");
		bool ok;
		if (in.opcode == OP_DCL)
			ok = ScanDeclaration(&in);
		else if (in.opcode == OP_DEF || in.opcode == OP_DEFI || in.opcode == OP_DEFB)
			ok = ScanConstant(&in);
		else
			ok = ScanFlow(&in) && ScanRegisters(&in);
		if (!ok)
			return false;
		position += 1 + (token >> 24 & 0xF);
	}
	if (!ended)
		return Fail("no end token");
	if (flowDepth)
		return Fail("an if or loop that isn't closed");
	if (functionCount && !afterReturn)
		return Fail("a subroutine without a ret");
	for (u32 i = 0; i < MAX_LABELS; i++)
	{
		if (calledAt[i] && !labelDefined[i])
		{
			position = calledAt[i];
			return Fail("a call of a subroutine that doesn't exist");
		}
	}
	return Describe();
}

// Fills in the reflection from what the first pass found.
bool Converter::Describe()
{
	for (u32 i = 0; i < GFXVK_SM3_FLOAT_CONSTANTS; i++)
	{
		if (definedFloats[i / 32] >> (i % 32) & 1)
			out->floatConstants[i / 32] &= ~(1u << (i % 32));  // the shader's own value: the device's isn't read
		else if (out->floatConstants[i / 32] >> (i % 32) & 1)
			out->floatConstantCount = i + 1;
	}
	if (out->floatConstantsRelative)
		out->floatConstantCount = GFXVK_SM3_FLOAT_CONSTANTS;
	out->intConstants &= (u16)~definedInts;
	out->boolConstants &= (u16)~definedBools;
	usesInts = out->intConstants != 0;
	usesBools = out->boolConstants != 0;
	out->samplers = usedSamplers;
	for (u32 i = 0; i < pieceCount; i++)
	{
		const Piece *p = &pieces[i];
		if (p->type == REG_INPUT || (pixel && p->type == REG_TEXTURE))
			out->inputs[out->inputCount++] = p->semantic;
		else
			out->outputs[out->outputCount++] = p->semantic;
		if (!pixel && p->type != REG_INPUT && p->semantic.usage == USAGE_PSIZE)
			out->writesPointSize = true;
	}
	if (out->floatConstantCount)
		out->bindings[out->bindingCount++] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_IMAGE_VIEW_TYPE_2D};
	if (usesInts || usesBools)
		out->bindings[out->bindingCount++] = {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_IMAGE_VIEW_TYPE_2D};
	for (u32 i = 0; i < 16; i++)
	{
		if (!(usedSamplers >> i & 1))
			continue;
		out->bindings[out->bindingCount++] = {GFXVK_BINDING_SAMPLER + i, VK_DESCRIPTOR_TYPE_SAMPLER, VK_IMAGE_VIEW_TYPE_2D};
		out->bindings[out->bindingCount++] = {GFXVK_BINDING_RESOURCE + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
			out->samplerTypes[i]};
		if (pixel && out->samplerTypes[i] == VK_IMAGE_VIEW_TYPE_2D && !(options.neverDepth >> i & 1))
		{
			out->depthSamplers |= (u16)(1 << i);
			out->bindings[out->bindingCount++] = {GFXVK_BINDING_DEPTH + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
				VK_IMAGE_VIEW_TYPE_2D};
		}
	}
	return true;
}

// ---- writing words -----------------------------------------------------------------------------------------
bool Converter::Append(WordBuffer *buffer, u32 word)
{
	if (failed)
		return false;
	if (buffer->count == buffer->capacity)
	{
		const u32 capacity = buffer->capacity ? buffer->capacity * 2 : 1024;
		if (capacity > MAX_WORDS)
			return Fail("the program is too large");
		u32 *words = (u32 *)GfxVkPlatform_Realloc(buffer->words, (unsigned long long)capacity * 4);
		if (!words)
			return Fail("out of memory");
		buffer->words = words;
		buffer->capacity = capacity;
	}
	buffer->words[buffer->count++] = word;
	return true;
}

template <typename... W>
void Converter::Emit(WordBuffer *buffer, u32 opcode, W... words)
{
	const u32 list[] = {0, (u32)words...};  // the 0 keeps the array from being empty
	const u32 count = sizeof(list) / 4;
	Append(buffer, count << 16 | opcode);
	for (u32 i = 1; i < count; i++)
		Append(buffer, list[i]);
}

// An instruction with a result, in the code.
template <typename... W>
Id Converter::Value(u32 opcode, Id type, W... operands)
{
	const Id id = NewId();
	Emit(&code, opcode, type, id, operands...);
	const bool arithmetic = opcode == SpvFNegate || opcode == SpvFAdd || opcode == SpvFSub || opcode == SpvFMul
		|| opcode == SpvFDiv || opcode == SpvVectorTimesScalar || opcode == SpvDot;
	if (options.precise && arithmetic)
		Emit(&decorations, SpvDecorate, id, SpvDecorationNoContraction);
	return id;
}

template <typename... W>
Id Converter::Glsl(u32 function, Id type, W... operands)
{
	return Value(SpvExtInst, type, glsl, function, operands...);
}

// ---- types, constants, variables ---------------------------------------------------------------------------
// SPIR-V wants each (non-aggregate) type declared once: one already in the module is found by its words.
template <typename... W>
Id Converter::Type(u32 opcode, W... words)
{
	const u32 list[] = {0, (u32)words...};
	const u32 count = sizeof(list) / 4;
	for (u32 at = 0; at < globals.count; at += globals.words[at] >> 16)
	{
		if (globals.words[at] != ((count + 1) << 16 | opcode))
			continue;
		if (!memcmp(&globals.words[at + 2], list + 1, (count - 1) * 4))
			return globals.words[at + 1];
	}
	const Id id = NewId();
	Emit(&globals, opcode, id, words...);
	return id;
}

Id Converter::FloatType(u32 components)
{
	if (!floatTypes[components])
	{
		const Id scalar = Type(SpvTypeFloat, 32);
		floatTypes[components] = components == 1 ? scalar : Type(SpvTypeVector, scalar, components);
	}
	return floatTypes[components];
}

Id Converter::BoolType(u32 components)
{
	if (!boolTypes[components])
	{
		const Id scalar = Type(SpvTypeBool);
		boolTypes[components] = components == 1 ? scalar : Type(SpvTypeVector, scalar, components);
	}
	return boolTypes[components];
}

Id Converter::ScalarConstant(Id type, u32 bits)
{
	for (u32 i = 0; i < constantCount; i++)
		if (constants[i].type == type && constants[i].bits == bits)
			return constants[i].id;
	const Id id = NewId();
	Emit(&globals, SpvConstant, type, id, bits);
	if (constantCount < MAX_CONSTANTS)  // past that, a repeated constant is declared again, which is allowed
		constants[constantCount++] = {type, id, bits};
	return id;
}

Id Converter::FloatBits(u32 bits, u32 components)
{
	if (components == 1)
		return ScalarConstant(FloatType(1), bits);
	const u32 all[4] = {bits, bits, bits, bits};
	if (components == 4)
		return Float4(all);
	const Id type = FloatType(components), scalar = ScalarConstant(FloatType(1), bits);
	for (u32 i = 0; i < constantCount; i++)
		if (constants[i].type == type && constants[i].bits == scalar)
			return constants[i].id;
	const Id id = NewId();
	if (components == 2)
		Emit(&globals, SpvConstantComposite, type, id, scalar, scalar);
	else
		Emit(&globals, SpvConstantComposite, type, id, scalar, scalar, scalar);
	if (constantCount < MAX_CONSTANTS)
		constants[constantCount++] = {type, id, scalar};
	return id;
}

Id Converter::Float(float value, u32 components)
{
	return FloatBits(AsBits(value), components);
}

Id Converter::Float4(const u32 *bits)
{
	Id parts[4];
	for (u32 i = 0; i < 4; i++)
		parts[i] = ScalarConstant(FloatType(1), bits[i]);
	const Id type = FloatType(4);
	for (u32 at = 0; at < globals.count; at += globals.words[at] >> 16)
		if (globals.words[at] == (7 << 16 | SpvConstantComposite) && globals.words[at + 1] == type
			&& !memcmp(&globals.words[at + 3], parts, sizeof(parts)))
			return globals.words[at + 2];
	const Id id = NewId();
	Emit(&globals, SpvConstantComposite, type, id, parts[0], parts[1], parts[2], parts[3]);
	return id;
}

Id Converter::SpecConstant(u32 specId, u32 value)
{
	const Id type = UintType();
	const Id id = NewId();
	Emit(&globals, SpvSpecConstant, type, id, value);
	Emit(&decorations, SpvDecorate, id, SpvDecorationSpecId, specId);
	return id;
}

Id Converter::Null(Id type)
{
	for (u32 at = 0; at < globals.count; at += globals.words[at] >> 16)
		if (globals.words[at] == (3 << 16 | SpvConstantNull) && globals.words[at + 1] == type)
			return globals.words[at + 2];
	const Id id = NewId();
	Emit(&globals, SpvConstantNull, type, id);
	return id;
}

// A module-scope variable. Private and output ones start as zero: Direct3D's runtime refuses programs that read a
// register before writing it, so the value only matters to be the same on every GPU.
Id Converter::Variable(u32 storage, Id type)
{
	const Id pointer = Type(SpvTypePointer, storage, type);
	Id id;
	if (storage == SpvStoragePrivate)
	{
		const Id zero = Null(type);
		id = NewId();
		Emit(&globals, SpvVariable, pointer, id, storage, zero);
	}
	else
	{
		id = NewId();
		Emit(&globals, SpvVariable, pointer, id, storage);
	}
	if (variableCount == MAX_VARIABLES)
		Fail("too many registers");
	else
		variables[variableCount++] = id;
	return id;
}

// A vertex attribute, a varying, a pixel output or a built-in.
Id Converter::Interface(u32 storage, Id type, u32 decoration, u32 value)
{
	const Id id = Variable(storage, type);
	Emit(&decorations, SpvDecorate, id, decoration, value);
	return id;
}

Id Converter::Resource(Id type, u32 storage, u32 binding)
{
	const Id id = Variable(storage, type);
	Emit(&decorations, SpvDecorate, id, SpvDecorationDescriptorSet, out->stage);
	Emit(&decorations, SpvDecorate, id, SpvDecorationBinding, binding);
	return id;
}

// An array type of its own each time: one in a uniform buffer carries a stride, which a private one must not.
Id Converter::Array(Id element, u32 length)
{
	const Id count = Uint(length);
	const Id id = NewId();
	Emit(&globals, SpvTypeArray, id, element, count);
	return id;
}

Id Converter::VectorType(ValueKind kind, u32 components)
{
	if (kind == VALUE_FLOAT)
		return FloatType(components);
	if (kind == VALUE_BOOL)
		return BoolType(components);
	const Id scalar = IntType();
	return components == 1 ? scalar : Type(SpvTypeVector, scalar, components);
}

// c[index] from b0, or from the instance's copy there.
Id Converter::FloatRegister(Id index)
{
	const bool instanced = !pixel && options.constantCopies > 1;
	if (instanced)
	{
		if (!instanceIndex)
			instanceIndex = Interface(SpvStorageInput, IntType(), SpvDecorationBuiltIn, SpvBuiltInInstanceIndex);
		const Id first = Value(SpvIMul, IntType(), Load(IntType(), instanceIndex), Int((int)options.constantStride));
		index = Value(SpvIAdd, IntType(), first, index);
	}
	if (!floatBlock)
	{
		const Id array = Array(FloatType(4), instanced ? options.constantStride * options.constantCopies : out->floatConstantCount);
		Emit(&decorations, SpvDecorate, array, SpvDecorationArrayStride, 16);
		const Id block = NewId();
		Emit(&globals, SpvTypeStruct, block, array);
		Emit(&decorations, SpvDecorate, block, SpvDecorationBlock);
		Emit(&decorations, SpvMemberDecorate, block, 0, SpvDecorationOffset, 0);
		floatBlock = Resource(block, SpvStorageUniform, 0);
	}
	const Id pointer = Type(SpvTypePointer, SpvStorageUniform, FloatType(4));
	return Load(FloatType(4), Value(SpvAccessChain, pointer, floatBlock, Int(0), index));
}

// A component of i<index>, or, for index 16, the word of booleans (GfxVkSm3IntBlock).
Id Converter::IntRegister(u32 index, u32 component)
{
	if (index < 16 && definedInts >> index & 1)
		return Int((int)intValues[index][component]);
	if (!intBlock)
	{
		const Id array = Array(VectorType(VALUE_INT, 4), 16);
		Emit(&decorations, SpvDecorate, array, SpvDecorationArrayStride, 16);
		const Id unsignedType = UintType();
		const Id block = NewId();
		Emit(&globals, SpvTypeStruct, block, array, unsignedType);
		Emit(&decorations, SpvDecorate, block, SpvDecorationBlock);
		Emit(&decorations, SpvMemberDecorate, block, 0, SpvDecorationOffset, 0);
		Emit(&decorations, SpvMemberDecorate, block, 1, SpvDecorationOffset, 256);
		intBlock = Resource(block, SpvStorageUniform, 1);
	}
	if (index == 16)
	{
		const Id pointer = Type(SpvTypePointer, SpvStorageUniform, UintType());
		return Load(UintType(), Value(SpvAccessChain, pointer, intBlock, Int(1)));
	}
	const Id pointer = Type(SpvTypePointer, SpvStorageUniform, IntType());
	return Load(IntType(), Value(SpvAccessChain, pointer, intBlock, Int(0), Int((int)index), Int((int)component)));
}

// ---- registers ---------------------------------------------------------------------------------------------
Id Converter::Private(Id *variable, Id type)
{
	if (!*variable)
		*variable = Variable(SpvStoragePrivate, type);
	return *variable;
}

// index + a0.<component>, or index + aL
Id Converter::RelativeIndex(const Register *reg)
{
	Id base;
	if (reg->relativeToLoop)
		base = Load(IntType(), Private(&loopRegister, IntType()));
	else
		base = Value(SpvCompositeExtract, IntType(),
			Load(VectorType(VALUE_INT, 4), Private(&address, VectorType(VALUE_INT, 4))), reg->relativeComponent);
	return reg->index ? Value(SpvIAdd, IntType(), base, Int(reg->index)) : base;
}

// Compared unsigned, so a negative index is out of range too.
Id Converter::InRange(Id index, u32 count)
{
	return Value(SpvULessThan, BoolType(1), index, Int((int)count));
}

// The variable that holds a register other than a constant.
Id Converter::RegisterPointer(const Register *reg)
{
	const Id vector = FloatType(4);
	switch (reg->type)
	{
	case REG_TEMP: return Private(&temps[reg->index], vector);
	case REG_INPUT: case REG_OUTPUT:
	{
		const bool input = reg->type == REG_INPUT;
		if (!(input ? relativeInput : relativeOutput))
			return Private(input ? &inputs[reg->index] : &outputs[reg->index], vector);
		const u32 count = input ? 16 : 12;
		Id *array = input ? &inputArray : &outputArray;
		if (!*array)
			*array = Variable(SpvStoragePrivate, Array(vector, count));
		Id index;
		if (reg->relative)
		{
			// Direct3D leaves an index past the registers undefined; it must not reach other memory here
			index = RelativeIndex(reg);
			index = Value(SpvSelect, IntType(), InRange(index, count), index, Int(0));
		}
		else
		{
			index = Int(reg->index);
		}
		return Value(SpvAccessChain, Type(SpvTypePointer, SpvStoragePrivate, vector), *array, index);
	}
	case REG_TEXTURE: return Private(&textures[reg->index], vector);
	case REG_RASTOUT: return Private(&raster[reg->index], vector);
	case REG_ATTROUT: return Private(&attributes[reg->index], vector);
	case REG_COLOROUT: return Private(&colors[reg->index], vector);
	case REG_DEPTHOUT: return Private(&depth, vector);
	case REG_MISC: return Private(&misc[reg->index], vector);
	default:
		Fail("a register that holds no vector");
		return 0;
	}
}

// c#: the program's own def, or b0. Read relatively, a register past c255 is zero (Direct3D's rule for a constant
// that isn't there), and a def'd register is still the def's.
Id Converter::LoadConstant(const Register *reg)
{
	const Id vector = FloatType(4);
	if (!reg->relative)
	{
		if (definedFloats[reg->index / 32] >> (reg->index % 32) & 1)
			return Float4(floatValues[reg->index]);
		return FloatRegister(Int(reg->index));
	}
	const Id index = RelativeIndex(reg);
	const Id inRange = InRange(index, GFXVK_SM3_FLOAT_CONSTANTS);
	Id value = FloatRegister(Value(SpvSelect, IntType(), inRange, index, Int(0)));
	value = Value(SpvSelect, vector, inRange, value, Float(0.0f, 4));
	for (u32 i = 0; i < GFXVK_SM3_FLOAT_CONSTANTS; i++)
	{
		if (!(definedFloats[i / 32] >> (i % 32) & 1))
			continue;
		const Id defined = Float4(floatValues[i]);
		value = Value(SpvSelect, vector, Value(SpvIEqual, BoolType(1), index, Int((int)i)), defined, value);
	}
	return value;
}

Id Converter::LoadRegister(const Register *reg)
{
	return reg->type == REG_CONST ? LoadConstant(reg) : Load(FloatType(4), RegisterPointer(reg));
}

Id Converter::Extract(Id vector, u32 component)
{
	return Value(SpvCompositeExtract, FloatType(1), vector, component);
}

Id Converter::Shuffle(Id vector, const u8 *components, u32 count)
{
	if (count == 1)
		return Extract(vector, components[0]);
	if (count == 2)
		return Value(SpvVectorShuffle, FloatType(2), vector, vector, components[0], components[1]);
	if (count == 3)
		return Value(SpvVectorShuffle, FloatType(3), vector, vector, components[0], components[1], components[2]);
	if (components[0] == 0 && components[1] == 1 && components[2] == 2 && components[3] == 3)
		return vector;
	return Value(SpvVectorShuffle, FloatType(4), vector, vector, components[0], components[1], components[2],
		components[3]);
}

// An operand's value for the components in mask: component i of the instruction reads swizzle[i] of the register.
// The modifiers apply to the swizzled value, the absolute value before the negation.
Id Converter::Source(const Register *reg, u32 mask)
{
	u8 components[4];
	u32 count = 0;
	for (u32 i = 0; i < 4; i++)
		if (mask >> i & 1)
			components[count++] = reg->swizzle[i];
	const Id type = FloatType(count);
	Id value = Shuffle(LoadRegister(reg), components, count);
	if (reg->modifier == SRC_ABS || reg->modifier == SRC_ABSNEG)
		value = Glsl(GlslFAbs, type, value);
	if (reg->modifier == SRC_NEG || reg->modifier == SRC_ABSNEG)
		value = Value(SpvFNegate, type, value);
	return value;
}

// The instruction's predicate for the written components.
Id Converter::PredicateMask(const Instruction *in, u32 mask)
{
	const Id all = Load(BoolType(4), Private(&predicateRegister, BoolType(4)));
	Id parts[4];
	u32 count = 0;
	for (u32 i = 0; i < 4; i++)
		if (mask >> i & 1)
			parts[count++] = Value(SpvCompositeExtract, BoolType(1), all, in->predicate.swizzle[i]);
	Id value = count == 1 ? parts[0]
		: count == 2 ? Value(SpvCompositeConstruct, BoolType(2), parts[0], parts[1])
		: count == 3 ? Value(SpvCompositeConstruct, BoolType(3), parts[0], parts[1], parts[2])
		: Value(SpvCompositeConstruct, BoolType(4), parts[0], parts[1], parts[2], parts[3]);
	return in->predicate.modifier == SRC_NOT ? Value(SpvLogicalNot, BoolType(count), value) : value;
}

// Writes a result (as many components as the mask has) to the destination's masked components: clamped to 0..1 by
// _sat, and left alone where the predicate is false.
void Converter::Write(const Instruction *in, Id value, ValueKind kind)
{
	const u32 mask = in->mask, count = CountBits(mask);
	const Id vector = VectorType(kind, 4), scalar = VectorType(kind, 1);
	if (in->saturate && kind == VALUE_FLOAT)
		value = Saturate(value, count);
	const Id pointer = kind == VALUE_INT ? Private(&address, vector)
		: kind == VALUE_BOOL ? Private(&predicateRegister, vector) : RegisterPointer(&in->destination);
	if (mask == 0xF && !in->predicated)
	{
		Store(pointer, value);
		return;
	}
	const Id old = Load(vector, pointer);
	Id parts[4];
	u32 next = 0;
	const Id predicate = in->predicated ? PredicateMask(in, mask) : 0;
	for (u32 i = 0; i < 4; i++)
	{
		const Id before = Value(SpvCompositeExtract, scalar, old, i);
		if (!(mask >> i & 1))
		{
			parts[i] = before;
			continue;
		}
		parts[i] = count == 1 ? value : Value(SpvCompositeExtract, scalar, value, next);
		if (predicate)
		{
			const Id write = count == 1 ? predicate : Value(SpvCompositeExtract, BoolType(1), predicate, next);
			parts[i] = Value(SpvSelect, scalar, write, parts[i], before);
		}
		next++;
	}
	Store(pointer, Value(SpvCompositeConstruct, vector, parts[0], parts[1], parts[2], parts[3]));
}

// What if, callnz and breakp test: a boolean constant or a component of p0, either possibly negated.
Id Converter::Condition(const Register *reg)
{
	Id value;
	if (reg->type == REG_PREDICATE)
	{
		value = Value(SpvCompositeExtract, BoolType(1),
			Load(BoolType(4), Private(&predicateRegister, BoolType(4))), reg->swizzle[0]);
	}
	else if (definedBools >> reg->index & 1)
	{
		const bool set = boolValues >> reg->index & 1;
		value = Value(SpvINotEqual, BoolType(1), Uint(set), Uint(0));
	}
	else
	{
		const Id bit = Value(SpvBitwiseAnd, UintType(), IntRegister(16, 0), Uint(1u << reg->index));
		value = Value(SpvINotEqual, BoolType(1), bit, Uint(0));
	}
	return reg->modifier == SRC_NOT ? Value(SpvLogicalNot, BoolType(1), value) : value;
}

// ---- arithmetic --------------------------------------------------------------------------------------------
// Whether a * b is the same with and without Direct3D's rule that zero times anything is zero: when one factor is a
// constant that is neither zero nor infinite, or both are the same value but for the sign.
bool Converter::PlainProduct(const Register *a, const Register *b, u32 mask)
{
	if (options.plainMultiply)
		return true;
	const Register *both[2] = {a, b};
	for (const Register *reg : both)
	{
		if (reg->type != REG_CONST || reg->relative || !(definedFloats[reg->index / 32] >> (reg->index % 32) & 1))
			continue;
		bool ordinary = true;
		for (u32 i = 0; i < 4; i++)
		{
			const u32 bits = floatValues[reg->index][reg->swizzle[i]] & 0x7FFFFFFF;
			if (mask >> i & 1)
				ordinary &= bits >= 0x00800000 && bits < 0x7F800000;
		}
		if (ordinary)
			return true;
	}
	if (a->type != b->type || a->index != b->index || a->relative || b->relative)
		return false;
	for (u32 i = 0; i < 4; i++)
		if (mask >> i & 1 && a->swizzle[i] != b->swizzle[i])
			return false;
	return true;
}

// Makes a plain product follow the rule: where one factor is zero, the other becomes zero. (This form, one select per
// factor, is the one drivers recognise and turn into their hardware's own Direct3D 9 multiply.)
void Converter::ZeroRule(Id *a, Id *b, u32 components)
{
	const Id type = FloatType(components), boolean = BoolType(components), zero = Float(0.0f, components);
	const Id first = Value(SpvSelect, type, Value(SpvFOrdEqual, boolean, *b, zero), zero, *a);
	const Id second = Value(SpvSelect, type, Value(SpvFOrdEqual, boolean, *a, zero), zero, *b);
	*a = first;
	*b = second;
}

Id Converter::Multiply(Id a, Id b, u32 components, bool plain)
{
	if (!plain && !options.plainMultiply)
		ZeroRule(&a, &b, components);
	return Value(SpvFMul, FloatType(components), a, b);
}

Id Converter::Dot(Id a, Id b, u32 components, bool plain)
{
	if (!plain && !options.plainMultiply)
		ZeroRule(&a, &b, components);
	return Value(SpvDot, FloatType(1), a, b);
}

// D3DSHADER_COMPARISON. As in IEEE arithmetic, only "not equal" is true of a NaN.
Id Converter::Compare(u32 control, Id a, Id b, u32 components)
{
	static const u16 opcodes[7] = {0, SpvFOrdGreaterThan, SpvFOrdEqual, SpvFOrdGreaterThanEqual, SpvFOrdLessThan,
		SpvFUnordNotEqual, SpvFOrdLessThanEqual};
	return Value(opcodes[control], BoolType(components), a, b);
}

// Direct3D 9 documents 1 / 0 as the largest float, not infinity: so x * rcp(0) stays finite, and 0 * rcp(0) is 0.
Id Converter::Reciprocal(Id x)
{
	const Id type = FloatType(1);
	const Id isZero = Value(SpvFOrdEqual, BoolType(1), x, Float(0.0f));
	return Value(SpvSelect, type, isZero, FloatBits(FLOAT_MAX_BITS), Value(SpvFDiv, type, Float(1.0f), x));
}

// 1 / sqrt(|x|), the largest float for 0.
Id Converter::ReciprocalSquareRoot(Id x)
{
	const Id type = FloatType(1);
	const Id magnitude = Glsl(GlslFAbs, type, x);
	const Id isZero = Value(SpvFOrdEqual, BoolType(1), magnitude, Float(0.0f));
	return Value(SpvSelect, type, isZero, FloatBits(FLOAT_MAX_BITS), Glsl(GlslInverseSqrt, type, magnitude));
}

// log2(|x|), the lowest float for 0.
Id Converter::Logarithm(Id x)
{
	const Id type = FloatType(1);
	const Id magnitude = Glsl(GlslFAbs, type, x);
	const Id isZero = Value(SpvFOrdEqual, BoolType(1), magnitude, Float(0.0f));
	return Value(SpvSelect, type, isZero, FloatBits(FLOAT_MAX_BITS | 0x80000000), Glsl(GlslLog2, type, magnitude));
}

Id Converter::Splat(Id scalar, u32 components)
{
	const Id type = FloatType(components);
	return components == 1 ? scalar : components == 2 ? Value(SpvCompositeConstruct, type, scalar, scalar)
		: components == 3 ? Value(SpvCompositeConstruct, type, scalar, scalar, scalar)
		: Value(SpvCompositeConstruct, type, scalar, scalar, scalar, scalar);
}

// NClamp: a NaN becomes 0, as Direct3D's _sat makes it.
Id Converter::Saturate(Id value, u32 components)
{
	return Glsl(GlslNClamp, FloatType(components), value, Float(0.0f, components), Float(1.0f, components));
}

// Of four scalars, those in mask, as one value.
Id Converter::Pick(const Id *parts, u32 mask)
{
	Id picked[4];
	u32 count = 0;
	for (u32 i = 0; i < 4; i++)
		if (mask >> i & 1)
			picked[count++] = parts[i];
	const Id type = FloatType(count);
	return count == 1 ? picked[0] : count == 2 ? Value(SpvCompositeConstruct, type, picked[0], picked[1])
		: count == 3 ? Value(SpvCompositeConstruct, type, picked[0], picked[1], picked[2])
		: Value(SpvCompositeConstruct, type, picked[0], picked[1], picked[2], picked[3]);
}

// lit: x is N.L, y N.H, w the exponent, held within +-127.9961 by comparisons, as documented. The result is 1, max(x, 0), the specular power (only
// where both dot products are positive) and 1.
Id Converter::ConvertLit(const Instruction *in)
{
	const Id type = FloatType(1), boolean = BoolType(1), zero = Float(0.0f), one = Float(1.0f);
	const Id source = Source(&in->source[0], 0xF);
	const Id x = Extract(source, 0), y = Extract(source, 1);
	const Id least = Float(-127.9961f), most = Float(127.9961f);
	Id exponent = Extract(source, 3);
	exponent = Value(SpvSelect, type, Value(SpvFOrdLessThan, boolean, exponent, least), least, exponent);
	exponent = Value(SpvSelect, type, Value(SpvFOrdGreaterThan, boolean, exponent, most), most, exponent);
	const Id diffuse = Value(SpvFOrdGreaterThan, boolean, x, zero);
	const Id specular = Value(SpvLogicalAnd, boolean, diffuse, Value(SpvFOrdGreaterThan, boolean, y, zero));
	const Id power = Glsl(GlslExp2, type, Multiply(Logarithm(y), exponent, 1, false));
	const Id parts[4] = {one, Value(SpvSelect, type, diffuse, x, zero), Value(SpvSelect, type, specular, power, zero),
		one};
	return Pick(parts, in->mask);
}

// m4x4 and the rest: component n is the dot product with the n-th register from the second operand's.
Id Converter::ConvertMatrix(const Instruction *in)
{
	const u32 mask = in->opcode == OP_M4X4 || in->opcode == OP_M4X3 ? 0xF : 7;
	const Id vector = Source(&in->source[0], mask);
	Id parts[4] = {};
	for (u32 row = 0; row < 4; row++)
	{
		if (!(in->mask >> row & 1))
			continue;
		Register matrix = in->source[1];
		matrix.index = (u16)(matrix.index + row);
		parts[row] = Dot(vector, Source(&matrix, mask), CountBits(mask), false);
	}
	return Pick(parts, in->mask);
}

void Converter::ConvertArithmetic(const Instruction *in)
{
	const Register *s = in->source;
	const u32 mask = in->mask, count = CountBits(mask);
	const Id type = FloatType(count), boolean = BoolType(count);
	Id value = 0;
	switch (in->opcode)
	{
	case OP_MOV:
		value = Source(&s[0], mask);
		break;
	case OP_ADD:
		value = Source(&s[0], mask);
		value = Value(SpvFAdd, type, value, Source(&s[1], mask));
		break;
	case OP_SUB:
		value = Source(&s[0], mask);
		value = Value(SpvFSub, type, value, Source(&s[1], mask));
		break;
	case OP_MUL: case OP_MAD:
		value = Source(&s[0], mask);
		value = Multiply(value, Source(&s[1], mask), count, PlainProduct(&s[0], &s[1], mask));
		if (in->opcode == OP_MAD)
			value = Value(SpvFAdd, type, value, Source(&s[2], mask));
		break;
	case OP_RCP:
		value = Splat(Reciprocal(Scalar(&s[0])), count);
		break;
	case OP_RSQ:
		value = Splat(ReciprocalSquareRoot(Scalar(&s[0])), count);
		break;
	case OP_DP3: case OP_DP4:
	{
		const u32 terms = in->opcode == OP_DP3 ? 7 : 0xF;
		value = Source(&s[0], terms);
		value = Dot(value, Source(&s[1], terms), CountBits(terms), PlainProduct(&s[0], &s[1], terms));
		value = Splat(value, count);
		break;
	}
	case OP_DP2ADD:
		value = Source(&s[0], 3);
		value = Dot(value, Source(&s[1], 3), 2, PlainProduct(&s[0], &s[1], 3));
		value = Splat(Value(SpvFAdd, FloatType(1), value, Scalar(&s[2])), count);
		break;
	// min and max as documented, with a comparison: which operand a NaN gives is then defined
	case OP_MIN: case OP_MAX:
	{
		const Id a = Source(&s[0], mask), b = Source(&s[1], mask);
		const Id first = Value(in->opcode == OP_MIN ? SpvFOrdLessThan : SpvFOrdGreaterThanEqual, boolean, a, b);
		value = Value(SpvSelect, type, first, a, b);
		break;
	}
	case OP_SLT: case OP_SGE:
	{
		const Id a = Source(&s[0], mask), b = Source(&s[1], mask);
		const Id test = Value(in->opcode == OP_SLT ? SpvFOrdLessThan : SpvFOrdGreaterThanEqual, boolean, a, b);
		value = Value(SpvSelect, type, test, Float(1.0f, count), Float(0.0f, count));
		break;
	}
	case OP_EXP: case OP_EXPP:
		value = Splat(Glsl(GlslExp2, FloatType(1), Scalar(&s[0])), count);
		break;
	case OP_LOG: case OP_LOGP:
		value = Splat(Logarithm(Scalar(&s[0])), count);
		break;
	case OP_POW:
	{
		// 2 ^ (y * log2 |x|), what the hardware's expansion computes: with the rules above, 0 ^ 0 is 1. (SPIR-V's
		// Pow leaves a zero base with a zero exponent undefined.)
		const Id logarithm = Logarithm(Scalar(&s[0]));
		value = Splat(Glsl(GlslExp2, FloatType(1), Multiply(Scalar(&s[1]), logarithm, 1, false)), count);
		break;
	}
	case OP_LIT:
		value = ConvertLit(in);
		break;
	case OP_DST:
	{
		const Id a = Source(&s[0], 0xF), b = Source(&s[1], 0xF);
		const Id parts[4] = {Float(1.0f), Multiply(Extract(a, 1), Extract(b, 1), 1, false), Extract(a, 2),
			Extract(b, 3)};
		value = Pick(parts, mask);
		break;
	}
	case OP_LRP:
	{
		// a * (b - c) + c
		const Id a = Source(&s[0], mask), b = Source(&s[1], mask), c = Source(&s[2], mask);
		value = Value(SpvFAdd, type, Multiply(a, Value(SpvFSub, type, b, c), count, false), c);
		break;
	}
	case OP_FRC:
		value = Source(&s[0], mask);
		value = Value(SpvFSub, type, value, Glsl(GlslFloor, type, value));
		break;
	case OP_M4X4: case OP_M4X3: case OP_M3X4: case OP_M3X3: case OP_M3X2:
		value = ConvertMatrix(in);
		break;
	case OP_CRS:
	{
		static const u8 yzx[3] = {1, 2, 0}, zxy[3] = {2, 0, 1};
		const Id a = Source(&s[0], 0xF), b = Source(&s[1], 0xF), three = FloatType(3);
		const Id left = Multiply(Shuffle(a, yzx, 3), Shuffle(b, zxy, 3), 3, false);
		const Id right = Multiply(Shuffle(a, zxy, 3), Shuffle(b, yzx, 3), 3, false);
		const Id cross = Value(SpvFSub, three, left, right);
		const Id parts[4] = {Extract(cross, 0), Extract(cross, 1), Extract(cross, 2), 0};
		value = Pick(parts, mask);
		break;
	}
	case OP_SGN:  // its other two operands are scratch registers its expansion used
	{
		const Id x = Source(&s[0], mask), zero = Float(0.0f, count);
		const Id positive = Value(SpvSelect, type, Value(SpvFOrdEqual, boolean, x, zero), zero, Float(1.0f, count));
		value = Value(SpvSelect, type, Value(SpvFOrdLessThan, boolean, x, zero), Float(-1.0f, count), positive);
		break;
	}
	case OP_ABS:
		value = Glsl(GlslFAbs, type, Source(&s[0], mask));
		break;
	case OP_NRM:
	{
		// all written components (w too) by 1 / sqrt(x*x + y*y + z*z); the zero vector stays zero
		const Id xyz = Source(&s[0], 7);
		const Id scale = ReciprocalSquareRoot(Dot(xyz, xyz, 3, true));
		value = Multiply(Source(&s[0], mask), Splat(scale, count), count, false);
		break;
	}
	case OP_SINCOS:  // x the cosine, y the sine
	{
		const Id angle = Scalar(&s[0]);
		const Id parts[4] = {mask & 1 ? Glsl(GlslCos, FloatType(1), angle) : 0,
			mask & 2 ? Glsl(GlslSin, FloatType(1), angle) : 0, 0, 0};
		value = Pick(parts, mask);
		break;
	}
	case OP_CMP:  // a >= 0 ? b : c, for each component
	{
		const Id a = Source(&s[0], mask), b = Source(&s[1], mask), c = Source(&s[2], mask);
		value = Value(SpvSelect, type, Value(SpvFOrdGreaterThanEqual, boolean, a, Float(0.0f, count)), b, c);
		break;
	}
	case OP_DSX:
		value = Value(SpvDPdx, type, Source(&s[0], mask));
		break;
	case OP_DSY:  // y grows downwards in both APIs' pixel coordinates; the flipped viewport doesn't change them
		value = Value(SpvDPdy, type, Source(&s[0], mask));
		break;
	case OP_MOVA:
	{
		// to the nearest integer. Limited to what an index can use: converting a huge float is undefined in SPIR-V
		const Id limited = Glsl(GlslNClamp, type, Source(&s[0], mask), Float(-32768.0f, count), Float(32767.0f, count));
		Write(in, Value(SpvConvertFToS, VectorType(VALUE_INT, count), Glsl(GlslRoundEven, type, limited)), VALUE_INT);
		return;
	}
	case OP_SETP:
	{
		const Id a = Source(&s[0], mask), b = Source(&s[1], mask);
		Write(in, Compare(in->control, a, b, count), VALUE_BOOL);
		return;
	}
	default:
		Fail("an opcode without a conversion");
		return;
	}
	Write(in, value);
}

// ---- textures ----------------------------------------------------------------------------------------------
// One sample of s<slot> by the image operand given (0: the pixel quad's own level of detail). With a reference it is a
// depth comparison, and its one result fills the vector.
Id Converter::Sample(u32 slot, Id coordinate, Id reference, u32 operand, Id value, Id value2)
{
	const bool compare = reference != 0;
	const u32 dim = out->samplerTypes[slot] == VK_IMAGE_VIEW_TYPE_2D ? SpvDim2D
		: out->samplerTypes[slot] == VK_IMAGE_VIEW_TYPE_CUBE ? SpvDimCube : SpvDim3D;
	// the comparison has a binding of its own: Vulkan's rules for what may be bound to an image differ for the two
	const Id image = Type(SpvTypeImage, FloatType(1), dim, compare, 0, 0, 1, 0);
	const Id samplerType = Type(SpvTypeSampler);
	Id *variable = compare ? &shadowVariable[slot] : &imageVariable[slot];
	if (!*variable)
		*variable = Resource(image, SpvStorageUniformConstant,
			(compare ? GFXVK_BINDING_DEPTH : GFXVK_BINDING_RESOURCE) + slot);
	if (!samplerVariable[slot])
		samplerVariable[slot] = Resource(samplerType, SpvStorageUniformConstant, GFXVK_BINDING_SAMPLER + slot);
	const Id combined = Value(SpvSampledImageOp, Type(SpvTypeSampledImage, image), Load(image, *variable),
		Load(samplerType, samplerVariable[slot]));
	const bool implicit = operand == 0 || operand == SpvImageBias;
	const u32 opcode = compare ? (implicit ? SpvImageSampleDrefImplicitLod : SpvImageSampleDrefExplicitLod)
		: implicit ? SpvImageSampleImplicitLod : SpvImageSampleExplicitLod;
	const Id type = FloatType(compare ? 1 : 4);
	const Id id = NewId();
	const u32 operands = operand == 0 ? 0 : operand == SpvImageGrad ? 3 : 2;
	Append(&code, (5 + compare + operands) << 16 | opcode);
	Append(&code, type);
	Append(&code, id);
	Append(&code, combined);
	Append(&code, coordinate);
	if (compare)
		Append(&code, reference);
	if (operands)
	{
		Append(&code, operand);
		Append(&code, value);
	}
	if (operands == 3)
		Append(&code, value2);
	return compare ? Splat(id, 4) : id;
}

// texld (plain, projected: divided by w first, biased: level of detail plus w), texldl (level w), texldd (the
// gradients given). The sampler operand's swizzle rearranges the result.
void Converter::ConvertTexture(const Instruction *in)
{
	const u32 slot = in->source[1].index;
	const bool flat = out->samplerTypes[slot] == VK_IMAGE_VIEW_TYPE_2D;
	const u32 dimensions = flat ? 2 : 3;
	static const u8 identity[4] = {0, 1, 2, 3};
	Id coordinates = Source(&in->source[0], 0xF);
	u32 operand = 0;
	Id value = 0, value2 = 0;
	if (in->opcode == OP_TEXLDL)
	{
		operand = SpvImageLod;
		value = Extract(coordinates, 3);
	}
	else if (in->opcode == OP_TEXLDD)
	{
		operand = SpvImageGrad;
		value = Source(&in->source[2], (1u << dimensions) - 1);
		value2 = Source(&in->source[3], (1u << dimensions) - 1);
	}
	else if (in->control == 1)  // D3DSI_TEXLD_PROJECT
	{
		coordinates = Value(SpvFDiv, FloatType(4), coordinates, Splat(Extract(coordinates, 3), 4));
	}
	else if (in->control == 2)  // D3DSI_TEXLD_BIAS
	{
		operand = SpvImageBias;
		value = Extract(coordinates, 3);
	}
	const Id location = Shuffle(coordinates, identity, dimensions);
	Id result;
	if (out->depthSamplers >> slot & 1)
	{
		// Direct3D 9 has no comparison sampler: sampling a texture of a depth format compares its depth with the
		// coordinate's z, and the shader is the same either way. The device says which samplers have one.
		const Id bit = Value(SpvBitwiseAnd, UintType(), depthTextures, Uint(1u << slot));
		const Id isDepth = Value(SpvINotEqual, BoolType(1), bit, Uint(0));
		const Id compared = NewId(), plain = NewId(), merge = NewId();
		Emit(&code, SpvSelectionMerge, merge, 0);
		Emit(&code, SpvBranchConditional, isDepth, compared, plain);
		Label(compared);
		// the reference is clamped as a fixed-point depth texture's would be, whatever format holds the depth here
		const Id shadow = Sample(slot, location, Saturate(Extract(coordinates, 2), 1), operand, value, value2);
		Branch(merge);
		Label(plain);
		const Id color = Sample(slot, location, 0, operand, value, value2);
		Branch(merge);
		Label(merge);
		result = Value(SpvPhi, FloatType(4), shadow, compared, color, plain);
	}
	else
	{
		result = Sample(slot, location, 0, operand, value, value2);
	}
	u8 components[4];
	u32 count = 0;
	for (u32 i = 0; i < 4; i++)
		if (in->mask >> i & 1)
			components[count++] = in->source[1].swizzle[i];
	Write(in, Shuffle(result, components, count));
}

// Discards the pixel where the condition holds. Direct3D runs the rest of the program for the pixel's neighbours,
// which may need it for their gradients: a demotion, not a kill.
void Converter::Demote(Id condition)
{
	const Id kill = NewId(), next = NewId();
	Emit(&code, SpvSelectionMerge, next, 0);
	Emit(&code, SpvBranchConditional, condition, kill, next);
	Label(kill);
	Emit(&code, SpvDemoteToHelperInvocation);
	Branch(next);
	Label(next);
}

// texkill: where any of the register's named components is below zero. (Only shader model 1 looks at just the first
// three.)
void Converter::ConvertKill(const Instruction *in)
{
	const u32 count = CountBits(in->mask);
	const Id boolean = BoolType(count);
	Id below = Value(SpvFOrdLessThan, boolean, Source(&in->destination, in->mask), Float(0.0f, count));
	if (in->predicated)
		below = Value(SpvLogicalAnd, boolean, below, PredicateMask(in, in->mask));
	Demote(count == 1 ? below : Value(SpvAny, BoolType(1), below));
}

// ---- flow control ------------------------------------------------------------------------------------------
void Converter::BeginFunction(Id function)
{
	const Id nothing = Type(SpvTypeVoid);
	Emit(&code, SpvFunction, nothing, function, 0, Type(SpvTypeFunction, nothing));
	Label(NewId());
}

void Converter::BeginIf(Id condition)
{
	Flow *f = &flow[flowDepth++];
	f->kind = FLOW_IF;
	f->merge = NewId();
	f->elseLabel = NewId();
	const Id then = NewId();
	Emit(&code, SpvSelectionMerge, f->merge, 0);
	Emit(&code, SpvBranchConditional, condition, then, f->elseLabel);
	Label(then);
}

// loop aL, i#: i#.x times, aL from i#.y in steps of i#.z. rep i#: i#.x times. The count is limited to the 255
// Direct3D allows, so no constant can hang the GPU.
void Converter::BeginLoop(const Instruction *in)
{
	const bool loop = in->opcode == OP_LOOP;
	const u32 constant = in->source[loop ? 1 : 0].index;
	Flow *f = &flow[flowDepth++];
	f->kind = loop ? FLOW_LOOP : FLOW_REP;
	f->merge = NewId();
	f->header = NewId();
	f->continueLabel = NewId();
	f->counter = Variable(SpvStoragePrivate, IntType());
	const Id wanted = IntRegister(constant, 0);
	const Id count = Value(SpvSelect, IntType(), Value(SpvSLessThan, BoolType(1), wanted, Int(255)), wanted, Int(255));
	if (loop)
	{
		const Id variable = Private(&loopRegister, IntType());
		f->outerLoopRegister = Load(IntType(), variable);
		f->step = IntRegister(constant, 2);
		Store(variable, IntRegister(constant, 1));
	}
	Store(f->counter, Int(0));
	const Id test = NewId(), body = NewId();
	Branch(f->header);
	Label(f->header);
	Emit(&code, SpvLoopMerge, f->merge, f->continueLabel, 0);
	Branch(test);
	Label(test);
	const Id more = Value(SpvSLessThan, BoolType(1), Load(IntType(), f->counter), count);
	Emit(&code, SpvBranchConditional, more, body, f->merge);
	Label(body);
}

void Converter::EndLoop()
{
	Flow *f = &flow[--flowDepth];
	Branch(f->continueLabel);
	Label(f->continueLabel);
	Store(f->counter, Value(SpvIAdd, IntType(), Load(IntType(), f->counter), Int(1)));
	if (f->kind == FLOW_LOOP)
		Store(loopRegister, Value(SpvIAdd, IntType(), Load(IntType(), loopRegister), f->step));
	Branch(f->header);
	Label(f->merge);
	if (f->kind == FLOW_LOOP)
		Store(loopRegister, f->outerLoopRegister);  // the enclosing loop's aL is current again
}

// Leaves the innermost loop, where the condition holds or (0) always.
void Converter::Break(Id condition)
{
	u32 i = flowDepth - 1;
	while (flow[i].kind != FLOW_LOOP && flow[i].kind != FLOW_REP)
		i--;
	const Id next = NewId();
	if (condition)
	{
		const Id leave = NewId();
		Emit(&code, SpvSelectionMerge, next, 0);
		Emit(&code, SpvBranchConditional, condition, leave, next);
		Label(leave);
	}
	Branch(flow[i].merge);
	Label(next);  // after an unconditional break: a block nothing reaches, for whatever follows
}

void Converter::ConvertFlow(const Instruction *in)
{
	const Register *s = in->source;
	switch (in->opcode)
	{
	case OP_IF:
		BeginIf(Condition(&s[0]));
		break;
	case OP_IFC: case OP_BREAKC:
	{
		const Id a = Scalar(&s[0]);
		const Id condition = Compare(in->control, a, Scalar(&s[1]), 1);
		if (in->opcode == OP_IFC)
			BeginIf(condition);
		else
			Break(condition);
		break;
	}
	case OP_ELSE:
	{
		Flow *f = &flow[flowDepth - 1];
		f->kind = FLOW_ELSE;
		Branch(f->merge);
		Label(f->elseLabel);
		break;
	}
	case OP_ENDIF:
	{
		const Flow *f = &flow[--flowDepth];
		Branch(f->merge);
		if (f->kind == FLOW_IF)  // no else: it is empty
		{
			Label(f->elseLabel);
			Branch(f->merge);
		}
		Label(f->merge);
		break;
	}
	case OP_LOOP: case OP_REP:
		BeginLoop(in);
		break;
	case OP_ENDLOOP: case OP_ENDREP:
		EndLoop();
		break;
	case OP_BREAK:
		Break(0);
		break;
	case OP_BREAKP:
		Break(Condition(&s[0]));
		break;
	case OP_CALL: case OP_CALLNZ:
	{
		if (in->opcode == OP_CALLNZ)
			BeginIf(Condition(&s[1]));
		Id *function = &functions[s[0].index];
		if (!*function)
			*function = NewId();
		Value(SpvFunctionCall, Type(SpvTypeVoid), *function);
		if (in->opcode == OP_CALLNZ)
		{
			Instruction end = {};
			end.opcode = OP_ENDIF;
			ConvertFlow(&end);
		}
		break;
	}
	case OP_LABEL:
	{
		Id *function = &functions[s[0].index];
		if (!*function)
			*function = NewId();
		BeginFunction(*function);
		afterReturn = false;
		break;
	}
	case OP_RET:
		// the first ends the main program, the others their subroutines
		if (!functionCount++)
		{
			if (pixel)
				FinishPixel();
			else
				FinishVertex();
		}
		Emit(&code, SpvReturn);
		Emit(&code, SpvFunctionEnd);
		afterReturn = true;
		break;
	default:
		break;
	}
}

// ---- inputs and outputs ------------------------------------------------------------------------------------
// Fills v# (and t#, vPos, vFace) from the stage's inputs, at the start of the program.
void Converter::LoadInputs()
{
	const Id vector = FloatType(4), scalar = FloatType(1);
	for (u32 i = 0; i < pieceCount; i++)
	{
		Piece *p = &pieces[i];
		if (p->type != REG_INPUT && !(pixel && p->type == REG_TEXTURE))
			continue;
		for (u32 j = 0; j < i && !p->variable; j++)  // two registers may read parts of one semantic
			if (pieces[j].variable && pieces[j].semantic.location == p->semantic.location)
				p->variable = pieces[j].variable;
		if (!p->variable)
		{
			p->variable = Interface(SpvStorageInput, vector, SpvDecorationLocation, p->semantic.location);
			if (p->centroid && pixel)
				Emit(&decorations, SpvDecorate, p->variable, SpvDecorationCentroid);
		}
		// A semantic's components keep their places: x of the vertex shader's output is x here, wherever else the
		// registers put them. What a register's declarations leave out reads as zero.
		Register reg = {};
		reg.type = p->type;
		reg.index = p->reg;
		const Id pointer = RegisterPointer(&reg);
		if (p->semantic.mask == 0xF)
		{
			Store(pointer, Load(vector, p->variable));
			continue;
		}
		const Id value = Load(vector, p->variable), old = Load(vector, pointer);
		u32 parts[4];
		for (u32 c = 0; c < 4; c++)
			parts[c] = p->semantic.mask >> c & 1 ? 4 + c : c;
		Store(pointer, Value(SpvVectorShuffle, vector, old, value, parts[0], parts[1], parts[2], parts[3]));
	}
	if (out->readsPosition)
	{
		// vPos counts whole pixels; Vulkan's gl_FragCoord is at their centres, half a pixel further. Only x and y exist.
		const Id coordinate = Load(vector, Interface(SpvStorageInput, vector, SpvDecorationBuiltIn, SpvBuiltInFragCoord));
		const Id half = Float(0.5f), zero = Float(0.0f);
		const Id x = Value(SpvFSub, scalar, Extract(coordinate, 0), half);
		const Id y = Value(SpvFSub, scalar, Extract(coordinate, 1), half);
		Store(Private(&misc[0], vector), Value(SpvCompositeConstruct, vector, x, y, zero, zero));
	}
	if (out->readsFace)
	{
		// vFace: positive for a triangle facing the viewer, clockwise in Direct3D 9; its size isn't defined. The
		// rasterizer state must keep clockwise as the front (GfxVkRasterizerState::frontCounterClockwise false).
		const Id front = Load(BoolType(1), Interface(SpvStorageInput, BoolType(1), SpvDecorationBuiltIn,
			SpvBuiltInFrontFacing));
		Store(Private(&misc[1], vector), Splat(Value(SpvSelect, scalar, front, Float(1.0f), Float(-1.0f)), 4));
	}
}

// Copies the output registers to the stage's outputs, at the end of the program.
void Converter::FinishVertex()
{
	const Id vector = FloatType(4), scalar = FloatType(1);
	const Id zero = Float(0.0f);
	Id positionParts[4] = {zero, zero, zero, zero};
	Id parts[GFXVK_SM3_VARYINGS][4];
	for (u32 i = 0; i < GFXVK_SM3_VARYINGS; i++)
		for (u32 c = 0; c < 4; c++)
			parts[i][c] = zero;
	for (u32 i = 0; i < pieceCount; i++)
	{
		const Piece *p = &pieces[i];
		if (p->type == REG_INPUT)
			continue;
		Register reg = {};
		reg.type = p->type;
		reg.index = p->reg;
		Id value = Load(vector, RegisterPointer(&reg));
		if (p->saturate)
			value = Saturate(value, 4);  // the colours of shader models 1 and 2 are clamped to 0..1
		if (p->semantic.usage == USAGE_PSIZE && !p->semantic.usageIndex)
		{
			u32 component = 0;
			while (!(p->semantic.mask >> component & 1))
				component++;
			const Id size = Interface(SpvStorageOutput, scalar, SpvDecorationBuiltIn, SpvBuiltInPointSize);
			Store(size, Extract(value, component));
			continue;
		}
		Id *target = p->semantic.location == 0xFF ? positionParts : parts[p->semantic.location];
		for (u32 c = 0; c < 4; c++)
			if (p->semantic.mask >> c & 1)
				target[c] = Extract(value, c);
	}
	// Invariant: two shaders that compute the position the same way give the same depth, which a later pass that
	// tests for equal depth needs and Direct3D 9 drivers gave.
	const Id position = Interface(SpvStorageOutput, vector, SpvDecorationBuiltIn, SpvBuiltInPosition);
	Emit(&decorations, SpvDecorate, position, SpvDecorationInvariant);
	Store(position, Value(SpvCompositeConstruct, vector, positionParts[0], positionParts[1], positionParts[2],
		positionParts[3]));
	// Every varying is written, used or not: a pixel shader may read one this program doesn't have (Direct3D 9 lets
	// it), and Vulkan requires the vertex shader to have it. The driver drops those the pixel shader doesn't read.
	for (u32 i = 0; i < GFXVK_SM3_VARYINGS; i++)
	{
		const Id variable = Interface(SpvStorageOutput, vector, SpvDecorationLocation, i);
		Store(variable, Value(SpvCompositeConstruct, vector, parts[i][0], parts[i][1], parts[i][2], parts[i][3]));
	}
}

void Converter::FinishPixel()
{
	const Id vector = FloatType(4), scalar = FloatType(1), boolean = BoolType(1);
	const Id uintType = UintType(), noBits = Uint(0);
	if (out->colorOutputs & 1)
	{
		// The alpha test, on oC0 as written, before any sRGB conversion; a failing pixel writes nothing, depth
		// included. Direct3D compares the 8-bit reference with alpha at the target's precision, so alpha is rounded to
		// ALPHA_MAX steps first (0: a float target, compared as it is).
		const Id func = SpecConstant(GFXVK_SM3_SPEC_ALPHA_FUNC, VK_COMPARE_OP_ALWAYS);
		const Id ref = SpecConstant(GFXVK_SM3_SPEC_ALPHA_REF, 0);
		const Id max = SpecConstant(GFXVK_SM3_SPEC_ALPHA_MAX, 255);
		const Id test = NewId(), next = NewId();
		const Id enabled = Value(SpvINotEqual, boolean, func, Uint(VK_COMPARE_OP_ALWAYS));
		Emit(&code, SpvSelectionMerge, next, 0);
		Emit(&code, SpvBranchConditional, enabled, test, next);
		Label(test);
		const Id alpha = Extract(Load(vector, Private(&colors[0], vector)), 3);
		const Id exact = Value(SpvIEqual, boolean, max, noBits);
		const Id steps = Value(SpvConvertUToF, scalar, max);
		const Id rounded = Glsl(GlslRoundEven, scalar, Value(SpvFMul, scalar, Saturate(alpha, 1), steps));
		const Id value = Value(SpvSelect, scalar, exact, alpha, rounded);
		const Id reference = Value(SpvConvertUToF, scalar, ref);
		// ref * max / 255: whole for 8 bits
		const Id scaled = Value(SpvFDiv, scalar, Value(SpvFMul, scalar, reference,
			Value(SpvSelect, scalar, exact, Float(1.0f), steps)), Float(255.0f));
		// VkCompareOp's three bits are "passes when less, equal, greater", as are D3DCMPFUNC's after subtracting one
		const Id greater = Value(SpvSelect, uintType, Value(SpvFOrdGreaterThan, boolean, value, scaled), Uint(4), noBits);
		const Id equal = Value(SpvSelect, uintType, Value(SpvFOrdEqual, boolean, value, scaled), Uint(2), greater);
		const Id relation = Value(SpvSelect, uintType, Value(SpvFOrdLessThan, boolean, value, scaled), Uint(1), equal);
		const Id passes = Value(SpvBitwiseAnd, uintType, func, relation);
		Demote(Value(SpvIEqual, boolean, passes, noBits));
		Branch(next);
		Label(next);
	}
	Id encode = 0;
	if (out->colorOutputs)
		encode = Value(SpvINotEqual, boolean, SpecConstant(GFXVK_SM3_SPEC_SRGB_WRITE, 0), noBits);
	for (u32 i = 0; i < 4; i++)
	{
		if (!(out->colorOutputs >> i & 1))
			continue;
		const Id color = Load(vector, Private(&colors[i], vector));
		const Id write = NewId(), next = NewId(), before = NewId();
		Branch(before);  // a block with a known label, for the phi
		Label(before);
		Emit(&code, SpvSelectionMerge, next, 0);
		Emit(&code, SpvBranchConditional, encode, write, next);
		Label(write);
		// D3DRS_SRGBWRITEENABLE for a target whose format has no sRGB form in Vulkan: the sRGB curve on r, g and b
		const Id linear = Saturate(color, 4);
		const Id small = Value(SpvFMul, vector, linear, Float(12.92f, 4));
		const Id curve = Glsl(GlslPow, vector, linear, Float(1.0f / 2.4f, 4));
		const Id large = Value(SpvFSub, vector, Value(SpvFMul, vector, curve, Float(1.055f, 4)), Float(0.055f, 4));
		const Id low = Value(SpvFOrdLessThanEqual, BoolType(4), linear, Float(0.0031308f, 4));
		const Id encoded = Value(SpvSelect, vector, low, small, large);
		const Id withAlpha = Value(SpvVectorShuffle, vector, encoded, color, 0, 1, 2, 7);
		Branch(next);
		Label(next);
		const Id result = Value(SpvPhi, vector, color, before, withAlpha, write);
		Store(Interface(SpvStorageOutput, vector, SpvDecorationLocation, i), result);
	}
	// GfxVkPixelVariant::wide: oC0 once more at location 1, not cut at 1, for a target's second image (gfx_wide.h). NaN is 0
	// there as in 8 bits, and what is out of all proportion is held where sums of it stay finite.
	if (out->colorOutputs == 1 && options.wideOutput)
	{
		const Id color = Load(vector, Private(&colors[0], vector));
		const Id mode = SpecConstant(GFXVK_SM3_SPEC_WIDE, 0), asked = Value(SpvINotEqual, boolean, mode, noBits);
		const Id wanted = NewId(), none = NewId();
		const Id before = NewId();
		Branch(before);
		Label(before);
		Emit(&code, SpvSelectionMerge, none, 0);
		Emit(&code, SpvBranchConditional, asked, wanted, none);
		Label(wanted);
		const Id linear = Glsl(GlslNMin, vector, Glsl(GlslNMax, vector, color, Float(0.0f, 4)), Float(64.0f, 4));
		const Id small = Value(SpvFMul, vector, linear, Float(12.92f, 4));
		const Id curve = Glsl(GlslPow, vector, linear, Float(1.0f / 2.4f, 4));
		const Id large = Value(SpvFSub, vector, Value(SpvFMul, vector, curve, Float(1.055f, 4)), Float(0.055f, 4));
		const Id low = Value(SpvFOrdLessThanEqual, BoolType(4), linear, Float(0.0031308f, 4));
		const Id encoded = Value(SpvSelect, vector, low, small, large);
		const Id srgb = Value(SpvIEqual, boolean, mode, Uint(2));
		const Id four = Value(SpvCompositeConstruct, BoolType(4), srgb, srgb, srgb, srgb);
		const Id chosen = Value(SpvSelect, vector, four, encoded, linear);
		const Id withAlpha = Value(SpvVectorShuffle, vector, chosen, Saturate(color, 4), 0, 1, 2, 7);
		Branch(none);
		Label(none);
		Store(Interface(SpvStorageOutput, vector, SpvDecorationLocation, 1),
			Value(SpvPhi, vector, color, before, withAlpha, wanted));
	}
	if (out->writesDepth)
	{
		const Id value = Extract(Load(vector, Private(&depth, vector)), 0);
		Store(Interface(SpvStorageOutput, scalar, SpvDecorationBuiltIn, SpvBuiltInFragDepth), Saturate(value, 1));
	}
}

// ---- the module --------------------------------------------------------------------------------------------
bool Converter::Generate()
{
	nextId = 1;
	glsl = NewId();
	const Id mainFunction = NewId();
	functionCount = 0;
	afterReturn = false;
	flowDepth = 0;
	if (out->depthSamplers)
		depthTextures = SpecConstant(GFXVK_SM3_SPEC_DEPTH_TEXTURES, 0);
	BeginFunction(mainFunction);
	LoadInputs();
	for (position = 1; tokens[position] != OP_END && !failed;)
	{
		const u32 token = tokens[position];
		if ((token & 0xFFFF) == OP_COMMENT)
		{
			position += 1 + (token >> 16 & 0x7FFF);
			continue;
		}
		Instruction in;
		if (!ReadInstruction(&in))
			return false;
		switch (in.opcode)
		{
		case OP_NOP: case OP_DCL: case OP_DEF: case OP_DEFI: case OP_DEFB:
			break;
		case OP_TEX: case OP_TEXLDL: case OP_TEXLDD:
			ConvertTexture(&in);
			break;
		case OP_TEXKILL:
			ConvertKill(&in);
			break;
		case OP_IF: case OP_IFC: case OP_ELSE: case OP_ENDIF: case OP_LOOP: case OP_REP: case OP_ENDLOOP:
		case OP_ENDREP: case OP_BREAK: case OP_BREAKC: case OP_BREAKP: case OP_CALL: case OP_CALLNZ: case OP_LABEL:
		case OP_RET:
			ConvertFlow(&in);
			break;
		default:
			ConvertArithmetic(&in);
			break;
		}
		position += 1 + (token >> 24 & 0xF);
	}
	if (!afterReturn)  // the usual program has no ret
	{
		Instruction end = {};
		end.opcode = OP_RET;
		ConvertFlow(&end);
	}
	return !failed && Assemble();
}

bool Converter::Assemble()
{
	WordBuffer module = {};
	const Id mainFunction = glsl + 1;
	Append(&module, SpvMagic);
	Append(&module, SpvVersion16);
	Append(&module, 0);  // no registered generator
	Append(&module, nextId);
	Append(&module, 0);
	Emit(&module, SpvCapability, SpvCapabilityShader);
	if (pixel && (out->kills || out->colorOutputs & 1))
		Emit(&module, SpvCapability, SpvCapabilityDemote);
	if (options.flushDenormals)
		Emit(&module, SpvCapability, SpvCapabilityDenormFlushToZero);
	if (options.preserveInfNan)
		Emit(&module, SpvCapability, SpvCapabilitySignedZeroInfNanPreserve);
	Emit(&module, SpvExtInstImport, glsl, 0x4C534C47, 0x6474732E, 0x3035342E, 0);  // "GLSL.std.450"
	Emit(&module, SpvMemoryModel, 0, 1);  // Logical, GLSL450
	Append(&module, (5 + variableCount) << 16 | SpvEntryPoint);
	Append(&module, pixel ? 4 : 0);
	Append(&module, mainFunction);
	Append(&module, 0x6E69616D);  // "main"
	Append(&module, 0);
	for (u32 i = 0; i < variableCount; i++)  // from SPIR-V 1.4 on, every variable used, not only inputs and outputs
		Append(&module, variables[i]);
	if (pixel)
		Emit(&module, SpvExecutionMode, mainFunction, SpvModeOriginUpperLeft);
	if (out->writesDepth)
		Emit(&module, SpvExecutionMode, mainFunction, SpvModeDepthReplacing);
	if (options.flushDenormals)
		Emit(&module, SpvExecutionMode, mainFunction, SpvModeDenormFlushToZero, 32);
	if (options.preserveInfNan)
		Emit(&module, SpvExecutionMode, mainFunction, SpvModeSignedZeroInfNanPreserve, 32);
	const WordBuffer *const parts[3] = {&decorations, &globals, &code};
	for (const WordBuffer *part : parts)
		for (u32 i = 0; i < part->count; i++)
			Append(&module, part->words[i]);
	if (failed)
	{
		GfxVkPlatform_Free(module.words);
		return false;
	}
	out->spirv = module.words;
	out->wordCount = module.count;
	return true;
}

bool Converter::Run()
{
	if (tokenCount > MAX_TOKENS)
		return Fail("the program is too long");
	return Scan() && Generate();
}

void Converter::FreeBuffers()
{
	GfxVkPlatform_Free(decorations.words);
	GfxVkPlatform_Free(globals.words);
	GfxVkPlatform_Free(code.words);
}

bool GfxVkSm3_Convert(const u32 *tokens, u32 tokenCount, const GfxVkSm3Options *options, GfxVkSm3Shader *out)
{
	memset(out, 0, sizeof(*out));
	// too big for the stack of a game thread; zeroed by the allocator
	Converter *converter = (Converter *)GfxVkPlatform_Alloc(sizeof(Converter));
	if (!converter)
	{
		memcpy(out->error, "out of memory", 14);
		return false;
	}
	converter->tokens = tokens;
	converter->tokenCount = tokenCount;
	if (options)
		converter->options = *options;
	converter->out = out;
	const bool ok = converter->Run();
	converter->FreeBuffers();
	GfxVkPlatform_Free(converter);
	return ok;
}

void GfxVkSm3_Free(GfxVkSm3Shader *shader)
{
	if (shader->spirv)
		GfxVkPlatform_Free(shader->spirv);
	shader->spirv = nullptr;
	shader->wordCount = 0;
}
