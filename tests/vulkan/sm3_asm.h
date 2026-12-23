// A small assembler for Direct3D 9 shader models 2 and 3, for the converter's tests: Microsoft's syntax, one
// instruction a line (or separated by ';'), '//' comments. It writes whatever tokens the text says and checks little,
// so tests can also build programs that are wrong.
//
//	ps_3_0
//	dcl_texcoord0 v0.xy
//	dcl_2d s0
//	def c0, 1, 0, 0.5, 2
//	(!p0.x) mad_sat r0.xyz, -v0, c0_abs.x, c[a0.x + 4]
//	if_gt r0.x, c0.y ... break_lt r0.x, r0.y ... endif
#pragma once

#include <string>
#include <vector>

// The tokens, or an empty vector with the reason in *error.
std::vector<unsigned> Sm3_Assemble(const std::string &text, std::string *error);
