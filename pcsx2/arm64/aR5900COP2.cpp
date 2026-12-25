// SPDX-FileCopyrightText: 2026 isztld <https://isztld.com/>
// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

// The main processor's transfers to and from the first vector unit, and its waiting for it: what
// x86/microVU_Macro.inl has. EEINST_COP2_* says where the analysis found that there is something to wait for.
//
// _vu0FinishMicro overwrites cpuRegs.cycle with the unit's own. The block's cycles are therefore committed only
// where the unit catches up with them, and otherwise kept for later.

#include "arm64/aR5900Block.h"

#include "Config.h"
#include "R5900.h"
#include "R5900OpcodeTables.h"
#include "VU.h"
#include "VUmicro.h"

namespace a64 = vixl::aarch64;

using namespace EeBlock;

extern void _vu0WaitMicro();

// Per-block "this block contains an interlocked (cpuRegs.code & 1) COP2 op" flag — x86's
// s_nBlockInterlocked. Set by COP2_Interlock, baked into the ExecuteBlockJIT `interlocked`
// arg.
static bool s_nBlockInterlocked = false;

void EeBlock::StartBlockCOP2()
{
	s_nBlockInterlocked = false;
}

// mVUFinishVU0: if VU0 is running a micro program (VPU_STAT&1), finish it (run to E-bit).
void EeBlock::EmitFinishVU0()
{
	armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_VPU_STAT].UL);
	armAsm->Ldr(RWARG3, a64::MemOperand(RSCRATCHADDR));
	a64::Label skipvuidle;
	armAsm->Tbz(RWARG3, 0, &skipvuidle); // VPU_STAT&1 == 0 -> nothing running
	armEmitCall(reinterpret_cast<const void*>(_vu0FinishMicro));
	armAsm->Bind(&skipvuidle);
}

// mVUSyncVU0: commit the block's cycles, then if VU0 is running and has fallen >=4 cycles
// behind the EE, run one VU0 block to catch it up (lazy sync, not a full finish).
static void mVUSyncVU0()
{
	const a64::Register rax = RXARG4;

	EmitCommitCycles(rax);

	armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_VPU_STAT].UL);
	armAsm->Ldr(RWARG3, a64::MemOperand(RSCRATCHADDR));
	a64::Label skipvuidle;
	armAsm->Tbz(RWARG3, 0, &skipvuidle);

	// rax -= VU0.cycle  (and, under the VU-sync gamefixes, -= VU0.nextBlockCycles)
	armMoveAddressToReg(RSCRATCHADDR, &VU0.cycle);
	armAsm->Ldr(RXARG3, a64::MemOperand(RSCRATCHADDR));
	armAsm->Sub(rax, rax, RXARG3);
	if (EmuConfig.Gamefixes.VUSyncHack || EmuConfig.Gamefixes.FullVU0SyncHack)
	{
		armMoveAddressToReg(RSCRATCHADDR, &VU0.nextBlockCycles);
		armAsm->Ldr(RXARG3, a64::MemOperand(RSCRATCHADDR));
		armAsm->Sub(rax, rax, RXARG3);
	}

	a64::Label skip;
	armAsm->Cmp(rax, 4);
	armAsm->B(&skip, a64::lt); // < 4 cycles behind: don't bother running a block
	armMoveAddressToReg(RXARG1, CpuVU0);
	armAsm->Mov(RWARG2, s_nBlockInterlocked ? 1 : 0);
	armEmitCall(reinterpret_cast<const void*>(&BaseVUmicroCPU::ExecuteBlockJIT));
	armAsm->Bind(&skip);
	armAsm->Bind(&skipvuidle);
}

// COP2_Interlock: the cpuRegs.code & 1 interlocked path. For an interlocked op that the
// M1 MicroFinish pass flagged as needing sync (EEINST_COP2_SYNC_VU0), commit cycles and
// either run-to-catch-up + _vu0WaitMicro (M-bit sync) or _vu0FinishMicro.
static void COP2_Interlock(bool mBitSync)
{
	if (!(cpuRegs.code & 1))
		return;

	s_nBlockInterlocked = true;

	// We can safely skip the sync when nothing between CFC2/CTC2/COP2 ops can kick VU0.
	if (!(g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0))
		return;

	const a64::Register rax = RXARG4;

	EmitCommitCycles(rax);

	armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_VPU_STAT].UL);
	armAsm->Ldr(RWARG3, a64::MemOperand(RSCRATCHADDR));
	a64::Label skipvuidle;
	armAsm->Tbz(RWARG3, 0, &skipvuidle);

	if (mBitSync)
	{
		armMoveAddressToReg(RSCRATCHADDR, &VU0.cycle);
		armAsm->Ldr(RXARG3, a64::MemOperand(RSCRATCHADDR));
		armAsm->Sub(rax, rax, RXARG3);

		// Ratchet (and maybe others) flicker polygons under lazy COP2 sync unless the
		// micro resumption isn't deferred an extra EE block — hence the extra subtract.
		if (EmuConfig.Gamefixes.VUSyncHack || EmuConfig.Gamefixes.FullVU0SyncHack)
		{
			armMoveAddressToReg(RSCRATCHADDR, &VU0.nextBlockCycles);
			armAsm->Ldr(RXARG3, a64::MemOperand(RSCRATCHADDR));
			armAsm->Sub(rax, rax, RXARG3);
		}

		a64::Label skip;
		armAsm->Cmp(rax, 4);
		armAsm->B(&skip, a64::lt);
		armMoveAddressToReg(RXARG1, CpuVU0);
		armAsm->Mov(RWARG2, s_nBlockInterlocked ? 1 : 0);
		armEmitCall(reinterpret_cast<const void*>(&BaseVUmicroCPU::ExecuteBlockJIT));
		armAsm->Bind(&skip);

		armEmitCall(reinterpret_cast<const void*>(_vu0WaitMicro));
	}
	else
	{
		armEmitCall(reinterpret_cast<const void*>(_vu0FinishMicro));
	}
	armAsm->Bind(&skipvuidle);
}

// CFC2: VU0 control reg (VI[rd]) -> GPR[rt], with the interlock / lazy-sync prologue and
// the per-register sign/zero-extend the interpreter uses (CFC2 in VU0.cpp).
void EeBlock::EmitCFC2()
{
	COP2_Interlock(false);

	if (!_Rt_)
		return;

	if (!(cpuRegs.code & 1))
	{
		if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
			mVUSyncVU0();
		else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
			EmitFinishVU0();
	}

	const u32 rt = _Rt_;
	const u32 rd = _Rd_;
	const a64::Register val = RXVIXLSCRATCH; // x16 — dead after the sync calls above

	if (rd == 0)
	{
		// why would you read vi00? -> 0
		armAsm->Mov(val, 0);
	}
	else if (rd == REG_I)
	{
		// sign-extend the 32-bit VI[REG_I] into the 64-bit GPR
		armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_I].UL);
		armAsm->Ldr(val.W(), a64::MemOperand(RSCRATCHADDR));
		armAsm->Sxtw(val, val.W());
	}
	else if (rd == REG_R)
	{
		armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_R].UL);
		armAsm->Ldr(val.W(), a64::MemOperand(RSCRATCHADDR));
		armAsm->Sxtw(val, val.W());
		armAsm->And(val, val, 0x7FFFFF);
	}
	else if (rd >= REG_STATUS_FLAG) // FixMe (x86): should R-Reg have upper 9 bits 0?
	{
		armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[rd].UL);
		armAsm->Ldr(val.W(), a64::MemOperand(RSCRATCHADDR));
		armAsm->Sxtw(val, val.W());
	}
	else
	{
		// zero-extend the low 16 bits of VI[rd] (Ldrh zero-extends to W, W-write clears the
		// upper 32 of the X reg -> full 64-bit zero-extend)
		armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[rd].UL);
		armAsm->Ldrh(val.W(), a64::MemOperand(RSCRATCHADDR));
	}

	armAsm->Str(val, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
}

// CTC2: GPR[rt] -> VU0 control reg (VI[rd]), with the interlock(mBitSync=1)/lazy-sync
// prologue and the per-register write semantics from microVU_Macro.inl:recCTC2 (NOT the
// interpreter CTC2 — macro mode's REG_STATUS path also broadcasts the denormalized sticky
// status flag into VU0.micro_statusflags, which microVU0 reads). Memory-backed: the x86
// register-allocator (eax/_eeMoveGPRtoR/_allocVFtoXMMreg) becomes direct GPR<->VI loads/
// stores. _Rd_ is a compile-time constant, so only one switch arm is ever emitted.
void EeBlock::EmitCTC2()
{
	COP2_Interlock(true);

	if (!_Rd_)
		return;

	if (!(cpuRegs.code & 1))
	{
		if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
			mVUSyncVU0();
		else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
			EmitFinishVU0();
	}

	const u32 rt = _Rt_;
	const u32 rd = _Rd_;

	switch (rd)
	{
		case REG_MAC_FLAG:
		case REG_TPC:
		case REG_VPU_STAT:
			break; // read-only regs

		case REG_R:
			// VI[R] = (GPR[rt] & 0x7FFFFF) | 0x3F800000
			armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
			armAsm->And(RWARG1, RWARG1, 0x7FFFFF);
			armAsm->Orr(RWARG1, RWARG1, 0x3F800000);
			armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_R].UL);
			armAsm->Str(RWARG1, a64::MemOperand(RSCRATCHADDR));
			break;

		case REG_STATUS_FLAG:
		{
			// VI[STATUS] = (VI[STATUS] & 0x3F) | (rt ? (GPR[rt] & 0xFC0) : 0)
			armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_STATUS_FLAG].UL);
			armAsm->Ldr(RWARG2, a64::MemOperand(RSCRATCHADDR));
			armAsm->And(RWARG2, RWARG2, 0x3F);
			if (rt)
			{
				armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
				armAsm->And(RWARG1, RWARG1, 0xFC0);
				armAsm->Orr(RWARG2, RWARG2, RWARG1);
			}
			armAsm->Str(RWARG2, a64::MemOperand(RSCRATCHADDR));

			// Update microVU's sticky status flags: denormalize VI[STATUS] and broadcast it
			// across all 4 lanes of VU0.micro_statusflags. Inline port of mVUallocSFLAGd
			// (aVU_Alloc.inl) — pure bit-math, no microVU reg-alloc — into reg=w0,tmp1=w1,tmp2=w2.
			armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_STATUS_FLAG].UL);
			armAsm->Ldr(RWARG3, a64::MemOperand(RSCRATCHADDR)); // tmp2 = *memAddr
			armAsm->Mov(RWARG1, RWARG3);                        // reg
			armAsm->Lsr(RWARG1, RWARG1, 3);
			armAsm->And(RWARG1, RWARG1, 0x18);
			armAsm->Mov(RWARG2, RWARG3);                        // tmp1
			armAsm->Lsl(RWARG2, RWARG2, 11);
			armAsm->And(RWARG2, RWARG2, 0x1800);
			armAsm->Orr(RWARG1, RWARG1, RWARG2);
			armAsm->Lsl(RWARG3, RWARG3, 14);
			armAsm->And(RWARG3, RWARG3, 0x3cf0000);
			armAsm->Orr(RWARG1, RWARG1, RWARG3);

			armMoveAddressToReg(RSCRATCHADDR, &VU0.micro_statusflags[0]);
			armAsm->Dup(RQSCRATCH.V4S(), RWARG1);
			armAsm->Str(RQSCRATCH, a64::MemOperand(RSCRATCHADDR));
			break;
		}

		case REG_CMSAR1: // Execute VU1 Micro SubRoutine
			armAsm->Mov(RWARG1, 1);
			armEmitCall(reinterpret_cast<const void*>(vu1Finish));
			armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
			armEmitCall(reinterpret_cast<const void*>(vu1ExecMicro));
			break;

		case REG_FBRST:
		{
			if (!rt)
			{
				armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_FBRST].UL);
				armAsm->Str(a64::wzr, a64::MemOperand(RSCRATCHADDR));
				return;
			}

			armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
			armAsm->And(RWARG1, RWARG1, 0x0C0C);
			armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_FBRST].UL);
			armAsm->Str(RWARG1, a64::MemOperand(RSCRATCHADDR));

			// The resets come after, for they clear the register's bits of their unit.
			// TEST_FBRST_RESET: GPR[rt] is stable in memory across the reset calls, so reload it
			// each time instead of pinning a callee-saved reg (x86 allocs MODE_CALLEESAVED).
			a64::Label skip0;
			armAsm->Ldr(RWVIXLSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
			armAsm->Tst(RWVIXLSCRATCH, 0x002); // VU0 Reset
			armAsm->B(&skip0, a64::eq);
			armEmitCall(reinterpret_cast<const void*>(vu0ResetRegs));
			armAsm->Bind(&skip0);

			a64::Label skip1;
			armAsm->Ldr(RWVIXLSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
			armAsm->Tst(RWVIXLSCRATCH, 0x200); // VU1 Reset
			armAsm->B(&skip1, a64::eq);
			armEmitCall(reinterpret_cast<const void*>(vu1ResetRegs));
			armAsm->Bind(&skip1);

			break;
		}

		case 0:
			break; // ignore writes to vi00

		default:
			// VI 1..15 are 16-bit (write US[0]); VI >= REG_STATUS_FLAG (incl. REG_I, whose
			// x86 FPR mirror at VF#33 == &VU0.VI[REG_I].F collapses to this memory store with
			// no VF cache) take the full 32-bit write.
			armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[rd].UL);
			if (rd < REG_STATUS_FLAG)
			{
				armAsm->Ldrh(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
				armAsm->Strh(RWARG1, a64::MemOperand(RSCRATCHADDR));
			}
			else
			{
				armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
				armAsm->Str(RWARG1, a64::MemOperand(RSCRATCHADDR));
			}
			break;
	}
}

// QMFC2: VF[rd] (128-bit) -> GPR[rt] (128-bit). Interlock(false)/lazy-sync prologue, then a
// straight quad copy via RQSCRATCH. x86's vf00 cache special-case is moot memory-backed (no VF
// cache); reading VF[0] from memory is the real vf00.
void EeBlock::EmitQMFC2()
{
	COP2_Interlock(false);

	if (!_Rt_)
		return;

	if (!(cpuRegs.code & 1))
	{
		if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
			mVUSyncVU0();
		else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
			EmitFinishVU0();
	}

	armMoveAddressToReg(RSCRATCHADDR, &VU0.VF[_Rd_]);
	armAsm->Ldr(RQSCRATCH, a64::MemOperand(RSCRATCHADDR));
	armAsm->Str(RQSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(_Rt_)));
}

// QMTC2: GPR[rt] (128-bit) -> VF[rd] (128-bit). Interlock(true)/lazy-sync prologue; vf00 is
// not writable (early-out), and rt==0 zeroes the destination.
void EeBlock::EmitQMTC2()
{
	COP2_Interlock(true);

	if (!_Rd_)
		return; // can't write vf00

	if (!(cpuRegs.code & 1))
	{
		if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
			mVUSyncVU0();
		else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
			EmitFinishVU0();
	}

	armMoveAddressToReg(RSCRATCHADDR, &VU0.VF[_Rd_]);
	if (_Rt_)
		armAsm->Ldr(RQSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(_Rt_)));
	else
		armAsm->Movi(RQSCRATCH.V4S(), 0);
	armAsm->Str(RQSCRATCH, a64::MemOperand(RSCRATCHADDR));
}

// LQC2: memory[GPR[rs] + imm] (128-bit, 16-byte aligned) -> VF[rt]. Unlike the COP2
// transfer ops above there is NO COP2_Interlock (faithful to microVU_Macro.inl:recLQC2,
// which only does the analysis-driven SYNC/FINISH dispatch); the quad load reuses the
// non-cached vtlb quad path (armEmitVtlbReadQuad), the same slow path armEmitLoadQuad uses.
// LQC2 to vf00 (!_Rt_) discards.
void EeBlock::EmitLQC2()
{
	if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
		mVUSyncVU0();
	else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
		EmitFinishVU0();

	// Effective address into the read helper's first argument register, 16-byte aligned
	// (the EE silently aligns 128-bit accesses; matches x86 recLQC2's xAND(arg1regd, ~0xF)).
	armEmitEffectiveAddr(RWARG1, _Rs_, _Imm_);
	armAsm->And(RWARG1, RWARG1, ~0x0F);

	// Perform the read even when discarding (vf00) — the access can have I/O side effects.
	// The call inside ReadQuad clobbers v0-v7/v16-v31, so the Mov to RQSCRATCH is after it.
	armEmitVtlbReadQuad(RQSCRATCH, RWARG1);

	if (!_Rt_)
		return; // loading to vf00 -> toss away

	armMoveAddressToReg(RSCRATCHADDR, &VU0.VF[_Rt_]);
	armAsm->Str(RQSCRATCH, a64::MemOperand(RSCRATCHADDR));
}

// SQC2: VF[rt] (128-bit) -> memory[GPR[rs] + imm] (16-byte aligned). No COP2_Interlock
// (faithful to microVU_Macro.inl:recSQC2 — SYNC/FINISH dispatch only). vf00 stores VU0.VF[0]
// (memory-backed: no microVU VF cache to special-case). Reuses the non-cached vtlb quad path.
void EeBlock::EmitSQC2()
{
	if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
		mVUSyncVU0();
	else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
		EmitFinishVU0();

	// Load VF[rt] (vf00 reads VU0.VF[0]) into the quad scratch before computing the address;
	// WriteQuad moves it to q0 before its call, so it only needs to live until then.
	armMoveAddressToReg(RSCRATCHADDR, &VU0.VF[_Rt_]);
	armAsm->Ldr(RQSCRATCH, a64::MemOperand(RSCRATCHADDR));

	// Effective address into the write helper's first argument register, 16-byte aligned.
	armEmitEffectiveAddr(RWARG1, _Rs_, _Imm_);
	armAsm->And(RWARG1, RWARG1, ~0x0F);

	armEmitVtlbWriteQuad(RWARG1, RQSCRATCH);
}
