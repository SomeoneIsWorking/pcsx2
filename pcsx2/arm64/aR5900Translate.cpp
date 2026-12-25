// SPDX-FileCopyrightText: 2026 isztld <https://isztld.com/>
// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

// One instruction of the main processor becomes host code here, by itself. What ends a block is in aR5900.cpp.

#include "arm64/aR5900Block.h"

#include "Memory.h"
#include "R5900.h"
#include "R5900OpcodeTables.h"

#include "common/Assertions.h"
#include "common/Pcsx2Defs.h"

#include <cstring>

namespace a64 = vixl::aarch64;

using namespace EeBlock;

// Byte offset of cpuRegs.CP0.n.Status (the COP0 interrupt/mode status word the DI
// generator clears Status.EIE in).
static constexpr u32 EE_COP0_STATUS_OFFSET =
	static_cast<u32>(offsetof(cpuRegisters, CP0) + offsetof(CP0regs, n.Status));

// --------------------------------------------------------------------------------------
//  Single-instruction decode + dispatch (Phase 2.3)
// --------------------------------------------------------------------------------------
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

// MMI sub-group decoders (Phase 5.4). The MMI0/1/2/3 classes carry their real
// opcode in the `sa` field (bits 10:6); each indexes a 32-entry table (see
// R5900OpcodeTables.cpp tbl_MMI0..3) — the case labels below mirror those tables
// exactly. Any sub-op without a native generator returns false and falls back to
// the interpreter.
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
		case 0x1B: armEmitQFSRV(rd, rs, rt); return true;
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

// MFC0 and MTC0 of a register that goes with the time: the same ones as on x86, for every commit rounds up to a cycle.
static bool NeedsTime(u32 op, u32 rs, u32 rt, u32 rd)
{
	const bool writes = rs == 0x04;
	if (rs != 0x00 && !writes)
		return false;
	switch (rd)
	{
		case 9: return true; // Count
		case 12: return writes; // Status
		case 25: // the counters, and their control where the lowest bit is clear
			if (op & 1)
				return writes || rt != 0;
			return writes && (op & 0x3e) == 0;
		default: return false;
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
				case 0x28: armEmitMFSA(rd); return true;
				case 0x29: armEmitMTSA(rs); return true;
				case 0x0F: return true; // SYNC: there is no pipeline to wait for
				default:   return false;
			}

		// MMI
		case 0x1C:
			switch (funct)
			{
				case 0x18: armEmitMULT1(rd, rs, rt); return true;
				case 0x19: armEmitMULTU1(rd, rs, rt); return true;
				case 0x1A: armEmitDIV1(rs, rt); return true;
				case 0x1B: armEmitDIVU1(rs, rt); return true;
				case 0x00: armEmitMADD(rd, rs, rt); return true;
				case 0x01: armEmitMADDU(rd, rs, rt); return true;
				case 0x20: armEmitMADD1(rd, rs, rt); return true;
				case 0x21: armEmitMADDU1(rd, rs, rt); return true;
				case 0x10: armEmitMFHI1(rd); return true;
				case 0x11: armEmitMTHI1(rs); return true;
				case 0x12: armEmitMFLO1(rd); return true;
				case 0x13: armEmitMTLO1(rs); return true;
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

		// REGIMM: what is no branch and no trap.
		case 0x01:
			switch (rt)
			{
				case 0x18: armEmitMTSAB(rs, imm); return true;
				case 0x19: armEmitMTSAH(rs, imm); return true;
				default:   return false;
			}

		// COP1 (FPU). The sub-opcode is the rs field, S-format ops sub-decode on
		// funct.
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

		// CACHE and PREF: there is no cache.
		case 0x2F:
		case 0x33: return true;

		// COP0: the interpreter does it. Some registers go with the time, which has to be right before the call.
		case 0x10:
			if (NeedsTime(op, rs, rt, rd))
				EmitCommitCycles(RXARG1);
			return false;

		// COP2, VU0 macro mode. They read the instruction from cpuRegs.code while they are written.
		case 0x12:
			switch (rs)
			{
				case 0x01: EmitQMFC2(); return true;
				case 0x02: EmitCFC2(); return true;
				case 0x05: EmitQMTC2(); return true;
				case 0x06: EmitCTC2(); return true;
				default:
					if (recVUMacroIsMode0(op))
					{
						if (g_pCurInstInfo->info & (EEINST_COP2_SYNC_VU0 | EEINST_COP2_FINISH_VU0))
							EmitFinishVU0();
						recVUMacroEmitMode0(op);
						return true;
					}
					// CALLMS and CALLMSR start a VU0 program, which takes the time from here.
					EmitCommitCycles(RXARG1);
					return false;
			}

		case OP_LQC2: EmitLQC2(); return true;
		case OP_SQC2: EmitSQC2(); return true;

		default: return false;
	}
}

void EeBlock::EmitInterpreter(u32 op, u32 pc)
{
	EmitWritePc(pc + 4);
	armAsm->Mov(RSCRATCHADDR.W(), op);
	armAsm->Str(RSCRATCHADDR.W(), a64::MemOperand(RESTATEPTR, EE_CODE_OFFSET));
	armEmitCall(reinterpret_cast<const void*>(R5900::GetInstruction(op).interpret));
}

void EeBlock::EmitInstruction(u32 op, u32 pc)
{
	cpuRegs.code = op;
	if (!recTranslateOp(op))
		EmitInterpreter(op, pc);
}

// COP0 DI — clear Status.EIE (disable interrupts) under the same condition as
// Interpreter::COP0::DI and the x86 recDI (iCOP0.cpp): only when the CPU is in a
// privileged context, i.e. (Status & (EXL|ERL|EDI)) != 0  ||  Status.KSU == 0.
// This emits just the "DI takes effect" status update; the one-instruction delay
// the x86 rec applies (recompileNextInstruction before this) is reproduced by the
// caller, which emits the following guest instruction first.
//
// Emitted with only encodable logical immediates so VIXL never needs a scratch
// register, and the status word is held in RSCRATCHADDR.W() (x17, removed from the
// VIXL scratch pool in armStartBlock) — so it cannot be clobbered by an implicit
// VIXL temp. Touches only cpuRegs.CP0.n.Status (no guest GPRs), so it is safe to
// splice into the middle of a block after the delayed instruction.
void EeBlock::EmitDisableInterrupts()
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
}

// --------------------------------------------------------------------------------------
//  MIPS trap opcodes — native codegen (block-conditional). The interpreter trap funcs
//  (R5900OpcodeImpl.cpp) compute "if (cond) trap()", and trap() does cpuRegs.pc -= 4 then
//  cpuException(0x34) which redirects pc to the exception vector. The recompiler can't
//  continue straight-line through a taken trap, so this mirrors x86's recBranchCall
//  treatment (block-terminating) — but only on the rare TAKEN path: we emit a native
//  64-bit compare and branch OVER the raise block when the trap is NOT taken (the common
//  case stays in-block, no dispatch). On the taken path we run the interpreter op (which
//  raises), commit the block's cycles, and tail into DispatcherEvent to service events and
//  re-dispatch from the new pc. RSCRATCHADDR(x17)=lhs, RXVIXLSCRATCH(x16)=rhs — dead scratch between ops; both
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
// trap op; returns false (emitting nothing) for a non-trap op.
bool EeBlock::EmitTrapCondition(u32 op, a64::Label* skip)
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
