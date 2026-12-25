// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "arm64/aR5900.h"
#include "arm64/aR5900Analysis.h"

#include <array>

// What the files of the main processor's recompiler share while they translate a block: aR5900.cpp walks through the
// block, aR5900Translate.cpp writes its instructions and aR5900COP2.cpp those that move data to the vector unit.
namespace EeBlock
{
	// Registers whose value is known while the block is translated. The memory always holds it too.
	class Constants
	{
	public:
		void Forget() { m_known = 1; }
		void Forget(u32 reg) { m_known &= ~(1u << reg) | 1; }
		void Set(u32 reg, u64 value)
		{
			if (reg == 0)
				return;
			m_known |= 1u << reg;
			m_values[reg] = value;
		}
		bool Has(u32 reg) const { return (m_known >> reg) & 1; }
		u64 Get(u32 reg) const { return m_values[reg]; }

	private:
		u32 m_known = 1; // register zero
		std::array<u64, 32> m_values{};
	};

	extern Constants g_constants;

	// The cycles since the last commit are added to the processor's count, which is left in `cycles`, a 64-bit register.
	void EmitCommitCycles(const vixl::aarch64::Register& cycles);

	void EmitWritePc(u32 pc);

	// Runs the interpreter's function for the instruction `op` at `pc`.
	void EmitInterpreter(u32 op, u32 pc);

	// An instruction that neither branches nor ends the block.
	void EmitInstruction(u32 op, u32 pc);

	// Leaves the flags for `branch if the condition holds`, for every branch with a condition.
	vixl::aarch64::Condition EmitBranchCondition(u32 op);

	// Skips to `skip` when the trap `op` does not strike. False when it is no trap.
	bool EmitTrapCondition(u32 op, vixl::aarch64::Label* skip);

	void EmitDisableInterrupts();

	// The transfers to and from the vector unit, cpuRegs.code is the instruction.
	void EmitCFC2();
	void EmitCTC2();
	void EmitQMFC2();
	void EmitQMTC2();
	void EmitLQC2();
	void EmitSQC2();
	void EmitFinishVU0();
	void StartBlockCOP2();
} // namespace EeBlock

// The vector unit's own instructions, in aVU_Macro.inl.
bool recVUMacroIsMode0(u32 op);
bool recVUMacroEmitMode0(u32 op);
