// SPDX-FileCopyrightText: 2026 isztld <https://isztld.com/>
// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

// The conditions of the main processor's branches.

#include "arm64/aR5900Block.h"

#include "Hw.h"
#include "Memory.h"
#include "R5900.h"
#include "VU.h"

#include "common/Assertions.h"

namespace a64 = vixl::aarch64;

// Scratch register (caller-saved; clobbered freely by these generators).
static const a64::Register RSCRATCH = RSCRATCHADDR;
static const a64::Register RSCRATCHW = RSCRATCHADDR.W();

static constexpr u32 FPUflagC = 0x00800000;
static constexpr u32 VU0_VBS0 = 0x100;

vixl::aarch64::Condition EeBlock::EmitBranchCondition(u32 op)
{
	const u32 opcode = op >> 26;
	const u32 rs = (op >> 21) & 0x1f;
	const u32 rt = (op >> 16) & 0x1f;

	switch (opcode)
	{
		case 0x04: // BEQ
		case 0x05: // BNE
		case 0x14: // BEQL
		case 0x15: // BNEL
			armAsm->Ldr(RSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rs)));
			armAsm->Ldr(RXVIXLSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rt)));
			armAsm->Cmp(RSCRATCH, RXVIXLSCRATCH);
			return (opcode & 1) ? a64::ne : a64::eq;

		case 0x06: // BLEZ
		case 0x07: // BGTZ
		case 0x16: // BLEZL
		case 0x17: // BGTZL
			armAsm->Ldr(RSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rs)));
			armAsm->Cmp(RSCRATCH, 0);
			return (opcode & 1) ? a64::gt : a64::le;

		case 0x01: // REGIMM: BLTZ / BGEZ and what goes with them
			armAsm->Ldr(RSCRATCH, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(rs)));
			armAsm->Cmp(RSCRATCH, 0);
			return (rt & 1) ? a64::ge : a64::lt;

		case 0x10: // COP0: BC0F / BC0T, whether every DMA channel of DMAC_PCR is done
			armMoveAddressToReg(RSCRATCHADDR, &psHu32(DMAC_PCR));
			armAsm->Ldr(RWARG1, a64::MemOperand(RSCRATCHADDR));
			armMoveAddressToReg(RSCRATCHADDR, &psHu32(DMAC_STAT));
			armAsm->Ldr(RWARG2, a64::MemOperand(RSCRATCHADDR));
			armAsm->Bic(RWARG1, RWARG1, RWARG2);
			armAsm->Tst(RWARG1, 0x3ff);
			return (rt & 1) ? a64::eq : a64::ne;

		case 0x11: // COP1: BC1F / BC1T
			armAsm->Ldr(RSCRATCHW, a64::MemOperand(RESTATEPTR, EE_FPRC_OFFSET(31)));
			armAsm->Tst(RSCRATCHW, FPUflagC);
			return (rt & 1) ? a64::ne : a64::eq;

		case 0x12: // COP2: BC2F / BC2T. No waiting for the unit, as on x86.
			armMoveAddressToReg(RSCRATCHADDR, &VU0.VI[REG_VPU_STAT].UL);
			armAsm->Ldr(RSCRATCHW, a64::MemOperand(RSCRATCHADDR));
			armAsm->Tst(RSCRATCHW, VU0_VBS0);
			return (rt & 1) ? a64::ne : a64::eq;

		default:
			pxFailRel("not a branch");
			return a64::nv;
	}
}
