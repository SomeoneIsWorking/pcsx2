// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "pcsx2/Config.h"
#include "pcsx2/R5900.h"

#include <array>
#include <span>

// The console's main processor with its memory, without a console program: a test places a few instructions, runs them
// through the recompiler or the interpreter from the same registers, and compares what is left.
class EeMachine
{
public:
	static constexpr u32 CodeBase = 0x01000000; // not where the game has its code: hooks sit there
	static constexpr u32 CodeSize = 0x00080000;
	static constexpr u32 DataBase = 0x01200000;
	static constexpr u32 DataSize = 0x1000;
	static constexpr u32 Done = 0x01300000; // a program is over when it jumps here
	static constexpr u64 StartCycle = 0x10000;
	static constexpr u64 EventCycle = StartCycle + 0x100000;

	struct State
	{
		cpuRegisters cpu;
		fpuRegisters fpu;
		std::array<u8, DataSize> data;
	};

	// Null where this computer cannot give the memory.
	static EeMachine* Get();

	State Blank() const;

	// The address of `words`, followed by the jump that ends the program.
	u32 Place(std::span<const u32> words);
	// The next programs lie at the start of a page, with room for many.
	void StartPage();
	void Write(u32 address, u32 word);

	// Leaves the translated code after each block. The cycles that are left are those of the program.
	State RunRecompiler(u32 pc, const State& start);
	// Lets the blocks lead into each other until the next event, which a program that is over waits for.
	State RunLinked(u32 pc, const State& start);
	State RunInterpreter(u32 pc, const State& start);

	// Throws every translated block away.
	void Reset();
	bool Finished() const { return m_finished; }

private:
	EeMachine() = default;
	~EeMachine();
	bool Open();
	void Load(u32 pc, const State& start);
	State Save();

	u32 m_next_code = CodeBase;
	bool m_finished = false;
	bool m_open = false;
};
