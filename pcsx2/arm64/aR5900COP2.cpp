// SPDX-FileCopyrightText: 2026 isztld <https://isztld.com/>
// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "arm64/aR5900.h"
#include "arm64/aR5900Analysis.h"

#include "Config.h"
#include "Memory.h"
#include "R5900.h"
#include "R5900OpcodeTables.h"
#include "VMManager.h"
#include "VU.h"
#include "VUmicro.h"

#include "common/Assertions.h"
#include "common/Console.h"
#include "common/FastJmp.h"
#include "common/Pcsx2Defs.h"

#include <cstring>
#include <vector>

namespace a64 = vixl::aarch64;


// Block cycles accumulated up to and including the current COP2/LQC2/SQC2 op, stashed by the
// emit loop (recRecompile) for the op's handler to hand to the M2 sync helpers. The faithful
// analog of x86's s_nBlockCycles fed to scaleblockcycles_clear(): the helpers commit it to
// cpuRegs.cycle only on a real SYNC (mVUSyncVU0 / the COP2_Interlock SYNC branch), and the emit
// loop clears the accumulator only then. FINISH-only / no-sync ops leave the cycles in the
// accumulator so they ride forward and survive _vu0FinishMicro's cpuRegs.cycle = VU0.cycle
// collapse (a pre-commit, as the old unconditional pre-flush did, would be lost there).

// --------------------------------------------------------------------------------------
//  Macro mode (Phase 7.9 / M2) — EE↔VU0 sync / interlock emit helpers
// --------------------------------------------------------------------------------------
// Faithful VIXL ports of microVU_Macro.inl's mVUFinishVU0 / mVUSyncVU0 / COP2_Interlock.
// These emit the *precise, analysis-driven* VU0 catch-up that x86 macro mode does, to
// replace the current blanket inline-interp self-sync (Phase 5.3). They are not wired
// into the COP2 path yet — M3 consumes the M1 EEINST_COP2_* flags through them — so they
// are [[maybe_unused]] for now (no behavior change this phase).
//
// Translation notes vs x86:
//   - No EE register allocator on ARM64, so the x86 iFlushCall(FLUSH_FOR_POSSIBLE_MICRO_EXEC)
//     / _freeX86reg(eax) calls have no equivalent — we are memory-backed and use the
//     caller-saved scratch GPRs directly (M3's transfer ops likewise spill to cpuRegs).
//   - x86's `rax` (block-cycle accumulator -> VU0 catch-up delta) maps to RXVIXLSCRATCH (x16),
//     which is dead before the ExecuteBlockJIT args are loaded into x0/x1.
//   - x86 scaleblockcycles_clear() is reproduced with recScaleBlockCycles(raw): the caller
//     passes the block's accumulated raw cycles (s_cop2RawCycles), the helper commits them to
//     cpuRegs.cycle here (its `if (raw != 0)` branch), and the emit loop clears its accumulator
//     iff this op syncs — see recOpNeedsCycleFlush / s_cop2RawCycles.
//   - xLoadFarAddr(arg1reg, CpuVU0) bakes the (stable, post-init) CpuVU0 object pointer as an
//     immediate; armMoveAddressToReg(RXARG1, CpuVU0) does the same. s_nBlockInterlocked is a
//     compile-time bool baked into arg2 just like x86.

extern void _vu0WaitMicro();

// Per-block "this block contains an interlocked (cpuRegs.code & 1) COP2 op" flag — x86's
// s_nBlockInterlocked. Set by COP2_Interlock, baked into the ExecuteBlockJIT `interlocked`
// arg, reset per block in recRecompile.
static bool s_nBlockInterlocked = false;

// mVUFinishVU0: if VU0 is running a micro program (VPU_STAT&1), finish it (run to E-bit).
static void mVUFinishVU0()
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
static void mVUSyncVU0(u32 raw)
{
	const a64::Register rax = RXVIXLSCRATCH; // x16 (dead before the call args are set up)

	// scaleblockcycles_clear(): cpuRegs.cycle += scaled raw; keep the new value in rax.
	armAsm->Ldr(rax, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	if (raw != 0)
	{
		armAsm->Add(rax, rax, recScaleBlockCycles(raw));
		armAsm->Str(rax, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	}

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
static void COP2_Interlock(bool mBitSync, u32 raw)
{
	if (!(cpuRegs.code & 1))
		return;

	s_nBlockInterlocked = true;

	// We can safely skip the sync when nothing between CFC2/CTC2/COP2 ops can kick VU0.
	if (!(g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0))
		return;

	const a64::Register rax = RXVIXLSCRATCH; // x16

	armAsm->Ldr(rax, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	if (raw != 0)
	{
		armAsm->Add(rax, rax, recScaleBlockCycles(raw));
		armAsm->Str(rax, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	}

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

// --------------------------------------------------------------------------------------
//  Macro mode (Phase 7.9 / M3) — native COP2 transfer ops (faithful, memory-backed)
// --------------------------------------------------------------------------------------
// Faithful ports of microVU_Macro.inl's recCFC2/recCTC2/recQMFC2/recQMTC2, with the x86
// register-allocator calls (_allocX86reg/_allocVFtoXMMreg/_checkXMMreg/_eeMoveGPRtoR…)
// replaced by direct, non-caching memory access: the emit loop has already flushed the EE
// GPR cache to memory before recTranslateOp runs (recTranslateOpOptimized: recCacheFlushAll),
// and recCacheApplyNativeEffects/recConstApplyNativeEffects kill the whole cache after a 0x12
// op, so reading/writing cpuRegs.GPR and VU0.VI straight from memory is correct. They read
// the *host-side* cpuRegs.code via the _Rt_/_Rd_ macros (and cpuRegs.code & 1 for interlock),
// so the recTranslateOp dispatch must `cpuRegs.code = op` before calling.
//
// Cycle accounting (faithful to x86): the emit loop does NOT pre-commit cpuRegs.cycle. Instead
// it stashes the block's accumulated raw cycles in s_cop2RawCycles and these handlers pass it to
// the M2 sync helpers, which commit it to cpuRegs.cycle (recScaleBlockCycles, x86's
// scaleblockcycles_clear) only on a real SYNC — inside mVUSyncVU0 / the COP2_Interlock SYNC
// branch — and the emit loop clears its accumulator only then. mVUFinishVU0 (and any op that
// doesn't SYNC) commits nothing, so the accumulated cycles ride forward to the next sync / block
// tail. This is essential: _vu0FinishMicro overwrites cpuRegs.cycle with VU0.cycle (VU0.cpp), so
// pre-committing before a finish (as an earlier unconditional pre-flush did) silently lost those
// cycles; x86 keeps them uncommitted in s_nBlockCycles for exactly this reason.

// recCFC2: VU0 control reg (VI[rd]) -> GPR[rt], with the interlock / lazy-sync prologue and
// the per-register sign/zero-extend the interpreter uses (CFC2 in VU0.cpp).
static void recCFC2()
{
	COP2_Interlock(false, s_cop2RawCycles);

	if (!_Rt_)
		return;

	if (!(cpuRegs.code & 1))
	{
		if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
			mVUSyncVU0(s_cop2RawCycles);
		else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
			mVUFinishVU0();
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

// recCTC2: GPR[rt] -> VU0 control reg (VI[rd]), with the interlock(mBitSync=1)/lazy-sync
// prologue and the per-register write semantics from microVU_Macro.inl:recCTC2 (NOT the
// interpreter CTC2 — macro mode's REG_STATUS path also broadcasts the denormalized sticky
// status flag into VU0.micro_statusflags, which microVU0 reads). Memory-backed: the x86
// register-allocator (eax/_eeMoveGPRtoR/_allocVFtoXMMreg) becomes direct GPR<->VI loads/
// stores. _Rd_ is a compile-time constant, so only one switch arm is ever emitted.
static void recCTC2()
{
	COP2_Interlock(true, s_cop2RawCycles);

	if (!_Rd_)
		return;

	if (!(cpuRegs.code & 1))
	{
		if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
			mVUSyncVU0(s_cop2RawCycles);
		else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
			mVUFinishVU0();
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

			armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
			armAsm->And(RWARG1, RWARG1, 0x0C0C);
			armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_FBRST].UL);
			armAsm->Str(RWARG1, a64::MemOperand(RSCRATCHADDR));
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

// recQMFC2: VF[rd] (128-bit) -> GPR[rt] (128-bit). Interlock(false)/lazy-sync prologue, then a
// straight quad copy via RQSCRATCH. x86's vf00 cache special-case is moot memory-backed (no VF
// cache); reading VF[0] from memory is the real vf00.
static void recQMFC2()
{
	COP2_Interlock(false, s_cop2RawCycles);

	if (!_Rt_)
		return;

	if (!(cpuRegs.code & 1))
	{
		if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
			mVUSyncVU0(s_cop2RawCycles);
		else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
			mVUFinishVU0();
	}

	armMoveAddressToReg(RSCRATCHADDR, &VU0.VF[_Rd_]);
	armAsm->Ldr(RQSCRATCH, a64::MemOperand(RSCRATCHADDR));
	armAsm->Str(RQSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(_Rt_)));
}

// recQMTC2: GPR[rt] (128-bit) -> VF[rd] (128-bit). Interlock(true)/lazy-sync prologue; vf00 is
// not writable (early-out), and rt==0 zeroes the destination.
static void recQMTC2()
{
	COP2_Interlock(true, s_cop2RawCycles);

	if (!_Rd_)
		return; // can't write vf00

	if (!(cpuRegs.code & 1))
	{
		if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
			mVUSyncVU0(s_cop2RawCycles);
		else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
			mVUFinishVU0();
	}

	armMoveAddressToReg(RSCRATCHADDR, &VU0.VF[_Rd_]);
	if (_Rt_)
		armAsm->Ldr(RQSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(_Rt_)));
	else
		armAsm->Movi(RQSCRATCH.V4S(), 0);
	armAsm->Str(RQSCRATCH, a64::MemOperand(RSCRATCHADDR));
}

// recLQC2: memory[GPR[rs] + imm] (128-bit, 16-byte aligned) -> VF[rt]. Unlike the COP2
// transfer ops above there is NO COP2_Interlock (faithful to microVU_Macro.inl:recLQC2,
// which only does the analysis-driven SYNC/FINISH dispatch); the quad load reuses the
// non-cached vtlb quad path (armEmitVtlbReadQuad), the same slow path armEmitLoadQuad uses.
// Memory-backed: the EE GPR cache is flushed before recTranslateOp and killed after, so the
// effective address reads GPR[rs] straight from cpuRegs. LQC2 to vf00 (!_Rt_) discards.
static void recLQC2()
{
	if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
		mVUSyncVU0(s_cop2RawCycles);
	else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
		mVUFinishVU0();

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

// recSQC2: VF[rt] (128-bit) -> memory[GPR[rs] + imm] (16-byte aligned). No COP2_Interlock
// (faithful to microVU_Macro.inl:recSQC2 — SYNC/FINISH dispatch only). vf00 stores VU0.VF[0]
// (memory-backed: no microVU VF cache to special-case). Reuses the non-cached vtlb quad path.
static void recSQC2()
{
	if (g_pCurInstInfo->info & EEINST_COP2_SYNC_VU0)
		mVUSyncVU0(s_cop2RawCycles);
	else if (g_pCurInstInfo->info & EEINST_COP2_FINISH_VU0)
		mVUFinishVU0();

	// Load VF[rt] (vf00 reads VU0.VF[0]) into the quad scratch before computing the address;
	// WriteQuad moves it to q0 before its call, so it only needs to live until then.
	armMoveAddressToReg(RSCRATCHADDR, &VU0.VF[_Rt_]);
	armAsm->Ldr(RQSCRATCH, a64::MemOperand(RSCRATCHADDR));

	// Effective address into the write helper's first argument register, 16-byte aligned.
	armEmitEffectiveAddr(RWARG1, _Rs_, _Imm_);
	armAsm->And(RWARG1, RWARG1, ~0x0F);

	armEmitVtlbWriteQuad(RWARG1, RQSCRATCH);
}

// Install a freshly-compiled block's self-modifying-code protection and return the pointer
// to record in its recLUT slot. Direct port of x86 memory_protect_recompiled_code
// (iR5900.cpp), adapted to this port's body-first layout: the caller has already emitted
// the block body + dispatch tail (entry `body_entry`); for a manually-protected page we
// emit a checksum prologue AFTER the body and make THAT the block entry (it verifies the
// guest code and branches into the body).
//
// The whole point: on Apple Silicon the host page is 16 KB (4 KB on x86), so a single data
// write — e.g. an FMV frame the IPU/EE streams into RAM — can sit on the same page as
// compiled code and fault it. Tier 1 (Write) re-protects read-only and recompiles on every
// such write, which thrashes. Once a page has faulted it becomes Manual: we stop
// re-protecting it and instead self-check the code bytes on each block entry, so pure data
