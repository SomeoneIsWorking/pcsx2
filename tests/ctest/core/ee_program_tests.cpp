// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "EeMachine.h"

#include "pcsx2/AVPE/GuestClock.h"
#include "pcsx2/Memory.h"

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

// Whole programs: branches with their delay slots, blocks that lead into each other, code that is written over, cycles
// and exceptions.
namespace
{
	using State = EeMachine::State;
	using Words = std::vector<u32>;

	constexpr u32 V0 = 2, V1 = 3, A0 = 4, A1 = 5, T0 = 8, T1 = 9, T2 = 10, RA = 31;

	constexpr u32 I(const u32 opcode, const u32 rt, const u32 rs, const s32 immediate)
	{
		return (opcode << 26) | (rs << 21) | (rt << 16) | (static_cast<u32>(immediate) & 0xFFFF);
	}
	constexpr u32 Nop = 0;
	constexpr u32 Addiu(const u32 rt, const u32 rs, const s32 value) { return I(0x09, rt, rs, value); }
	constexpr u32 Lui(const u32 rt, const u32 value) { return I(0x0F, rt, 0, static_cast<s32>(value)); }
	constexpr u32 Ori(const u32 rt, const u32 rs, const u32 value) { return I(0x0D, rt, rs, static_cast<s32>(value)); }
	constexpr u32 Addu(const u32 rd, const u32 rs, const u32 rt) { return (rs << 21) | (rt << 16) | (rd << 11) | 0x21; }
	constexpr u32 Beq(const u32 rs, const u32 rt, const s32 words) { return I(0x04, rt, rs, words); }
	constexpr u32 Bne(const u32 rs, const u32 rt, const s32 words) { return I(0x05, rt, rs, words); }
	constexpr u32 Lw(const u32 rt, const u32 rs, const s32 at) { return I(0x23, rt, rs, at); }
	constexpr u32 Sw(const u32 rt, const u32 rs, const s32 at) { return I(0x2B, rt, rs, at); }
	constexpr u32 J(const u32 to) { return 0x08000000 | ((to >> 2) & 0x03FFFFFF); }
	constexpr u32 Jal(const u32 to) { return 0x0C000000 | ((to >> 2) & 0x03FFFFFF); }
	constexpr u32 Jr(const u32 rs) { return (rs << 21) | 0x08; }
	constexpr u32 Jalr(const u32 rd, const u32 rs) { return (rs << 21) | (rd << 11) | 0x09; }
	constexpr u32 Syscall = 0x0C, Break = 0x0D;
	constexpr u32 Mfc0(const u32 rt, const u32 from) { return 0x40000000 | (rt << 16) | (from << 11); }
	constexpr u32 Mtc0(const u32 rt, const u32 to) { return 0x40800000 | (rt << 16) | (to << 11); }
	constexpr u32 Ei = 0x42000038, Di = 0x42000039, Eret = 0x42000018;

	class EeProgram : public testing::Test
	{
	protected:
		void SetUp() override
		{
			machine = EeMachine::Get();
			if (!machine)
				GTEST_SKIP() << "no memory for the console";
			machine->Reset();
			start = machine->Blank();
		}

		// Runs it both ways that the recompiler has and in the interpreter, and gives back the first.
		State Compare(const Words& words)
		{
			const u32 pc = machine->Place(words);
			const State expected = machine->RunInterpreter(pc, start);
			EXPECT_TRUE(machine->Finished()) << "in the interpreter";
			const State linked = machine->RunLinked(pc, start);
			EXPECT_TRUE(machine->Finished()) << "linked, at " << std::hex << linked.cpu.pc;
			const State stepped = machine->RunRecompiler(pc, start);
			EXPECT_TRUE(machine->Finished()) << "stepped, at " << std::hex << stepped.cpu.pc;
			Same(expected, linked, "linked");
			Same(expected, stepped, "stepped");
			return stepped;
		}

		static void Same(const State& expected, const State& actual, const char* how)
		{
			for (u32 i = 0; i < 32; i++)
			{
				EXPECT_EQ(expected.cpu.GPR.r[i].UD[0], actual.cpu.GPR.r[i].UD[0]) << how << ", r" << i;
				EXPECT_EQ(expected.cpu.GPR.r[i].UD[1], actual.cpu.GPR.r[i].UD[1]) << how << ", r" << i;
			}
			EXPECT_EQ(expected.cpu.CP0.n.EPC, actual.cpu.CP0.n.EPC) << how;
			EXPECT_EQ(expected.cpu.CP0.n.Cause, actual.cpu.CP0.n.Cause) << how;
			EXPECT_EQ(expected.cpu.CP0.n.Status.val, actual.cpu.CP0.n.Status.val) << how;
			EXPECT_EQ(expected.data, actual.data) << how;
		}

		static u64 Value(const State& state, const u32 reg) { return state.cpu.GPR.r[reg].UD[0]; }
		static u64 Cycles(const State& state) { return state.cpu.cycle - EeMachine::StartCycle; }

		EeMachine* machine = nullptr;
		State start;
	};
} // namespace

TEST_F(EeProgram, Loop)
{
	const State end = Compare({Addiu(T0, 0, 5), Addu(V0, V0, T0), Addiu(T0, T0, -1), Bne(T0, 0, -3), Addiu(V1, V1, 2)});
	EXPECT_EQ(Value(end, V0), 15u);
	EXPECT_EQ(Value(end, V1), 10u);
}

TEST_F(EeProgram, EveryBranch)
{
	struct Branch
	{
		const char* name;
		u32 bits;
	};
	const u32 rs = A0 << 21, rt = A1 << 16;
	const Branch branches[] = {{"BEQ", (0x04u << 26) | rs | rt}, {"BNE", (0x05u << 26) | rs | rt}, {"BLEZ", (0x06u << 26) | rs},
		{"BGTZ", (0x07u << 26) | rs}, {"BEQL", (0x14u << 26) | rs | rt}, {"BNEL", (0x15u << 26) | rs | rt},
		{"BLEZL", (0x16u << 26) | rs}, {"BGTZL", (0x17u << 26) | rs}, {"BLTZ", (0x01u << 26) | rs},
		{"BGEZ", (0x01u << 26) | rs | (1 << 16)}, {"BLTZL", (0x01u << 26) | rs | (2 << 16)},
		{"BGEZL", (0x01u << 26) | rs | (3 << 16)}, {"BLTZAL", (0x01u << 26) | rs | (0x10 << 16)},
		{"BGEZAL", (0x01u << 26) | rs | (0x11 << 16)}, {"BLTZALL", (0x01u << 26) | rs | (0x12 << 16)},
		{"BGEZALL", (0x01u << 26) | rs | (0x13 << 16)}, {"BC1F", 0x45000000}, {"BC1T", 0x45010000}, {"BC1FL", 0x45020000},
		{"BC1TL", 0x45030000}, {"BC0F", 0x41000000}, {"BC0T", 0x41010000}, {"BC0FL", 0x41020000}, {"BC0TL", 0x41030000}};
	const s16 values[][2] = {{0, 0}, {1, 1}, {-1, 1}, {1, -1}, {-5, -5}, {7, 0}};
	for (const Branch& branch : branches)
	{
		for (const auto& value : values)
		{
			SCOPED_TRACE(std::string(branch.name) + " " + std::to_string(value[0]) + " " + std::to_string(value[1]));
			for (const bool known : {false, true})
			{
				start.cpu.GPR.r[A0].SD[0] = value[0];
				start.cpu.GPR.r[A1].SD[0] = value[1];
				start.fpu.fprc[31] = value[0] == 1 ? 0x01800001 : 0x01000001;
				// The delay slot writes over what the branch compared.
				Compare({known ? Addiu(A0, 0, value[0]) : Nop, known ? Addiu(A1, 0, value[1]) : Nop, branch.bits | 3,
					Addiu(A0, A1, 9), Addiu(V0, V0, 1), Addiu(V0, V0, 2), Addiu(V1, V1, 4)});
			}
		}
	}
}

TEST_F(EeProgram, TheWholeRegisterDecides)
{
	start.cpu.GPR.r[A0].UD[0] = 0x100000000;
	Compare({Beq(A0, 0, 2), Nop, Addiu(V0, 0, 1), I(0x07, 0, A0, 2), Nop, Addiu(V1, 0, 1)});
	start.cpu.GPR.r[A0].UD[0] = 0x8000000000000000;
	Compare({Beq(A0, 0, 2), Nop, Addiu(V0, 0, 1), I(0x07, 0, A0, 2), Nop, Addiu(V1, 0, 1)});
}

TEST_F(EeProgram, Calls)
{
	const u32 function = machine->Place(Words{Addiu(V0, V0, 7), Jr(RA), Addiu(RA, 0, 12)});
	const State end = Compare({Jal(function), Addiu(A0, RA, 0), Addu(T0, V0, V0), Lui(T1, function >> 16),
		Ori(T1, T1, function & 0xFFFF), Jalr(RA, T1), Addiu(T1, 0, 1), Addiu(A1, V0, 1)});
	EXPECT_EQ(Value(end, V0), 14u);
	EXPECT_EQ(Value(end, T0), 14u);
	EXPECT_EQ(Value(end, A1), 15u);

	start.cpu.GPR.r[T2].UD[0] = function;
	Compare({Jalr(T2, T2), Addiu(RA, T2, 0), Nop});
}

TEST_F(EeProgram, LinkBeforeTheRegisterIsRead)
{
	Compare({I(0x01, 0x11, RA, 2), Nop, Addiu(V0, 0, 1), Nop}); // BGEZAL ra
}

TEST_F(EeProgram, ManyInstructions)
{
	// More than a page: it is split, and the parts lead into each other.
	Words words;
	for (u32 i = 0; i < 3000; i++)
		words.push_back(Addu(V0 + i % 6, V0 + (i * 7) % 6, V0 + (i * 5 + 1) % 6));
	for (u32 i = 0; i < 6; i++)
		start.cpu.GPR.r[V0 + i].UD[0] = 0x1234567 * (i + 1);
	const u32 pc = machine->Place(words);
	const State linked = machine->RunLinked(pc, start);
	EXPECT_TRUE(machine->Finished());
	State expected = start;
	for (const u32 word : words)
	{
		const auto low = [&](u32 reg) { return expected.cpu.GPR.r[reg & 31].UL[0]; };
		expected.cpu.GPR.r[(word >> 11) & 31].SD[0] = static_cast<s32>(low(word >> 21) + low(word >> 16));
	}
	Same(expected, linked, "linked");
}

// A block goes when any of its words is written, not only the first: what the game's own calls rely on.
TEST_F(EeProgram, ClearedAnywhere)
{
	for (const u32 changed : {0u, 1u, 3u, 5u})
	{
		SCOPED_TRACE(changed);
		const Words words(6, Addiu(V0, V0, 1));
		const u32 pc = machine->Place(words);
		EXPECT_EQ(Value(machine->RunLinked(pc, start), V0), 6u);
		machine->Write(pc + changed * 4, Addiu(V0, V0, 100));
		recCpu.Clear(pc + changed * 4, 1);
		EXPECT_EQ(Value(machine->RunLinked(pc, start), V0), 105u);
	}
}

TEST_F(EeProgram, ClearedBehindALink)
{
	const u32 second = machine->Place(Words{Addiu(V0, V0, 1), Addiu(V0, V0, 1)});
	const u32 first = machine->Place(Words{J(second), Addiu(V0, V0, 1)});
	EXPECT_EQ(Value(machine->RunLinked(first, start), V0), 3u);
	EXPECT_EQ(Value(machine->RunLinked(first, start), V0), 3u);
	machine->Write(second + 4, Addiu(V0, V0, 50));
	recCpu.Clear(second + 4, 1);
	EXPECT_EQ(Value(machine->RunLinked(first, start), V0), 52u);
	EXPECT_EQ(Value(machine->RunLinked(first, start), V0), 52u);
}

TEST_F(EeProgram, ClearingLeavesTheNeighbours)
{
	const u32 before = machine->Place(Words{Addiu(V0, V0, 1)});
	const u32 after = machine->Place(Words{Addiu(V0, V0, 2)});
	machine->RunLinked(before, start);
	machine->RunLinked(after, start);
	// Written without a word to the recompiler: only a block that was translated again shows it. The page is not
	// protected against this memcpy when nothing in it was run, so both are run first.
	recCpu.Clear(before - 4, 1);
	recCpu.Clear(after + 12, 1);
	EXPECT_EQ(Value(machine->RunLinked(before, start), V0), 1u);
	EXPECT_EQ(Value(machine->RunLinked(after, start), V0), 2u);
}

// The console's program writes its own code. First the page's protection notices, then each block's own check.
TEST_F(EeProgram, WritesItsOwnCode)
{
	const u32 target = machine->Place(Words{Addiu(V0, V0, 1), Addiu(V0, V0, 1), Addiu(V0, V0, 1)});
	const auto writer = [&](u32 word, u32 at) {
		return machine->Place(Words{Jal(target), Lui(T0, word >> 16), Ori(T0, T0, word & 0xFFFF), Lui(T1, at >> 16),
			Ori(T1, T1, at & 0xFFFF), Sw(T0, T1, 0), Jal(target), Nop});
	};
	machine->Write(target + 12, Jr(RA));
	for (u32 turn = 0; turn < 8; turn++)
	{
		SCOPED_TRACE(turn);
		const u32 at = target + (turn % 3) * 4;
		const u32 before = static_cast<u32>(Value(machine->RunLinked(machine->Place(Words{Jal(target), Nop}), start), V0));
		const s32 was = static_cast<s16>(memRead32(at));
		const u32 pc = writer(Addiu(V0, V0, 10 * turn + 3), at);
		const State end = machine->RunLinked(pc, start);
		EXPECT_TRUE(machine->Finished());
		EXPECT_EQ(Value(end, V0), 2 * before - was + 10 * turn + 3);
	}
}

// A page whose blocks check themselves gets its protection back after they ran often enough.
TEST_F(EeProgram, ProtectedAgain)
{
	const u32 target = machine->Place(Words(60, Addiu(V0, V0, 1)));
	for (u32 round = 0; round < 3; round++)
	{
		SCOPED_TRACE(round);
		EXPECT_EQ(Value(machine->RunLinked(target, start), V0), 60u + round);
		// loops over the block 2000 times
		machine->Write(target + 240, Addiu(T0, T0, -1));
		recCpu.Clear(target + 240, 1);
		State many = start;
		many.cpu.GPR.r[T0].UD[0] = 2000;
		machine->Write(target + 244, Bne(T0, 0, -62));
		machine->Write(target + 248, Nop);
		machine->Write(target + 252, J(EeMachine::Done));
		machine->Write(target + 256, Nop);
		recCpu.Clear(target + 244, 4);
		EXPECT_EQ(Value(machine->RunLinked(target, many), V0), 2000 * (60u + round));
		machine->Write(target + 240, J(EeMachine::Done));
		machine->Write(target + 244, Nop);
		machine->Write(target + 4 * round, Addiu(V0, V0, 2));
		recCpu.Clear(target, 65);
	}
}

TEST_F(EeProgram, Traps)
{
	const u32 functions[] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x36};
	const u32 immediates[] = {0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0E};
	const s16 values[][2] = {{0, 0}, {1, 1}, {-1, 1}, {1, -1}, {-5, -5}, {7, 0}};
	for (const auto& value : values)
	{
		start.cpu.GPR.r[A0].SD[0] = value[0];
		start.cpu.GPR.r[A1].SD[0] = value[1];
		for (u32 i = 0; i < 6; i++)
		{
			for (const u32 word : {(A0 << 21) | (A1 << 16) | functions[i], I(0x01, immediates[i], A0, value[1])})
			{
				SCOPED_TRACE(std::to_string(value[0]) + " " + std::to_string(value[1]) + " " + std::to_string(i));
				const u32 pc = machine->Place(Words{Addiu(V0, 0, 1), word, Addiu(V0, 0, 2)});
				const State expected = machine->RunInterpreter(pc, start);
				const bool trapped = !machine->Finished();
				const State actual = machine->RunLinked(pc, start);
				EXPECT_EQ(trapped, !machine->Finished());
				Same(expected, actual, "linked");
				EXPECT_EQ(Value(actual, V0), trapped ? 1u : 2u);
			}
		}
	}
}

TEST_F(EeProgram, SyscallAndBreak)
{
	for (const u32 word : {Syscall, Break})
	{
		SCOPED_TRACE(word);
		const u32 pc = machine->Place(Words{Addiu(V1, 0, 0x7F), word, Addiu(V0, 0, 2)});
		const State expected = machine->RunInterpreter(pc, start);
		EXPECT_EQ(expected.cpu.CP0.n.EPC, pc + 4);
		const State actual = machine->RunLinked(pc, start);
		EXPECT_EQ(actual.cpu.pc, expected.cpu.pc);
		Same(expected, actual, "linked");
	}
}

TEST_F(EeProgram, ReturnsFromAnException)
{
	const u32 handler = machine->Place(Words{Addiu(V0, V0, 1), Mfc0(T0, 14), Addiu(T0, T0, 4), Mtc0(T0, 14), Eret, Nop});
	machine->Write(0x180, J(handler));
	recCpu.Clear(0x180, 1);
	const State end = Compare({Addiu(V1, 0, 0x7F), Syscall, Addiu(V0, V0, 16), Break, Addiu(V0, V0, 32)});
	EXPECT_EQ(Value(end, V0), 50u);
	machine->Write(0x180, J(0x180));
	recCpu.Clear(0x180, 1);
}

TEST_F(EeProgram, FlushingTheCacheIsLeftOut)
{
	const u32 pc = machine->Place(Words{Addiu(V1, 0, 0x64), Syscall, Addiu(V0, 0, 2)});
	const State end = machine->RunRecompiler(pc, start);
	EXPECT_TRUE(machine->Finished());
	EXPECT_EQ(Value(end, V0), 2u);
	EXPECT_GT(Cycles(end), 700u);
}

TEST_F(EeProgram, DisablingInterruptsComesOneInstructionLate)
{
	start.cpu.CP0.n.Status.val |= 0x10000;
	const State end = Compare({Di, Nop, Mfc0(V0, 12), Ei, Mfc0(V1, 12), Nop});
	EXPECT_EQ(Value(end, V0) & 0x10000, 0u);
	EXPECT_EQ(Value(end, V1) & 0x10000, 0x10000u);
	const State next = machine->RunRecompiler(machine->Place(Words{Di, Mfc0(V0, 12), Mfc0(V1, 12)}), start);
	EXPECT_EQ(Value(next, V0) & 0x10000, 0x10000u);
	EXPECT_EQ(Value(next, V1) & 0x10000, 0u);
}

// What a block costs, as x86 counts it.
TEST_F(EeProgram, Cycles)
{
	const auto cycles = [&](const Words& words) { return Cycles(machine->RunRecompiler(machine->Place(words), start)); };
	EXPECT_EQ(cycles({}), 4u); // the jump to the end and its delay slot
	EXPECT_EQ(cycles(Words(16, Addu(V0, V0, V1))), 40u);
	EXPECT_EQ(cycles(Words(16, Nop)), 40u);
	EXPECT_EQ(cycles({(A0 << 21) | (A1 << 16) | 0x1A}), 32u); // DIV
	const State loop = machine->RunRecompiler(
		machine->Place(Words{Addiu(T0, 0, 10), Addiu(T0, T0, -1), Addu(V0, V0, T0), Bne(T0, 0, -3), Nop}), start);
	EXPECT_EQ(Cycles(loop), 96u);
}

#ifdef ARCH_ARM64
// On x86 a block ends where one begins that exists, and the clock depends on what was thrown away before.
TEST_F(EeProgram, OtherBlocksDoNotMoveTheClock)
{
	const Words words(16, Addu(V0, V0, V1));
	for (const u32 within : {3u, 7u, 12u})
	{
		SCOPED_TRACE(within);
		const u32 pc = machine->Place(words);
		machine->RunRecompiler(pc + within * 4, start);
		EXPECT_EQ(Cycles(machine->RunRecompiler(pc, start)), 40u);
	}
}
#endif

TEST_F(EeProgram, TheCounterGoesOnWithinABlock)
{
	Words words{Mfc0(V0, 9)};
	words.insert(words.end(), 40, Addu(T0, T0, T1));
	words.push_back(Mfc0(V1, 9));
	const State end = machine->RunRecompiler(machine->Place(words), start);
	EXPECT_EQ(Value(end, V1) - Value(end, V0), 92u);
}

// The time is brought up to date only for registers that go with it, for it is rounded up each time.
TEST_F(EeProgram, ReadingStatusTakesNoMoreTime)
{
	const State status = machine->RunRecompiler(machine->Place(Words(8, Mfc0(V0, 12))), start);
	const State address = machine->RunRecompiler(machine->Place(Words(8, Mfc0(V0, 14))), start);
	EXPECT_EQ(Cycles(status), Cycles(address));
}

TEST_F(EeProgram, OneCycleABlockAtDeviceSpeed)
{
#ifdef GTEST_HAS_DEATH_TEST
	// In a process of its own, for it cannot be taken back.
	EXPECT_EXIT(
		{
			AVPE::GuestClock::RunAtDeviceSpeed();
			machine->Reset();
			Words words(100, Addu(V0, V0, V1));
			words.insert(words.end(), {Addiu(T0, 0, 10), Addiu(T0, T0, -1), Addu(V0, V0, T0), Bne(T0, 0, -3), Nop});
			const State end = machine->RunRecompiler(machine->Place(words), start);
			std::fprintf(stderr, "%u cycles", static_cast<u32>(Cycles(end)));
			std::fflush(stderr); // for _Exit leaves it, on Windows
			std::_Exit(machine->Finished() ? 0 : 1);
		},
		testing::ExitedWithCode(0), "^12 cycles");
#endif
}

// A loop that waits for something passes the time until the next event at once.
TEST_F(EeProgram, WaitLoop)
{
	const u32 pc = machine->Place(Words{Lui(T1, EeMachine::DataBase >> 16), Lw(T0, T1, 0), Nop, Beq(T0, 0, -3), Nop});
	const State end = machine->RunLinked(pc, start);
	EXPECT_FALSE(machine->Finished());
	EXPECT_EQ(end.cpu.pc, pc + 4);
	EXPECT_EQ(end.cpu.cycle, EeMachine::EventCycle);
}

TEST_F(EeProgram, CountingDownForNothing)
{
	const u32 loop = EeMachine::CodeBase + 0x4000;
	const Words body{Addiu(V0, V0, -1), Nop, Nop, Bne(V0, 0, -4), Nop, J(EeMachine::Done), Nop};
	for (u32 i = 0; i < body.size(); i++)
		machine->Write(loop + i * 4, body[i]);
	recCpu.Clear(loop, 8);
	start.cpu.GPR.r[V0].UD[0] = 5000;
	State end = machine->RunLinked(loop, start);
	EXPECT_TRUE(machine->Finished());
	EXPECT_EQ(Value(end, V0), 0u);

	start.cpu.GPR.r[V0].UD[0] = 0x100000; // eight cycles a turn: the event comes first
	end = machine->RunLinked(loop, start);
	EXPECT_FALSE(machine->Finished());
	EXPECT_EQ(Value(end, V0), 0x100000u - 0x100000 / 8);
	EXPECT_EQ(end.cpu.cycle, EeMachine::EventCycle);
}
