// SPDX-FileCopyrightText: 2026 isztld <https://isztld.com/>
// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

// ARM64 IOP (R3000A) recompiler, as x86/iR3000A.cpp has it. Not here: the debugger's breakpoints.
//
// The R3000A is plain 32-bit MIPS-I, so
// this is a strict subset of the EE recompiler (pcsx2/arm64/aR5900.cpp): 32-bit GPRs,
// no 128-bit / FPU state, and memory access via the iopMem* helpers (no vtlb fastmem).

#include "arm64/BlockTable.h"
#include "arm64/aR3000A.h"

#include "AVPE/NativeBiosTrace.h"
#include "AVPE/NativeIopExecutionHooks.h"
#include "AVPE/NativeIopReturnSites.h"
#include "Config.h"
#include "DebugTools/Debug.h"
#include "DebugTools/SymbolGuardian.h"
#include "Host.h"
#include "IopBios.h"
#include "IopDma.h"
#include "IopHw.h"
#include "IopMem.h"
#include "Memory.h"
#include "R3000A.h"
#include "R5900.h"
#include "VMManager.h"

#include "common/Assertions.h"
#include "common/Console.h"
#include "common/Pcsx2Defs.h"
#include "common/Perf.h"

#include "fmt/format.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace a64 = vixl::aarch64;

using namespace R3000A;

// --------------------------------------------------------------------------------------
//  IOP code-cache layout
// --------------------------------------------------------------------------------------
// The IOP rec region is pre-reserved by SysMemory (HostMemoryMap::IOPrec*). As with the
// EE rec we carve a tail for the ArmConstantPool (far-jump trampolines + literals VIXL
// loads PC-relative) and roll a cursor through the rest.
static constexpr u32 IOP_CONSTPOOL_SIZE = static_cast<u32>(_1mb);
static constexpr u32 RECOMPILE_HEADROOM = static_cast<u32>(_1mb);

static u8* recPtr = nullptr;
static u8* recPtrEnd = nullptr;
static ArmConstantPool s_const_pool;

// --------------------------------------------------------------------------------------
//  recLUT block-lookup table (mirrors aR5900.cpp / x86 iR3000A.cpp)
// --------------------------------------------------------------------------------------
// Two-level guest-PC -> host-block lookup. recLUT[pc>>16] holds a per-64 KB-page base,
// pre-biased so that *(uptr*)(recLUT[pc>>16] + pc*2) is the one host-pointer slot for
// that 4-byte guest word.
alignas(16) static uptr recLUT[0x10000];

// What makes an address physical when added to it, by its page of 64 KB.
alignas(16) static u32 hwLUT[0x10000];

static __fi u32 HWADDR(u32 mem) { return hwLUT[mem >> 16] + mem; }

static std::vector<uptr> recLutReserve;
static std::vector<uptr> recLutUnmapped;
static size_t recLutEntries = 0;
static uptr* recRAM = nullptr;
static uptr* recROM = nullptr;
static uptr* recROM1 = nullptr;
static uptr* recROM2 = nullptr;

static bool s_extra_ram = false;

static BlockTable s_blocks;

static const void* DispatcherReg = nullptr;
static const void* JITCompile = nullptr;
static const void* EnterRecompiledCode = nullptr;
static const void* ExitRecompiledCode = nullptr;
static const void* UnmappedRecLUTPage = nullptr;

static __fi uptr* recPtrToBlock(u32 pc)
{
	return reinterpret_cast<uptr*>(recLUT[pc >> 16] + pc * (sizeof(uptr) / 4));
}

static bool iopRecExecuting = false;
static bool iopRecNeedsReset = false;

static void recResetRaw();
static void recRecompile(u32 startpc);

// Associate one 64 KB guest page with the slot array `mapbase`, biased so recPtrToBlock
// lands at the right element. Direct port of x86 recLUT_SetPage / aR5900.cpp.
static void recLUT_SetPage(uptr* mapbase, uint pagebase, uint pageidx, uint mappage)
{
	const uint page = pagebase + pageidx;
	pxAssert(page < 0x10000);
	recLUT[page] = reinterpret_cast<uptr>(&mapbase[(static_cast<s32>(mappage) - static_cast<s32>(page)) << 14]);
	hwLUT[page] = 0u - (pagebase << 16);
}

static void recReserveLUT()
{
	recLutEntries = (Ps2MemSize::ExposedIopRam + Ps2MemSize::Rom + Ps2MemSize::Rom1 + Ps2MemSize::Rom2) / 4;
	recLutReserve.assign(recLutEntries, 0);
	recLutUnmapped.assign(_64kb / 4, 0);

	uptr* basepos = recLutReserve.data();
	recRAM = basepos;
	basepos += (Ps2MemSize::ExposedIopRam / 4);
	recROM = basepos;
	basepos += (Ps2MemSize::Rom / 4);
	recROM1 = basepos;
	basepos += (Ps2MemSize::Rom1 / 4);
	recROM2 = basepos;
	basepos += (Ps2MemSize::Rom2 / 4);

	uptr* const unmapped = recLutUnmapped.data();
	for (int i = 0; i < 0x10000; i++)
	{
		recLUT_SetPage(unmapped, i, 0, 0);
		hwLUT[i] = 0;
	}

	// IOP RAM is mirrored at segments 0x0000 / 0x8000 / 0xa000; 0x80 pages (8 MB worth)
	// masked down to the actual RAM size so extra-RAM and 2 MB configs both alias right.
	for (int i = 0; i < 0x80; i++)
	{
		const u32 mask = (Ps2MemSize::ExposedIopRam / _64kb) - 1;
		recLUT_SetPage(recRAM, 0x0000, i, i & mask);
		recLUT_SetPage(recRAM, 0x8000, i, i & mask);
		recLUT_SetPage(recRAM, 0xa000, i, i & mask);
	}

	for (int i = 0x1fc0; i < 0x2000; i++)
	{
		recLUT_SetPage(recROM, 0x0000, i, i - 0x1fc0);
		recLUT_SetPage(recROM, 0x8000, i, i - 0x1fc0);
		recLUT_SetPage(recROM, 0xa000, i, i - 0x1fc0);
	}

	for (int i = 0x1e00; i < 0x1e40; i++)
	{
		recLUT_SetPage(recROM1, 0x0000, i, i - 0x1e00);
		recLUT_SetPage(recROM1, 0x8000, i, i - 0x1e00);
		recLUT_SetPage(recROM1, 0xa000, i, i - 0x1e00);
	}

	for (int i = 0x1e40; i < 0x1e48; i++)
	{
		recLUT_SetPage(recROM2, 0x0000, i, i - 0x1e40);
		recLUT_SetPage(recROM2, 0x8000, i, i - 0x1e40);
		recLUT_SetPage(recROM2, 0xa000, i, i - 0x1e40);
	}
}

static void recClearLUT()
{
	std::fill(recLutReserve.begin(), recLutReserve.end(), reinterpret_cast<uptr>(JITCompile));
	std::fill(recLutUnmapped.begin(), recLutUnmapped.end(), reinterpret_cast<uptr>(UnmappedRecLUTPage));
}

static void recReserve()
{
	recPtr = SysMemory::GetIOPRec();
	recPtrEnd = SysMemory::GetIOPRecEnd() - IOP_CONSTPOOL_SIZE;
	s_const_pool.Init(recPtrEnd, IOP_CONSTPOOL_SIZE);
	recReserveLUT();
}

static void recShutdown()
{
	s_const_pool.Destroy();
	recLutReserve.clear();
	recLutReserve.shrink_to_fit();
	recLutUnmapped.clear();
	recLutUnmapped.shrink_to_fit();
	recRAM = recROM = recROM1 = recROM2 = nullptr;
	recPtr = nullptr;
	recPtrEnd = nullptr;
}

static void recError(u32 error)
{
	Host::ReportErrorAsync("R3000A Exception",
		fmt::format("Jump to {} (PC: 0x{:08x})", error == 0 ? "unmapped recLUT page" : "unaligned address", psxRegs.pc));
	VMManager::SetPaused(true);
	Cpu->ExitExecution();
}

// The code comes out the same at the same place, so a reset while a block is translated may return into it.
static void recGenDispatchers()
{
	armSetAsmPtr(recPtr, recPtrEnd - recPtr, &s_const_pool);
	armStartBlock();

	a64::Label dispatch, leave;

	// *(uptr*)(recLUT[pc>>16] + pc*2)
	DispatcherReg = armGetCurrentCodePointer();
	armAsm->Bind(&dispatch);
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, IOP_PC_OFFSET));
	armAsm->Lsr(RXARG2, RXARG1, 16);
	armMoveAddressToReg(RXARG3, recLUT);
	armAsm->Ldr(RXARG3, a64::MemOperand(RXARG3, RXARG2, a64::LSL, 3));
	armAsm->Add(RXARG3, RXARG3, a64::Operand(RXARG1, a64::LSL, 1));
	armAsm->Ldr(RXARG3, a64::MemOperand(RXARG3));
	armAsm->Br(RXARG3);

	JITCompile = armGetCurrentCodePointer();
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, IOP_PC_OFFSET));
	armEmitCall(reinterpret_cast<const void*>(recRecompile));
	armAsm->B(&dispatch);

	EnterRecompiledCode = armGetCurrentCodePointer();
	armBeginStackFrame(false);
	armMoveAddressToReg(RESTATEPTR, &psxRegs);
	armAsm->B(&dispatch);

	ExitRecompiledCode = armGetCurrentCodePointer();
	armAsm->Bind(&leave);
	armEndStackFrame(false);
	armAsm->Ret();

	UnmappedRecLUTPage = armGetCurrentCodePointer();
	armAsm->Mov(RWARG1, 0);
	armEmitCall(reinterpret_cast<const void*>(recError));
	armAsm->B(&leave);

	recPtr = armEndBlock();
}

static void recResetRaw()
{
	if (CHECK_EXTRAMEM != s_extra_ram)
	{
		recReserveLUT();
		s_extra_ram = !s_extra_ram;
	}

	recPtr = SysMemory::GetIOPRec();
	s_const_pool.Reset();
	recGenDispatchers();
	recClearLUT();
	s_blocks.Reset(JITCompile);
	iopRecNeedsReset = false;
}

static void recResetIOP()
{
	if (iopRecExecuting)
	{
		// The running block has to end first. The cycles that are left count as not run.
		iopRecNeedsReset = true;
		if (psxRegs.iopCycleEE > 0)
		{
			psxRegs.iopBreak += psxRegs.iopCycleEE;
			psxRegs.iopCycleEE = 0;
		}
		return;
	}
	recResetRaw();
}

// --------------------------------------------------------------------------------------
//  Emit helpers
// --------------------------------------------------------------------------------------

// Emit psxRegs.code = op; then call the IOP interpreter handler for `op` (psxBSC, the
// R3000A primary-opcode dispatch table). The handler reads its operands from psxRegs.code
// and does NOT advance pc or charge a cycle. Not for branches.
static void recEmitInterpInline(u32 op)
{
	armAsm->Mov(RWARG1, op);
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, IOP_CODE_OFFSET));
	armEmitCall(reinterpret_cast<const void*>(psxBSC[op >> 26]));
}

// psxRegs.pc = imm (block fallthrough / resume target).
static void recEmitWritePc(u32 pc)
{
	armAsm->Mov(RWARG1, pc);
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, IOP_PC_OFFSET));
}

// --------------------------------------------------------------------------------------
//  Native integer generators (Phase 6.3)
// --------------------------------------------------------------------------------------
// 32-bit MIPS-I integer ops — a strict subset of the EE arith generators
// (pcsx2/arm64/aR5900Arith.cpp + aR5900MultDiv.cpp), but with 32-bit GPRs (no
// sign-extend-to-64) and 32-bit HI/LO. Semantics mirror R3000AOpcodeTables.cpp exactly.
//
// No register allocator yet: each source GPR is read from psxRegs (via RESTATEPTR =
// &psxRegs), the result computed in a scratch W-reg, and stored straight back. GPR[0]
// ($zero) writes are discarded, like the interpreter.
//
// Scratch discipline (see aR5900MultDiv.cpp): x17 (RSCRATCHADDR) is the only register
// removed from VIXL's scratch list by armStartBlock, so it is the safe manual scratch;
// x16 (RXVIXLSCRATCH) doubles as VIXL's macro temp, usable as a plain operand reg only
// when no live value must survive a macro that materialises an immediate.
static const a64::Register RSCRATCH = RSCRATCHADDR;
static const a64::Register RSCRATCHW = RSCRATCHADDR.W();
static const a64::Register RSCRATCH2W = RXVIXLSCRATCH.W();

static __fi a64::MemOperand iopGpr(u32 n) { return a64::MemOperand(RESTATEPTR, IOP_GPR_OFFSET(n)); }
static __fi a64::MemOperand iopHi() { return a64::MemOperand(RESTATEPTR, IOP_HI_OFFSET); }
static __fi a64::MemOperand iopLo() { return a64::MemOperand(RESTATEPTR, IOP_LO_OFFSET); }

// --- I-type immediate ops -------------------------------------------------------------

// ADDI/ADDIU (0x08/0x09): Rt = Rs + (s16)imm. The interpreter never traps overflow, so
// these are identical in the JIT.
static void iopADDI(u32 rt, u32 rs, s32 imm)
{
	if (rt == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	if (imm != 0)
		armAsm->Add(RSCRATCHW, RSCRATCHW, imm);
	armAsm->Str(RSCRATCHW, iopGpr(rt));
}

// SLTI (0x0A): Rt = (s32)Rs < (s32)imm
static void iopSLTI(u32 rt, u32 rs, s32 imm)
{
	if (rt == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Cmp(RSCRATCHW, imm);
	armAsm->Cset(RSCRATCHW, a64::lt);
	armAsm->Str(RSCRATCHW, iopGpr(rt));
}

// SLTIU (0x0B): Rt = (u32)Rs < (u32)(s32)imm. The signed-immediate cmp gives the right
// unsigned result because cmp/cmn set carry identically for the wrapped operand.
static void iopSLTIU(u32 rt, u32 rs, s32 imm)
{
	if (rt == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Cmp(RSCRATCHW, imm);
	armAsm->Cset(RSCRATCHW, a64::lo);
	armAsm->Str(RSCRATCHW, iopGpr(rt));
}

// ANDI/ORI/XORI (0x0C/0x0D/0x0E): Rt = Rs op (u16)imm (zero-extended). The 16-bit value
// is not always a valid ARM64 logical immediate, so materialize it into x16 first.
static void iopANDI(u32 rt, u32 rs, u32 immu)
{
	if (rt == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	if (immu == 0)
	{
		armAsm->Mov(RSCRATCHW, 0);
	}
	else
	{
		armAsm->Mov(RSCRATCH2W, immu);
		armAsm->And(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	}
	armAsm->Str(RSCRATCHW, iopGpr(rt));
}

static void iopORI(u32 rt, u32 rs, u32 immu)
{
	if (rt == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	if (immu != 0)
	{
		armAsm->Mov(RSCRATCH2W, immu);
		armAsm->Orr(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	}
	armAsm->Str(RSCRATCHW, iopGpr(rt));
}

static void iopXORI(u32 rt, u32 rs, u32 immu)
{
	if (rt == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	if (immu != 0)
	{
		armAsm->Mov(RSCRATCH2W, immu);
		armAsm->Eor(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	}
	armAsm->Str(RSCRATCHW, iopGpr(rt));
}

// LUI (0x0F): Rt = imm << 16
static void iopLUI(u32 rt, u32 imm)
{
	if (rt == 0)
		return;
	armAsm->Mov(RSCRATCHW, imm << 16);
	armAsm->Str(RSCRATCHW, iopGpr(rt));
}

// --- R-type reg-reg ALU ops -----------------------------------------------------------

// ADD/ADDU (0x20/0x21): Rd = Rs + Rt (no overflow trap in the JIT).
static void iopADD(u32 rd, u32 rs, u32 rt)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Add(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// SUB/SUBU (0x22/0x23): Rd = Rs - Rt.
static void iopSUB(u32 rd, u32 rs, u32 rt)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Sub(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// AND (0x24).
static void iopAND(u32 rd, u32 rs, u32 rt)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->And(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// OR (0x25).
static void iopOR(u32 rd, u32 rs, u32 rt)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Orr(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// XOR (0x26).
static void iopXOR(u32 rd, u32 rs, u32 rt)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Eor(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// NOR (0x27): Rd = ~(Rs | Rt).
static void iopNOR(u32 rd, u32 rs, u32 rt)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Orr(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Mvn(RSCRATCHW, RSCRATCHW);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// SLT (0x2A): Rd = (s32)Rs < (s32)Rt.
static void iopSLT(u32 rd, u32 rs, u32 rt)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Cmp(RSCRATCHW, RSCRATCH2W);
	armAsm->Cset(RSCRATCHW, a64::lt);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// SLTU (0x2B): Rd = (u32)Rs < (u32)Rt.
static void iopSLTU(u32 rd, u32 rs, u32 rt)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Cmp(RSCRATCHW, RSCRATCH2W);
	armAsm->Cset(RSCRATCHW, a64::lo);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// --- Shifts ---------------------------------------------------------------------------
// 32-bit: amount masked to 5 bits. ARM64 W-reg variable shifts use the low 5 bits of the
// amount reg natively, matching MIPS.

// SLL (0x00).
static void iopSLL(u32 rd, u32 rt, u32 sa)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rt));
	armAsm->Lsl(RSCRATCHW, RSCRATCHW, sa);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// SRL (0x02).
static void iopSRL(u32 rd, u32 rt, u32 sa)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rt));
	armAsm->Lsr(RSCRATCHW, RSCRATCHW, sa);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// SRA (0x03).
static void iopSRA(u32 rd, u32 rt, u32 sa)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rt));
	armAsm->Asr(RSCRATCHW, RSCRATCHW, sa);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// SLLV (0x04): Rd = Rt << (Rs & 31).
static void iopSLLV(u32 rd, u32 rt, u32 rs)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rt));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rs));
	armAsm->Lsl(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// SRLV (0x06): Rd = Rt >> (Rs & 31) (logical).
static void iopSRLV(u32 rd, u32 rt, u32 rs)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rt));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rs));
	armAsm->Lsr(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// SRAV (0x07): Rd = Rt >> (Rs & 31) (arithmetic).
static void iopSRAV(u32 rd, u32 rt, u32 rs)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopGpr(rt));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rs));
	armAsm->Asr(RSCRATCHW, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

// --- HI/LO moves ----------------------------------------------------------------------

static void iopMFHI(u32 rd)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopHi());
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

static void iopMFLO(u32 rd)
{
	if (rd == 0)
		return;
	armAsm->Ldr(RSCRATCHW, iopLo());
	armAsm->Str(RSCRATCHW, iopGpr(rd));
}

static void iopMTHI(u32 rs)
{
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Str(RSCRATCHW, iopHi());
}

static void iopMTLO(u32 rs)
{
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Str(RSCRATCHW, iopLo());
}

// --- Multiply / divide ----------------------------------------------------------------
// HI:LO = Rs * Rt (32x32->64). Unlike the R5900, the R3000A MULT/MULTU do NOT write Rd.

static void iopMult(bool sign, u32 rs, u32 rt)
{
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	if (sign)
		armAsm->Smull(RSCRATCH, RSCRATCHW, RSCRATCH2W);
	else
		armAsm->Umull(RSCRATCH, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopLo()); // LO = low 32 bits of the product
	armAsm->Lsr(RSCRATCH, RSCRATCH, 32);
	armAsm->Str(RSCRATCHW, iopHi()); // HI = high 32 bits
}

// DIV (0x1A): signed. LO = Rs/Rt, HI = Rs%Rt. ARM SDIV reproduces the x86 INT_MIN/-1
// overflow quirk for free (quotient 0x80000000, remainder 0). Only ÷0 needs a fixup:
//   ÷0: LO = (s32)Rs < 0 ? 1 : 0xFFFFFFFF, HI = Rs (already correct — SDIV ÷0 yields 0,
//       so remainder = Rs - 0 = Rs).
static void iopDIV(u32 rs, u32 rt)
{
	a64::Label done;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));  // dividend
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt)); // divisor
	armAsm->Sdiv(RSCRATCHW, RSCRATCHW, RSCRATCH2W);  // quotient
	armAsm->Mul(RSCRATCH2W, RSCRATCHW, RSCRATCH2W);  // quotient * divisor
	armAsm->Str(RSCRATCHW, iopLo());                 // LO = quotient
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Sub(RSCRATCH2W, RSCRATCHW, RSCRATCH2W);  // remainder
	armAsm->Str(RSCRATCH2W, iopHi());                // HI = remainder

	// ÷0 fixup for LO (HI is already == dividend, which is correct for ÷0).
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Cmp(RSCRATCH2W, 0);
	armAsm->B(a64::ne, &done);
	armAsm->Ldr(RSCRATCHW, iopGpr(rs)); // dividend
	armAsm->Cmp(RSCRATCHW, 0);
	armAsm->Mov(RSCRATCH2W, 1);
	armAsm->Csneg(RSCRATCH2W, RSCRATCH2W, RSCRATCH2W, a64::lt); // (dividend<0) ? 1 : -1
	armAsm->Str(RSCRATCH2W, iopLo());
	armAsm->Bind(&done);
}

// DIVU (0x1B): unsigned. ÷0: LO = 0xFFFFFFFF, HI = Rs.
static void iopDIVU(u32 rs, u32 rt)
{
	a64::Label done;
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Udiv(RSCRATCHW, RSCRATCHW, RSCRATCH2W);  // quotient (÷0 -> 0)
	armAsm->Mul(RSCRATCH2W, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCHW, iopLo());
	armAsm->Ldr(RSCRATCHW, iopGpr(rs));
	armAsm->Sub(RSCRATCH2W, RSCRATCHW, RSCRATCH2W);
	armAsm->Str(RSCRATCH2W, iopHi());

	// ÷0 fixup for LO (HI already == dividend).
	armAsm->Ldr(RSCRATCH2W, iopGpr(rt));
	armAsm->Cmp(RSCRATCH2W, 0);
	armAsm->B(a64::ne, &done);
	armAsm->Mov(RSCRATCHW, 0xFFFFFFFFu);
	armAsm->Str(RSCRATCHW, iopLo());
	armAsm->Bind(&done);
}

// --- Load / store ---------------------------------------------------------------------
// IOP memory access goes through the iopMemRead/Write8/16/32 C++ helpers (no vtlb fastmem
// on the IOP). Each generator computes the effective address GPR[rs] + (s16)imm into
// RWARG1 and calls the helper; loads land the result in RWRET (w0). The helper call
// clobbers all caller-saved regs (incl. x16/x17 scratch), but RESTATEPTR=x19 is callee-
// saved and survives, and each generator reads its inputs from psxRegs fresh, so no
// cross-call state is held in scratch.
//
// The IOP ignores load-delay-slots (as does the x86 IOP rec), so writing GPR[rt] right
// after the load — and compiling the following op natively — is correct.

// Effective address GPR[rs] + (s16)imm into dst.W (mirrors armEmitEffectiveAddr).
static void iopEmitEffectiveAddr(const a64::Register& dst, u32 rs, s32 imm)
{
	if (rs == 0)
	{
		armAsm->Mov(dst.W(), imm);
		return;
	}
	armAsm->Ldr(dst.W(), iopGpr(rs));
	if (imm != 0)
		armAsm->Add(dst.W(), dst.W(), imm); // MacroAssembler materializes any s16 imm
}

// LB/LBU/LH/LHU/LW. The read is performed even when rt==0 (the access can have I/O side
// effects); only the GPR write is suppressed, matching psxLB..psxLW.
static void iopEmitLoad(u32 bits, bool sign, u32 rt, u32 rs, s32 imm)
{
	iopEmitEffectiveAddr(RWARG1, rs, imm);

	const void* fn = (bits == 8)  ? reinterpret_cast<const void*>(&iopMemRead8) :
	                 (bits == 16) ? reinterpret_cast<const void*>(&iopMemRead16) :
	                                reinterpret_cast<const void*>(&iopMemRead32);
	armEmitCall(fn);

	if (rt == 0)
		return;

	switch (bits)
	{
		case 8:  sign ? armAsm->Sxtb(RWRET, RWRET) : armAsm->Uxtb(RWRET, RWRET); break;
		case 16: sign ? armAsm->Sxth(RWRET, RWRET) : armAsm->Uxth(RWRET, RWRET); break;
		case 32: break; // full 32-bit result already in RWRET
	}
	armAsm->Str(RWRET, iopGpr(rt));
}

// SB/SH/SW. GPR[0] reads as zero straight from psxRegs, so rt==0 needs no special case.
static void iopEmitStore(u32 bits, u32 rt, u32 rs, s32 imm)
{
	armAsm->Ldr(RWARG2, iopGpr(rt)); // value to store (low `bits` bits used by the helper)
	iopEmitEffectiveAddr(RWARG1, rs, imm);

	const void* fn = (bits == 8)  ? reinterpret_cast<const void*>(&iopMemWrite8) :
	                 (bits == 16) ? reinterpret_cast<const void*>(&iopMemWrite16) :
	                                reinterpret_cast<const void*>(&iopMemWrite32);
	armEmitCall(fn);
}

// --- Unaligned load / store (LWL/LWR/SWL/SWR) -----------------------------------------
// Read-modify-(write) with a runtime byte shift = (EA & 3) << 3 and runtime masks, mirroring
// psxLWL/psxLWR/psxSWL/psxSWR exactly. The aligned word at (EA & ~3) is read with
// iopMemRead32; stores then merge GPR[rt] with it and iopMemWrite32 it back.
//
// Only `mem` (the iopMemRead32 result, in RWRET) has to survive forward across the merge;
// the address and shift are recomputed from psxRegs after the call (GPR[rs] is unchanged by
// the access, so the recompute is identical). Working regs after the call: RWRET(w0),
// RWARG2..4 (w1-w3) and RSCRATCHW(x17) — all caller-saved/scratch, no live x16/x19 state.
// Between the SWL/SWR read and write calls no other call intervenes, so those regs are free.

// LWL (0x22): Rt = (Rt & (0x00ffffff >> shift)) | (mem << (24 - shift)).
static void iopEmitLWL(u32 rt, u32 rs, s32 imm)
{
	iopEmitEffectiveAddr(RWARG1, rs, imm);
	armAsm->And(RWARG1, RWARG1, ~3);
	armEmitCall(reinterpret_cast<const void*>(&iopMemRead32)); // RWRET = mem
	if (rt == 0)
		return;

	iopEmitEffectiveAddr(RWARG2, rs, imm);
	armAsm->And(RWARG2, RWARG2, 3);
	armAsm->Lsl(RWARG2, RWARG2, 3); // RWARG2 = shift

	armAsm->Mov(RWARG3, 24);
	armAsm->Sub(RWARG3, RWARG3, RWARG2);   // 24 - shift
	armAsm->Lsl(RWRET, RWRET, RWARG3);     // mem << (24 - shift)

	armAsm->Ldr(RWARG4, iopGpr(rt));
	armAsm->Mov(RSCRATCHW, 0x00ffffffu);
	armAsm->Lsr(RSCRATCHW, RSCRATCHW, RWARG2); // 0x00ffffff >> shift
	armAsm->And(RWARG4, RWARG4, RSCRATCHW);
	armAsm->Orr(RWARG4, RWARG4, RWRET);
	armAsm->Str(RWARG4, iopGpr(rt));
}

// LWR (0x26): Rt = (Rt & (0xffffff00 << (24 - shift))) | (mem >> shift).
static void iopEmitLWR(u32 rt, u32 rs, s32 imm)
{
	iopEmitEffectiveAddr(RWARG1, rs, imm);
	armAsm->And(RWARG1, RWARG1, ~3);
	armEmitCall(reinterpret_cast<const void*>(&iopMemRead32)); // RWRET = mem
	if (rt == 0)
		return;

	iopEmitEffectiveAddr(RWARG2, rs, imm);
	armAsm->And(RWARG2, RWARG2, 3);
	armAsm->Lsl(RWARG2, RWARG2, 3); // RWARG2 = shift

	armAsm->Lsr(RWRET, RWRET, RWARG2);     // mem >> shift

	armAsm->Mov(RWARG3, 24);
	armAsm->Sub(RWARG3, RWARG3, RWARG2);   // 24 - shift
	armAsm->Mov(RSCRATCHW, 0xffffff00u);
	armAsm->Lsl(RSCRATCHW, RSCRATCHW, RWARG3); // 0xffffff00 << (24 - shift)

	armAsm->Ldr(RWARG4, iopGpr(rt));
	armAsm->And(RWARG4, RWARG4, RSCRATCHW);
	armAsm->Orr(RWARG4, RWARG4, RWRET);
	armAsm->Str(RWARG4, iopGpr(rt));
}

// SWL (0x2A): mem[EA&~3] = (Rt >> (24 - shift)) | (mem & (0xffffff00 << shift)).
static void iopEmitSWL(u32 rt, u32 rs, s32 imm)
{
	iopEmitEffectiveAddr(RWARG1, rs, imm);
	armAsm->And(RWARG1, RWARG1, ~3);
	armEmitCall(reinterpret_cast<const void*>(&iopMemRead32)); // RWRET = mem

	iopEmitEffectiveAddr(RWARG2, rs, imm);
	armAsm->And(RWARG2, RWARG2, 3);
	armAsm->Lsl(RWARG2, RWARG2, 3); // RWARG2 = shift

	armAsm->Mov(RWARG3, 0xffffff00u);
	armAsm->Lsl(RWARG3, RWARG3, RWARG2);   // 0xffffff00 << shift
	armAsm->And(RWRET, RWRET, RWARG3);     // mem & mask

	armAsm->Mov(RWARG4, 24);
	armAsm->Sub(RWARG4, RWARG4, RWARG2);   // 24 - shift
	armAsm->Ldr(RSCRATCHW, iopGpr(rt));
	armAsm->Lsr(RSCRATCHW, RSCRATCHW, RWARG4); // Rt >> (24 - shift)

	armAsm->Orr(RWARG2, RSCRATCHW, RWRET); // value -> RWARG2

	iopEmitEffectiveAddr(RWARG1, rs, imm);
	armAsm->And(RWARG1, RWARG1, ~3);
	armEmitCall(reinterpret_cast<const void*>(&iopMemWrite32));
}

// SWR (0x2E): mem[EA&~3] = (Rt << shift) | (mem & (0x00ffffff >> (24 - shift))).
static void iopEmitSWR(u32 rt, u32 rs, s32 imm)
{
	iopEmitEffectiveAddr(RWARG1, rs, imm);
	armAsm->And(RWARG1, RWARG1, ~3);
	armEmitCall(reinterpret_cast<const void*>(&iopMemRead32)); // RWRET = mem

	iopEmitEffectiveAddr(RWARG2, rs, imm);
	armAsm->And(RWARG2, RWARG2, 3);
	armAsm->Lsl(RWARG2, RWARG2, 3); // RWARG2 = shift

	armAsm->Mov(RWARG4, 24);
	armAsm->Sub(RWARG4, RWARG4, RWARG2);   // 24 - shift
	armAsm->Mov(RWARG3, 0x00ffffffu);
	armAsm->Lsr(RWARG3, RWARG3, RWARG4);   // 0x00ffffff >> (24 - shift)
	armAsm->And(RWRET, RWRET, RWARG3);     // mem & mask

	armAsm->Ldr(RSCRATCHW, iopGpr(rt));
	armAsm->Lsl(RSCRATCHW, RSCRATCHW, RWARG2); // Rt << shift

	armAsm->Orr(RWARG2, RSCRATCHW, RWRET); // value -> RWARG2

	iopEmitEffectiveAddr(RWARG1, rs, imm);
	armAsm->And(RWARG1, RWARG1, ~3);
	armEmitCall(reinterpret_cast<const void*>(&iopMemWrite32));
}

// Decode a single instruction into the open block. Returns true if a native generator
// handled it, false to fall back to the interpreter. Control-flow ops are handled separately.
static bool recTranslateOp(u32 op)
{
	const u32 opcode = op >> 26;
	const u32 rs = (op >> 21) & 0x1f;
	const u32 rt = (op >> 16) & 0x1f;
	const u32 rd = (op >> 11) & 0x1f;
	const u32 sa = (op >> 6) & 0x1f;
	const u32 funct = op & 0x3f;
	const s32 imm = static_cast<s16>(op);

	switch (opcode)
	{
		// SPECIAL — R-type ops dispatched on funct.
		case 0x00:
			switch (funct)
			{
				case 0x00: iopSLL(rd, rt, sa); return true;
				case 0x02: iopSRL(rd, rt, sa); return true;
				case 0x03: iopSRA(rd, rt, sa); return true;
				case 0x04: iopSLLV(rd, rt, rs); return true;
				case 0x06: iopSRLV(rd, rt, rs); return true;
				case 0x07: iopSRAV(rd, rt, rs); return true;
				case 0x10: iopMFHI(rd); return true;
				case 0x11: iopMTHI(rs); return true;
				case 0x12: iopMFLO(rd); return true;
				case 0x13: iopMTLO(rs); return true;
				case 0x18: iopMult(true, rs, rt); return true;  // MULT
				case 0x19: iopMult(false, rs, rt); return true; // MULTU
				case 0x1A: iopDIV(rs, rt); return true;
				case 0x1B: iopDIVU(rs, rt); return true;
				case 0x20: iopADD(rd, rs, rt); return true;
				case 0x21: iopADD(rd, rs, rt); return true; // ADDU
				case 0x22: iopSUB(rd, rs, rt); return true;
				case 0x23: iopSUB(rd, rs, rt); return true; // SUBU
				case 0x24: iopAND(rd, rs, rt); return true;
				case 0x25: iopOR(rd, rs, rt); return true;
				case 0x26: iopXOR(rd, rs, rt); return true;
				case 0x27: iopNOR(rd, rs, rt); return true;
				case 0x2A: iopSLT(rd, rs, rt); return true;
				case 0x2B: iopSLTU(rd, rs, rt); return true;
				default: return false;
			}

		// I-type immediate ops.
		case 0x08: iopADDI(rt, rs, imm); return true;
		case 0x09: iopADDI(rt, rs, imm); return true; // ADDIU
		case 0x0A: iopSLTI(rt, rs, imm); return true;
		case 0x0B: iopSLTIU(rt, rs, imm); return true;
		case 0x0C: iopANDI(rt, rs, static_cast<u16>(op)); return true;
		case 0x0D: iopORI(rt, rs, static_cast<u16>(op)); return true;
		case 0x0E: iopXORI(rt, rs, static_cast<u16>(op)); return true;
		case 0x0F: iopLUI(rt, static_cast<u16>(op)); return true;

		// Loads (0x20..0x26) / stores (0x28..0x2E), aligned + unaligned.
		case 0x20: iopEmitLoad(8, true, rt, rs, imm); return true;   // LB
		case 0x21: iopEmitLoad(16, true, rt, rs, imm); return true;  // LH
		case 0x22: iopEmitLWL(rt, rs, imm); return true;             // LWL
		case 0x23: iopEmitLoad(32, false, rt, rs, imm); return true; // LW
		case 0x24: iopEmitLoad(8, false, rt, rs, imm); return true;  // LBU
		case 0x25: iopEmitLoad(16, false, rt, rs, imm); return true; // LHU
		case 0x26: iopEmitLWR(rt, rs, imm); return true;             // LWR
		case 0x28: iopEmitStore(8, rt, rs, imm); return true;   // SB
		case 0x29: iopEmitStore(16, rt, rs, imm); return true;  // SH
		case 0x2A: iopEmitSWL(rt, rs, imm); return true;        // SWL
		case 0x2B: iopEmitStore(32, rt, rs, imm); return true;  // SW
		case 0x2E: iopEmitSWR(rt, rs, imm); return true;        // SWR

		// Coprocessor ops — all straight-line (the IOP interpreter has no COP0/COP2
		// branches; those table slots are psxNULL). Inline the interpreter handler and keep
		// the block intact instead of breaking + single-stepping, mirroring the EE Phase
		// 5.1/5.3 trick and the x86 IOP rec (REC_GTE_FUNC / rpsxCP0 — flush + call handler,
		// no block break). None write psxRegs.pc.
		case 0x10: // COP0: MFC0/CFC0/MTC0/CTC0/RFE (psxCOP0 dispatches on rs)
			recEmitInterpInline(op);
			if (rs == 0x10) // RFE: raise any pending IOP interrupts (matches x86 rpsxRFE)
				armEmitCall(reinterpret_cast<const void*>(&iopTestIntc));
			return true;
		case 0x12: // COP2: GTE ops + MFC2/CFC2/MTC2/CTC2 (psxCOP2 dispatches on funct)
			recEmitInterpInline(op);
			return true;
		case 0x32: // LWC2 — GTE quad load
		case 0x3A: // SWC2 — GTE quad store
			recEmitInterpInline(op);
			return true;

		default: return false;
	}
}

// --------------------------------------------------------------------------------------
//  The block that is being translated
// --------------------------------------------------------------------------------------
static u32 s_pc = 0; // the next instruction
static u32 s_end = 0;
static u32 s_cycles = 0;
static bool s_over = false; // its last jump is written
static u32 s_branch_to = 0; // where its branch leads
static bool s_wait_loop = false; // it leads to its start and does nothing else

static u32 Opcode(u32 op) { return op >> 26; }
static u32 Rs(u32 op) { return (op >> 21) & 0x1f; }
static u32 Rt(u32 op) { return (op >> 16) & 0x1f; }
static u32 Rd(u32 op) { return (op >> 11) & 0x1f; }
static u32 Funct(u32 op) { return op & 0x3f; }

static bool IsRegisterJump(u32 op) { return Opcode(op) == 0 && (Funct(op) == 0x08 || Funct(op) == 0x09); }
static bool IsJump(u32 op) { return Opcode(op) == 2 || Opcode(op) == 3; }
static bool IsConditionalBranch(u32 op)
{
	return (Opcode(op) >= 4 && Opcode(op) <= 7) || (Opcode(op) == 1 && (Rt(op) & 0x0e) == 0);
}

static u32 BranchTarget(u32 op, u32 pc) { return pc + 4 + static_cast<u32>(static_cast<s16>(op)) * 4; }
static u32 JumpTarget(u32 op, u32 pc) { return ((op & 0x03ffffff) << 2) | ((pc + 4) & 0xf0000000); }

// Takes cycles of the main processor's clock from what this one may still run, and leaves the flags of what is left.
// Without a number `cycles` holds them.
static void EmitSubtractCycles(std::optional<u32> number, const a64::Register& cycles)
{
	const a64::Register left = RWARG2;
	if (!(psxHu32(HW_ICFG) & (1 << 3)))
	{
		armAsm->Ldr(left, a64::MemOperand(RESTATEPTR, IOP_CYCLEEE_OFFSET));
		number ? armAsm->Subs(left, left, *number * 8) : armAsm->Subs(left, left, cycles.W());
		armAsm->Str(left, a64::MemOperand(RESTATEPTR, IOP_CYCLEEE_OFFSET));
		return;
	}

	// A PS1 program: the clocks are as 1280 to 147, and the rest is kept.
	static constexpr u32 CarryOffset = static_cast<u32>(offsetof(psxRegisters, iopCycleEECarry));
	const a64::Register sum = RWARG3, whole = RWARG4, divisor = a64::w9;
	if (number)
		armAsm->Mov(cycles.W(), *number * 1280);
	armAsm->Ldr(sum, a64::MemOperand(RESTATEPTR, CarryOffset));
	armAsm->Add(sum, sum, cycles.W());
	armAsm->Mov(divisor, 147);
	armAsm->Udiv(whole, sum, divisor);
	armAsm->Msub(sum, whole, divisor, sum);
	armAsm->Str(sum, a64::MemOperand(RESTATEPTR, CarryOffset));
	armAsm->Ldr(left, a64::MemOperand(RESTATEPTR, IOP_CYCLEEE_OFFSET));
	armAsm->Subs(left, left, whole);
	armAsm->Str(left, a64::MemOperand(RESTATEPTR, IOP_CYCLEEE_OFFSET));
}

static void EmitAddCycles()
{
	armAsm->Ldr(a64::x10, a64::MemOperand(RESTATEPTR, IOP_CYCLE_OFFSET));
	armAsm->Add(a64::x10, a64::x10, s_cycles);
	armAsm->Str(a64::x10, a64::MemOperand(RESTATEPTR, IOP_CYCLE_OFFSET));
	EmitSubtractCycles(s_cycles, RXARG1);
}

// Counts the block's cycles, leaves when the time is up, and lets events happen that are due. Goes on at `target`, or at
// psxRegs.pc without one.
static void EmitEventTest(std::optional<u32> target)
{
	const a64::Register cycle = a64::x10, next = a64::x11;
	a64::Label none;
	if (EmuConfig.Speedhacks.WaitLoop && s_wait_loop && target == s_branch_to)
	{
		// Up to the next event, or as long as it may run.
		const a64::Register now = a64::x12;
		armAsm->Ldr(cycle, a64::MemOperand(RESTATEPTR, IOP_CYCLE_OFFSET));
		armAsm->Ldr(now.W(), a64::MemOperand(RESTATEPTR, IOP_CYCLEEE_OFFSET));
		armAsm->Add(now, now, 7); // in 64 bits, as x86: with a few cycles too many run already, on to the next event
		armAsm->Add(now, cycle, a64::Operand(now, a64::LSR, 3));
		armAsm->Ldr(next, a64::MemOperand(RESTATEPTR, IOP_NEXTEVENTCYCLE_OFFSET));
		armAsm->Cmp(now, next);
		armAsm->Csel(now, next, now, a64::pl);
		armAsm->Str(now, a64::MemOperand(RESTATEPTR, IOP_CYCLE_OFFSET));
		armAsm->Sub(now, now, cycle);
		armAsm->Lsl(RXARG1, now, 3);
		EmitSubtractCycles(std::nullopt, RXARG1);
		armEmitCondBranch(a64::le, ExitRecompiledCode);
	}
	else
	{
		EmitAddCycles();
		armEmitCondBranch(a64::le, ExitRecompiledCode);
		armAsm->Ldr(next, a64::MemOperand(RESTATEPTR, IOP_NEXTEVENTCYCLE_OFFSET));
		armAsm->Cmp(cycle, next);
		armAsm->B(&none, a64::mi);
	}

	armEmitCall(reinterpret_cast<const void*>(iopEventTest));
	if (!target)
	{
		armAsm->Bind(&none);
		armEmitJmp(DispatcherReg);
		return;
	}

	// An event may have led elsewhere.
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, IOP_PC_OFFSET));
	armAsm->Mov(RWARG2, *target);
	armAsm->Cmp(RWARG1, RWARG2);
	armEmitCondBranch(a64::ne, DispatcherReg);
	armAsm->Bind(&none);
	s_blocks.EmitJump(HWADDR(*target));
}

static void EmitExit(u32 target)
{
	recEmitWritePc(target);
	EmitEventTest(target);
	s_over = true;
}

// A module's call into another one: j target; addiu $0, $0, number. Some are carried out here instead.
static void EmitImport(u32 op, u32 pc)
{
	const u32 table = irxImportTableAddr(pc);
	const u32 number = op & 0xffff;
	if (!table)
		return;

	const std::string library = iopMemReadString(table + 12, 8);
	const irxHLE carried_out = irxImportHLE(library, number);
#ifdef PCSX2_DEVBUILD
	const irxDEBUG debug = irxImportDebug(library, number);
	const char* const name = irxImportFuncname(library, number);
#else
	const irxDEBUG debug = nullptr;
	const char* const name = nullptr;
#endif
	if (!carried_out && !debug && !AVPE::NativeBiosTrace::IsEnabled())
		return;

	const auto call = [&](const void* function) {
		armAsm->Mov(RWARG1, table);
		armAsm->Mov(RWARG2, number);
		armEmitCall(function);
	};
	armAsm->Mov(RWARG1, op);
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, IOP_CODE_OFFSET));
	recEmitWritePc(pc + 4);
	call(reinterpret_cast<const void*>(irxImportTraceStart));
	if (TraceActive(IOP.Bios))
	{
		armAsm->Mov(RXARG3, reinterpret_cast<uintptr_t>(name));
		call(reinterpret_cast<const void*>(irxImportLog_rec));
	}
	if (debug)
		armEmitCall(reinterpret_cast<const void*>(debug));
	if (carried_out)
	{
		a64::Label fallback;
		armEmitCall(reinterpret_cast<const void*>(carried_out));
		armAsm->Cbz(RWRET, &fallback);
		armEmitCall(reinterpret_cast<const void*>(irxImportTraceHandled));
		armEmitJmp(DispatcherReg);
		armAsm->Bind(&fallback);
	}
	armEmitCall(reinterpret_cast<const void*>(irxImportTraceFallback));
}

static void EmitException(u32 code, u32 op, u32 pc, bool delay_slot)
{
	armAsm->Mov(RWARG1, op);
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, IOP_CODE_OFFSET));
	recEmitWritePc(pc);
	armAsm->Mov(RWARG1, code);
	armAsm->Mov(RWARG2, delay_slot ? 1 : 0);
	armEmitCall(reinterpret_cast<const void*>(psxException));

	a64::Label same;
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, IOP_PC_OFFSET));
	armAsm->Mov(RWARG2, pc);
	armAsm->Cmp(RWARG1, RWARG2);
	armAsm->B(&same, a64::eq);
	EmitAddCycles();
	armEmitJmp(DispatcherReg);
	armAsm->Bind(&same);
}

// What an instruction costs beyond its one cycle.
static u32 GetPenalty(u32 op)
{
	if (Opcode(op) != 0)
		return 0;
	switch (Funct(op))
	{
		case 0x18: case 0x19: return 7;
		case 0x1a: case 0x1b: return 40;
		default: return 0;
	}
}

static void CompileInstruction(u32 pc, bool delay_slot);

static void EmitLink(u32 reg, u32 pc)
{
	if (reg == 0)
		return;
	armAsm->Mov(RSCRATCHW, pc);
	armAsm->Str(RSCRATCHW, iopGpr(reg));
}

static a64::Condition EmitBranchCondition(u32 op)
{
	armAsm->Ldr(RSCRATCHW, iopGpr(Rs(op)));
	switch (Opcode(op))
	{
		case 0x04: // BEQ
		case 0x05: // BNE
			armAsm->Ldr(RSCRATCH2W, iopGpr(Rt(op)));
			armAsm->Cmp(RSCRATCHW, RSCRATCH2W);
			return Opcode(op) == 0x04 ? a64::eq : a64::ne;
		case 0x06: // BLEZ
		case 0x07: // BGTZ
			armAsm->Cmp(RSCRATCHW, 0);
			return Opcode(op) == 0x06 ? a64::le : a64::gt;
		default: // BLTZ, BGEZ and with a link
			armAsm->Cmp(RSCRATCHW, 0);
			return (Rt(op) & 1) ? a64::ge : a64::lt;
	}
}

static void CompileConditionalBranch(u32 op, u32 pc)
{
	if (Opcode(op) == 1 && (Rt(op) & 0x10))
		EmitLink(31, pc + 8);

	a64::Label not_taken;
	armAsm->B(&not_taken, a64::InvertCondition(EmitBranchCondition(op)));
	const u32 cycles = s_cycles;
	CompileInstruction(pc + 4, true);
	EmitExit(BranchTarget(op, pc));

	s_cycles = cycles;
	armAsm->Bind(&not_taken);
	CompileInstruction(pc + 4, true);
	EmitExit(pc + 8);
}

static void CompileRegisterJump(u32 op, u32 pc)
{
	static constexpr u32 TargetOffset = static_cast<u32>(offsetof(psxRegisters, pcWriteback));
	armAsm->Ldr(RWARG1, iopGpr(Rs(op)));
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, TargetOffset));
	if (Funct(op) == 0x09)
		EmitLink(Rd(op), pc + 8);
	CompileInstruction(pc + 4, true);

	a64::Label aligned;
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, TargetOffset));
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, IOP_PC_OFFSET));
	armAsm->Tst(RWARG1, 3);
	armAsm->B(&aligned, a64::eq);
	armAsm->Mov(RWARG1, 1);
	armEmitCall(reinterpret_cast<const void*>(recError));
	armEmitJmp(ExitRecompiledCode);
	armAsm->Bind(&aligned);
	EmitEventTest(std::nullopt);
	s_over = true;
}

static void CompileInstruction(u32 pc, bool delay_slot)
{
	const u32 op = iopMemRead32(pc);
	s_cycles += 1 + GetPenalty(op);

	if (IsJump(op) || IsRegisterJump(op) || IsConditionalBranch(op))
	{
		if (delay_slot) // no program has that
			return;
		if (IsRegisterJump(op))
		{
			CompileRegisterJump(op, pc);
		}
		else if (IsConditionalBranch(op))
		{
			CompileConditionalBranch(op, pc);
		}
		else
		{
			if (Opcode(op) == 3)
				EmitLink(31, pc + 8);
			CompileInstruction(pc + 4, true);
			EmitExit(JumpTarget(op, pc));
		}
	}
	else if (op >> 16 == 0x2400)
	{
		EmitImport(op, pc);
	}
	else if (Opcode(op) == 0 && (Funct(op) == 0x0c || Funct(op) == 0x0d))
	{
		EmitException(Funct(op) == 0x0c ? 0x20 : 0x24, op, pc, delay_slot);
	}
	else if (!recTranslateOp(op))
	{
		// The processor has no such instruction. Compilers leave traps of later ones behind a division.
		Console.WriteLn("psxUNK: %8.8x", op);
	}
}

// --------------------------------------------------------------------------------------
//  Blocks
// --------------------------------------------------------------------------------------
static void FindEnd(const u32 startpc)
{
	s_branch_to = 0xffffffff;
	for (u32 pc = startpc;; pc += 4)
	{
		s_end = pc;
		if (pc != startpc && (*recPtrToBlock(pc) != reinterpret_cast<uptr>(JITCompile) ||
								 (pc - startpc) / 4 >= BlockTable::MaxWords - 2))
		{
			return;
		}

		const u32 op = iopMemRead32(pc);
		if (IsRegisterJump(op))
		{
			s_end = pc + 8;
			return;
		}
		if (IsJump(op) || IsConditionalBranch(op))
		{
			s_branch_to = IsJump(op) ? JumpTarget(op, pc) : BranchTarget(op, pc);
			// A loop gets a block of its own.
			s_end = (!IsJump(op) && s_branch_to > startpc && s_branch_to < pc) ? s_branch_to : pc + 8;
			return;
		}
	}
}

static bool IsWaitLoop(const u32 startpc)
{
	if (s_branch_to != startpc)
		return false;
	for (u32 pc = startpc; pc < s_end; pc += 4)
	{
		if (pc != s_end - 8 && iopMemRead32(pc) != 0)
			return false;
	}
	return true;
}

// What PCSX2 does to the console's own program at certain addresses.
static void PatchBoot(const u32 startpc)
{
	// The second reset of an upgraded module set calls SYSMEM and LOADCORE directly.
	if (startpc == 0x890)
		R3000SymbolGuardian.ClearIrxModules();

	// Injects the IRX that the settings name.
	if (startpc == 0x1630 && EmuConfig.CurrentIRX.length() > 3 && iopMemRead32(0x20018) == 0x1F)
		iopMemWrite32(0x20094, 0xbffc0000);

	// The memory size that IOPBOOT is told. It runs once.
	if (startpc == 0xbfc4a000)
		psxRegs.GPR.n.a0 = Ps2MemSize::ExposedIopRam >> 20;
}

static void recRecompile(u32 startpc)
{
	pxAssert(startpc);
	PatchBoot(startpc);

	if (iopRecNeedsReset || recPtr >= recPtrEnd - RECOMPILE_HEADROOM)
		recResetRaw();

	armSetAsmPtr(recPtr, recPtrEnd - recPtr, &s_const_pool);
	recPtr = armStartBlock();
	const u32 start = HWADDR(startpc);
	s_blocks.Add(start, recPtr);

	s_pc = startpc;
	s_cycles = 0;
	s_over = false;
	if (AVPE::NativeIopReturnSites::Contains(startpc))
	{
		armAsm->Mov(RWARG1, startpc);
		armEmitCall(reinterpret_cast<const void*>(AVPE::NativeIopExecutionHooks::ObserveIopExecution));
	}
	if ((psxHu32(HW_ICFG) & 8) && (start == 0xa0 || start == 0xb0 || start == 0xc0))
	{
		a64::Label go_on;
		armEmitCall(reinterpret_cast<const void*>(psxBiosCall));
		armAsm->Tst(RWRET, 0xff);
		armAsm->B(&go_on, a64::eq);
		armEmitJmp(DispatcherReg);
		armAsm->Bind(&go_on);
	}

	FindEnd(startpc);
	s_wait_loop = IsWaitLoop(startpc);
	while (!s_over && s_pc < s_end)
	{
		CompileInstruction(s_pc, false);
		s_pc += 4;
	}
	if (s_over)
	{
		s_pc += 4; // the delay slot
	}
	else
	{
		EmitAddCycles();
		recEmitWritePc(s_pc);
		s_blocks.EmitJump(HWADDR(s_pc));
	}

	BlockTable::Words words;
	for (u32 pc = startpc; pc < s_pc; pc += 4)
		words.push_back(iopMemRead32(pc));
	s_blocks.Keep(start, words.data(), static_cast<u32>(words.size()));
	*recPtrToBlock(startpc) = reinterpret_cast<uptr>(recPtr);

	const u8* const code = recPtr;
	recPtr = armEndBlock();
	Perf::iop.RegisterPC(code, static_cast<u32>(recPtr - code), startpc);
}

static s32 recExecuteBlock(s32 eeCycles)
{
	psxRegs.iopBreak = 0;
	psxRegs.iopCycleEE = eeCycles;

	if (iopRecNeedsReset)
		recResetRaw();
	iopRecExecuting = true;
	reinterpret_cast<void (*)()>(reinterpret_cast<uintptr_t>(EnterRecompiledCode))();
	iopRecExecuting = false;

	return psxRegs.iopBreak + psxRegs.iopCycleEE;
}

// `Size` is in words. Every word that this processor writes comes here.
static void recClearIOP(u32 Addr, u32 Size)
{
	const u32 begin = HWADDR(Addr);
	s_blocks.ForOverlapping(begin, begin + Size * 4, [](const u32 start, const BlockTable::Words&) {
		s_blocks.Remove(start);
		*recPtrToBlock(start) = reinterpret_cast<uptr>(JITCompile);
	});
}

R3000Acpu psxRec = {
	recReserve,
	recResetIOP,
	recExecuteBlock,
	recClearIOP,
	recShutdown};
