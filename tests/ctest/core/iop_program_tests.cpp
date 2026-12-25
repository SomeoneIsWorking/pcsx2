// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "EeMachine.h"

#include "pcsx2/IopHw.h"
#include "pcsx2/IopMem.h"
#include "pcsx2/R3000A.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <random>
#include <span>
#include <string>
#include <vector>

// The second processor's recompiler against its interpreter: every instruction, then what only a whole program shows.
namespace
{
	using Random = std::mt19937;
	using Words = std::vector<u32>;

	constexpr u32 CodeBase = 0x00100000, CodeSize = 0x00040000;
	constexpr u32 DataBase = 0x00150000, DataSize = 0x1000;
	constexpr u32 Done = 0x00160000; // a program is over when it jumps here
	constexpr u32 Handler = 0x80; // of exceptions

	enum : u8 { Zero = 0, V0 = 2, V1 = 3, A0 = 4, A1 = 5, T0 = 8, T1 = 9, T2 = 10, S0 = 16, K0 = 26, K1 = 27, Pointer = 28, Ra = 31 };

	constexpr u32 R(const u32 function, const u32 rd, const u32 rs, const u32 rt, const u32 sa = 0)
	{
		return (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | function;
	}
	constexpr u32 I(const u32 opcode, const u32 rt, const u32 rs, const u32 immediate)
	{
		return (opcode << 26) | (rs << 21) | (rt << 16) | (immediate & 0xFFFF);
	}
	constexpr u32 Nop = 0;
	constexpr u32 Addiu(const u32 rt, const u32 rs, const s32 value) { return I(0x09, rt, rs, static_cast<u32>(value)); }
	constexpr u32 Addu(const u32 rd, const u32 rs, const u32 rt) { return R(0x21, rd, rs, rt); }
	constexpr u32 Lui(const u32 rt, const u32 value) { return I(0x0F, rt, 0, value); }
	constexpr u32 Ori(const u32 rt, const u32 rs, const u32 value) { return I(0x0D, rt, rs, value); }
	constexpr u32 Sw(const u32 rt, const u32 at, const u32 rs) { return I(0x2B, rt, rs, at); }
	constexpr u32 Lw(const u32 rt, const u32 at, const u32 rs) { return I(0x23, rt, rs, at); }
	constexpr u32 Beq(const u32 rs, const u32 rt, const s32 words) { return I(0x04, rt, rs, static_cast<u32>(words)); }
	constexpr u32 Bne(const u32 rs, const u32 rt, const s32 words) { return I(0x05, rt, rs, static_cast<u32>(words)); }
	constexpr u32 J(const u32 address) { return 0x08000000 | ((address >> 2) & 0x03FFFFFF); }
	constexpr u32 Jal(const u32 address) { return 0x0C000000 | ((address >> 2) & 0x03FFFFFF); }
	constexpr u32 Jr(const u32 rs) { return R(0x08, 0, rs, 0); }
	constexpr u32 Jalr(const u32 rd, const u32 rs) { return R(0x09, rd, rs, 0); }
	constexpr u32 Syscall = 0x0C, Break = 0x0D, Rfe = 0x42000010;
	constexpr u32 Mfc0(const u32 rt, const u32 rd) { return 0x40000000 | (rt << 16) | (rd << 11); }

	struct State
	{
		psxRegisters registers;
		std::array<u8, DataSize> data;
	};

	class IopMachine
	{
	public:
		static constexpr s32 Time = 8 * 20000; // in cycles of the main processor

		static IopMachine* Get()
		{
			if (!EeMachine::Get())
				return nullptr;
			static IopMachine machine;
			return &machine;
		}

		State Blank() const
		{
			State state{};
			state.registers.CP0.n.Status = 0x10900000 & ~0x00400000; // exceptions go to the memory
			state.registers.CP0.n.PRid = 0x1f;
			state.registers.GPR.r[Pointer] = DataBase + 0x400;
			return state;
		}

		void Write(const u32 address, const u32 word) { std::memcpy(&iopMem->Main[address], &word, 4); }

		u32 Place(const std::span<const u32> words)
		{
			const u32 size = static_cast<u32>(words.size() + 2) * 4;
			if (m_next + size > CodeBase + CodeSize)
				Reset();
			const u32 pc = m_next;
			for (u32 i = 0; i < words.size(); i++)
				Write(pc + i * 4, words[i]);
			Write(pc + size - 8, J(Done));
			Write(pc + size - 4, 0);
			m_next += size;
			return pc;
		}

		void Reset()
		{
			psxRec.Reset();
			m_next = CodeBase;
		}

		State Run(R3000Acpu& cpu, const u32 pc, const State& start, const s32 time = Time)
		{
			R3000Acpu* const before = psxCpu;
			psxCpu = &cpu;
			psxRegs = start.registers;
			psxRegs.pc = pc;
			psxRegs.cycle = 0x10000;
			psxRegs.iopNextEventCycle = psxRegs.cycle + 0x1000000;
			psxNextStartCounter = static_cast<u32>(psxRegs.cycle);
			psxNextDeltaCounter = 0x1000000;
			std::memcpy(&iopMem->Main[DataBase], start.data.data(), DataSize);
			m_left = cpu.ExecuteBlock(time);
			psxCpu = before;
			State state{psxRegs, {}};
			std::memcpy(state.data.data(), &iopMem->Main[DataBase], DataSize);
			return state;
		}

		// What was left of the time after the last run.
		s32 Left() const { return m_left; }

	private:
		IopMachine()
		{
			psxRec.Reserve();
			Reset();
			for (const u32 address : {Done, Handler})
			{
				Write(address, J(address));
				Write(address + 4, 0);
			}
		}
		~IopMachine() { psxRec.Shutdown(); }

		u32 m_next = CodeBase;
		s32 m_left = 0;
	};

	std::string Difference(const State& expected, const State& actual)
	{
		std::string text;
		const auto word = [&text](const std::string& name, const u32 want, const u32 have) {
			char line[100];
			if (want != have && text.size() < 400)
				text += (std::snprintf(line, sizeof(line), " %s %08X not %08X;", name.c_str(), have, want), line);
		};
		for (u32 i = 0; i < 34; i++) // with HI and LO
			word("r" + std::to_string(i), expected.registers.GPR.r[i], actual.registers.GPR.r[i]);
		for (u32 i = 0; i < 32; i++)
			word("cop0 " + std::to_string(i), expected.registers.CP0.r[i], actual.registers.CP0.r[i]);
		word("pc", expected.registers.pc, actual.registers.pc);
		for (u32 i = 0; i < DataSize; i += 4)
		{
			u32 want, have;
			std::memcpy(&want, &expected.data[i], 4);
			std::memcpy(&have, &actual.data[i], 4);
			word("data+" + std::to_string(i), want, have);
		}
		return text;
	}

	enum class Kind : u8 { ThreeRegisters, Shift, Immediate, Memory, FromCop0, ToCop0 };
	struct Instruction
	{
		const char* name;
		Kind kind;
		u32 bits;
	};
	constexpr Instruction Instructions[] = {
		{"ADD", Kind::ThreeRegisters, 0x20}, {"ADDU", Kind::ThreeRegisters, 0x21}, {"SUB", Kind::ThreeRegisters, 0x22},
		{"SUBU", Kind::ThreeRegisters, 0x23}, {"AND", Kind::ThreeRegisters, 0x24}, {"OR", Kind::ThreeRegisters, 0x25},
		{"XOR", Kind::ThreeRegisters, 0x26}, {"NOR", Kind::ThreeRegisters, 0x27}, {"SLT", Kind::ThreeRegisters, 0x2A},
		{"SLTU", Kind::ThreeRegisters, 0x2B}, {"SLLV", Kind::ThreeRegisters, 0x04}, {"SRLV", Kind::ThreeRegisters, 0x06},
		{"SRAV", Kind::ThreeRegisters, 0x07}, {"MFHI", Kind::ThreeRegisters, 0x10}, {"MTHI", Kind::ThreeRegisters, 0x11},
		{"MFLO", Kind::ThreeRegisters, 0x12}, {"MTLO", Kind::ThreeRegisters, 0x13}, {"MULT", Kind::ThreeRegisters, 0x18},
		{"MULTU", Kind::ThreeRegisters, 0x19}, {"DIV", Kind::ThreeRegisters, 0x1A}, {"DIVU", Kind::ThreeRegisters, 0x1B},
		{"SLL", Kind::Shift, 0x00}, {"SRL", Kind::Shift, 0x02}, {"SRA", Kind::Shift, 0x03},
		{"ADDI", Kind::Immediate, 0x08u << 26}, {"ADDIU", Kind::Immediate, 0x09u << 26}, {"SLTI", Kind::Immediate, 0x0Au << 26},
		{"SLTIU", Kind::Immediate, 0x0Bu << 26}, {"ANDI", Kind::Immediate, 0x0Cu << 26}, {"ORI", Kind::Immediate, 0x0Du << 26},
		{"XORI", Kind::Immediate, 0x0Eu << 26}, {"LUI", Kind::Immediate, 0x0Fu << 26},
		{"LB", Kind::Memory, 0x20u << 26}, {"LH", Kind::Memory, 0x21u << 26}, {"LWL", Kind::Memory, 0x22u << 26},
		{"LW", Kind::Memory, 0x23u << 26}, {"LBU", Kind::Memory, 0x24u << 26}, {"LHU", Kind::Memory, 0x25u << 26},
		{"LWR", Kind::Memory, 0x26u << 26}, {"SB", Kind::Memory, 0x28u << 26}, {"SH", Kind::Memory, 0x29u << 26},
		{"SWL", Kind::Memory, 0x2Au << 26}, {"SW", Kind::Memory, 0x2Bu << 26}, {"SWR", Kind::Memory, 0x2Eu << 26},
		{"MFC0", Kind::FromCop0, 0x40000000}, {"MTC0", Kind::ToCop0, 0x40800000}, {"RFE", Kind::ToCop0, Rfe},
	};

	u32 Encode(const Instruction& instruction, Random& random)
	{
		const auto any = [&random]() -> u32 { return random() % 5 == 0 ? 0 : 2 + random() % 14; };
		switch (instruction.kind)
		{
			case Kind::ThreeRegisters: return instruction.bits | R(0, any(), any(), any());
			case Kind::Shift: return instruction.bits | R(0, any(), 0, any(), random() % 32);
			case Kind::Immediate:
			{
				const u32 rt = any();
				// To register zero from register zero it is a module's call.
				return instruction.bits | I(0, rt, rt ? any() : 2, random());
			}
			case Kind::Memory:
			{
				const u32 opcode = instruction.bits >> 26;
				const u32 mask = (opcode == 0x23 || opcode == 0x2B) ? 3 : (opcode == 0x21 || opcode == 0x25 || opcode == 0x29) ? 1 : 0;
				return instruction.bits | I(0, any(), Pointer, ((random() % 0x600) - 0x300) & ~mask);
			}
			case Kind::FromCop0: return instruction.bits | R(0, 12 + random() % 4, 0, any());
			case Kind::ToCop0: return instruction.bits == Rfe ? Rfe : (instruction.bits | R(0, 14, 0, any()));
		}
		return 0;
	}

	class IopInstruction : public testing::TestWithParam<Instruction>
	{
	};

	class IopProgram : public testing::Test
	{
	protected:
		void SetUp() override
		{
			machine = IopMachine::Get();
			if (!machine)
				GTEST_SKIP() << "no memory for the console";
		}

		// Runs both, compares them, and gives what the recompiler left.
		State Same(const u32 pc, const State& start)
		{
			const State expected = machine->Run(psxInt, pc, start);
			const State actual = machine->Run(psxRec, pc, start);
			EXPECT_EQ(expected.registers.pc, Done);
			EXPECT_EQ(Difference(expected, actual), "");
			return actual;
		}
		State Same(const Words& words) { return Same(machine->Place(words), machine->Blank()); }

		// Cycles of the one block at `pc`: with less time than it takes, the processor stops behind it.
		u64 BlockCycles(const u32 pc) { return machine->Run(psxRec, pc, machine->Blank(), 1).registers.cycle - 0x10000; }

		// A handler that counts in k0 and goes on after the instruction.
		void PlaceHandler()
		{
			const Words words = {Addiu(K0, K0, 1), Mfc0(K1, 14), Mfc0(A1, 13), Addiu(K1, K1, 4), Jr(K1), Rfe};
			for (u32 i = 0; i < words.size(); i++)
				machine->Write(Handler + i * 4, words[i]);
			psxRec.Clear(Handler, static_cast<u32>(words.size()));
		}

		IopMachine* machine = nullptr;
	};
} // namespace

TEST_P(IopInstruction, SameAsTheInterpreter)
{
	IopMachine* const machine = IopMachine::Get();
	if (!machine)
		GTEST_SKIP() << "no memory for the console";

	constexpr u32 values[] = {0, 1, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 0x8000, 0x7FFF, 0xFFFF8000, 31, 32};
	Random random(0x3000);
	u32 wrong = 0;
	for (u32 form = 0; form < 40; form++)
	{
		const u32 word = Encode(GetParam(), random);
		const u32 pc = machine->Place({&word, 1});
		for (u32 turn = 0; turn < 10; turn++)
		{
			State start = machine->Blank();
			for (u32 i = 1; i < 34; i++)
				if (i != Pointer)
					start.registers.GPR.r[i] = random() % 3 ? random() : values[random() % std::size(values)];
			start.registers.CP0.n.Status |= random() & 0x3F;
			start.registers.CP0.n.Cause = random();
			for (u8& byte : start.data)
				byte = static_cast<u8>(random());
			const State expected = machine->Run(psxInt, pc, start, 8 * 20);
			ASSERT_EQ(expected.registers.pc, Done);
			const std::string difference = Difference(expected, machine->Run(psxRec, pc, start, 8 * 200));
			if (!difference.empty() && wrong++ < 5)
				ADD_FAILURE() << GetParam().name << std::hex << " " << word << difference;
		}
	}
	EXPECT_EQ(wrong, 0u);
}

INSTANTIATE_TEST_SUITE_P(All, IopInstruction, testing::ValuesIn(Instructions), [](const auto& info) { return std::string(info.param.name); });

TEST_F(IopProgram, Loop)
{
	const State end = Same({Addiu(T0, 0, 100), Addu(V0, V0, T0), Addiu(T0, T0, -1), Bne(T0, 0, -3), Addiu(V1, V1, 1)});
	EXPECT_EQ(end.registers.GPR.r[V0], 5050u);
	EXPECT_EQ(end.registers.GPR.r[V1], 100u);
}

TEST_F(IopProgram, EveryBranchBothWays)
{
	const u32 branches[] = {I(4, T1, T0, 2), I(5, T1, T0, 2), I(6, 0, T0, 2), I(7, 0, T0, 2), I(1, 0, T0, 2), I(1, 1, T0, 2),
		I(1, 0x10, T0, 2), I(1, 0x11, T0, 2)};
	for (const u32 branch : branches)
	{
		const u32 pc = machine->Place(Words{branch, Addiu(V0, V0, 1), Addiu(V0, V0, 16), Addiu(V0, V0, 256)});
		for (const u32 left : {0u, 1u, 0x80000000u, 0xFFFFFFFFu})
		{
			for (const u32 right : {0u, 1u})
			{
				State start = machine->Blank();
				start.registers.GPR.r[T0] = left;
				start.registers.GPR.r[T1] = right;
				Same(pc, start);
			}
		}
	}
}

TEST_F(IopProgram, DelaySlotChangesWhatTheBranchReads)
{
	const State taken = Same({Beq(T0, 0, 2), Addiu(T0, T0, 1), Addiu(V0, 0, 5), Nop});
	EXPECT_EQ(taken.registers.GPR.r[V0], 0u);
	// jr and jalr go where the register led before the delay slot, even when the link lands in it.
	const u32 routine = machine->Place(Words{Addiu(V0, V0, 7), Jr(Ra), Addiu(V1, V1, 1)});
	Same({Lui(T0, routine >> 16), Ori(T0, T0, routine & 0xFFFF), Jalr(Ra, T0), Addiu(T0, 0, 0), Nop});
}

TEST_F(IopProgram, Calls)
{
	const u32 routine = machine->Place(Words{Addu(V0, V0, A0), Jr(Ra), Addiu(V1, V1, 1)});
	const State end = Same({Addiu(A0, 0, 3), Jal(routine), Nop, Jal(routine), Addiu(A0, 0, 4), Nop});
	EXPECT_EQ(end.registers.GPR.r[V0], 7u);
	EXPECT_EQ(end.registers.GPR.r[V1], 2u);
}

TEST_F(IopProgram, LongerThanABlock)
{
	Words words;
	for (u32 i = 0; i < 3000; i++)
		words.push_back(i % 2 ? Addiu(V0, V0, static_cast<s32>(i)) : Addu(V1, V1, V0));
	Same(words);
}

// The same words through each of the three mirrors of the memory.
TEST_F(IopProgram, Mirrors)
{
	const u32 pc = machine->Place(Words{Addiu(V0, V0, 1), Nop});
	for (const u32 mirror : {0u, 0x80000000u, 0xA0000000u})
	{
		State end = machine->Run(psxRec, pc | mirror, machine->Blank());
		EXPECT_EQ(end.registers.GPR.r[V0], 1u);
	}
	machine->Write(pc, Addiu(V0, V0, 2));
	psxRec.Clear(pc, 1); // writes come with the physical address
	for (const u32 mirror : {0u, 0x80000000u, 0xA0000000u})
		EXPECT_EQ(machine->Run(psxRec, pc | mirror, machine->Blank()).registers.GPR.r[V0], 2u);
}

TEST_F(IopProgram, WritesItsOwnCode)
{
	const u32 pc = machine->Place(Words{Addiu(V0, V0, 1), Jr(Ra), Nop});
	const u32 other = Addiu(V0, V0, 100);
	const State end = machine->Run(psxRec, machine->Place(Words{Lui(T0, pc >> 16), Ori(T0, T0, pc & 0xFFFF), Jal(pc),
											   Lui(T1, other >> 16), Ori(T1, T1, other & 0xFFFF), Sw(T1, 0, T0), Jal(pc), Nop, Nop}),
		machine->Blank());
	EXPECT_EQ(end.registers.pc, Done);
	EXPECT_EQ(end.registers.GPR.r[V0], 101u);
}

TEST_F(IopProgram, ClearAnywhereInABlock)
{
#ifdef ARCH_X86
	GTEST_SKIP() << "x86 clears a block only when its first word is written";
#endif
	for (u32 at = 0; at < 6; at++)
	{
		const u32 pc = machine->Place(Words(6, Addiu(V0, V0, 1)));
		EXPECT_EQ(machine->Run(psxRec, pc, machine->Blank()).registers.GPR.r[V0], 6u);
		machine->Write(pc + at * 4, Addiu(V0, V0, 100));
		psxRec.Clear(pc + at * 4, 1);
		EXPECT_EQ(machine->Run(psxRec, pc, machine->Blank()).registers.GPR.r[V0], 105u) << at;
	}
}

// A block that others lead into directly.
TEST_F(IopProgram, ClearBehindALink)
{
	const u32 pc = machine->Place(Words{Addiu(T0, 0, 1), Beq(0, 0, 1), Nop, Addiu(V0, V0, 1), Nop});
	EXPECT_EQ(machine->Run(psxRec, pc, machine->Blank()).registers.GPR.r[V0], 1u);
	EXPECT_EQ(machine->Run(psxRec, pc, machine->Blank()).registers.GPR.r[V0], 1u);
	machine->Write(pc + 12, Addiu(V0, V0, 50));
	psxRec.Clear(pc + 12, 1);
	EXPECT_EQ(machine->Run(psxRec, pc, machine->Blank()).registers.GPR.r[V0], 50u);
}

TEST_F(IopProgram, Exceptions)
{
	PlaceHandler();
	for (const u32 word : {Syscall, Break})
	{
		const State end = Same({Addiu(V0, V0, 1), word, Addiu(V0, V0, 1), word, Addiu(V0, V0, 1)});
		EXPECT_EQ(end.registers.GPR.r[K0], 2u);
		EXPECT_EQ(end.registers.GPR.r[V0], 3u);
	}
}

TEST_F(IopProgram, ExceptionInADelaySlot)
{
#ifdef ARCH_X86
	GTEST_SKIP() << "x86 gives the delay slot's own address and leaves the flag out, which the PS2 does not";
#endif
	// The handler goes on behind the delay slot. The interpreter forgets the exception and follows the branch.
	const Words handler = {Mfc0(K0, 14), Mfc0(A1, 13), Addiu(K0, K0, 8), Jr(K0), Rfe};
	for (u32 i = 0; i < handler.size(); i++)
		machine->Write(Handler + i * 4, handler[i]);
	psxRec.Clear(Handler, static_cast<u32>(handler.size()));
	const u32 pc = machine->Place(Words{Addiu(V0, 0, 1), Beq(0, 0, 2), Syscall, Addiu(V0, V0, 1), Addiu(V0, V0, 1)});
	const State end = machine->Run(psxRec, pc, machine->Blank());
	EXPECT_EQ(end.registers.pc, Done);
	EXPECT_EQ(end.registers.CP0.n.EPC, pc + 4);
	EXPECT_EQ(end.registers.CP0.n.Cause & 0x8000007F, 0x80000020u);
	EXPECT_EQ(end.registers.GPR.r[V0], 3u);
}

TEST_F(IopProgram, Cycles)
{
	EXPECT_EQ(BlockCycles(machine->Place(Words{Addiu(V0, 0, 1), Addiu(V0, 0, 1), Addiu(V0, 0, 1)})), 5u); // with the jump
	EXPECT_EQ(BlockCycles(machine->Place(Words{R(0x18, 0, T0, T1)})), 3u + 7);
	EXPECT_EQ(BlockCycles(machine->Place(Words{R(0x1A, 0, T0, T1)})), 3u + 40);
	EXPECT_EQ(machine->Left(), 1 - 8 * 43);
	// Both ways out of a branch count the delay slot once.
	const u32 pc = machine->Place(Words{Beq(T0, 0, 3), R(0x18, 0, T0, T1), Nop, Nop, Nop});
	EXPECT_EQ(BlockCycles(pc), 9u);
	State start = machine->Blank();
	start.registers.GPR.r[T0] = 1;
	EXPECT_EQ(machine->Run(psxRec, pc, start, 1).registers.cycle - 0x10000, 9u);
}

// A loop that waits takes the time that is left at once, and no more.
TEST_F(IopProgram, WaitLoop)
{
	const State end = machine->Run(psxRec, Done, machine->Blank(), 8 * 1000);
	EXPECT_EQ(end.registers.pc, Done);
	EXPECT_EQ(end.registers.cycle - 0x10000, 1000u);
	EXPECT_EQ(machine->Left(), 0);
	// Called with a few cycles too many run already, it goes on to the next event: so does x86, and the game's whole timing
	// follows from it.
	EXPECT_EQ(machine->Run(psxRec, Done, machine->Blank(), -1).registers.cycle - 0x10000, 0x1000000u);
}

// The time that a PS1 program's slower clock leaves is kept for the next turn.
TEST_F(IopProgram, SlowerClock)
{
	psxHu32(HW_ICFG) |= 8;
	machine->Reset();
	const u32 pc = machine->Place(Words{Addiu(V0, 0, 1), Addiu(V0, 0, 1), Addiu(V0, 0, 1)});
	const State end = machine->Run(psxRec, pc, machine->Blank(), 1);
	psxHu32(HW_ICFG) &= ~8u;
	machine->Reset();
	EXPECT_EQ(machine->Left(), 1 - 5 * 1280 / 147);
	EXPECT_EQ(end.registers.iopCycleEECarry, 5u * 1280 % 147);
}

// A module's call that nothing here carries out goes to the module.
TEST_F(IopProgram, ImportWithoutACarrier)
{
	const u32 routine = machine->Place(Words{Jr(Ra), Addiu(V0, V0, 7)});
	const Words table = {0x41E00000, 0, 0x101, 0x74736574 /* test */, 0, J(routine), 0x24000004};
	const u32 stub = machine->Place(table) + 5 * 4;
	const State end = machine->Run(psxRec, machine->Place(Words{Jal(stub), Nop, Nop}), machine->Blank());
	EXPECT_EQ(end.registers.pc, Done);
	EXPECT_EQ(end.registers.GPR.r[V0], 7u);
}

// Blocks are translated again after a reset.
TEST_F(IopProgram, Reset)
{
	const u32 pc = machine->Place(Words{Addiu(V0, V0, 1), Nop});
	for (u32 i = 0; i < 3; i++)
	{
		machine->Reset();
		EXPECT_EQ(machine->Run(psxRec, pc, machine->Blank()).registers.GPR.r[V0], 1u);
	}
	machine->Reset(); // the next program lies here
}
