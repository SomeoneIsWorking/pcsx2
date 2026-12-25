// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "EeMachine.h"

#include "pcsx2/Config.h"

#include "common/FPControl.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

// Every instruction through the recompiler and through the interpreter from the same registers. Where the interpreter is
// known to be wrong, Corrected() says why and writes out what is right.
namespace
{
	using State = EeMachine::State;
	using Random = std::mt19937;

	constexpr u32 Pointer = 28; // holds the address of the data, and nothing writes it
	constexpr u32 PointerAt = 0x400;

	constexpr u32 R(const u32 function, const u32 rd, const u32 rs, const u32 rt, const u32 sa = 0, const u32 opcode = 0)
	{
		return (opcode << 26) | (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | function;
	}
	constexpr u32 I(const u32 opcode, const u32 rt, const u32 rs, const u32 immediate)
	{
		return (opcode << 26) | (rs << 21) | (rt << 16) | (immediate & 0xFFFF);
	}

	u32 Register(Random& random) { return random() % 5 == 0 ? 0 : 2 + random() % 14; }
	u32 Float(Random& random) { return random() % 8; }

	enum class Kind : u8
	{
		ThreeRegisters, // rd, rs, rt
		Shift, // rd, rt, sa
		Immediate, // rt, rs, 16 bits
		Memory, // rt, 16 bits(rs)
		FloatMemory,
		FloatThree, // fd, fs, ft
		FloatMove, // rt, fs
	};

	struct Instruction
	{
		const char* name;
		Kind kind;
		u32 bits; // what is the same in every form of it
	};

	constexpr u32 Mmi(const u32 function, const u32 sa = 0) { return (0x1Cu << 26) | (sa << 6) | function; }
	constexpr u32 Single(const u32 function) { return (0x11u << 26) | (0x10u << 21) | function; }

	constexpr Instruction Instructions[] = {
		{"ADD", Kind::ThreeRegisters, 0x20}, {"ADDU", Kind::ThreeRegisters, 0x21}, {"SUB", Kind::ThreeRegisters, 0x22},
		{"SUBU", Kind::ThreeRegisters, 0x23}, {"AND", Kind::ThreeRegisters, 0x24}, {"OR", Kind::ThreeRegisters, 0x25},
		{"XOR", Kind::ThreeRegisters, 0x26}, {"NOR", Kind::ThreeRegisters, 0x27}, {"SLT", Kind::ThreeRegisters, 0x2A},
		{"SLTU", Kind::ThreeRegisters, 0x2B}, {"DADD", Kind::ThreeRegisters, 0x2C}, {"DADDU", Kind::ThreeRegisters, 0x2D},
		{"DSUB", Kind::ThreeRegisters, 0x2E}, {"DSUBU", Kind::ThreeRegisters, 0x2F}, {"SLLV", Kind::ThreeRegisters, 0x04},
		{"SRLV", Kind::ThreeRegisters, 0x06}, {"SRAV", Kind::ThreeRegisters, 0x07}, {"DSLLV", Kind::ThreeRegisters, 0x14},
		{"DSRLV", Kind::ThreeRegisters, 0x16}, {"DSRAV", Kind::ThreeRegisters, 0x17}, {"MOVZ", Kind::ThreeRegisters, 0x0A},
		{"MOVN", Kind::ThreeRegisters, 0x0B}, {"MFHI", Kind::ThreeRegisters, 0x10}, {"MTHI", Kind::ThreeRegisters, 0x11},
		{"MFLO", Kind::ThreeRegisters, 0x12}, {"MTLO", Kind::ThreeRegisters, 0x13}, {"MULT", Kind::ThreeRegisters, 0x18},
		{"MULTU", Kind::ThreeRegisters, 0x19}, {"DIV", Kind::ThreeRegisters, 0x1A}, {"DIVU", Kind::ThreeRegisters, 0x1B},
		{"MFSA", Kind::ThreeRegisters, 0x28}, {"MTSA", Kind::ThreeRegisters, 0x29}, {"SYNC", Kind::ThreeRegisters, 0x0F},
		{"SLL", Kind::Shift, 0x00}, {"SRL", Kind::Shift, 0x02}, {"SRA", Kind::Shift, 0x03}, {"DSLL", Kind::Shift, 0x38},
		{"DSRL", Kind::Shift, 0x3A}, {"DSRA", Kind::Shift, 0x3B}, {"DSLL32", Kind::Shift, 0x3C}, {"DSRL32", Kind::Shift, 0x3E},
		{"DSRA32", Kind::Shift, 0x3F},

		{"ADDI", Kind::Immediate, 0x08u << 26}, {"ADDIU", Kind::Immediate, 0x09u << 26}, {"SLTI", Kind::Immediate, 0x0Au << 26},
		{"SLTIU", Kind::Immediate, 0x0Bu << 26}, {"ANDI", Kind::Immediate, 0x0Cu << 26}, {"ORI", Kind::Immediate, 0x0Du << 26},
		{"XORI", Kind::Immediate, 0x0Eu << 26}, {"LUI", Kind::Immediate, 0x0Fu << 26}, {"DADDI", Kind::Immediate, 0x18u << 26},
		{"DADDIU", Kind::Immediate, 0x19u << 26}, {"PREF", Kind::Immediate, 0x33u << 26},
		{"MTSAB", Kind::Immediate, (0x01u << 26) | (0x18u << 16)}, {"MTSAH", Kind::Immediate, (0x01u << 26) | (0x19u << 16)},

		{"LB", Kind::Memory, 0x20u << 26}, {"LH", Kind::Memory, 0x21u << 26}, {"LW", Kind::Memory, 0x23u << 26},
		{"LBU", Kind::Memory, 0x24u << 26}, {"LHU", Kind::Memory, 0x25u << 26}, {"LWU", Kind::Memory, 0x27u << 26},
		{"LD", Kind::Memory, 0x37u << 26}, {"LQ", Kind::Memory, 0x1Eu << 26}, {"SB", Kind::Memory, 0x28u << 26},
		{"SH", Kind::Memory, 0x29u << 26}, {"SW", Kind::Memory, 0x2Bu << 26}, {"SD", Kind::Memory, 0x3Fu << 26},
		{"SQ", Kind::Memory, 0x1Fu << 26}, {"LWL", Kind::Memory, 0x22u << 26}, {"LWR", Kind::Memory, 0x26u << 26},
		{"LDL", Kind::Memory, 0x1Au << 26}, {"LDR", Kind::Memory, 0x1Bu << 26}, {"SWL", Kind::Memory, 0x2Au << 26},
		{"SWR", Kind::Memory, 0x2Eu << 26}, {"SDL", Kind::Memory, 0x2Cu << 26}, {"SDR", Kind::Memory, 0x2Du << 26},
		{"LWC1", Kind::FloatMemory, 0x31u << 26}, {"SWC1", Kind::FloatMemory, 0x39u << 26},

		{"MADD", Kind::ThreeRegisters, Mmi(0x00)}, {"MADDU", Kind::ThreeRegisters, Mmi(0x01)},
		{"PLZCW", Kind::ThreeRegisters, Mmi(0x04)}, {"MFHI1", Kind::ThreeRegisters, Mmi(0x10)},
		{"MTHI1", Kind::ThreeRegisters, Mmi(0x11)}, {"MFLO1", Kind::ThreeRegisters, Mmi(0x12)},
		{"MTLO1", Kind::ThreeRegisters, Mmi(0x13)}, {"MULT1", Kind::ThreeRegisters, Mmi(0x18)},
		{"MULTU1", Kind::ThreeRegisters, Mmi(0x19)}, {"DIV1", Kind::ThreeRegisters, Mmi(0x1A)},
		{"DIVU1", Kind::ThreeRegisters, Mmi(0x1B)}, {"MADD1", Kind::ThreeRegisters, Mmi(0x20)},
		{"MADDU1", Kind::ThreeRegisters, Mmi(0x21)}, {"PMFHL.LW", Kind::ThreeRegisters, Mmi(0x30, 0)},
		{"PMFHL.UW", Kind::ThreeRegisters, Mmi(0x30, 1)}, {"PMFHL.SLW", Kind::ThreeRegisters, Mmi(0x30, 2)},
		{"PMFHL.LH", Kind::ThreeRegisters, Mmi(0x30, 3)}, {"PMFHL.SH", Kind::ThreeRegisters, Mmi(0x30, 4)},
		{"PMTHL", Kind::ThreeRegisters, Mmi(0x31)}, {"PSLLH", Kind::Shift, Mmi(0x34)}, {"PSRLH", Kind::Shift, Mmi(0x36)},
		{"PSRAH", Kind::Shift, Mmi(0x37)}, {"PSLLW", Kind::Shift, Mmi(0x3C)}, {"PSRLW", Kind::Shift, Mmi(0x3E)},
		{"PSRAW", Kind::Shift, Mmi(0x3F)},

		{"PADDW", Kind::ThreeRegisters, Mmi(0x08, 0x00)}, {"PSUBW", Kind::ThreeRegisters, Mmi(0x08, 0x01)},
		{"PCGTW", Kind::ThreeRegisters, Mmi(0x08, 0x02)}, {"PMAXW", Kind::ThreeRegisters, Mmi(0x08, 0x03)},
		{"PADDH", Kind::ThreeRegisters, Mmi(0x08, 0x04)}, {"PSUBH", Kind::ThreeRegisters, Mmi(0x08, 0x05)},
		{"PCGTH", Kind::ThreeRegisters, Mmi(0x08, 0x06)}, {"PMAXH", Kind::ThreeRegisters, Mmi(0x08, 0x07)},
		{"PADDB", Kind::ThreeRegisters, Mmi(0x08, 0x08)}, {"PSUBB", Kind::ThreeRegisters, Mmi(0x08, 0x09)},
		{"PCGTB", Kind::ThreeRegisters, Mmi(0x08, 0x0A)}, {"PADDSW", Kind::ThreeRegisters, Mmi(0x08, 0x10)},
		{"PSUBSW", Kind::ThreeRegisters, Mmi(0x08, 0x11)}, {"PEXTLW", Kind::ThreeRegisters, Mmi(0x08, 0x12)},
		{"PPACW", Kind::ThreeRegisters, Mmi(0x08, 0x13)}, {"PADDSH", Kind::ThreeRegisters, Mmi(0x08, 0x14)},
		{"PSUBSH", Kind::ThreeRegisters, Mmi(0x08, 0x15)}, {"PEXTLH", Kind::ThreeRegisters, Mmi(0x08, 0x16)},
		{"PPACH", Kind::ThreeRegisters, Mmi(0x08, 0x17)}, {"PADDSB", Kind::ThreeRegisters, Mmi(0x08, 0x18)},
		{"PSUBSB", Kind::ThreeRegisters, Mmi(0x08, 0x19)}, {"PEXTLB", Kind::ThreeRegisters, Mmi(0x08, 0x1A)},
		{"PPACB", Kind::ThreeRegisters, Mmi(0x08, 0x1B)}, {"PEXT5", Kind::ThreeRegisters, Mmi(0x08, 0x1E)},
		{"PPAC5", Kind::ThreeRegisters, Mmi(0x08, 0x1F)},

		{"PABSW", Kind::ThreeRegisters, Mmi(0x28, 0x01)}, {"PCEQW", Kind::ThreeRegisters, Mmi(0x28, 0x02)},
		{"PMINW", Kind::ThreeRegisters, Mmi(0x28, 0x03)}, {"PADSBH", Kind::ThreeRegisters, Mmi(0x28, 0x04)},
		{"PABSH", Kind::ThreeRegisters, Mmi(0x28, 0x05)}, {"PCEQH", Kind::ThreeRegisters, Mmi(0x28, 0x06)},
		{"PMINH", Kind::ThreeRegisters, Mmi(0x28, 0x07)}, {"PCEQB", Kind::ThreeRegisters, Mmi(0x28, 0x0A)},
		{"PADDUW", Kind::ThreeRegisters, Mmi(0x28, 0x10)}, {"PSUBUW", Kind::ThreeRegisters, Mmi(0x28, 0x11)},
		{"PEXTUW", Kind::ThreeRegisters, Mmi(0x28, 0x12)}, {"PADDUH", Kind::ThreeRegisters, Mmi(0x28, 0x14)},
		{"PSUBUH", Kind::ThreeRegisters, Mmi(0x28, 0x15)}, {"PEXTUH", Kind::ThreeRegisters, Mmi(0x28, 0x16)},
		{"PADDUB", Kind::ThreeRegisters, Mmi(0x28, 0x18)}, {"PSUBUB", Kind::ThreeRegisters, Mmi(0x28, 0x19)},
		{"PEXTUB", Kind::ThreeRegisters, Mmi(0x28, 0x1A)}, {"QFSRV", Kind::ThreeRegisters, Mmi(0x28, 0x1B)},

		{"PMADDW", Kind::ThreeRegisters, Mmi(0x09, 0x00)}, {"PSLLVW", Kind::ThreeRegisters, Mmi(0x09, 0x02)},
		{"PSRLVW", Kind::ThreeRegisters, Mmi(0x09, 0x03)}, {"PMSUBW", Kind::ThreeRegisters, Mmi(0x09, 0x04)},
		{"PMFHI", Kind::ThreeRegisters, Mmi(0x09, 0x08)}, {"PMFLO", Kind::ThreeRegisters, Mmi(0x09, 0x09)},
		{"PINTH", Kind::ThreeRegisters, Mmi(0x09, 0x0A)}, {"PMULTW", Kind::ThreeRegisters, Mmi(0x09, 0x0C)},
		{"PDIVW", Kind::ThreeRegisters, Mmi(0x09, 0x0D)}, {"PCPYLD", Kind::ThreeRegisters, Mmi(0x09, 0x0E)},
		{"PMADDH", Kind::ThreeRegisters, Mmi(0x09, 0x10)}, {"PHMADH", Kind::ThreeRegisters, Mmi(0x09, 0x11)},
		{"PAND", Kind::ThreeRegisters, Mmi(0x09, 0x12)}, {"PXOR", Kind::ThreeRegisters, Mmi(0x09, 0x13)},
		{"PMSUBH", Kind::ThreeRegisters, Mmi(0x09, 0x14)}, {"PHMSBH", Kind::ThreeRegisters, Mmi(0x09, 0x15)},
		{"PEXEH", Kind::ThreeRegisters, Mmi(0x09, 0x1A)}, {"PREVH", Kind::ThreeRegisters, Mmi(0x09, 0x1B)},
		{"PMULTH", Kind::ThreeRegisters, Mmi(0x09, 0x1C)}, {"PDIVBW", Kind::ThreeRegisters, Mmi(0x09, 0x1D)},
		{"PEXEW", Kind::ThreeRegisters, Mmi(0x09, 0x1E)}, {"PROT3W", Kind::ThreeRegisters, Mmi(0x09, 0x1F)},

		{"PMADDUW", Kind::ThreeRegisters, Mmi(0x29, 0x00)}, {"PSRAVW", Kind::ThreeRegisters, Mmi(0x29, 0x03)},
		{"PMTHI", Kind::ThreeRegisters, Mmi(0x29, 0x08)}, {"PMTLO", Kind::ThreeRegisters, Mmi(0x29, 0x09)},
		{"PINTEH", Kind::ThreeRegisters, Mmi(0x29, 0x0A)}, {"PMULTUW", Kind::ThreeRegisters, Mmi(0x29, 0x0C)},
		{"PDIVUW", Kind::ThreeRegisters, Mmi(0x29, 0x0D)}, {"PCPYUD", Kind::ThreeRegisters, Mmi(0x29, 0x0E)},
		{"POR", Kind::ThreeRegisters, Mmi(0x29, 0x12)}, {"PNOR", Kind::ThreeRegisters, Mmi(0x29, 0x13)},
		{"PEXCH", Kind::ThreeRegisters, Mmi(0x29, 0x1A)}, {"PCPYH", Kind::ThreeRegisters, Mmi(0x29, 0x1B)},
		{"PEXCW", Kind::ThreeRegisters, Mmi(0x29, 0x1E)},

		{"ADD.S", Kind::FloatThree, Single(0x00)}, {"SUB.S", Kind::FloatThree, Single(0x01)},
		{"MUL.S", Kind::FloatThree, Single(0x02)}, {"DIV.S", Kind::FloatThree, Single(0x03)},
		{"SQRT.S", Kind::FloatThree, Single(0x04)}, {"ABS.S", Kind::FloatThree, Single(0x05)},
		{"MOV.S", Kind::FloatThree, Single(0x06)}, {"NEG.S", Kind::FloatThree, Single(0x07)},
		{"RSQRT.S", Kind::FloatThree, Single(0x16)}, {"ADDA.S", Kind::FloatThree, Single(0x18)},
		{"SUBA.S", Kind::FloatThree, Single(0x19)}, {"MULA.S", Kind::FloatThree, Single(0x1A)},
		{"MADD.S", Kind::FloatThree, Single(0x1C)}, {"MSUB.S", Kind::FloatThree, Single(0x1D)},
		{"MADDA.S", Kind::FloatThree, Single(0x1E)}, {"MSUBA.S", Kind::FloatThree, Single(0x1F)},
		{"CVT.W", Kind::FloatThree, Single(0x24)}, {"MAX.S", Kind::FloatThree, Single(0x28)},
		{"MIN.S", Kind::FloatThree, Single(0x29)}, {"C.F", Kind::FloatThree, Single(0x30)},
		{"C.EQ", Kind::FloatThree, Single(0x32)}, {"C.LT", Kind::FloatThree, Single(0x34)},
		{"C.LE", Kind::FloatThree, Single(0x36)}, {"CVT.S", Kind::FloatThree, (0x11u << 26) | (0x14u << 21) | 0x20},
		{"MFC1", Kind::FloatMove, 0x11u << 26}, {"MTC1", Kind::FloatMove, (0x11u << 26) | (0x04u << 21)},
		{"CFC1", Kind::FloatMove, (0x11u << 26) | (0x02u << 21)}, {"CTC1", Kind::FloatMove, (0x11u << 26) | (0x06u << 21)},
	};

	u32 Encode(const Instruction& instruction, Random& random)
	{
		switch (instruction.kind)
		{
			case Kind::ThreeRegisters:
			{
				u32 word = R(0, Register(random), Register(random), Register(random));
				if (!std::strcmp(instruction.name, "MTSA"))
					word &= ~0x001FF800u; // no other register
				return instruction.bits | word;
			}
			case Kind::Shift:
				return instruction.bits | R(0, Register(random), 0, Register(random), random() % 32);
			case Kind::Immediate:
			{
				u32 word = I(0, Register(random), Register(random), random());
				if ((instruction.bits >> 26) == 1)
					word &= ~0x001F0000u;
				return instruction.bits | word;
			}
			case Kind::Memory:
				return instruction.bits | I(0, Register(random), Pointer, (random() % 0x600) - 0x300);
			case Kind::FloatMemory:
				return instruction.bits | I(0, Float(random), Pointer, ((random() % 0x600) - 0x300) & ~3u);
			case Kind::FloatThree:
				return instruction.bits | R(0, Float(random), 0, Float(random), Float(random));
			case Kind::FloatMove:
			{
				const bool control = ((instruction.bits >> 21) & 3) == 2;
				const u32 fs = control ? (random() % 2 ? 31 : 0) : Float(random);
				return instruction.bits | R(0, fs, 0, Register(random));
			}
		}
		return 0;
	}

	// The aligned loads and stores want an aligned address.
	u32 Aligned(u32 word)
	{
		switch (word >> 26)
		{
			case 0x21: case 0x25: case 0x29: return word & ~1u;
			case 0x23: case 0x27: case 0x2B: return word & ~3u;
			case 0x37: case 0x3F: return word & ~7u;
			case 0x1E: case 0x1F: return word & ~15u;
			default: return word;
		}
	}

	u32 InterestingWord(Random& random)
	{
		constexpr u32 values[] = {0, 1, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 0x8000, 0x7FFF, 0xFFFF8000, 0x80008000, 0x7FFF7FFF, 31, 32};
		return random() % 3 ? random() : values[random() % std::size(values)];
	}

	u32 InterestingFloat(Random& random)
	{
		constexpr u32 values[] = {0, 0x80000000, 0x3F800000, 0xBF800000, 0x00000001, 0x807FFFFF, 0x00800000, 0x80800000, 0x7F7FFFFF,
			0xFF7FFFFF, 0x7F800000, 0xFF800000, 0x7FFFFFFF, 0xFFFFFFFF, 0x7F800001, 0x4F000000, 0xCF000000, 0x4EFFFFFF, 0x33800000};
		switch (random() % 3)
		{
			case 0: return values[random() % std::size(values)];
			case 1: return (random() % 2 << 31) | ((100 + random() % 56) << 23) | (random() & 0x7FFFFF); // near one
			default: return random();
		}
	}

	State Start(const EeMachine& machine, Random& random)
	{
		State state = machine.Blank();
		for (u32 i = 1; i < 32; i++)
			for (u32& word : state.cpu.GPR.r[i].UL)
				word = InterestingWord(random);
		// Most programs keep signed words in the registers.
		for (u32 i = 1; i < 32; i++)
			if (random() % 2)
				state.cpu.GPR.r[i].SD[0] = state.cpu.GPR.r[i].SL[0];
		for (u32 i = 0; i < 4; i++)
		{
			state.cpu.HI.UL[i] = InterestingWord(random);
			state.cpu.LO.UL[i] = InterestingWord(random);
		}
		state.cpu.GPR.r[Pointer].UD[0] = EeMachine::DataBase + PointerAt;
		state.cpu.sa = random() % 16;
		for (FPRreg& value : state.fpu.fpr)
			value.UL = InterestingFloat(random);
		state.fpu.ACC.UL = InterestingFloat(random);
		state.fpu.fprc[31] |= random() & 0x0083C078;
		for (u8& byte : state.data)
			byte = static_cast<u8>(random());
		return state;
	}

	// What the recompilers make of the PS2's floats. It has no infinities, no numbers that are none and no denormals,
	// rounds to zero, and adds without the digits that fall off the smaller number. The interpreter lacks the last, divides
	// with the wrong rounding, and clears the overflow and underflow flags, which no recompiler keeps. Checked on x86 too.
	class FloatModel
	{
	public:
		explicit FloatModel(const State& start) : m_start(start) {}

		// False for an instruction the interpreter already does right.
		bool Run(const u32 word, State& result) const
		{
			const u32 function = word & 0x3F, format = (word >> 21) & 31;
			if ((word >> 26) != 0x11 || format != 0x10)
				return false;
			const u32 fs = m_start.fpu.fpr[(word >> 11) & 31].UL, ft = m_start.fpu.fpr[(word >> 16) & 31].UL;
			const u32 acc = m_start.fpu.ACC.UL;
			u32& fd = result.fpu.fpr[(word >> 6) & 31].UL;
			u32& flags = result.fpu.fprc[31];
			const auto finish = [&](u32& target, const u32 value) {
				// The interpreter may have written the target already; everything else is as it was.
				result.fpu = m_start.fpu;
				target = value;
				return true;
			};
			switch (function)
			{
				case 0x00: return finish(fd, Clamped(Add(fs, ft)));
				case 0x01: return finish(fd, Clamped(Add(fs, ft ^ Sign)));
				case 0x02: return finish(fd, Clamped(Multiply(fs, ft)));
				case 0x18: return finish(result.fpu.ACC.UL, Clamped(Add(fs, ft)));
				case 0x19: return finish(result.fpu.ACC.UL, Clamped(Add(fs, ft ^ Sign)));
				case 0x1A: return finish(result.fpu.ACC.UL, Clamped(Multiply(fs, ft)));
				case 0x1C: return finish(fd, Clamped(Add(acc, Multiply(fs, ft))));
				case 0x1D: return finish(fd, Clamped(Add(acc, Multiply(fs, ft) ^ Sign)));
				case 0x1E: return finish(result.fpu.ACC.UL, Clamped(Add(acc, Multiply(fs, ft))));
				case 0x1F: return finish(result.fpu.ACC.UL, Clamped(Add(acc, Multiply(fs, ft) ^ Sign)));
				case 0x05: return finish(fd, Finite(fs & ~Sign));
				case 0x07: return finish(fd, Finite(fs ^ Sign));
				case 0x28: return finish(fd, Order(Finite(fs)) > Order(Finite(ft)) ? Finite(fs) : Finite(ft));
				case 0x29: return finish(fd, Order(Finite(fs)) < Order(Finite(ft)) ? Finite(fs) : Finite(ft));
				case 0x03: // DIV
				{
					const u32 most = ((fs ^ ft) & Sign) | Most;
					finish(fd, IsZero(ft) ? most : Clamped(Divide(fs, ft, EmuConfig.Cpu.FPUDivFPCR)));
					flags &= ~(Invalid | ByZero);
					if (IsZero(ft))
						flags |= IsZero(fs) ? Invalid | StickyInvalid : ByZero | StickyByZero;
					return true;
				}
				case 0x04: // SQRT
				{
					FPControlRegister nearest = EmuConfig.Cpu.FPUFPCR;
					nearest.SetRoundMode(FPRoundMode::Nearest);
					finish(fd, Root(Finite(ft & ~Sign), nearest));
					flags &= ~(Invalid | ByZero);
					if (ft & Sign)
						flags |= Invalid | StickyInvalid;
					return true;
				}
				case 0x16: // RSQRT
				{
					const FPControlRegister& mode = EmuConfig.Cpu.FPUFPCR;
					finish(fd, IsZero(ft) ? (fs & Sign) | Most : Clamped(Divide(fs, Root(ft & ~Sign, mode), mode)));
					flags &= ~(Invalid | ByZero);
					if (ft & Sign)
						flags |= Invalid | StickyInvalid;
					if (IsZero(ft))
						flags |= IsZero(fs) ? Invalid | StickyInvalid : ByZero | StickyByZero;
					return true;
				}
				default:
					return false;
			}
		}

	private:
		static constexpr u32 Sign = 0x80000000, Most = 0x7F7FFFFF;
		static constexpr u32 Invalid = 0x20000, ByZero = 0x10000, StickyInvalid = 0x40, StickyByZero = 0x20;

		const State& m_start;

		static u32 Exponent(const u32 value) { return (value >> 23) & 0xFF; }
		static bool IsZero(const u32 value) { return Exponent(value) == 0; }
		static s64 Order(const u32 value) { return value & Sign ? -static_cast<s64>(value & ~Sign) - 1 : value; }
		static u32 Finite(const u32 value) { return Exponent(value) == 0xFF ? (value & Sign) | Most : value; }
		// An outcome that is no number becomes the greatest one.
		static u32 Clamped(const u32 value) { return (value & ~Sign) > 0x7F800000 ? Most : Finite(value); }

		template <typename Operation>
		static u32 Calculate(const u32 a, const u32 b, const FPControlRegister& mode, const Operation& operation)
		{
			volatile float left, right, result;
			std::memcpy(const_cast<float*>(&left), &a, 4);
			std::memcpy(const_cast<float*>(&right), &b, 4);
			const FPControlRegister before = FPControlRegister::GetCurrent();
			FPControlRegister::SetCurrent(mode);
			result = operation(left, right);
			FPControlRegister::SetCurrent(before);
			u32 bits;
			std::memcpy(&bits, const_cast<const float*>(&result), 4);
			return bits;
		}

		static u32 Multiply(const u32 a, const u32 b)
		{
			return Calculate(a, b, EmuConfig.Cpu.FPUFPCR, [](const float x, const float y) { return x * y; });
		}
		static u32 Divide(const u32 a, const u32 b, const FPControlRegister& mode)
		{
			return Calculate(a, b, mode, [](const float x, const float y) { return x / y; });
		}
		static u32 Root(const u32 a, const FPControlRegister& mode)
		{
			return Calculate(a, a, mode, [](const float x, float) { return std::sqrt(x); });
		}
		static u32 Add(u32 a, u32 b)
		{
			const s32 apart = static_cast<s32>(Exponent(a)) - static_cast<s32>(Exponent(b));
			u32& smaller = apart > 0 ? b : a;
			const u32 lost = static_cast<u32>(std::abs(apart));
			if (lost >= 25)
				smaller &= Sign;
			else if (lost > 0)
				smaller &= 0xFFFFFFFFu << (lost - 1);
			return Calculate(a, b, EmuConfig.Cpu.FPUFPCR, [](const float x, const float y) { return x + y; });
		}
	};

	// What is right after `word`, from what the interpreter made of it.
	State Corrected(const u32 word, const State& start, State result)
	{
		FloatModel(start).Run(word, result);
		result.cpu.GPR.r[0] = {}; // its loads write to register zero
		result.cpu.sa &= 15; // its MTSA keeps bits the register does not have; upstream 23d8b859c
		if ((word & 0xFC00003F) == 0x70000009 && (((word >> 6) & 31) == 0x00 || ((word >> 6) & 31) == 0x04))
		{
			// Its PMADDW and PMSUBW add two 32-bit numbers without saying what an overflow gives: a compiler may keep the
			// carry. The PS2 extends the sign of the 32 bits.
			result.cpu.LO.SD[0] = result.cpu.LO.SL[0];
			result.cpu.LO.SD[1] = result.cpu.LO.SL[2];
		}
		if ((word >> 26) == 0x11 && ((word >> 21) & 31) == 2 && ((word >> 16) & 31)) // CFC1 leaves the revision and fixed bits out
			result.cpu.GPR.r[(word >> 16) & 31].SD[0] = static_cast<s32>(
				((word >> 11) & 31) >= 16 ? (start.fpu.fprc[31] & 0x0083C078) | 0x01000001 : start.fpu.fprc[0]);
		return result;
	}

	// Where the x86 recompiler is known to be wrong; it stays as it is until upstream's fixes are taken over.
	bool IsKnownOnX86([[maybe_unused]] const u32 word, [[maybe_unused]] const State& start)
	{
#ifdef ARCH_X86
		const u32 opcode = word >> 26, function = word & 0x3F, sa = (word >> 6) & 31;
		const auto denormal = [&start](const u32 fpr) {
			const u32 value = start.fpu.fpr[fpr].UL;
			return (value & 0x7F800000) == 0;
		};
		if (opcode == 0x26) // LWR clears the upper word; upstream 29ea20f06
			return true;
		if ((opcode == 0 || opcode == 0x1C) && function == 0x1A && ((word >> 16) & 0x3FF) == 0) // DIV of register zero by itself
			return true;
		if (opcode == 0x1C && ((function == 0x09 && (sa == 0x00 || sa == 0x04)) || (function == 0x29 && sa == 0x00)))
			return true; // PMADDW, PMSUBW, PMADDUW: the sums the PS2 makes from the old HI are left out
		if (opcode == 0x11 && ((word >> 21) & 31) == 0x10 && (function == 0x05 || function == 0x28 || function == 0x29))
			return denormal((word >> 11) & 31) || denormal((word >> 16) & 31); // ABS, MAX and MIN lose them, the PS2 does not
#endif
		return false;
	}

	// What differs, empty when nothing does.
	std::string Difference(const State& expected, const State& actual)
	{
		std::string text;
		const auto word = [&text](const std::string& name, const u32 want, const u32 have) {
			char line[100];
			if (want != have && text.size() < 400)
				text += (std::snprintf(line, sizeof(line), " %s %08X not %08X;", name.c_str(), have, want), line);
		};
		for (u32 i = 0; i < 32; i++)
			for (u32 part = 0; part < 4; part++)
				word("r" + std::to_string(i) + "[" + std::to_string(part) + "]", expected.cpu.GPR.r[i].UL[part], actual.cpu.GPR.r[i].UL[part]);
		for (u32 part = 0; part < 4; part++)
		{
			word("hi[" + std::to_string(part) + "]", expected.cpu.HI.UL[part], actual.cpu.HI.UL[part]);
			word("lo[" + std::to_string(part) + "]", expected.cpu.LO.UL[part], actual.cpu.LO.UL[part]);
		}
		word("sa", expected.cpu.sa, actual.cpu.sa);
		for (u32 i = 0; i < 32; i++)
			word("f" + std::to_string(i), expected.fpu.fpr[i].UL, actual.fpu.fpr[i].UL);
		word("acc", expected.fpu.ACC.UL, actual.fpu.ACC.UL);
		word("fcr31", expected.fpu.fprc[31], actual.fpu.fprc[31]);
		for (u32 i = 0; i < EeMachine::DataSize; i += 4)
		{
			u32 want, have;
			std::memcpy(&want, &expected.data[i], 4);
			std::memcpy(&have, &actual.data[i], 4);
			word("data+" + std::to_string(i), want, have);
		}
		return text;
	}

	std::string Hex(const u32 word)
	{
		char text[16];
		std::snprintf(text, sizeof(text), "%08X", word);
		return text;
	}

	class EeInstruction : public testing::TestWithParam<Instruction>
	{
	};
} // namespace

TEST_P(EeInstruction, SameAsTheInterpreter)
{
	EeMachine* const machine = EeMachine::Get();
	if (!machine)
		GTEST_SKIP() << "no memory for the console";

	const Instruction& instruction = GetParam();
	Random random(0x2A2A);
	u32 compared = 0, wrong = 0;
	for (u32 form = 0; form < 40; form++)
	{
		const u32 word = Aligned(Encode(instruction, random));
		const u32 pc = machine->Place({&word, 1});
		for (u32 values = 0; values < 10; values++)
		{
			const State start = Start(*machine, random);
			if (IsKnownOnX86(word, start))
				continue;
			const State expected = Corrected(word, start, machine->RunInterpreter(pc, start));
			if (!machine->Finished())
				continue; // an overflow the interpreter raises and the recompilers leave out
			const State actual = machine->RunRecompiler(pc, start);
			ASSERT_TRUE(machine->Finished()) << instruction.name << " " << Hex(word) << " never ends";
			compared++;
			const std::string difference = Difference(expected, actual);
			if (!difference.empty() && wrong++ < 5)
			{
				const u32 fs = (word >> 11) & 31, ft = (word >> 16) & 31;
				ADD_FAILURE() << instruction.name << " " << Hex(word) << difference << " from fs=" << Hex(start.fpu.fpr[fs].UL)
							  << " ft=" << Hex(start.fpu.fpr[ft].UL) << " acc=" << Hex(start.fpu.ACC.UL)
							  << " fcr31=" << Hex(start.fpu.fprc[31]);
			}
		}
	}
	EXPECT_EQ(wrong, 0u) << "of " << compared;
	EXPECT_TRUE(compared > 100 || IsKnownOnX86(Encode(instruction, random), machine->Blank()));
}

INSTANTIATE_TEST_SUITE_P(All, EeInstruction, testing::ValuesIn(Instructions), [](const auto& info) {
	std::string name = info.param.name;
	std::replace(name.begin(), name.end(), '.', '_');
	return name;
});
