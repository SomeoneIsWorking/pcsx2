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

{
	// Debugger single-step. Recompilers fall back to the interpreter for this.
}

// --------------------------------------------------------------------------------------
//  Single-instruction decode + dispatch (Phase 2.3)
// --------------------------------------------------------------------------------------
// MIPS primary opcodes we can translate so far. Everything else falls back to a
// NOP placeholder for now (interpreter remains the active provider — see below).
// The unaligned variants (LWL/LWR/LDL/LDR, SWL/SWR/SDL/SDR) need byte-merge
// codegen and are deferred; scalar + quad aligned access is covered here.
enum : u32
{
	OP_LQ = 0x1e,
	OP_SQ = 0x1f,
	OP_LB = 0x20,
	OP_LH = 0x21,
	OP_LW = 0x23,
	OP_LBU = 0x24,
	OP_LHU = 0x25,
	OP_LWU = 0x27,
	OP_SB = 0x28,
	OP_SH = 0x29,
	OP_SW = 0x2b,
	OP_LD = 0x37,
	OP_SD = 0x3f,
	OP_LWC1 = 0x31,
	OP_SWC1 = 0x39,
	OP_LQC2 = 0x36,
	OP_SQC2 = 0x3e,
};

// access via the slow-path vtlb helpers).
// MMI sub-group decoders (Phase 5.4). The MMI0/1/2/3 classes carry their real
// opcode in the `sa` field (bits 10:6); each indexes a 32-entry table (see
// R5900OpcodeTables.cpp tbl_MMI0..3) — the case labels below mirror those tables
// exactly. Any sub-op without a native generator returns false and falls back to
// the interpreter (e.g. QFSRV, whose shift amount is the runtime SA register).
static bool recTranslateMMI0(u32 sa, u32 rd, u32 rs, u32 rt)
{
	switch (sa)
	{
		case 0x00: armEmitPADDW(rd, rs, rt); return true;
		case 0x01: armEmitPSUBW(rd, rs, rt); return true;
		case 0x02: armEmitPCGTW(rd, rs, rt); return true;
		case 0x03: armEmitPMAXW(rd, rs, rt); return true;
		case 0x04: armEmitPADDH(rd, rs, rt); return true;
		case 0x05: armEmitPSUBH(rd, rs, rt); return true;
		case 0x06: armEmitPCGTH(rd, rs, rt); return true;
		case 0x07: armEmitPMAXH(rd, rs, rt); return true;
		case 0x08: armEmitPADDB(rd, rs, rt); return true;
		case 0x09: armEmitPSUBB(rd, rs, rt); return true;
		case 0x0A: armEmitPCGTB(rd, rs, rt); return true;
		case 0x10: armEmitPADDSW(rd, rs, rt); return true;
		case 0x11: armEmitPSUBSW(rd, rs, rt); return true;
		case 0x12: armEmitPEXTLW(rd, rs, rt); return true;
		case 0x13: armEmitPPACW(rd, rs, rt); return true;
		case 0x14: armEmitPADDSH(rd, rs, rt); return true;
		case 0x15: armEmitPSUBSH(rd, rs, rt); return true;
		case 0x16: armEmitPEXTLH(rd, rs, rt); return true;
		case 0x17: armEmitPPACH(rd, rs, rt); return true;
		case 0x18: armEmitPADDSB(rd, rs, rt); return true;
		case 0x19: armEmitPSUBSB(rd, rs, rt); return true;
		case 0x1A: armEmitPEXTLB(rd, rs, rt); return true;
		case 0x1B: armEmitPPACB(rd, rs, rt); return true;
		case 0x1E: armEmitPEXT5(rd, rt); return true;
		case 0x1F: armEmitPPAC5(rd, rt); return true;
		default:   return false;
	}
}

static bool recTranslateMMI1(u32 sa, u32 rd, u32 rs, u32 rt)
{
	switch (sa)
	{
		case 0x01: armEmitPABSW(rd, rt); return true;
		case 0x02: armEmitPCEQW(rd, rs, rt); return true;
		case 0x03: armEmitPMINW(rd, rs, rt); return true;
		case 0x04: armEmitPADSBH(rd, rs, rt); return true;
		case 0x05: armEmitPABSH(rd, rt); return true;
		case 0x06: armEmitPCEQH(rd, rs, rt); return true;
		case 0x07: armEmitPMINH(rd, rs, rt); return true;
		case 0x0A: armEmitPCEQB(rd, rs, rt); return true;
		case 0x10: armEmitPADDUW(rd, rs, rt); return true;
		case 0x11: armEmitPSUBUW(rd, rs, rt); return true;
		case 0x12: armEmitPEXTUW(rd, rs, rt); return true;
		case 0x14: armEmitPADDUH(rd, rs, rt); return true;
		case 0x15: armEmitPSUBUH(rd, rs, rt); return true;
		case 0x16: armEmitPEXTUH(rd, rs, rt); return true;
		case 0x18: armEmitPADDUB(rd, rs, rt); return true;
		case 0x19: armEmitPSUBUB(rd, rs, rt); return true;
		case 0x1A: armEmitPEXTUB(rd, rs, rt); return true;
		// 0x1B QFSRV: shift amount comes from the runtime SA register (cpuRegs.sa),
		// not the instruction — left to the interpreter.
		default:   return false;
	}
}

static bool recTranslateMMI2(u32 sa, u32 rd, u32 rs, u32 rt)
{
	// Indices mirror R5900OpcodeTables.cpp tbl_MMI2[(op>>6)&0x1F].
	switch (sa)
	{
		case 0x00: armEmitPMADDW(rd, rs, rt); return true;
		case 0x02: armEmitPSLLVW(rd, rs, rt); return true;
		case 0x03: armEmitPSRLVW(rd, rs, rt); return true;
		case 0x04: armEmitPMSUBW(rd, rs, rt); return true;
		case 0x08: armEmitPMFHI(rd); return true;
		case 0x09: armEmitPMFLO(rd); return true;
		case 0x0A: armEmitPINTH(rd, rs, rt); return true;
		case 0x0C: armEmitPMULTW(rd, rs, rt); return true;
		case 0x0E: armEmitPCPYLD(rd, rs, rt); return true;
		case 0x10: armEmitPMADDH(rd, rs, rt); return true;
		case 0x11: armEmitPHMADH(rd, rs, rt); return true;
		case 0x12: armEmitPAND(rd, rs, rt); return true;
		case 0x13: armEmitPXOR(rd, rs, rt); return true;
		case 0x14: armEmitPMSUBH(rd, rs, rt); return true;
		case 0x15: armEmitPHMSBH(rd, rs, rt); return true;
		case 0x1A: armEmitPEXEH(rd, rt); return true;
		case 0x1B: armEmitPREVH(rd, rt); return true;
		case 0x1C: armEmitPMULTH(rd, rs, rt); return true;
		case 0x1E: armEmitPEXEW(rd, rt); return true;
		case 0x1F: armEmitPROT3W(rd, rt); return true;
		default:   return false;
	}
}

static bool recTranslateMMI3(u32 sa, u32 rd, u32 rs, u32 rt)
{
	// Indices mirror R5900OpcodeTables.cpp tbl_MMI3[(op>>6)&0x1F].
	switch (sa)
	{
		case 0x00: armEmitPMADDUW(rd, rs, rt); return true;
		case 0x03: armEmitPSRAVW(rd, rs, rt); return true;
		case 0x08: armEmitPMTHI(rs); return true;
		case 0x09: armEmitPMTLO(rs); return true;
		case 0x0A: armEmitPINTEH(rd, rs, rt); return true;
		case 0x0C: armEmitPMULTUW(rd, rs, rt); return true;
		case 0x0E: armEmitPCPYUD(rd, rs, rt); return true;
		case 0x12: armEmitPOR(rd, rs, rt); return true;
		case 0x13: armEmitPNOR(rd, rs, rt); return true;
		case 0x1A: armEmitPEXCH(rd, rt); return true;
		case 0x1B: armEmitPCPYH(rd, rt); return true;
		case 0x1E: armEmitPEXCW(rd, rt); return true;
		default:   return false;
	}
}

static bool recTranslateOp(u32 op)
{
	const u32 opcode = op >> 26;
	const u32 rs = (op >> 21) & 0x1f;
	const u32 rt = (op >> 16) & 0x1f;
	const u32 rd = (op >> 11) & 0x1f;
	const u32 funct = op & 0x3f;
	const s32 imm = static_cast<s16>(op);

	const u32 sa = (op >> 6) & 0x1f;

	switch (opcode)
	{
		// SPECIAL — R-type register-register ops (Phase 3.2 + 3.3)
		case 0x00:
			switch (funct)
			{
				// Shifts (Phase 3.3) — immediate
				case 0x00: armEmitSLL(rd, rt, sa); return true;
				case 0x02: armEmitSRL(rd, rt, sa); return true;
				case 0x03: armEmitSRA(rd, rt, sa); return true;
				// Shifts (Phase 3.3) — variable
				case 0x04: armEmitSLLV(rd, rt, rs); return true;
				case 0x06: armEmitSRLV(rd, rt, rs); return true;
				case 0x07: armEmitSRAV(rd, rt, rs); return true;
				// Arithmetic (Phase 3.2)
				case 0x20: armEmitADD(rd, rs, rt); return true;
				case 0x21: armEmitADDU(rd, rs, rt); return true;
				case 0x22: armEmitSUB(rd, rs, rt); return true;
				case 0x23: armEmitSUBU(rd, rs, rt); return true;
				case 0x24: armEmitAND(rd, rs, rt); return true;
				case 0x25: armEmitOR(rd, rs, rt); return true;
				case 0x26: armEmitXOR(rd, rs, rt); return true;
				case 0x27: armEmitNOR(rd, rs, rt); return true;
				case 0x2A: armEmitSLT(rd, rs, rt); return true;
				case 0x2B: armEmitSLTU(rd, rs, rt); return true;
				case 0x2C: armEmitDADD(rd, rs, rt); return true;
				case 0x2D: armEmitDADDU(rd, rs, rt); return true;
				case 0x2E: armEmitDSUB(rd, rs, rt); return true;
				case 0x2F: armEmitDSUBU(rd, rs, rt); return true;
				// Shifts (Phase 3.3) — variable 64-bit
				case 0x14: armEmitDSLLV(rd, rt, rs); return true;
				case 0x16: armEmitDSRLV(rd, rt, rs); return true;
				case 0x17: armEmitDSRAV(rd, rt, rs); return true;
				// Shifts (Phase 3.3) — immediate 64-bit + DS*32
				case 0x38: armEmitDSLL(rd, rt, sa); return true;
				case 0x3A: armEmitDSRL(rd, rt, sa); return true;
				case 0x3B: armEmitDSRA(rd, rt, sa); return true;
				case 0x3C: armEmitDSLL32(rd, rt, sa); return true;
				case 0x3E: armEmitDSRL32(rd, rt, sa); return true;
				case 0x3F: armEmitDSRA32(rd, rt, sa); return true;
				// Moves (Phase 3.4)
				case 0x0A: armEmitMOVZ(rd, rs, rt); return true;
				case 0x0B: armEmitMOVN(rd, rs, rt); return true;
				case 0x10: armEmitMFHI(rd); return true;
				case 0x11: armEmitMTHI(rs); return true;
				case 0x12: armEmitMFLO(rd); return true;
				case 0x13: armEmitMTLO(rs); return true;
				// Multiply/Divide (Phase 3.5)
				case 0x18: armEmitMULT(rd, rs, rt); return true;
				case 0x19: armEmitMULTU(rd, rs, rt); return true;
				case 0x1A: armEmitDIV(rs, rt); return true;
				case 0x1B: armEmitDIVU(rs, rt); return true;
				// SYNC (funct 0x0F): pipeline/memory barrier whose interpreter body is
				// EMPTY in this emulator (no EE pipeline/cache timing modelled — see
				// R5900OpcodeImpl SYNC()). Emit nothing instead of block-terminating and
				// single-stepping it; the emit loop still charges its cycles. By far the
				// dominant EE single-step op in real games (The Getaway: ~59% of them).
				case 0x0F: return true;
				default:   return false;
			}

		// MMI — second-pipeline multiply/divide (Phase 3.5). Other MMI ops (SIMD,
		// MFHI1/MFLO1, ...) are not yet implemented and fall through to false.
		case 0x1C:
			switch (funct)
			{
				case 0x18: armEmitMULT1(rd, rs, rt); return true;
				case 0x19: armEmitMULTU1(rd, rs, rt); return true;
				case 0x1A: armEmitDIV1(rs, rt); return true;
				case 0x1B: armEmitDIVU1(rs, rt); return true;
				// Direct tbl_MMI entries (indexed by funct = op & 0x3F).
				case 0x04: armEmitPLZCW(rd, rs); return true;
				// MMI0/1/2/3 SIMD sub-groups (Phase 5.4); sub-op in `sa`.
				case 0x08: return recTranslateMMI0(sa, rd, rs, rt);
				case 0x28: return recTranslateMMI1(sa, rd, rs, rt);
				case 0x09: return recTranslateMMI2(sa, rd, rs, rt);
				case 0x29: return recTranslateMMI3(sa, rd, rs, rt);
				// PMFHL variant is in `sa`; PMTHL is only defined for sa==0.
				case 0x30: return armEmitPMFHL(rd, sa);
				case 0x31: armEmitPMTHL(rs, sa); return true;
				// Parallel shifts by immediate (Phase 5.4 continuation).
				case 0x34: armEmitPSLLH(rd, rt, sa); return true;
				case 0x36: armEmitPSRLH(rd, rt, sa); return true;
				case 0x37: armEmitPSRAH(rd, rt, sa); return true;
				case 0x3C: armEmitPSLLW(rd, rt, sa); return true;
				case 0x3E: armEmitPSRLW(rd, rt, sa); return true;
				case 0x3F: armEmitPSRAW(rd, rt, sa); return true;
				default:   return false;
			}

		// COP1 (FPU). The sub-opcode is the rs field, S-format ops sub-decode on
		// funct. Remaining float arithmetic / compares / BC1 branches return false
		// and fall to the interpreter until they get native EE FPU semantics.
		// Operand mapping per R5900OpcodeTables: ft=rt, fs=rd, fd=sa.
		case 0x11:
			switch (rs)
			{
				case 0x00: armEmitMFC1(rt, rd); return true; // MFC1
				case 0x02: armEmitCFC1(rt, rd); return true; // CFC1
				case 0x04: armEmitMTC1(rd, rt); return true; // MTC1 (fs=rd)
				case 0x06: armEmitCTC1(rd, rt); return true; // CTC1 (fs=rd)
				case 0x10:                                   // COP1_S (single-precision)
					switch (funct)
					{
						// Float arithmetic (Phase 5.2b): ft=rt, fs=rd, fd=sa.
						case 0x00: armEmitADD_S(sa, rd, rt); return true; // ADD_S
						case 0x01: armEmitSUB_S(sa, rd, rt); return true; // SUB_S
						case 0x02: armEmitMUL_S(sa, rd, rt); return true; // MUL_S
						case 0x03: armEmitDIV_S(sa, rd, rt); return true; // DIV_S
						case 0x04: armEmitSQRT_S(sa, rt); return true;    // SQRT_S (ft=rt)
						case 0x16: armEmitRSQRT_S(sa, rd, rt); return true; // RSQRT_S
						case 0x18: armEmitADDA_S(rd, rt); return true;    // ADDA_S (-> ACC)
						case 0x19: armEmitSUBA_S(rd, rt); return true;    // SUBA_S (-> ACC)
						case 0x1A: armEmitMULA_S(rd, rt); return true;    // MULA_S (-> ACC)
						case 0x1C: armEmitMADD_S(sa, rd, rt); return true;  // MADD_S
						case 0x1D: armEmitMSUB_S(sa, rd, rt); return true;  // MSUB_S
						case 0x1E: armEmitMADDA_S(rd, rt); return true;     // MADDA_S (-> ACC)
						case 0x1F: armEmitMSUBA_S(rd, rt); return true;     // MSUBA_S (-> ACC)
						case 0x28: armEmitMAX_S(sa, rd, rt); return true;   // MAX_S
						case 0x29: armEmitMIN_S(sa, rd, rt); return true;   // MIN_S
						case 0x24: armEmitCVT_W(sa, rd); return true;       // CVT_W (fd=sa, fs=rd)
						case 0x30: armEmitC_F(rd, rt); return true;  // C.F  (set FCR31 C-bit; fs=rd, ft=rt)
						case 0x32: armEmitC_EQ(rd, rt); return true; // C.EQ
						case 0x34: armEmitC_LT(rd, rt); return true; // C.LT
						case 0x36: armEmitC_LE(rd, rt); return true; // C.LE
						// Bit-exact ops (Phase 5.2a).
						case 0x05: armEmitABS_S(sa, rd); return true; // ABS_S (fd=sa, fs=rd)
						case 0x06: armEmitMOV_S(sa, rd); return true; // MOV_S
						case 0x07: armEmitNEG_S(sa, rd); return true; // NEG_S
						default:   return false;
					}
				case 0x14: // COP1_W: only CVT_S (funct 0x20); fd=sa, fs=rd.
					if (funct == 0x20) { armEmitCVT_S(sa, rd); return true; }
					return false;
				default: return false;
			}

		// Immediate arithmetic (Phase 3.1)
		case 0x08: armEmitADDI(rt, rs, imm); return true;
		case 0x09: armEmitADDIU(rt, rs, imm); return true;
		case 0x0A: armEmitSLTI(rt, rs, imm); return true;
		case 0x0B: armEmitSLTIU(rt, rs, imm); return true;
		case 0x0C: armEmitANDI(rt, rs, static_cast<u16>(op)); return true;
		case 0x0D: armEmitORI(rt, rs, static_cast<u16>(op)); return true;
		case 0x0E: armEmitXORI(rt, rs, static_cast<u16>(op)); return true;
		case 0x0F: armEmitLUI(rt, static_cast<u16>(op)); return true;
		case 0x18: armEmitDADDI(rt, rs, imm); return true;
		case 0x19: armEmitDADDIU(rt, rs, imm); return true;

		// Scalar loads. The (bits, sign) pair drives the extend inside the helper:
		// LWU zero-extends a word, LD is a full 64-bit load (sign is irrelevant).
		case OP_LB:  armEmitLoadGpr(8,  true,  rt, rs, imm); return true;
		case OP_LBU: armEmitLoadGpr(8,  false, rt, rs, imm); return true;
		case OP_LH:  armEmitLoadGpr(16, true,  rt, rs, imm); return true;
		case OP_LHU: armEmitLoadGpr(16, false, rt, rs, imm); return true;
		case OP_LW:  armEmitLoadGpr(32, true,  rt, rs, imm); return true;
		case OP_LWU: armEmitLoadGpr(32, false, rt, rs, imm); return true;
		case OP_LD:  armEmitLoadGpr(64, false, rt, rs, imm); return true;

		// Scalar stores (the low `bits` bits of GPR[rt]).
		case OP_SB: armEmitStoreGpr(8,  rt, rs, imm); return true;
		case OP_SH: armEmitStoreGpr(16, rt, rs, imm); return true;
		case OP_SW: armEmitStoreGpr(32, rt, rs, imm); return true;
		case OP_SD: armEmitStoreGpr(64, rt, rs, imm); return true;

		// Unaligned load/store byte-merge forms (interpreter-exact; heavily used in
		// memcpy-style loops — previously interpreter single-steps).
		case 0x22: armEmitLWL(rt, rs, imm); return true;
		case 0x26: armEmitLWR(rt, rs, imm); return true;
		case 0x2A: armEmitSWL(rt, rs, imm); return true;
		case 0x2E: armEmitSWR(rt, rs, imm); return true;
		case 0x1A: armEmitLDL(rt, rs, imm); return true;
		case 0x1B: armEmitLDR(rt, rs, imm); return true;
		case 0x2C: armEmitSDL(rt, rs, imm); return true;
		case 0x2D: armEmitSDR(rt, rs, imm); return true;

		// 128-bit quadword load/store (16-byte aligned).
		case OP_LQ: armEmitLoadQuad(rt, rs, imm); return true;
		case OP_SQ: armEmitStoreQuad(rt, rs, imm); return true;

		// FPU load/store (Phase 5.2a) — 32-bit transfer between memory and FPR[rt].
		case OP_LWC1: armEmitLWC1(rt, rs, imm); return true;
		case OP_SWC1: armEmitSWC1(rt, rs, imm); return true;

		// CACHE (0x2F): EE data-cache hint/maintenance. It does real work in the
		// interpreter (Cache.cpp CACHE(): line invalidate/writeback, writes CP0.TagLo)
		// so it can't be a no-op — but it only reads rs, writes no GPR, never touches
		// cpuRegs.pc, raises no exception, and does NOT trigger code invalidation
		// (Cpu->Clear). So inline-interpret it in-block exactly like the COP0 ops below
		// instead of block-terminating + single-stepping. recTranslateOp runs after
		// recCacheFlushAll (recTranslateOpOptimized), so cpuRegs holds the current rs.
		// 2nd-most-dominant EE single-step op (The Getaway: ~39% of them).
		case 0x2F: recEmitInterpInline(op); return true;

		// COP0 (Phase 5.1) — same inline-interpreter strategy as COP2: keep straight-line
		// COP0 ops in the block instead of breaking it + single-stepping. COP0 is not a
		// per-op perf item (see x86/iCOP0.cpp's note), so the win is purely avoiding block
		// fragmentation. We must NOT inline anything that:
		//   - writes cpuRegs.pc:       BC0 branches (rs==0x08), ERET (C0 funct 0x18);
		//   - needs a live cpuRegs.cycle: MFC0/MTC0 of Count (Rd==9) or the PERF counters
		//     (Rd==25). This rec only flushes cpuRegs.cycle at the block tail, so a
		//     mid-block read would be stale — COP0.cpp warns that two MFC0 Count in one
		//     block before the cycle update return increment 0 and games lock up;
		//   - gates interrupts with timing the x86 rec specifically branches after: EI/DI,
		//     WAIT.
		// Those stay on the interpreter single-step path (return false) here. NOTE: a
		// straight-line DI is intercepted earlier, in recRecompile's emit loop, and emitted
		// natively with the x86 recDI one-instruction delay (recIsCop0DI + recEmitCop0DI);
		// it only reaches this default→false path when it sits in a branch delay slot, where
		// x86 likewise skips the delay (g_recompilingDelaySlot) and the inline-interp DI here
		// just applies the Status update. MTC0 Status/Config
		// are fine to inline: the x86 rec doesn't force a branch after them either, so a
		// resulting interrupt is recognised at the block-tail event test just the same;
		// TLB writes call MapTLB→recClear, which is safe mid-block (targeted recLUT reset,
		// the running block keeps its valid host code and recompiles cleared slots on the
		// next dispatch).
		case 0x10:
			switch (rs)
			{
				case 0x00: // MFC0
				case 0x04: // MTC0
					if (rd == 9 || rd == 25)
						return false; // Count / PERF need a live cpuRegs.cycle
					recEmitInterpInline(op);
					return true;
				case 0x10: // C0 — inline the TLB ops only
					switch (funct)
					{
						case 0x01: // TLBR
						case 0x02: // TLBWI
						case 0x06: // TLBWR
						case 0x08: // TLBP
							recEmitInterpInline(op);
							return true;
						default:
							return false; // ERET (0x18) writes PC; EI/DI/WAIT gate interrupts
					}
				default:
					return false; // BC0 branches (rs==0x08) + COP0_Unknown
			}

		// COP2 — VU0 macro mode. CpuVU0 is microVU0 (a recompiler), so a COP2 op may need
		// to finish/sync a deferred VU0 micro program before touching VU0 state. Macro mode
		// (Phase 7.9) drives that precise, analysis-driven sync via the M2 helpers + M1 flags.
		// Transfer ops ported natively as M3 lands them; the rest still inline the interpreter
		// (which self-syncs via _vu0FinishMicro) until M5 ports the ALU. The host-side
		// cpuRegs.code is set before the native handlers because their _Rt_/_Rd_ macros and
		// COP2_Interlock read it at emit time. The BC2 branches (rs==0x08) write cpuRegs.pc
		// and are emitted natively by recRecompile (recIsHandledBranch/recIsLikelyBranch +
		// recEmitBranch/armEmitBranchLikelyTest, Phase M4), which ends the block at them — so
		// they never reach here as a straight-line op (the case below is a defensive fallback).
		case 0x12:
			switch (rs)
			{
				case 0x01: // QMFC2 (M3.3) — native, memory-backed
					cpuRegs.code = op;
					recQMFC2();
					return true;
				case 0x02: // CFC2 (M3.1) — native, memory-backed
					cpuRegs.code = op;
					recCFC2();
					return true;
				case 0x05: // QMTC2 (M3.3) — native, memory-backed
					cpuRegs.code = op;
					recQMTC2();
					return true;
				case 0x06: // CTC2 (M3.2) — native, memory-backed
					cpuRegs.code = op;
					recCTC2();
					return true;
				case 0x08:
					return false; // BC2F/BC2T/BC2FL/BC2TL — handled natively as a block-terminating
					              // branch in recRecompile (M4); never reached here in practice.
				default:
					// SPECIAL1/SPECIAL2 macro ops. All the VU ALU/transfer families emit natively
					// via the microVU0 single-op emitters (M5.1-M5.4). Faithful to x86 recCOP2_SPEC1:
					// emit the FINISH prologue — mVUFinishVU0 on EEINST_COP2_{SYNC,FINISH}_VU0, a
					// full finish (ALU ops never lazy-SYNC and never interlock) — then the native
					// op. mVUFinishVU0 commits no cycles (so the macro ops are excluded from
					// recOpNeedsCycleFlush and their cycles ride forward).
					//
					// The else branch is reached only by CALLMS/CALLMSR (M5.5), which stay on the
					// interpreter by design — x86 emits them via INTERPRETATE_COP2_FUNC, not a
					// native macro. The inline-interp path is faithful: the interpreter
					// (vu0ExecMicro) self-finishes any running VU0 and launches the microprogram,
					// reading VU state from the memory the macro emitters keep committed — at least
					// as strong as x86's iFlushCall(FLUSH_FREE_XMM | FLUSH_FREE_VU0). The matching
					// cycle commit (x86's scaleblockcycles_clear before recCall) is emitted in
					// recRecompile via recCop2IsCallms/recEmitCommitBlockCycles. (An unknown/illegal
					// COP2 SPECIAL op would also land here and harmlessly run the interpreter.)
					cpuRegs.code = op; // _Fs_/_Ft_/_X_Y_Z_W read microVU0.code = cpuRegs.code
					if (recVUMacroIsMode0(op))
					{
						if (g_pCurInstInfo->info & (EEINST_COP2_SYNC_VU0 | EEINST_COP2_FINISH_VU0))
							mVUFinishVU0();
						recVUMacroEmitMode0(op);
					}
					else
					{
						recEmitInterpInline(op); // CALLMS/CALLMSR (interp by design, M5.5)
					}
					return true;
			}

		// COP2 quadword load/store (VF[rt] ↔ memory). Native (M3.4): the analysis-driven
		// SYNC/FINISH dispatch + the vtlb quad path, targeting VU0.VF[rt]. No COP2_Interlock
		// (faithful to microVU_Macro.inl). cpuRegs.code set for the _Rt_/_Rs_/_Imm_ macros.
		case OP_LQC2:
			cpuRegs.code = op;
			recLQC2();
			return true;
		case OP_SQC2:
			cpuRegs.code = op;
			recSQC2();
			return true;

		default: return false;
	}
}

// --------------------------------------------------------------------------------------
//  Branch / jump compilation (Phase 4.3)
// --------------------------------------------------------------------------------------
// Decode a control-flow opcode at branchpc and emit the matching Phase 4.1/4.2
// generator (which writes cpuRegs.pc and any link register). Returns true if a
// generator handled it. The compile-time target/fallthrough/link constants follow
// the interpreter's macros with _PC_ == branchpc + 4 (the delay-slot address):
//   J/JAL  target = (instr_index << 2) | ((branchpc + 4) & 0xF0000000)
//   branch target = (branchpc + 4) + (s16(imm) << 2)
//   fallthrough / link = branchpc + 8
// Likely branches, coprocessor branches, and traps return false (interpreter
// fallback handles them, including their delay-slot semantics).
static bool recEmitBranch(u32 op, u32 branchpc)
{
	const u32 opcode = op >> 26;
	const u32 rs = (op >> 21) & 0x1f;
	const u32 rt = (op >> 16) & 0x1f;
	const u32 rd = (op >> 11) & 0x1f;
	const u32 funct = op & 0x3f;

	const u32 delaypc = branchpc + 4;
	const u32 jtarget = ((op & 0x03ffffff) << 2) | (delaypc & 0xf0000000u);
	const u32 btarget = delaypc + (static_cast<u32>(static_cast<s32>(static_cast<s16>(op))) << 2);
	const u32 fallthrough = branchpc + 8;
	const u32 linkpc = branchpc + 8;

	switch (opcode)
	{
		case 0x02: armEmitJ(jtarget); return true;
		case 0x03: armEmitJAL(jtarget, linkpc); return true;
		case 0x04: armEmitBEQ(rs, rt, btarget, fallthrough); return true;
		case 0x05: armEmitBNE(rs, rt, btarget, fallthrough); return true;
		case 0x06: armEmitBLEZ(rs, btarget, fallthrough); return true;
		case 0x07: armEmitBGTZ(rs, btarget, fallthrough); return true;

		case 0x00: // SPECIAL: JR / JALR
			if (funct == 0x08) { armEmitJR(rs); return true; }
			if (funct == 0x09) { armEmitJALR(rd, rs, linkpc); return true; }
			return false;

		case 0x01: // REGIMM: BLTZ / BGEZ / BLTZAL / BGEZAL (rt selector)
			switch (rt)
			{
				case 0x00: armEmitBLTZ(rs, btarget, fallthrough); return true;
				case 0x01: armEmitBGEZ(rs, btarget, fallthrough); return true;
				case 0x10: armEmitBLTZAL(rs, btarget, fallthrough, linkpc); return true;
				case 0x11: armEmitBGEZAL(rs, btarget, fallthrough, linkpc); return true;
				default: return false; // likely (BLTZL/...) + traps
			}

		case 0x11: // COP1: BC1 branches live under rs==0x08 (BC); rt selects tf/likely.
			if (rs == 0x08)
			{
				if (rt == 0x00) { armEmitBC1F(btarget, fallthrough); return true; }  // BC1F
				if (rt == 0x01) { armEmitBC1T(btarget, fallthrough); return true; }  // BC1T
			}
			return false; // BC1FL/BC1TL (likely) + non-branch COP1 ops

		case 0x12: // COP2: BC2 branches live under rs==0x08 (BC); rt selects tf/likely.
			if (rs == 0x08)
			{
				if (rt == 0x00) { armEmitBC2F(btarget, fallthrough); return true; }  // BC2F
				if (rt == 0x01) { armEmitBC2T(btarget, fallthrough); return true; }  // BC2T
			}
			return false; // BC2FL/BC2TL (likely) + COP2 transfer/macro ops (straight-line)

		default: return false;
	}
}

// block-terminating branch; everything else is either straight-line codegen or an
// interpreter fallback.)
static bool recIsHandledBranch(u32 op)
{
	const u32 opcode = op >> 26;
	const u32 funct = op & 0x3f;
	const u32 rs = (op >> 21) & 0x1f;
	const u32 rt = (op >> 16) & 0x1f;
	switch (opcode)
	{
		case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
			return true;
		case 0x00:
			return funct == 0x08 || funct == 0x09;
		case 0x01:
			return rt == 0x00 || rt == 0x01 || rt == 0x10 || rt == 0x11;
		case 0x11: // COP1: only BC1F/BC1T (rs==BC, rt 0/1); all other COP1 ops are straight-line.
			return rs == 0x08 && (rt == 0x00 || rt == 0x01);
		case 0x12: // COP2: only BC2F/BC2T (rs==BC, rt 0/1); all other COP2 ops are straight-line/macro.
			return rs == 0x08 && (rt == 0x00 || rt == 0x01);
		default:
			return false;
	}
}

// Branch-likely forms (delay slot nullified when not taken). These get native
// codegen via armEmitBranchLikelyTest + a conditional skip over the delay-slot
// code in recRecompile; previously every one forced an interpreter single-step
// block (a C call + full dispatcher round-trip per execution).
static bool recIsLikelyBranch(u32 op)
{
	const u32 opcode = op >> 26;
	const u32 rs = (op >> 21) & 0x1f;
	const u32 rt = (op >> 16) & 0x1f;
	switch (opcode)
	{
		case 0x14: // BEQL
		case 0x15: // BNEL
		case 0x16: // BLEZL
		case 0x17: // BGTZL
			return true;
		case 0x01: // REGIMM: BLTZL / BGEZL
			return rt == 0x02 || rt == 0x03;
		case 0x11: // COP1: BC1FL / BC1TL
			return rs == 0x08 && (rt == 0x02 || rt == 0x03);
		case 0x12: // COP2: BC2FL / BC2TL
			return rs == 0x08 && (rt == 0x02 || rt == 0x03);
		default:
			return false;
	}
}

// COP0 DI (disable interrupts): COP0, CO (rs==0x10), funct 0x39.
static bool recIsCop0DI(u32 op)
{
	return (op >> 26) == 0x10 && ((op >> 21) & 0x1f) == 0x10 && (op & 0x3f) == 0x39;
}

// MIPS trap ops: SPECIAL T{GE,GEU,LT,LTU,EQ,NE} (funct 0x30-0x34,0x36) and REGIMM
// T{GE,GEU,LT,LTU,EQ,NE}I (rt 0x08-0x0C,0x0E). Emitted natively (block-conditional)
// in recRecompile — see recEmitTrapCompareIfTrap.
static bool recIsTrap(u32 op)
{
	const u32 opcode = op >> 26;
	if (opcode == 0x00)
	{
		const u32 funct = op & 0x3f;
		return funct == 0x30 || funct == 0x31 || funct == 0x32 ||
		       funct == 0x33 || funct == 0x34 || funct == 0x36;
	}
	if (opcode == 0x01)
	{
		const u32 rt = (op >> 16) & 0x1f;
		return rt == 0x08 || rt == 0x09 || rt == 0x0A ||
		       rt == 0x0B || rt == 0x0C || rt == 0x0E;
	}
	return false;
}

// Can `op` be safely emitted inline as DI's one-instruction-delayed slot? The x86
// recDI compiles whatever follows DI before applying the interrupt-disable; on this
// rec the delayed op is emitted straight-line via recEmitOp (native, else inline
// interpreter), so it must be an op that is correct to splice mid-block in program
// order. That excludes control-flow / PC-writing / interrupt-gating / exception-
// raising / cycle-sensitive ops, for which we instead end the block at DI and let it
// single-step (DI then applies immediately — an accepted corner; a benign straight-
// line op is what virtually always follows a DI). Branches are caught by the


// Emit cpuRegs.code = op, then call the interpreter's handler for `op`. Used for a
// delay-slot instruction the straight-line generators can't handle. Does NOT touch
// cpuRegs.pc (the branch generator already committed the next PC, and a normal
// delay-slot op never writes PC). RESTATEPTR(x19) is callee-saved across the call.
static void recEmitInterpInline(u32 op)
{
	armAsm->Mov(RSCRATCHADDR.W(), op);
	armAsm->Str(RSCRATCHADDR.W(), a64::MemOperand(RESTATEPTR, EE_CODE_OFFSET));
	armEmitCall(reinterpret_cast<const void*>(R5900::GetInstruction(op).interpret));
}

// COP0 DI — clear Status.EIE (disable interrupts) under the same condition as
// Interpreter::COP0::DI and the x86 recDI (iCOP0.cpp): only when the CPU is in a
// privileged context, i.e. (Status & (EXL|ERL|EDI)) != 0  ||  Status.KSU == 0.
// This emits just the "DI takes effect" status update; the one-instruction delay
// the x86 rec applies (recompileNextInstruction before this) is reproduced by the
// caller in recRecompile, which emits the following guest instruction first.
//
// Emitted with only encodable logical immediates so VIXL never needs a scratch
// register, and the status word is held in RSCRATCHADDR.W() (x17, removed from the
// VIXL scratch pool in armStartBlock) — so it cannot be clobbered by an implicit
// VIXL temp. Touches only cpuRegs.CP0.n.Status (no guest GPRs), so it is safe to
// splice into the middle of a block after the delayed instruction.
static void recEmitCop0DI()
{
	const a64::Register status = RSCRATCHADDR.W();
	armAsm->Ldr(status, a64::MemOperand(RESTATEPTR, EE_COP0_STATUS_OFFSET));

	a64::Label do_clear, done;
	armAsm->Tst(status, 0x6);      // EXL | ERL set -> privileged, clear EIE
	armAsm->B(&do_clear, a64::ne);
	armAsm->Tst(status, 0x20000);  // EDI set -> clear EIE
	armAsm->B(&do_clear, a64::ne);
	armAsm->Tst(status, 0x18);     // KSU: non-zero == user/supervisor -> leave EIE
	armAsm->B(&done, a64::ne);
	armAsm->Bind(&do_clear);
	armAsm->Bic(status, status, 0x10000); // EIE
	armAsm->Str(status, a64::MemOperand(RESTATEPTR, EE_COP0_STATUS_OFFSET));
	armAsm->Bind(&done);

// --------------------------------------------------------------------------------------
//  MIPS trap opcodes — native codegen (block-conditional). The interpreter trap funcs
//  (R5900OpcodeImpl.cpp) compute "if (cond) trap()", and trap() does cpuRegs.pc -= 4 then
//  cpuException(0x34) which redirects pc to the exception vector. The recompiler can't
//  continue straight-line through a taken trap, so this mirrors x86's recBranchCall
//  treatment (block-terminating) — but only on the rare TAKEN path: we emit a native
//  64-bit compare and branch OVER the raise block when the trap is NOT taken (the common
//  case stays in-block, no dispatch). On the taken path we run the interpreter op (which
//  raises), commit the block's cycles, and tail into DispatcherEvent to service events and
//  re-dispatch from the new pc. The caller has already flushed+killed the GPR cache (so
//  memory is authoritative for both the compare and the interpreter), exactly like a
//  branch. RSCRATCHADDR(x17)=lhs, RXVIXLSCRATCH(x16)=rhs — dead scratch between ops; both
//  are consumed by the Cmp before the raise block (which reuses x17) runs.
//
//  The skip condition passed in is the INVERSE of the interpreter's trap-if test:
//   TGE/TGEI rs>=rt  -> skip lt   TGEU/TGEIU rs>=rt(u) -> skip lo
//   TLT/TLTI rs<rt   -> skip ge   TLTU/TLTIU rs<rt(u)  -> skip hs
//   TEQ/TEQI rs==rt  -> skip ne   TNE/TNEI   rs!=rt    -> skip eq
static void recEmitTrapRegCompare(u32 rs, u32 rt, a64::Condition skip_cond, a64::Label* skip)
{
	armAsm->Ldr(RSCRATCHADDR, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rs))); // GPR[rs].UD[0]
	if (rt == 0)
		armAsm->Cmp(RSCRATCHADDR, 0);
	else
	{
		armAsm->Ldr(RXVIXLSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt))); // GPR[rt].UD[0]
		armAsm->Cmp(RSCRATCHADDR, RXVIXLSCRATCH);
	}
	armAsm->B(skip, skip_cond);
}

static void recEmitTrapImmCompare(u32 rs, s32 imm, a64::Condition skip_cond, a64::Label* skip)
{
	armAsm->Ldr(RSCRATCHADDR, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rs))); // GPR[rs].UD[0]
	// _Imm_ is the sign-extended 16-bit immediate. The signed forms compare against the
	// s64 value; the unsigned forms (TGEIU/TLTIU) compare (u64)_Imm_, which is the same
	// bit pattern — only the branch condition differs.
	armAsm->Mov(RXVIXLSCRATCH, static_cast<u64>(static_cast<s64>(imm)));
	armAsm->Cmp(RSCRATCHADDR, RXVIXLSCRATCH);
	armAsm->B(skip, skip_cond);
}

// Emits the trap-condition compare + "branch over the raise block when NOT taken" for a
// trap op; returns false (emitting nothing) for a non-trap op. Decode mirrors recIsTrap.
static bool recEmitTrapCompareIfTrap(u32 op, a64::Label* skip)
{
	const u32 opcode = op >> 26;
	const u32 funct = op & 0x3f;
	const u32 rs = (op >> 21) & 0x1f;
	const u32 rt = (op >> 16) & 0x1f;
	const s32 imm = static_cast<s16>(op);
	if (opcode == 0x00) // SPECIAL register-form traps
	{
		switch (funct)
		{
			case 0x30: recEmitTrapRegCompare(rs, rt, a64::lt, skip); return true; // TGE
			case 0x31: recEmitTrapRegCompare(rs, rt, a64::lo, skip); return true; // TGEU
			case 0x32: recEmitTrapRegCompare(rs, rt, a64::ge, skip); return true; // TLT
			case 0x33: recEmitTrapRegCompare(rs, rt, a64::hs, skip); return true; // TLTU
			case 0x34: recEmitTrapRegCompare(rs, rt, a64::ne, skip); return true; // TEQ
			case 0x36: recEmitTrapRegCompare(rs, rt, a64::eq, skip); return true; // TNE
			default:   return false;
		}
	}
	if (opcode == 0x01) // REGIMM immediate-form traps
	{
		switch (rt)
		{
			case 0x08: recEmitTrapImmCompare(rs, imm, a64::lt, skip); return true; // TGEI
			case 0x09: recEmitTrapImmCompare(rs, imm, a64::lo, skip); return true; // TGEIU
			case 0x0A: recEmitTrapImmCompare(rs, imm, a64::ge, skip); return true; // TLTI
			case 0x0B: recEmitTrapImmCompare(rs, imm, a64::hs, skip); return true; // TLTIU
			case 0x0C: recEmitTrapImmCompare(rs, imm, a64::ne, skip); return true; // TEQI
			case 0x0E: recEmitTrapImmCompare(rs, imm, a64::eq, skip); return true; // TNEI
			default:   return false;
		}
	}
	return false;
}

// True for ops that run the interpreter inline AND need a live, current cpuRegs.cycle —
// COP2 / VU0-macro ops (opcode 0x12, excluding the BC2 branches which already single-step).
// The VU sync inside the COP2 handler reads cpuRegs.cycle, so the block's accumulated cycles
// must be committed first; x86 does this via `cpuRegs.cycle += scaleblockcycles_clear()` before
// every COP2 op (microVU_Macro.inl). Without it the VU kicks at a stale EE time and geometry
