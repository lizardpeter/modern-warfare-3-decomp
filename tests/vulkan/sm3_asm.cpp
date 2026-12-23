// The tests' assembler (sm3_asm.h), written from the bytecode's documentation, sharing nothing with the converter.
#include "sm3_asm.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace
{
struct Name
{
	const char *name;
	unsigned opcode;
	unsigned control;
};

const Name s_instructions[] = {
	{"nop", 0, 0}, {"mov", 1, 0}, {"add", 2, 0}, {"sub", 3, 0}, {"mad", 4, 0}, {"mul", 5, 0}, {"rcp", 6, 0},
	{"rsq", 7, 0}, {"dp3", 8, 0}, {"dp4", 9, 0}, {"min", 10, 0}, {"max", 11, 0}, {"slt", 12, 0}, {"sge", 13, 0},
	{"exp", 14, 0}, {"log", 15, 0}, {"lit", 16, 0}, {"dst", 17, 0}, {"lrp", 18, 0}, {"frc", 19, 0}, {"m4x4", 20, 0},
	{"m4x3", 21, 0}, {"m3x4", 22, 0}, {"m3x3", 23, 0}, {"m3x2", 24, 0}, {"call", 25, 0}, {"callnz", 26, 0},
	{"loop", 27, 0}, {"ret", 28, 0}, {"endloop", 29, 0}, {"label", 30, 0}, {"pow", 32, 0}, {"crs", 33, 0},
	{"sgn", 34, 0}, {"abs", 35, 0}, {"nrm", 36, 0}, {"sincos", 37, 0}, {"rep", 38, 0}, {"endrep", 39, 0},
	{"if", 40, 0}, {"else", 42, 0}, {"endif", 43, 0}, {"break", 44, 0}, {"mova", 46, 0}, {"texkill", 65, 0},
	{"texld", 66, 0}, {"texldp", 66, 1}, {"texldb", 66, 2}, {"expp", 78, 0}, {"logp", 79, 0}, {"cmp", 88, 0},
	{"dp2add", 90, 0}, {"dsx", 91, 0}, {"dsy", 92, 0}, {"texldd", 93, 0}, {"texldl", 95, 0}, {"breakp", 96, 0},
};
const char *const s_comparisons[] = {"", "gt", "eq", "ge", "lt", "ne", "le"};
const Name s_usages[] = {
	{"position", 0, 0}, {"blendweight", 1, 0}, {"blendindices", 2, 0}, {"normal", 3, 0}, {"psize", 4, 0},
	{"texcoord", 5, 0}, {"tangent", 6, 0}, {"binormal", 7, 0}, {"tessfactor", 8, 0}, {"positiont", 9, 0},
	{"color", 10, 0}, {"fog", 11, 0}, {"depth", 12, 0}, {"sample", 13, 0},
};
// the register types, longest name first so "oPos" isn't "o"
const Name s_registers[] = {
	{"oDepth", 9, 0}, {"vFace", 17, 1}, {"vPos", 17, 0}, {"oPos", 4, 0}, {"oFog", 4, 1}, {"oPts", 4, 2}, {"oC", 8, 0},
	{"oD", 5, 0}, {"oT", 6, 0}, {"aL", 15, 0}, {"r", 0, 0}, {"v", 1, 0}, {"c", 2, 0}, {"a", 3, 0}, {"t", 3, 0},
	{"o", 6, 0}, {"i", 7, 0}, {"s", 10, 0}, {"b", 14, 0}, {"l", 18, 0}, {"p", 19, 0},
};

struct Assembler
{
	std::vector<unsigned> tokens;
	std::string error;
	bool pixel;
	unsigned major;

	bool Fail(const std::string &why)
	{
		if (error.empty())
			error = why;
		return false;
	}

	static std::string Trim(const std::string &s)
	{
		size_t a = 0, b = s.size();
		while (a < b && isspace((unsigned char)s[a]))
			a++;
		while (b > a && isspace((unsigned char)s[b - 1]))
			b--;
		return s.substr(a, b - a);
	}

	static std::vector<std::string> Split(const std::string &s, char separator)
	{
		std::vector<std::string> out;
		size_t start = 0;
		for (size_t i = 0; i <= s.size(); i++)
		{
			if (i == s.size() || s[i] == separator)
			{
				out.push_back(Trim(s.substr(start, i - start)));
				start = i + 1;
			}
		}
		return out;
	}

	static unsigned Bits(float value)
	{
		unsigned bits;
		memcpy(&bits, &value, 4);
		return bits;
	}

	static int Component(char c)
	{
		const char *const at = strchr("xyzwrgba", c);
		return c && at ? (int)((at - "xyzwrgba") & 3) : -1;
	}

	// a register's name and number at s[*at]: the type in its two fields and the number
	bool Register(const std::string &s, size_t *at, unsigned *bits)
	{
		for (const Name &r : s_registers)
		{
			const size_t length = strlen(r.name);
			if (s.compare(*at, length, r.name))
				continue;
			*at += length;
			unsigned number = r.control;
			if (*at < s.size() && isdigit((unsigned char)s[*at]))
				number += (unsigned)strtoul(s.c_str() + *at, nullptr, 10);
			while (*at < s.size() && isdigit((unsigned char)s[*at]))
				++*at;
			*bits = (r.opcode & 7) << 28 | (r.opcode & 0x18) << 8 | number | 0x80000000;
			return true;
		}
		return Fail("unknown register: " + s);
	}

	// name, or name[a0.x + n]: the register's token fields, and the token of what it is relative to
	bool Reference(const std::string &s, size_t *at, unsigned *bits, unsigned *relative)
	{
		*relative = 0;
		if (!Register(s, at, bits))
			return false;
		if (*at >= s.size() || s[*at] != '[')
			return true;
		const size_t close = s.find(']', *at);
		if (close == std::string::npos)
			return Fail("no ]: " + s);
		for (const std::string &term : Split(s.substr(*at + 1, close - *at - 1), '+'))
		{
			if (!term.empty() && isdigit((unsigned char)term[0]))
			{
				*bits += (unsigned)strtoul(term.c_str(), nullptr, 10);
				continue;
			}
			size_t t = 0;
			if (!Register(term, &t, relative))
				return false;
			const int component = t < term.size() && term[t] == '.' ? Component(term[t + 1]) : 0;
			*relative |= (unsigned)(component * 0x55) << 16;
		}
		*bits |= 1 << 13;
		*at = close + 1;
		return true;
	}

	bool Destination(const std::string &s, unsigned modifiers)
	{
		size_t at = 0;
		unsigned bits, relative, mask = 0xF;
		if (!Reference(s, &at, &bits, &relative))
			return false;
		if (at < s.size() && s[at] == '.')
		{
			mask = 0;
			for (at++; at < s.size() && Component(s[at]) >= 0; at++)
				mask |= 1u << Component(s[at]);
		}
		if (at != s.size())
			return Fail("destination: " + s);
		tokens.push_back(bits | mask << 16 | modifiers << 20);
		if (relative)
			tokens.push_back(relative);
		return true;
	}

	bool Source(const std::string &text)
	{
		std::string s = text;
		unsigned modifier = 0;
		if (!s.empty() && s[0] == '-')
		{
			modifier = 1;
			s = s.substr(1);
		}
		else if (!s.empty() && s[0] == '!')
		{
			modifier = 13;
			s = s.substr(1);
		}
		size_t at = 0;
		unsigned bits, relative;
		if (!Reference(s, &at, &bits, &relative))
			return false;
		if (!s.compare(at, 4, "_abs"))
		{
			modifier = modifier == 1 ? 12 : 11;
			at += 4;
		}
		unsigned swizzle = 0xE4;
		if (at < s.size() && s[at] == '.')
		{
			at++;
			int last = 0;
			swizzle = 0;
			for (unsigned i = 0; i < 4; i++)
			{
				if (at < s.size())
					last = Component(s[at++]);
				if (last < 0)
					return Fail("swizzle: " + text);
				swizzle |= (unsigned)last << 2 * i;
			}
		}
		if (at != s.size())
			return Fail("source: " + text);
		tokens.push_back(bits | swizzle << 16 | modifier << 24);
		if (relative)
			tokens.push_back(relative);
		return true;
	}

	bool Declaration(const std::string &name, const std::string &operand)
	{
		// dcl, dcl_2d, dcl_texcoord3, dcl_texcoord3_centroid, dcl_color0_pp
		unsigned declaration = 0x80000000, modifiers = 0;
		const std::vector<std::string> parts = Split(name, '_');
		for (size_t i = 1; i < parts.size(); i++)
		{
			const std::string &p = parts[i];
			if (p == "2d" || p == "cube" || p == "volume")
			{
				declaration |= (p == "2d" ? 2u : p == "cube" ? 3u : 4u) << 27;
				continue;
			}
			if (p == "centroid" || p == "pp" || p == "sat")
			{
				modifiers |= p == "centroid" ? 4 : p == "pp" ? 2 : 1;
				continue;
			}
			size_t letters = 0;
			while (letters < p.size() && !isdigit((unsigned char)p[letters]))
				letters++;
			bool found = false;
			for (const Name &u : s_usages)
			{
				if (p.substr(0, letters) == u.name)
				{
					declaration |= u.opcode | (unsigned)strtoul(p.c_str() + letters, nullptr, 10) << 16;
					found = true;
				}
			}
			if (!found)
				return Fail("unknown usage: " + p);
		}
		tokens.push_back(declaration);
		return Destination(operand, modifiers);
	}

	bool Line(const std::string &line)
	{
		std::string rest = line;
		std::string predicate;
		if (rest[0] == '(')
		{
			const size_t close = rest.find(')');
			predicate = Trim(rest.substr(1, close - 1));
			rest = Trim(rest.substr(close + 1));
		}
		size_t space = 0;
		while (space < rest.size() && !isspace((unsigned char)rest[space]))
			space++;
		std::string name = rest.substr(0, space);
		const std::string operandText = Trim(rest.substr(space));
		std::vector<std::string> operands;
		if (!operandText.empty())
			operands = Split(operandText, ',');
		const size_t at = tokens.size();
		tokens.push_back(0);
		unsigned opcode = 0, control = 0;
		if (!name.compare(0, 3, "dcl"))
		{
			opcode = 31;
			if (operands.size() != 1 || !Declaration(name, operands[0]))
				return Fail("declaration: " + line);
		}
		else if (name == "def" || name == "defi" || name == "defb")
		{
			opcode = name == "def" ? 81 : name == "defi" ? 48 : 47;
			if (operands.size() != (name == "defb" ? 2u : 5u) || !Destination(operands[0], 0))
				return Fail("constant: " + line);
			for (size_t i = 1; i < operands.size(); i++)
				tokens.push_back(name == "def" ? Bits(strtof(operands[i].c_str(), nullptr))
					: name == "defi" ? (unsigned)strtol(operands[i].c_str(), nullptr, 10) : operands[i] == "true");
		}
		else
		{
			unsigned modifiers = 0;
			std::vector<std::string> parts = Split(name, '_');
			for (size_t i = 1; i < parts.size(); i++)
			{
				const std::string &p = parts[i];
				if (p == "sat")
					modifiers |= 1;
				else if (p == "pp")
					modifiers |= 2;
				else if (p == "centroid")
					modifiers |= 4;
				else
				{
					for (unsigned c = 1; c <= 6; c++)
						if (p == s_comparisons[c])
							control = c;
					if (!control)
						return Fail("unknown modifier: " + line);
				}
			}
			if (parts[0] == "setp")
				opcode = 94;
			else if (parts[0] == "if" && control)
				opcode = 41;
			else if (parts[0] == "break" && control)
				opcode = 45;
			else
			{
				bool found = false;
				for (const Name &n : s_instructions)
				{
					if (parts[0] == n.name)
					{
						opcode = n.opcode;
						control = n.control;
						found = true;
					}
				}
				if (!found)
					return Fail("unknown instruction: " + line);
			}
			const bool flow = (opcode >= 25 && opcode <= 30) || (opcode >= 38 && opcode <= 45) || opcode == 96;
			for (size_t i = 0; i < operands.size(); i++)
			{
				if (!(i == 0 && !flow ? Destination(operands[i], modifiers) : Source(operands[i])))
					return false;
				if (i == 0 && !predicate.empty() && !Source(predicate))
					return false;
			}
		}
		tokens[at] = opcode | control << 16 | (unsigned)(tokens.size() - at - 1) << 24
			| (predicate.empty() ? 0u : 1u << 28);
		return true;
	}

	bool Run(const std::string &text)
	{
		std::string clean;
		for (size_t i = 0; i < text.size(); i++)
		{
			if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/')
				while (i < text.size() && text[i] != '\n')
					i++;
			clean += i >= text.size() || text[i] == ';' ? '\n' : text[i];
		}
		for (const std::string &line : Split(clean, '\n'))
		{
			if (line.empty())
				continue;
			if (tokens.empty())
			{
				// vs_3_0, ps_2_x
				pixel = line[0] == 'p';
				major = (unsigned)(line[3] - '0');
				const unsigned minor = line[5] == 'x' ? 1 : (unsigned)(line[5] - '0');
				tokens.push_back((pixel ? 0xFFFF0000 : 0xFFFE0000) | major << 8 | minor);
				continue;
			}
			if (!Line(line))
				return Fail(line);
		}
		tokens.push_back(0xFFFF);
		return true;
	}
};
}

std::vector<unsigned> Sm3_Assemble(const std::string &text, std::string *error)
{
	Assembler assembler = {};
	if (!assembler.Run(text))
	{
		*error = assembler.error;
		return {};
	}
	return assembler.tokens;
}
