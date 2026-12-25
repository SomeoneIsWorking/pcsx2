// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "EeMachine.h"

#include "pcsx2/Config.h"
#include "pcsx2/Memory.h"
#include "pcsx2/VUmicro.h"

#include "common/FPControl.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <ostream>
#include <random>
#include <string>
#include <vector>

// The vector units' recompilers, as small programs of their own and as instructions of the main processor. The
// interpreter clamps and rounds in its own way, so the outcomes are held against those of the x86 recompiler, which the
// game is played with: vu_expected.inl has a checksum of each, written by the disabled test at the end.
namespace
{
	// Its own numbers are wider than 32 bits on some computers.
	class Random
	{
	public:
		explicit Random(const u32 seed) : m_numbers(seed) {}
		u32 operator()() { return static_cast<u32>(m_numbers()); }

	private:
		std::mt19937 m_numbers;
	};

	constexpr u32 NopUpper = 0x000002FF, NopLower = 0x8000033C, EndBit = 1u << 30, ImmediateBit = 1u << 31;

	struct Pair
	{
		u32 upper = NopUpper;
		u32 lower = NopLower;
	};
	using Program = std::vector<Pair>;

	struct Outcome
	{
		std::array<VECTOR, 32> vf;
		std::array<u32, 32> vi;
		VECTOR acc;
		std::array<u8, 0x1000> memory;
	};

	enum class Kind : u8
	{
		Vector, // dest, ft, fs, fd
		VectorAll, // the same with xyz
		Divide, // two components in the place of dest
		LoadVector, // dest ft, imm11(is)
		StoreVector, // dest fs, imm11(it)
		LoadInteger, // one of dest, it, imm11(is)
		StoreInteger,
		Immediate15, // it, is, imm15
		Immediate5, // it, is, imm5
		Integers, // id, is, it
		ClipImmediate, // imm24
		StatusImmediate, // it, imm12
		MacCompare, // it, is
		LoadStep, // dest ft, (is)
		StoreStep, // dest fs, (it)
		LoadIntegerAt, // one of dest, it, (is)
		StoreIntegerAt,
		ToInteger, // it, fs component
		FromInteger, // dest ft, is
		RandomNumber, // dest ft, or fs component
	};

	struct Instruction
	{
		const char* name;
		Kind kind;
		u32 bits;
	};

	constexpr u32 Upper3(const u32 index) { return ((index >> 2) << 6) | 0x3C | (index & 3); }
	constexpr u32 Lower(const u32 opcode) { return opcode << 25; }
	constexpr u32 Lower3(const u32 sa, const u32 part) { return (0x40u << 25) | (sa << 6) | 0x3C | part; }

	std::vector<Instruction> Uppers()
	{
		static const char* const names[0x30] = {"ADDx", "ADDy", "ADDz", "ADDw", "SUBx", "SUBy", "SUBz", "SUBw", "MADDx", "MADDy",
			"MADDz", "MADDw", "MSUBx", "MSUBy", "MSUBz", "MSUBw", "MAXx", "MAXy", "MAXz", "MAXw", "MINIx", "MINIy", "MINIz", "MINIw",
			"MULx", "MULy", "MULz", "MULw", "MULq", "MAXi", "MULi", "MINIi", "ADDq", "MADDq", "ADDi", "MADDi", "SUBq", "MSUBq", "SUBi",
			"MSUBi", "ADD", "MADD", "MUL", "MAX", "SUB", "MSUB", "OPMSUB", "MINI"};
		static const char* const special[0x30] = {"ADDAx", "ADDAy", "ADDAz", "ADDAw", "SUBAx", "SUBAy", "SUBAz", "SUBAw", "MADDAx",
			"MADDAy", "MADDAz", "MADDAw", "MSUBAx", "MSUBAy", "MSUBAz", "MSUBAw", "ITOF0", "ITOF4", "ITOF12", "ITOF15", "FTOI0",
			"FTOI4", "FTOI12", "FTOI15", "MULAx", "MULAy", "MULAz", "MULAw", "MULAq", "ABS", "MULAi", "CLIP", "ADDAq", "MADDAq",
			"ADDAi", "MADDAi", "SUBAq", "MSUBAq", "SUBAi", "MSUBAi", "ADDA", "MADDA", "MULA", nullptr, "SUBA", "MSUBA", "OPMULA",
			"NOP"};
		std::vector<Instruction> all;
		all.reserve(std::size(names) + std::size(special));
		for (u32 i = 0; i < 0x30; i++)
			all.push_back({names[i], i == 0x2E ? Kind::VectorAll : Kind::Vector, i});
		for (u32 i = 0; i < 0x30; i++)
			if (special[i])
				all.push_back({special[i], (i == 0x1F || i == 0x2E) ? Kind::VectorAll : Kind::Vector, Upper3(i)});
		return all;
	}

	// Those of the lower half that the main processor has as well.
	std::vector<Instruction> SharedLowers()
	{
		return {{"MOVE", Kind::Vector, Lower3(0x0C, 0)}, {"MR32", Kind::Vector, Lower3(0x0C, 1)},
			{"LQI", Kind::LoadStep, Lower3(0x0D, 0)}, {"SQI", Kind::StoreStep, Lower3(0x0D, 1)},
			{"LQD", Kind::LoadStep, Lower3(0x0D, 2)}, {"SQD", Kind::StoreStep, Lower3(0x0D, 3)},
			{"DIV", Kind::Divide, Lower3(0x0E, 0)}, {"SQRT", Kind::Divide, Lower3(0x0E, 1)}, {"RSQRT", Kind::Divide, Lower3(0x0E, 2)},
			{"MTIR", Kind::ToInteger, Lower3(0x0F, 0)}, {"MFIR", Kind::FromInteger, Lower3(0x0F, 1)},
			{"ILWR", Kind::LoadIntegerAt, Lower3(0x0F, 2)}, {"ISWR", Kind::StoreIntegerAt, Lower3(0x0F, 3)},
			{"RNEXT", Kind::RandomNumber, Lower3(0x10, 0)}, {"RGET", Kind::RandomNumber, Lower3(0x10, 1)},
			{"RINIT", Kind::Divide, Lower3(0x10, 2)}, {"RXOR", Kind::Divide, Lower3(0x10, 3)},
			{"IADD", Kind::Integers, Lower(0x40) | 0x30}, {"ISUB", Kind::Integers, Lower(0x40) | 0x31},
			{"IADDI", Kind::Immediate5, Lower(0x40) | 0x32}, {"IAND", Kind::Integers, Lower(0x40) | 0x34},
			{"IOR", Kind::Integers, Lower(0x40) | 0x35}};
	}

	std::vector<Instruction> Lowers()
	{
		std::vector<Instruction> all = SharedLowers();
		const Instruction more[] = {{"LQ", Kind::LoadVector, Lower(0x00)}, {"SQ", Kind::StoreVector, Lower(0x01)},
			{"ILW", Kind::LoadInteger, Lower(0x04)}, {"ISW", Kind::StoreInteger, Lower(0x05)},
			{"IADDIU", Kind::Immediate15, Lower(0x08)}, {"ISUBIU", Kind::Immediate15, Lower(0x09)},
			{"FCEQ", Kind::ClipImmediate, Lower(0x10)}, {"FCSET", Kind::ClipImmediate, Lower(0x11)},
			{"FCAND", Kind::ClipImmediate, Lower(0x12)}, {"FCOR", Kind::ClipImmediate, Lower(0x13)},
			{"FSEQ", Kind::StatusImmediate, Lower(0x14)}, {"FSSET", Kind::StatusImmediate, Lower(0x15)},
			{"FSAND", Kind::StatusImmediate, Lower(0x16)}, {"FSOR", Kind::StatusImmediate, Lower(0x17)},
			{"FMEQ", Kind::MacCompare, Lower(0x18)}, {"FMAND", Kind::MacCompare, Lower(0x1A)}, {"FMOR", Kind::MacCompare, Lower(0x1B)},
			{"FCGET", Kind::MacCompare, Lower(0x1C)}, {"MFP", Kind::RandomNumber, Lower3(0x19, 0)},
			{"XTOP", Kind::MacCompare, Lower3(0x1A, 0)}, {"XITOP", Kind::MacCompare, Lower3(0x1A, 1)},
			{"ESADD", Kind::VectorAll, Lower3(0x1C, 0)}, {"ERSADD", Kind::VectorAll, Lower3(0x1C, 1)},
			{"ELENG", Kind::VectorAll, Lower3(0x1C, 2)}, {"ERLENG", Kind::VectorAll, Lower3(0x1C, 3)},
			{"EATANxy", Kind::Divide, (12u << 21) | Lower3(0x1D, 0)}, {"EATANxz", Kind::Divide, (10u << 21) | Lower3(0x1D, 1)}, {"ESUM", Kind::Divide, (15u << 21) | Lower3(0x1D, 2)},
			{"ESQRT", Kind::Divide, Lower3(0x1E, 0)}, {"ERSQRT", Kind::Divide, Lower3(0x1E, 1)}, {"ERCPR", Kind::Divide, Lower3(0x1E, 2)},
			{"WAITP", Kind::Divide, Lower3(0x1E, 3)}, {"ESIN", Kind::Divide, Lower3(0x1F, 0)}, {"EATAN", Kind::Divide, Lower3(0x1F, 1)},
			{"EEXP", Kind::Divide, Lower3(0x1F, 2)}};
		all.insert(all.end(), std::begin(more), std::end(more));
		return all;
	}

	u32 Encode(const Instruction& instruction, Random& random)
	{
		const u32 dest = (1 + random() % 15) << 21, one = (1u << (random() % 4)) << 21, any = (random() % 16) << 21;
		const u32 components = (instruction.bits & (15u << 21)) ? 0 : any; // some need certain ones
		const u32 ft = (random() % 8) << 16, fs = (random() % 8) << 11, fd = (random() % 8) << 6;
		const u32 it = (random() % 8) << 16, is = (random() % 8) << 11, id = (random() % 8) << 6;
		const u32 offset = random() & 0x7FF;
		u32 fields = 0;
		switch (instruction.kind)
		{
			case Kind::Vector: fields = dest | ft | fs | ((instruction.bits & 0x3C) == 0x3C ? 0 : fd); break;
			case Kind::VectorAll: fields = (14u << 21) | ft | fs | ((instruction.bits & 0x3C) == 0x3C ? 0 : fd); break;
			case Kind::Divide: fields = components | ft | fs; break;
			case Kind::LoadVector: fields = dest | ft | is | offset; break;
			case Kind::StoreVector: fields = dest | it | fs | offset; break;
			case Kind::LoadInteger: fields = one | it | is | offset; break;
			case Kind::StoreInteger: fields = dest | it | is | offset; break;
			case Kind::Immediate15: fields = components | it | is | offset; break;
			case Kind::Immediate5: fields = it | is | ((random() & 31) << 6); break;
			case Kind::Integers: fields = it | is | id; break;
			case Kind::ClipImmediate: fields = random() & 0xFFFFFF; break;
			case Kind::StatusImmediate: fields = it | offset | ((random() & 1) << 21); break;
			case Kind::MacCompare: fields = it | is; break;
			// Not with register zero, which cannot step: x86 then reads across a quadword and crashes in LQD.
			case Kind::LoadStep: fields = dest | ft | (is ? is : 1u << 11); break;
			case Kind::StoreStep: fields = dest | (it ? it : 1u << 16) | fs; break;
			case Kind::LoadIntegerAt: fields = one | it | is; break;
			case Kind::StoreIntegerAt: fields = dest | it | is; break;
			case Kind::ToInteger: fields = ((random() & 3) << 21) | it | fs; break;
			case Kind::FromInteger: fields = dest | ft | is; break;
			case Kind::RandomNumber: fields = dest | ft; break;
		}
		return instruction.bits | fields;
	}

	u32 InterestingFloat(Random& random)
	{
		constexpr u32 values[] = {0, 0x80000000, 0x3F800000, 0xBF800000, 0x00000001, 0x807FFFFF, 0x00800000, 0x7F7FFFFF, 0xFF7FFFFF,
			0x7F800000, 0xFF800000, 0x7FFFFFFF, 0xFFFFFFFF, 0x7F800001, 0x4F000000, 0xCF000000};
		switch (random() % 6)
		{
			case 0: return values[random() % std::size(values)];
			case 1: return random();
			default: return (random() % 2 << 31) | ((110 + random() % 36) << 23) | (random() & 0x7FFFFF);
		}
	}

	class VuMachine
	{
	public:
		static VuMachine* Get()
		{
			static VuMachine machine;
			return EeMachine::Get() ? &machine : nullptr;
		}

		// Fills one unit's registers and memory.
		void Fill(VURegs& vu, Random& random)
		{
			for (u32 i = 1; i < 32; i++)
				for (u32& word : vu.VF[i].UL)
					word = InterestingFloat(random);
			vu.VF[0].UL[0] = vu.VF[0].UL[1] = vu.VF[0].UL[2] = 0;
			vu.VF[0].UL[3] = 0x3F800000;
			for (u32 i = 0; i < 16; i++)
				vu.VI[i].UL = i ? random() & (random() % 2 ? 0xFFFF : 0x3F) : 0;
			for (u32& word : vu.ACC.UL)
				word = InterestingFloat(random);
			vu.VI[REG_R].UL = 0x3F800000 | (random() & 0x7FFFFF);
			vu.VI[REG_I].UL = InterestingFloat(random);
			vu.VI[REG_Q].UL = vu.q.UL = vu.pending_q = InterestingFloat(random);
			vu.VI[REG_P].UL = vu.p.UL = vu.pending_p = InterestingFloat(random);
			vu.VI[REG_STATUS_FLAG].UL = 0;
			vu.VI[REG_MAC_FLAG].UL = random() & 0xFFFF;
			vu.VI[REG_CLIP_FLAG].UL = random() & 0xFFFFFF;
			for (u32 i = 0; i < 4; i++)
			{
				vu.micro_statusflags[i] = 0;
				vu.micro_macflags[i] = vu.VI[REG_MAC_FLAG].UL;
				vu.micro_clipflags[i] = vu.VI[REG_CLIP_FLAG].UL;
			}
			for (u32 at = 0; at < (vu.idx ? 0x4000u : 0x1000u); at += 4)
			{
				const u32 word = InterestingFloat(random);
				std::memcpy(vu.Mem + at, &word, 4);
			}
			vu.flags = 0;
		}

		Outcome Read(const VURegs& vu) const
		{
			Outcome outcome;
			std::memcpy(&outcome.vf, vu.VF, sizeof(outcome.vf));
			outcome.vi.fill(0);
			for (u32 i = 0; i < 16; i++)
				outcome.vi[i] = vu.VI[i].UL & 0xFFFF;
			for (const u32 i : {REG_STATUS_FLAG, REG_MAC_FLAG, REG_CLIP_FLAG, REG_R, REG_I, REG_Q, REG_P})
				outcome.vi[i] = vu.VI[i].UL;
			outcome.acc = vu.ACC;
			outcome.memory.fill(0);
			// The second unit's memory is folded into the size of the first one's.
			for (u32 at = 0; at < (vu.idx ? 0x4000u : 0x1000u); at++)
				outcome.memory[at & 0xFFF] = static_cast<u8>(outcome.memory[at & 0xFFF] * 31 + vu.Mem[at]);
			return outcome;
		}

		// Runs `program` in unit `index`, whose registers are as Fill() left them. The end is added.
		Outcome Run(const u32 index, Program program, const u32 cycles = 0x8000)
		{
			VURegs& vu = vuRegs[index];
			for (u32 i = 0; i < 6; i++)
				program.push_back({});
			program.push_back({NopUpper | EndBit, NopLower});
			program.push_back({});

			const u32 size = static_cast<u32>(program.size()) * 8;
			for (u32 i = 0; i < program.size(); i++)
			{
				std::memcpy(vu.Micro + i * 8, &program[i].lower, 4);
				std::memcpy(vu.Micro + i * 8 + 4, &program[i].upper, 4);
			}
			BaseVUmicroCPU* const cpu = index ? static_cast<BaseVUmicroCPU*>(&CpuMicroVU1) : &CpuMicroVU0;
			cpu->Clear(0, size);
			VU0.VI[REG_VPU_STAT].UL = index ? 0x100 : 1;
			vu.cycle = cpuRegs.cycle;
			vu.VI[REG_TPC].UL = 0;
			cpu->SetStartPC(0);
			for (u32 turn = 0; turn < 8 && VU0.VI[REG_VPU_STAT].UL; turn++)
				cpu->Execute(cycles);
			m_finished = VU0.VI[REG_VPU_STAT].UL == 0;
			return Read(vu);
		}
		bool Finished() const { return m_finished; }

	private:
		bool m_finished = false;
	};

	std::string Describe(const Outcome& outcome)
	{
		std::string text;
		char line[120];
		// An operation without an outcome, 0 times infinity, gives a NaN that is negative on x86 and positive on arm. The
		// PS2 has neither, so the sign is left out, in the flags too.
		bool none = false;
		const auto word = [&none](const u32 value) {
			none |= (value & 0x7FFFFFFF) == 0x7FC00000;
			return value == 0xFFC00000 ? 0x7FC00000 : value;
		};
		const auto vector = [&](const char* name, const u32 i, const VECTOR& value) {
			std::snprintf(line, sizeof(line), "%s%02u %08X %08X %08X %08X\n", name, i, word(value.UL[0]), word(value.UL[1]),
				word(value.UL[2]), word(value.UL[3]));
			text += line;
		};
		for (u32 i = 0; i < 32; i++)
			vector("vf", i, outcome.vf[i]);
		vector("acc", 0, outcome.acc);
		for (u32 i = 0; i < 24; i++)
		{
			const u32 signs = !none ? 0 : i == REG_STATUS_FLAG ? 0x82 : i == REG_MAC_FLAG ? 0xF0 : 0;
			std::snprintf(line, sizeof(line), "vi%02u %08X\n", i, word(outcome.vi[i]) & ~signs);
			text += line;
		}
		for (u32 i = 0; i < 256; i++)
		{
			VECTOR value;
			std::memcpy(&value, &outcome.memory[i * 16], 16);
			vector("mem", i, value);
		}
		return text;
	}

	u32 Checksum(const std::string& text)
	{
		u32 sum = 2166136261u;
		for (const char character : text)
			sum = (sum ^ static_cast<u8>(character)) * 16777619u;
		return sum;
	}

	const std::map<std::string, u32>& Expected()
	{
		static const std::map<std::string, u32> table = {
#include "vu_expected.inl"
		};
		return table;
	}

	std::string Words(const Program& program)
	{
		std::string text;
		char line[40];
		for (const Pair& pair : program)
			text += (std::snprintf(line, sizeof(line), "%08X %08X; ", pair.upper, pair.lower), line);
		return text + "\n";
	}

	// Everything there is to try, each by a name, and what comes of it as text.
	struct Case
	{
		std::string name;
		std::string (*run)(const Case& self);
		Instruction instruction = {};
		u32 number = 0; // of the unit, or of a random program
	};

	// Programs whose outcome on arm64 differs from x86's, and so is not compared. The reasons are read from the two outcomes.
	enum class Reason : u8
	{
		NaNSign, // of an operation without an outcome, as in Describe(), but seen only in a flag or in what was made of it
		TwoNaNs, // the operands are both none: x86 hands on the first, arm the signalling one, and the PS2 has huge numbers there
		ClampedAcc, // x86 clamps the accumulator for MADD and goes on with that; upstream has since mended it (2fb06a920), so have we
		WideInteger, // x86's MFIR leaves 32 bits in a 16-bit register's place; mended upstream (ec637ff97) and here
	};
	struct Exception
	{
		const char* name;
		u32 number;
		Reason reason;
	};
	constexpr Exception Exceptions[] = {
		{"COP2_ADDi", 19, Reason::NaNSign},
		{"COP2_MULq", 16, Reason::NaNSign},
		{"COP2_Mixed12", 16, Reason::ClampedAcc},
		{"COP2_Mixed22", 11, Reason::ClampedAcc},
		{"COP2_Mixed23", 8, Reason::ClampedAcc},
		{"COP2_Mixed32", 6, Reason::ClampedAcc},
		{"COP2_Mixed35", 13, Reason::ClampedAcc},
		{"COP2_Mixed7", 5, Reason::ClampedAcc},
		{"VU0_MADD", 35, Reason::TwoNaNs},
		{"VU0_MADDq", 2, Reason::NaNSign},
		{"VU1_Loops", 2, Reason::TwoNaNs},
		{"VU1_MADD", 35, Reason::TwoNaNs},
		{"VU1_Mixed13", 0, Reason::TwoNaNs},
		{"VU1_Mixed2", 1, Reason::NaNSign},
		{"VU1_Mixed37", 7, Reason::NaNSign},
		{"VU1_Mixed9", 4, Reason::WideInteger},
	};

	std::string Compared(const Case& self, const u32 number, std::string outcome)
	{
		const bool left_out = std::any_of(std::begin(Exceptions), std::end(Exceptions),
			[&](const Exception& one) { return self.name == one.name && number == one.number; });
		return left_out ? "left out\n" : std::move(outcome);
	}

	std::string RunMicro(const Case& self)
	{
		VuMachine& machine = *VuMachine::Get();
		Random random(Checksum(self.instruction.name));
		const bool lower = self.instruction.bits >> 25;
		std::string text;
		for (u32 form = 0; form < 40; form++)
		{
			Program program;
			if (self.instruction.kind == Kind::StatusImmediate) // it has something to read then
			{
				program.push_back({NopUpper, Lower(0x15) | (random() & 0x7FF) | ((random() & 1) << 21)});
				program.resize(6);
			}
			Pair pair;
			(lower ? pair.lower : pair.upper) = Encode(self.instruction, random);
			program.push_back(pair);
			machine.Fill(vuRegs[self.number], random);
			text += Words(program) + Compared(self, form, Describe(machine.Run(self.number, program)));
			if (!machine.Finished())
				text += "never ends\n";
		}
		return text;
	}

	// Pairs of any two instructions behind each other: registers in use, flags on their way, waits.
	std::string RunMixed(const Case& self)
	{
		static const std::vector<Instruction> uppers = Uppers(), lowers = Lowers();
		VuMachine& machine = *VuMachine::Get();
		Random random(self.number);
		std::string text;
		for (u32 turn = 0; turn < 10; turn++)
		{
			Program program(4 + random() % 30);
			for (Pair& pair : program)
			{
				pair.upper = Encode(uppers[random() % uppers.size()], random);
				if (random() % 12 == 0)
				{
					pair.upper |= ImmediateBit;
					pair.lower = InterestingFloat(random);
				}
				else if (random() % 4)
				{
					pair.lower = Encode(lowers[random() % lowers.size()], random);
				}
			}
			machine.Fill(VU1, random);
			text += Words(program) + Compared(self, turn, Describe(machine.Run(1, program)));
		}
		return text;
	}

	// The same as instructions of the main processor.
	std::string RunMacro(const Case& self)
	{
		static const std::vector<Instruction> shared = [] {
			std::vector<Instruction> all = Uppers();
			const std::vector<Instruction> more = SharedLowers();
			all.insert(all.end(), more.begin(), more.end());
			return all;
		}();
		VuMachine& vu = *VuMachine::Get();
		EeMachine& ee = *EeMachine::Get();
		Random random(self.instruction.name ? Checksum(self.instruction.name) : self.number);
		std::string text;
		for (u32 turn = 0; turn < 20; turn++)
		{
			std::vector<u32> words;
			const u32 count = self.instruction.name ? 1 : 2 + random() % 20;
			for (u32 i = 0; i < count; i++)
			{
				const u32 rt = (8 + random() % 8) << 16, fs = (random() % 8) << 11;
				const Instruction& instruction = self.instruction.name ? self.instruction : shared[random() % shared.size()];
				switch (self.instruction.name ? 9 : random() % 12)
				{
					case 0: words.push_back(0x48200000 | rt | fs); break; // QMFC2
					case 1: words.push_back(0x48A00000 | rt | fs); break; // QMTC2
					case 2: words.push_back(0x48400000 | rt | fs | ((random() % 3) * (8u << 11))); break; // CFC2, some of flags
					case 3: words.push_back(0x48C00000 | rt | fs); break; // CTC2
					case 4: words.push_back(0xD8000000 | (28u << 21) | (random() % 8 << 16) | (random() & 0x1F0)); break; // LQC2
					case 5: words.push_back(0xF8000000 | (28u << 21) | (random() % 8 << 16) | (random() & 0x1F0)); break; // SQC2
					default: words.push_back(0x4A000000 | (Encode(instruction, random) & 0x01FFFFFF)); break;
				}
			}
			const u32 pc = ee.Place(words);
			EeMachine::State start = ee.Blank();
			start.cpu.CP0.n.Status.val |= 0x40000000;
			for (u32 i = 1; i < 32; i++)
				for (u32& word : start.cpu.GPR.r[i].UL)
					word = InterestingFloat(random);
			start.cpu.GPR.r[28].UD[0] = EeMachine::DataBase + 0x200;
			for (u8& byte : start.data)
				byte = static_cast<u8>(random());
			vu.Fill(VU0, random);
			VU0.VI[REG_VPU_STAT].UL = 0;
			const EeMachine::State end = ee.RunRecompiler(pc, start);
			for (const u32 word : words)
			{
				char line[12];
				text += (std::snprintf(line, sizeof(line), "%08X ", word), line);
			}
			std::string outcome = Describe(vu.Read(VU0));
			for (u32 i = 8; i < 16; i++)
			{
				char line[60];
				const GPR_reg& value = end.cpu.GPR.r[i];
				std::snprintf(line, sizeof(line), "r%02u %08X %08X %08X %08X\n", i, value.UL[0], value.UL[1], value.UL[2], value.UL[3]);
				outcome += line;
			}
			char line[40];
			outcome += (std::snprintf(line, sizeof(line), "data %08X\n",
						 Checksum(std::string(reinterpret_cast<const char*>(end.data.data()), end.data.size()))), line);
			text += "\n" + Compared(self, turn, std::move(outcome));
		}
		return text;
	}

	constexpr u32 Iaddiu(const u32 it, const u32 is, const u32 value) { return Lower(0x08) | (it << 16) | (is << 11) | (value & 0x7FF); }
	constexpr u32 Isubiu(const u32 it, const u32 is, const u32 value) { return Lower(0x09) | (it << 16) | (is << 11) | (value & 0x7FF); }
	constexpr u32 Branch(const u32 opcode, const u32 it, const u32 is, const s32 pairs)
	{
		return Lower(opcode) | (it << 16) | (is << 11) | (static_cast<u32>(pairs) & 0x7FF);
	}

	// Branches of every kind, and a second one in the first one's delay slot, for each value a register may have.
	std::string RunBranch(const Case& self)
	{
		VuMachine& machine = *VuMachine::Get();
		std::string text;
		const u32 opcodes[] = {0x28, 0x29, 0x2C, 0x2D, 0x2E, 0x2F}; // IBEQ IBNE IBLTZ IBGTZ IBLEZ IBGEZ
		for (const u32 opcode : opcodes)
		{
			for (const u32 other : opcodes)
			{
				for (const u32 value : {0u, 1u, 0x100u, 0x7FFFu, 0x8000u, 0xFFFFu})
				{
					Random random(1);
					machine.Fill(VU1, random);
					Program program(24);
					for (u32 i = 0; i < program.size(); i++)
						program[i].lower = Iaddiu(1 + i % 2, 1 + i % 2, 1u << (i % 11)); // shows which pairs ran
					program[0].lower = Iaddiu(3, 0, 0);
					for (u32 i = 1; i < 6; i++)
						program[i].lower = NopLower;
					VU1.VI[4].UL = value;
					program[6].lower = Branch(opcode, 3, 4, 5);
					if (self.number)
						program[7].lower = Branch(other, 3, 4, 9);
					const Outcome outcome = machine.Run(1, program);
					char line[80];
					std::snprintf(line, sizeof(line), "%02X %02X %04X: %04X %04X%s\n", opcode, other, value, outcome.vi[1], outcome.vi[2],
						machine.Finished() ? "" : " never ends");
					text += line;
				}
			}
		}
		return text;
	}

	std::string RunLoops(const Case& self)
	{
		VuMachine& machine = *VuMachine::Get();
		Random random(7);
		std::string text;
		// A matrix by every vector of the memory, as a game does, with a call and the flags read in the loop.
		for (u32 turn = 0; turn < 10; turn++)
		{
			machine.Fill(VU1, random);
			const u32 fs = 5, body = 3;
			Program program = {
				{NopUpper, Iaddiu(3, 0, 40)}, {NopUpper, Iaddiu(4, 0, 0)}, {NopUpper, Iaddiu(5, 0, 100)},
				{NopUpper, Lower3(0x0D, 0) | (15u << 21) | (fs << 16) | (4u << 11)}, // LQI vf5, (vi4++)
				{},
				{Upper3(0x18) | (15u << 21) | (fs << 16) | (1u << 11), NopLower}, // MULAx
				{Upper3(0x09) | (15u << 21) | (fs << 16) | (2u << 11), Isubiu(3, 3, 1)}, // MADDAy
				{Upper3(0x0A) | (15u << 21) | (fs << 16) | (3u << 11), NopLower}, // MADDAz
				{0x0B | (15u << 21) | (fs << 16) | (4u << 11) | (6u << 6), NopLower}, // MADDw vf6
				{Upper3(0x1F) | (14u << 21) | (6u << 16) | (6u << 11), Lower3(0x0E, 0) | (3u << 23) | (6u << 16)}, // CLIP; DIV
				{}, {}, {},
				{0x1C | (14u << 21) | (6u << 11) | (6u << 6), Lower(0x12) | 0x3F}, // MULq; FCAND
				{NopUpper, Lower(0x40) | 0x30 | (1u << 16) | (6u << 11) | (6u << 6)}, // IADD vi6, vi6, vi1
				{NopUpper, Lower(0x1A) | (7u << 16) | (3u << 11)}, // FMAND
				{NopUpper, Lower3(0x0D, 1) | (15u << 21) | (5u << 16) | (6u << 11)}, // SQI vf6, (vi5++)
				{NopUpper, Branch(0x29, 0, 3, static_cast<s32>(body) - 18)}, {},
				{NopUpper, Lower(0x21) | (15u << 16) | 3}, {NopUpper, Iaddiu(8, 8, 1)}, // BAL
				{NopUpper, Iaddiu(9, 9, 1)}, {NopUpper, Iaddiu(9, 9, 2)}, // where it returns to
				{NopUpper, Iaddiu(10, 10, 1)}, {NopUpper, Iaddiu(10, 10, 1)},
			};
			text += Compared(self, turn, Describe(machine.Run(1, program, turn % 2 ? 50 : 0x8000)));
			text += machine.Finished() ? "" : "never ends\n";
		}
		return text;
	}

	std::vector<Case> Cases()
	{
		std::vector<Case> all;
		for (const Instruction& instruction : Uppers())
			for (const u32 unit : {0u, 1u})
				all.push_back({"VU" + std::to_string(unit) + "_" + instruction.name, RunMicro, instruction, unit});
		for (const Instruction& instruction : Lowers())
			all.push_back({std::string("VU1_") + instruction.name, RunMicro, instruction, 1});
		for (const Instruction& instruction : SharedLowers())
			all.push_back({std::string("VU0_") + instruction.name, RunMicro, instruction, 0});
		for (const Instruction& instruction : Uppers())
			all.push_back({std::string("COP2_") + instruction.name, RunMacro, instruction});
		for (const Instruction& instruction : SharedLowers())
			all.push_back({std::string("COP2_") + instruction.name, RunMacro, instruction});
		for (u32 i = 0; i < 40; i++)
			all.push_back({"VU1_Mixed" + std::to_string(i), RunMixed, {}, i});
		for (u32 i = 0; i < 40; i++)
			all.push_back({"COP2_Mixed" + std::to_string(i), RunMacro, {}, i});
		all.push_back({"VU1_Branches", RunBranch, {}, 0});
		all.push_back({"VU1_BranchesInDelaySlots", RunBranch, {}, 1});
		all.push_back({"VU1_Loops", RunLoops});
		return all;
	}

	void PrintTo(const Case& one, std::ostream* const out) { *out << one.name; }

	// A case knows nothing of those before it: what is on its way in the units, and their memory, counts too.
	std::string RunAlone(const Case& one)
	{
		FPControlRegister::SetCurrent(EmuConfig.Cpu.FPUFPCR); // the units change it only where theirs differs
		CpuMicroVU0.Reset();
		CpuMicroVU1.Reset();
		EeMachine::Get()->StartPage(); // a block ends where its page does, and flags are worked out by the block
		Random random(0);
		VuMachine::Get()->Fill(VU0, random);
		VuMachine::Get()->Fill(VU1, random);
		return one.run(one);
	}

	class VuProgram : public testing::TestWithParam<Case>
	{
	};
} // namespace

TEST_P(VuProgram, SameAsOnX86)
{
	if (!VuMachine::Get())
		GTEST_SKIP() << "no memory for the console";
	const auto found = Expected().find(GetParam().name);
	ASSERT_NE(found, Expected().end());
	EXPECT_EQ(Checksum(RunAlone(GetParam())), found->second)
		<< "VuOutcomes.DISABLED_Write writes both out; compare vu-outcomes.txt with that of x86";
}

INSTANTIATE_TEST_SUITE_P(All, VuProgram, testing::ValuesIn(Cases()), [](const auto& info) { return info.param.name; });

// Into the working directory: every outcome in full, and the table that goes into the source when it was run on x86.
TEST(VuOutcomes, DISABLED_Write)
{
	ASSERT_NE(VuMachine::Get(), nullptr);
	FILE* const outcomes = std::fopen("vu-outcomes.txt", "w");
	FILE* const table = std::fopen("vu_expected.inl", "w");
	ASSERT_TRUE(outcomes && table);
	for (const Case& one : Cases())
	{
		std::fprintf(outcomes, "== %s\n", one.name.c_str());
		std::fflush(outcomes);
		const std::string text = RunAlone(one);
		std::fputs(text.c_str(), outcomes);
		std::fprintf(table, "{\"%s\", 0x%08X},\n", one.name.c_str(), Checksum(text));
	}
	std::fclose(outcomes);
	std::fclose(table);
}
