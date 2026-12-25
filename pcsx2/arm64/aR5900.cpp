// SPDX-FileCopyrightText: 2026 isztld <https://isztld.com/>
// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

// The block compiler of the main processor's recompiler, as x86/ix86-32/iR5900.cpp has it. A block's registers all live
// in memory between its instructions. Not here: breakpoints on memory and the TLB fix for Goemon.

#include "arm64/BlockTable.h"
#include "arm64/aR5900Block.h"

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestClock.h"
#include "AVPE/NativeBiosTrace.h"
#include "AVPE/NativeEeExecutionHooks.h"
#include "Config.h"
#include "DebugTools/Breakpoints.h"
#include "Elfheader.h"
#include "Host.h"
#include "Memory.h"
#include "Patch.h"
#include "R3000A.h"
#include "R5900.h"
#include "R5900OpcodeTables.h"
#include "VMManager.h"
#include "vtlb.h"

#include "common/Assertions.h"
#include "common/Console.h"
#include "common/FastJmp.h"
#include "common/HostSys.h"
#include "common/Pcsx2Defs.h"
#include "common/Perf.h"

#include "fmt/format.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <vector>

using namespace EeBlock;

namespace a64 = vixl::aarch64;

// --------------------------------------------------------------------------------------
//  EE code-cache layout (Phase 1.3)
// --------------------------------------------------------------------------------------
// The EE recompiler region is pre-reserved by SysMemory (HostMemoryMap::EErec*, 64 MB).
// We do NOT allocate it ourselves; we just carve it:
//
//   [ GetEERec() ............................ recPtrEnd )   emitted block code
//   [ recPtrEnd ............................. GetEERecEnd() )   ArmConstantPool
//
// The constant pool holds far-jump trampolines and 64/128-bit literals that VIXL
// loads PC-relative (see ArmConstantPool in AsmHelpers). x86 has no such pool (it
// inlines immediates), so this tail carve-out is ARM64-specific. recPtr is the
// rolling emit cursor; block compilation (Phase 1.4) advances it and resets the
// whole cache when it runs past recPtrEnd.

// Space reserved at the tail of the EE rec region for the constant pool.
static constexpr u32 EE_CONSTPOOL_SIZE = static_cast<u32>(_1mb);

static u8* recPtr = nullptr;    // rolling emit cursor (start of next block)
static u8* recPtrEnd = nullptr; // end of the code region / start of the constant pool

static ArmConstantPool s_const_pool;

// --------------------------------------------------------------------------------------
//  recLUT block-lookup table (Phase 4.4)
// --------------------------------------------------------------------------------------
// Two-level guest-PC -> host-block lookup, ported from the x86 rec (iR5900.cpp +
// BaseblockEx.h). The top-level page table recLUT[pc>>16] holds, per 64 KB guest
// page, a base pointer pre-biased so that
//
//     slot   = (uptr*)(recLUT[pc >> 16] + pc * 2)
//     fnptr  = *slot
//
// indexes one host code pointer per 4-byte guest word (sizeof(uptr)==8, so pc*2 ==
// (pc/4)*8). The emitted DispatcherReg performs exactly this arithmetic and branches
// to `fnptr`. Uncompiled words point at the JITCompile stub (compile-on-jump);
// unmapped pages point every word at UnmappedRecLUTPage. The per-word slots live in
// recLutReserve (one contiguous array covering RAM + the three BIOS ROM regions);
// recLUT_SetPage maps each guest page (including its address mirrors) onto that
// array, mirroring x86 so the same code can be reached through any of its mirror
// addresses via a single shared block. hwLUT is intentionally omitted: invalidation
// addresses via a single shared block.
alignas(16) static uptr recLUT[0x10000];

// What makes an address physical when added to it, by its page of 64 KB.
alignas(16) static u32 hwLUT[0x10000];

static __fi u32 HWADDR(u32 mem) { return hwLUT[mem >> 16] + mem; }

// One host-pointer slot per guest word of RAM + ROM + ROM1 + ROM2, plus a single
// shared 64 KB page worth of slots that every unmapped guest page aliases onto.
static std::vector<uptr> recLutReserve;
static std::vector<uptr> recLutUnmapped;
static size_t recLutEntries = 0;
static uptr* recRAM = nullptr;
static uptr* recROM = nullptr;  // BIOS (0x1fc0..0x2000 in 64 KB pages)
static uptr* recROM1 = nullptr; // DVD player
static uptr* recROM2 = nullptr; // Chinese ROM extension

// C++-side equivalent of the emitted lookup: address of the block slot for `pc`.
static __fi uptr* recPtrToBlock(u32 pc)
{
	return reinterpret_cast<uptr*>(recLUT[pc >> 16] + pc * (sizeof(uptr) / 4));
}

static bool s_extra_ram = false;

static BlockTable s_blocks;

// The physical address of the block that is being translated.
static constexpr u32 NoBlock = 0xffffffff;
static u32 s_compiling = NoBlock;

// Kept free at the end of the code region: no block is larger, and VIXL cannot grow its buffer.
static constexpr u32 RECOMPILE_HEADROOM = static_cast<u32>(_1mb);

// Byte offsets (from RESTATEPTR = &cpuRegs) of the 64-bit cycle counters the emitted
// block tail reads/writes for the inline event test.
static constexpr u32 EE_CYCLE_OFFSET = static_cast<u32>(offsetof(cpuRegisters, cycle));
static constexpr u32 EE_NEXTEVENTCYCLE_OFFSET = static_cast<u32>(offsetof(cpuRegisters, nextEventCycle));

// Byte offset of cpuRegs.CP0.n.Status (the COP0 interrupt/mode status word the DI
// generator clears Status.EIE in — see recEmitCop0DI).
static constexpr u32 EE_COP0_STATUS_OFFSET =
	static_cast<u32>(offsetof(cpuRegisters, CP0) + offsetof(CP0regs, n.Status));

// Dynamically-generated dispatcher stubs (emitted into the head of the code cache by
// recGenDispatchers on every reset; addresses are stable across a reset because the
// stubs regenerate byte-identically at the same location — see recRecompile).
static const void* DispatcherReg = nullptr;        // lookup cpuRegs.pc in recLUT, jump
static const void* DispatcherEvent = nullptr;      // run event test, then fall to DispatcherReg
static const void* JITCompile = nullptr;           // compile block at cpuRegs.pc, then dispatch
static const void* EnterRecompiledCode = nullptr;  // C entry: pin RESTATEPTR, then dispatch
static const void* UnmappedRecLUTPage = nullptr;   // jumped to on an unmapped guest PC
static const void* DispatchBlockDiscard = nullptr; // a block's code is not what was translated -> clear + recompile
static const void* DispatchPageReset = nullptr;    // counted manual block -> retry write-protection

// Self-modifying-code (SMC) manual protection, mirroring x86 iR5900.cpp. Both arrays are
// indexed by host RAM page (the protection granularity, __pageshift — 16 KB on Apple
// Silicon, 4 KB on x86), so they stay consistent with the vtlb's m_PageProtectInfo. See
// recEmitManualProtection for how these drive the three-tier Write/Manual/uncounted scheme
// that stops the recompile storm on pages that mix code and data (the FMV/IPU case).
alignas(16) static u16 manual_page[Ps2MemSize::TotalRam >> __pageshift];
alignas(16) static u8 manual_counter[Ps2MemSize::TotalRam >> __pageshift];

// Execution / reset / exit plumbing, mirroring the x86 rec (iR5900.cpp).
static bool eeRecExecuting = false;
static bool eeRecNeedsReset = false;
static bool eeRecExitRequested = false;
static fastjmp_buf s_jmp_buf;

static void recResetRaw();
static void recGenDispatchers();
static void recRecompile(u32 startpc);
static void recEventTest();
static void recClear(u32 addr, u32 size);
static void dyna_block_discard(u32 start, u32 sz);
static void dyna_page_reset(u32 start, u32 sz);

// Associate one 64 KB guest page `pagebase+pageidx` with the slot array `mapbase`,
// biased so recPtrToBlock(pc) lands at &mapbase[mappage<<14 + (pc&0xffff)/4].
static void recLUT_SetPage(uptr* mapbase, uint pagebase, uint pageidx, uint mappage)
{
	const uint page = pagebase + pageidx;
	pxAssert(page < 0x10000);
	recLUT[page] = reinterpret_cast<uptr>(&mapbase[(static_cast<s32>(mappage) - static_cast<s32>(page)) << 14]);
	hwLUT[page] = 0u - (pagebase << 16);
}

// Allocate the per-word slot arrays and build the page table mapping every mapped
// guest page (and its mirrors) onto them. Mirrors x86 recReserveRAM.
static void recReserveLUT()
{
	recLutEntries = (Ps2MemSize::ExposedRam + Ps2MemSize::Rom + Ps2MemSize::Rom1 + Ps2MemSize::Rom2) / 4;
	recLutReserve.assign(recLutEntries, 0);
	recLutUnmapped.assign(_64kb / 4, 0);

	uptr* basepos = recLutReserve.data();
	recRAM = basepos;
	basepos += (Ps2MemSize::ExposedRam / 4);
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

	for (int i = 0x0000; i < static_cast<int>(Ps2MemSize::ExposedRam / 0x10000); i++)
	{
		recLUT_SetPage(recRAM, 0x0000, i, i);
		recLUT_SetPage(recRAM, 0x2000, i, i);
		recLUT_SetPage(recRAM, 0x3000, i, i);
		recLUT_SetPage(recRAM, 0x8000, i, i);
		recLUT_SetPage(recRAM, 0xa000, i, i);
		recLUT_SetPage(recRAM, 0xb000, i, i);
		recLUT_SetPage(recRAM, 0xc000, i, i);
		recLUT_SetPage(recRAM, 0xd000, i, i);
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

	for (int i = 0x1e40; i < 0x1e80; i++)
	{
		recLUT_SetPage(recROM2, 0x0000, i, i - 0x1e40);
		recLUT_SetPage(recROM2, 0x8000, i, i - 0x1e40);
		recLUT_SetPage(recROM2, 0xa000, i, i - 0x1e40);
	}
}

// Point every block slot at JITCompile (mapped words) / UnmappedRecLUTPage (unmapped
// pages) so the next jump to any guest PC compiles-on-demand or faults cleanly.
static void recClearLUT()
{
	for (uptr& slot : recLutReserve)
		slot = reinterpret_cast<uptr>(JITCompile);
	for (uptr& slot : recLutUnmapped)
		slot = reinterpret_cast<uptr>(UnmappedRecLUTPage);
}

static void recReserve()
{
	recPtr = SysMemory::GetEERec();
	recPtrEnd = SysMemory::GetEERecEnd() - EE_CONSTPOOL_SIZE;

	s_const_pool.Init(recPtrEnd, EE_CONSTPOOL_SIZE);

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

static void recResetRaw()
{
	// Rewind the emit cursor, drop all cached trampolines/literals, regenerate the
	// dispatcher stubs at the head of the cache, then reset every block slot. Order
	// matters: recGenDispatchers fills the JITCompile / UnmappedRecLUTPage pointers
	// that recClearLUT writes into the slots.
	Console.WriteLn(Color_StrongBlack, "EE/iR5900 Recompiler Reset");
	if (CHECK_EXTRAMEM != s_extra_ram)
	{
		recReserveLUT();
		s_extra_ram = !s_extra_ram;
	}

	recPtr = SysMemory::GetEERec();
	s_const_pool.Reset();
	recGenDispatchers();
	recClearLUT();
	s_blocks.Reset(JITCompile);

	// Drop all SMC manual-protection state — every block is being thrown away, so the
	// per-page counters/weights must start fresh (mirrors x86 lpReset in recResetRaw).
	std::memset(manual_page, 0, sizeof(manual_page));
	std::memset(manual_counter, 0, sizeof(manual_counter));

	eeRecNeedsReset = false;
}

static void recStep()
{
}

static void recExitExecution()
{
	fastjmp_jmp(&s_jmp_buf, 1);
}

static void recSafeExitExecution()
{
	// Events must be over before we leave, so it is only noted here.
	eeRecExitRequested = true;

	if (!eeEventTestIsActive)
	{
		cpuRegs.nextEventCycle = 0; // an event test at the end of this block
	}
	else if (psxRegs.iopCycleEE > 0)
	{
		// The other processor may be running: it stops too, and gets the cycles that it missed later.
		psxRegs.iopBreak += psxRegs.iopCycleEE;
		psxRegs.iopCycleEE = 0;
	}
}

static void recResetEE()
{
	if (eeRecExecuting)
	{
		eeRecNeedsReset = true;
		recSafeExitExecution();
		return;
	}

	recResetRaw();
}

static void recCancelInstruction()
{
	pxFailRel("recCancelInstruction() called, this should never happen!");
}

static void recError(u32 error)
{
	Host::ReportErrorAsync("R5900 Exception",
		fmt::format("Jump to {} (PC: 0x{:08x})", error == 0 ? "unmapped recLUT page" : "unaligned address", cpuRegs.pc));
	VMManager::SetPaused(true);
	recExitExecution();
}

// Emit the four dispatcher stubs into one contiguous block at the head of the code
// cache. They reference each other by label (DispatcherEvent / JITCompile / Enter /
// Unmapped all fall through to DispatcherReg) and are recorded as raw entry pointers.
// Regenerated on every reset; because recLUT, recEventTest and recRecompile live at
// fixed addresses, regeneration is byte-identical at the same location — which is why
// recRecompile can reset the cache mid-compile and safely return into JITCompile.
static void recGenDispatchers()
{
	armSetAsmPtr(recPtr, recPtrEnd - recPtr, &s_const_pool);
	armStartBlock();

	a64::Label dispatcher_reg;

	// DispatcherReg: fnptr = *(uptr*)(recLUT[pc>>16] + pc*2); br fnptr.
	DispatcherReg = armGetCurrentCodePointer();
	armAsm->Bind(&dispatcher_reg);
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_PC_OFFSET));    // x0 = pc (zero-extended)
	armAsm->Lsr(RXARG2, RXARG1, 16);                                  // x1 = pc >> 16
	armMoveAddressToReg(RXARG3, recLUT);                              // x2 = &recLUT[0]
	armAsm->Ldr(RXARG3, a64::MemOperand(RXARG3, RXARG2, a64::LSL, 3)); // x2 = recLUT[page]
	armAsm->Add(RXARG3, RXARG3, a64::Operand(RXARG1, a64::LSL, 1));    // x2 = base + pc*2
	armAsm->Ldr(RXARG3, a64::MemOperand(RXARG3));                      // x2 = fnptr
	armAsm->Br(RXARG3);

	// DispatcherEvent: run the EE event test, then DispatcherReg.
	DispatcherEvent = armGetCurrentCodePointer();
	armEmitCall(reinterpret_cast<const void*>(recEventTest));
	armAsm->B(&dispatcher_reg);

	// JITCompile: compile the block at cpuRegs.pc (which sets its recLUT slot), then
	// re-dispatch — the slot now points at the freshly compiled block.
	JITCompile = armGetCurrentCodePointer();
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_PC_OFFSET));
	armEmitCall(reinterpret_cast<const void*>(recRecompile));
	armAsm->B(&dispatcher_reg);

	// EnterRecompiledCode: the C entry point. Pin RESTATEPTR (x19) = &cpuRegs once,
	// then dispatch. We never return through here (exit is a fastjmp out of
	// recEventTest), so callee-saved registers need no preserving — fastjmp restores
	// recExecute's full context. Blocks therefore need no per-block prologue/epilogue.
	EnterRecompiledCode = armGetCurrentCodePointer();
	armMoveAddressToReg(RESTATEPTR, &cpuRegs);
	armAsm->B(&dispatcher_reg);

	// UnmappedRecLUTPage: target for every word of an unmapped guest page.
	UnmappedRecLUTPage = armGetCurrentCodePointer();
	armAsm->Mov(RWARG1, 0);
	armEmitCall(reinterpret_cast<const void*>(recError));
	armAsm->B(&dispatcher_reg);

	// DispatchBlockDiscard / DispatchPageReset: the tails of a manually-protected block's
	// entry check (see recEmitManualProtection), which has loaded x0 = the block's physical
	// address and x1 = its size in words.
	DispatchBlockDiscard = armGetCurrentCodePointer();
	armEmitCall(reinterpret_cast<const void*>(dyna_block_discard));
	armAsm->B(&dispatcher_reg);

	DispatchPageReset = armGetCurrentCodePointer();
	armEmitCall(reinterpret_cast<const void*>(dyna_page_reset));
	armAsm->B(&dispatcher_reg);

	recPtr = armEndBlock();
}

static void recEventTest()
{
	_cpuEventTest_Shared();

	if (eeRecExitRequested)
	{
		eeRecExitRequested = false;
		fastjmp_jmp(&s_jmp_buf, 1);
	}
}

static void recExecute()
{
	// A reset that comes while blocks run leaves through the event test and is done here.
	if (eeRecNeedsReset || !EnterRecompiledCode)
		recResetRaw();

	if (!fastjmp_set(&s_jmp_buf))
	{
		eeRecExecuting = true;
		reinterpret_cast<void (*)()>(reinterpret_cast<uintptr_t>(EnterRecompiledCode))();
	}
	eeRecExecuting = false;
}

static EEExecutionResult recExecuteUntil(const u32 target_pc, const u64 cycle_budget)
{
	// s_jmp_buf belongs to the execution that may already be running.
	return intCpu.ExecuteUntil(target_pc, cycle_budget);
}

// `size` is in words.
static void recClear(u32 addr, u32 size)
{
	const u32 begin = HWADDR(addr);
	const u32 end = static_cast<u32>(std::min<u64>(u64(begin) + u64(size) * 4, 0xffffffff));
	s_blocks.ForOverlapping(begin, end, [](const u32 start, const BlockTable::Words&) {
		if (start == s_compiling)
			return;
		s_blocks.Remove(start);
		*recPtrToBlock(start) = reinterpret_cast<uptr>(JITCompile);
	});
}

static u32 GetRamPage(u32 start)
{
	return HWADDR(start) >> __pageshift;
}

// A block under manual protection is not what was translated any more.
static void dyna_block_discard(u32 start, u32 sz)
{
	recClear(start, sz);
}

// Called (via the DispatchPageReset stub) when a counted manual block has run enough times
// to be worth retrying cheap write-protection: clear the whole page's blocks, bump the
// per-page retry counter, and re-arm vtlb write protection. Mirrors x86 dyna_page_reset.
static void dyna_page_reset(u32 start, u32 sz)
{
	recClear(start & ~static_cast<u32>(__pagemask), __pagesize / 4);
	manual_counter[GetRamPage(start)]++;
	mmap_MarkCountedRamPage(start);
}

// --------------------------------------------------------------------------------------
//  The block that is being translated
// --------------------------------------------------------------------------------------
Constants EeBlock::g_constants;

static u32 s_pc = 0; // the next instruction
static u32 s_end = 0;
static u32 s_cycles = 0; // since the last commit, in eighths
static bool s_over = false; // its last jump is written
static u32 s_branch_to = 0; // where its branch leads
static bool s_wait_loop = false; // it leads to its start, and running it again changes nothing
static std::vector<EEINST> s_info;

static __fi u32 ReadWord(u32 pc)
{
	return *reinterpret_cast<const u32*>(PSM(pc));
}

static u32 recScaleBlockCycles()
{
	if (AVPE::GuestClock::IsDeviceSpeed())
		return AVPE::GuestClock::CyclesOfBlock;

	const u32 raw = s_cycles;
	const bool lowcycles = (raw <= 40);
	const s8 cyclerate = EmuConfig.Speedhacks.EECycleRate;
	u32 scale_cycles;

	if (cyclerate == 0 || lowcycles || cyclerate < -99 || cyclerate > 3)
		scale_cycles = raw >> 3;
	else if (cyclerate > 1)
		scale_cycles = raw >> (2 + cyclerate);
	else if (cyclerate == 1)
		scale_cycles = static_cast<u32>((raw >> 3) / 1.3f);
	else if (cyclerate == -1)
		scale_cycles = (raw <= 80 || raw > 168 ? 5 : 7) * raw / 32;
	else
		scale_cycles = ((5 + (-2 * (cyclerate + 1))) * raw) >> 5;

	return (scale_cycles < 1) ? 1 : scale_cycles;
}

void EeBlock::EmitCommitCycles(const a64::Register& cycles)
{
	const u32 scaled = recScaleBlockCycles();
	const s8 cyclerate = EmuConfig.Speedhacks.EECycleRate;
	// What the scaling dropped counts for the next commit.
	s_cycles &= (s_cycles > 40 && cyclerate > 1) ? (1 << (cyclerate + 2)) - 1 : 7;

	armAsm->Ldr(cycles, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	armAsm->Add(cycles, cycles, scaled);
	armAsm->Str(cycles, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
}

void EeBlock::EmitWritePc(u32 pc)
{
	armAsm->Mov(RSCRATCHADDR.W(), pc);
	armAsm->Str(RSCRATCHADDR.W(), a64::MemOperand(RESTATEPTR, EE_PC_OFFSET));
}

// Adds the block's cycles, lets events happen that are due, and goes on at `target`, or at cpuRegs.pc without one.
static void EmitEventTest(std::optional<u32> target)
{
	armAsm->Ldr(RXARG1, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	armAsm->Add(RXARG1, RXARG1, recScaleBlockCycles());
	armAsm->Ldr(RXARG2, a64::MemOperand(RESTATEPTR, EE_NEXTEVENTCYCLE_OFFSET));
	armAsm->Cmp(RXARG1, RXARG2);

	if (EmuConfig.Speedhacks.WaitLoop && s_wait_loop && target == s_branch_to)
	{
		armAsm->Csel(RXARG1, RXARG2, RXARG1, a64::mi); // the time passes at once
		armAsm->Str(RXARG1, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
		armEmitJmp(DispatcherEvent);
		return;
	}

	armAsm->Str(RXARG1, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	if (target)
	{
		a64::Label due;
		armAsm->B(&due, a64::pl);
		s_blocks.EmitJump(HWADDR(*target));
		armAsm->Bind(&due);
	}
	else
	{
		armEmitCondBranch(a64::mi, DispatcherReg);
	}
	armEmitJmp(DispatcherEvent);
}

static void EmitExit(u32 target)
{
	EmitWritePc(target);
	EmitEventTest(target);
	s_over = true;
}

static void EmitExitToPc()
{
	EmitEventTest(std::nullopt);
	s_over = true;
}

// Starts a block with what notices that the guest wrote over it. A page is write-protected at first. Once something was
// written into it, its blocks compare their code each time they run instead; now and then the protection gets another try.
static void recEmitManualProtection(u32 startpc, u32 size_words)
{
	const u32 start = HWADDR(startpc);

	// The kernel/EENULL thread-context pages alias one physical page across many virtual
	// mappings; always treat them as manual (matches x86).
	const bool contains_thread_stack = ((startpc >> 12) == 0x81) || ((startpc >> 12) == 0x80001);
	const vtlb_ProtectionMode mode = contains_thread_stack ? ProtMode_Manual : mmap_GetRamPageInfo(start);
	if (mode == ProtMode_NotRequired)
		return;

	const u32 rampage = GetRamPage(start);
	if (mode != ProtMode_Manual)
	{
		mmap_MarkCountedRamPage(start);
		manual_page[rampage] = 0;
		return;
	}

	a64::Label run, changed, reset;
	const u8* const base = static_cast<const u8*>(PSM(start));
	armMoveAddressToReg(a64::x9, base);
	const auto compare = [&](const a64::Register& now, const a64::Register& then, u64 value, u32 offset) {
		armAsm->Ldr(now, a64::MemOperand(a64::x9, offset));
		armAsm->Mov(then, value);
		armAsm->Cmp(now, then);
		armAsm->B(&changed, a64::ne);
	};
	u32 word = 0;
	for (; word + 2 <= size_words; word += 2)
	{
		u64 value;
		std::memcpy(&value, base + word * 4, sizeof(value));
		compare(a64::x10, a64::x11, value, word * 4);
	}
	if (word < size_words)
	{
		u32 value;
		std::memcpy(&value, base + word * 4, sizeof(value));
		compare(a64::w10, a64::w11, value, word * 4);
	}

	// Counted by size. After three tries the page keeps its blocks' own checks.
	const bool counted = !contains_thread_stack && manual_counter[rampage] <= 3;
	if (counted)
	{
		armMoveAddressToReg(a64::x9, &manual_page[rampage]);
		armAsm->Ldrh(a64::w10, a64::MemOperand(a64::x9));
		armAsm->Add(a64::w10, a64::w10, size_words);
		armAsm->Strh(a64::w10, a64::MemOperand(a64::x9));
		armAsm->Tbnz(a64::w10, 16, &reset);
	}
	armAsm->B(&run);

	const auto leave = [&](a64::Label* label, const void* to) {
		armAsm->Bind(label);
		armAsm->Mov(RWARG1, start);
		armAsm->Mov(RWARG2, size_words);
		armEmitJmp(to);
	};
	leave(&changed, DispatchBlockDiscard);
	if (counted)
		leave(&reset, DispatchPageReset);
	armAsm->Bind(&run);
}

// --------------------------------------------------------------------------------------
//  Instructions
// --------------------------------------------------------------------------------------
static u32 Opcode(u32 op) { return op >> 26; }
static u32 Rs(u32 op) { return (op >> 21) & 0x1f; }
static u32 Rt(u32 op) { return (op >> 16) & 0x1f; }
static u32 Rd(u32 op) { return (op >> 11) & 0x1f; }
static u32 Sa(u32 op) { return (op >> 6) & 0x1f; }
static u32 Funct(u32 op) { return op & 0x3f; }
static s32 Imm(u32 op) { return static_cast<s16>(op); }

static bool IsRegisterJump(u32 op)
{
	return Opcode(op) == 0 && (Funct(op) == 0x08 || Funct(op) == 0x09);
}

static bool IsJump(u32 op)
{
	return Opcode(op) == 2 || Opcode(op) == 3;
}

static bool IsConditionalBranch(u32 op)
{
	switch (Opcode(op))
	{
		case 0x01:
			return (Rt(op) & 0x0c) == 0;
		case 0x04: case 0x05: case 0x06: case 0x07:
		case 0x14: case 0x15: case 0x16: case 0x17:
			return true;
		case 0x10: case 0x11: case 0x12:
			return Rs(op) == 0x08;
		default:
			return false;
	}
}

// Its delay slot runs only when it branches.
static bool IsLikely(u32 op)
{
	return Opcode(op) >= 0x14 || ((Opcode(op) == 0x01 || Opcode(op) >= 0x10) && (Rt(op) & 2));
}

static bool IsSyscallOrBreak(u32 op)
{
	return Opcode(op) == 0 && (Funct(op) == 0x0c || Funct(op) == 0x0d);
}

static bool IsCop0(u32 op, u32 funct)
{
	return Opcode(op) == 0x10 && Rs(op) == 0x10 && Funct(op) == funct;
}

static constexpr u32 FunctERET = 0x18;
static constexpr u32 FunctEI = 0x38;
static constexpr u32 FunctDI = 0x39;

static bool EndsBlock(u32 op)
{
	return IsRegisterJump(op) || IsJump(op) || IsConditionalBranch(op) || IsSyscallOrBreak(op) || IsCop0(op, FunctERET);
}

static u32 BranchTarget(u32 op, u32 pc)
{
	return pc + 4 + static_cast<u32>(Imm(op)) * 4;
}

static u32 JumpTarget(u32 op, u32 pc)
{
	return ((op & 0x03ffffff) << 2) | ((pc + 4) & 0xf0000000);
}

// What an instruction does to the known registers, once it is written.
static void UpdateConstants(u32 op)
{
	const auto sign = [](u64 value) { return static_cast<u64>(static_cast<s64>(static_cast<s32>(value))); };
	const u64 imm = static_cast<u64>(static_cast<s64>(Imm(op)));
	const u64 rs = g_constants.Get(Rs(op));
	const u64 rt = g_constants.Get(Rt(op));

	std::optional<u64> value;
	if (Opcode(op) == 0x00 || Opcode(op) == 0x1c)
	{
		if (Opcode(op) == 0x00 && g_constants.Has(Rs(op)) && g_constants.Has(Rt(op)))
		{
			switch (Funct(op))
			{
				case 0x00: value = sign(rt << Sa(op)); break;
				case 0x20: case 0x21: value = sign(rs + rt); break;
				case 0x22: case 0x23: value = sign(rs - rt); break;
				case 0x24: value = rs & rt; break;
				case 0x25: value = rs | rt; break;
				case 0x26: value = rs ^ rt; break;
				case 0x2c: case 0x2d: value = rs + rt; break;
				default: break;
			}
		}
		value ? g_constants.Set(Rd(op), *value) : g_constants.Forget(Rd(op));
		return;
	}

	// Every other instruction that writes a register names it here; some only read it.
	if (Opcode(op) == 0x0f)
	{
		value = sign(u64(op & 0xffff) << 16);
	}
	else if (g_constants.Has(Rs(op)))
	{
		switch (Opcode(op))
		{
			case 0x08: case 0x09: value = sign(rs + imm); break;
			case 0x0c: value = rs & (op & 0xffff); break;
			case 0x0d: value = rs | (op & 0xffff); break;
			case 0x0e: value = rs ^ (op & 0xffff); break;
			case 0x18: case 0x19: value = rs + imm; break;
			default: break;
		}
	}
	value ? g_constants.Set(Rt(op), *value) : g_constants.Forget(Rt(op));
}

// Whether a branch is taken, where the registers it compares are known.
static std::optional<bool> KnownCondition(u32 op)
{
	const u32 kind = Opcode(op) & ~0x10u;
	if (Opcode(op) >= 0x10 && Opcode(op) <= 0x12)
		return std::nullopt;
	if (!g_constants.Has(Rs(op)) || (kind != 0x01 && !g_constants.Has(Rt(op))))
		return std::nullopt;

	const u64 rs = g_constants.Get(Rs(op));
	const u64 rt = g_constants.Get(Rt(op));
	const s64 value = static_cast<s64>(rs);
	switch (kind)
	{
		case 0x01: return (Rt(op) & 1) ? value >= 0 : value < 0;
		case 0x04: return rs == rt;
		case 0x05: return rs != rt;
		case 0x06: return value <= 0;
		default: return value > 0;
	}
}

static void EmitObserve(u32 pc)
{
	if (!AVPE::NativeEeExecutionHooks::ShouldInstrumentEePc(pc))
		return;
	EmitWritePc(pc);
	armAsm->Mov(RWARG1, pc);
	armEmitCall(reinterpret_cast<const void*>(AVPE::NativeEeExecutionHooks::ObserveEeExecution));
	g_constants.Forget();
}

static void dynarecCheckBreakpoint()
{
	const u32 pc = cpuRegs.pc;
	if (CBreakPoints::CheckSkipFirst(BREAKPOINT_EE, pc) != 0)
	{
		CBreakPoints::ClearSkipFirst(BREAKPOINT_EE);
		return;
	}

	const auto hit = [](u32 address) {
		const BreakPointCond* const cond = CBreakPoints::GetBreakPointCondition(BREAKPOINT_EE, address);
		return !cond || const_cast<BreakPointCond*>(cond)->Evaluate();
	};
	const int needed = isBreakpointNeeded(pc);
	if (!((needed & 1) && hit(pc)) && !((needed & 2) && hit(pc + 4)))
		return;

	CBreakPoints::SetBreakpointTriggered(true, BREAKPOINT_EE);
	VMManager::SetPaused(true);
	recExitExecution();
}

static void CountCycles(u32 op)
{
	const u32 cycles = op == 0 ? 9 : R5900::GetInstruction(op).cycles;
	s_cycles += cycles * (2 - ((cpuRegs.CP0.n.Config >> 18) & 1));
}

static bool EmitTrap(u32 op, u32 pc)
{
	a64::Label skip;
	if (!EmitTrapCondition(op, &skip))
		return false;
	EmitInterpreter(op, pc);
	EmitEventTest(std::nullopt);
	armAsm->Bind(&skip);
	return true;
}

static void CompileDelaySlot(u32 pc)
{
	if (EmuConfig.EnablePatches)
		Patch::ApplyDynamicPatches(pc);

	const u32 op = ReadWord(pc);
	// A branch here does nothing, as on x86. The console's own answer is not known well enough to do better.
	if (IsRegisterJump(op) || IsJump(op) || (Opcode(op) < 0x10 && IsConditionalBranch(op)) ||
		(Opcode(op) >= 0x14 && Opcode(op) <= 0x17))
	{
		return;
	}

	g_pCurInstInfo++;
	CountCycles(op);
	if (IsCop0(op, FunctDI))
		EmitDisableInterrupts();
	else if (!EmitTrap(op, pc))
		EmitInstruction(op, pc);
	UpdateConstants(op);
}

static void EmitLink(u32 reg, u32 pc)
{
	if (reg == 0)
		return;
	armAsm->Mov(RSCRATCHADDR.W(), pc);
	armAsm->Str(RSCRATCHADDR, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(reg)));
	g_constants.Set(reg, pc);
}

static void CompileRegisterJump(u32 op, u32 pc)
{
	static constexpr u32 TargetOffset = static_cast<u32>(offsetof(cpuRegisters, pcWriteback));
	if (Funct(op) == 0x08)
		EmitObserve(pc + 4);

	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(Rs(op))));
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, TargetOffset));
	if (Funct(op) == 0x09)
		EmitLink(Rd(op), pc + 8);
	CompileDelaySlot(pc + 4);

	a64::Label aligned;
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, TargetOffset));
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, EE_PC_OFFSET));
	armAsm->Tst(RWARG1, 3);
	armAsm->B(&aligned, a64::eq);
	armAsm->Mov(RWARG1, 1);
	armEmitCall(reinterpret_cast<const void*>(recError));
	armAsm->Bind(&aligned);
	EmitExitToPc();
}

static void CompileConditionalBranch(u32 op, u32 pc)
{
	const u32 target = BranchTarget(op, pc);
	const u32 next = pc + 8;
	if (Opcode(op) == 0x01 && (Rt(op) & 0x10))
		EmitLink(31, next);

	const auto compile = [&](bool taken) {
		if (taken || !IsLikely(op))
			CompileDelaySlot(pc + 4);
		EmitExit(taken ? target : next);
	};
	if (const std::optional<bool> taken = KnownCondition(op))
	{
		compile(*taken);
		return;
	}

	a64::Label not_taken;
	armAsm->B(&not_taken, a64::InvertCondition(EmitBranchCondition(op)));

	const u32 cycles = s_cycles;
	const Constants constants = g_constants;
	EEINST* const info = g_pCurInstInfo;
	compile(true);

	s_cycles = cycles;
	g_constants = constants;
	g_pCurInstInfo = info;
	armAsm->Bind(&not_taken);
	compile(false);
}

static bool SkipsCacheFlush(u32 op)
{
	// FlushCache and iFlushCache, which have nothing to do here.
	const u32 number = g_constants.Get(3) & 0xff;
	if (Funct(op) != 0x0c || !g_constants.Has(3) || (number != 0x64 && number != 0x68))
		return false;

	armAsm->Mov(RWARG1, number);
	armAsm->Mov(RWARG2, static_cast<u32>(AVPE::NativeBiosTrace::EeSyscallOutcome::DirectNoResult));
	armEmitCall(reinterpret_cast<const void*>(AVPE::NativeBiosTrace::RecordCurrentEeSyscall));
	s_cycles += 5650; // what the console's handlers take, by github.com/F0bes/flushcache-cycles
	return true;
}

// The counters and other registers that an interrupt goes with.
static bool ReadsTimedRegister(u32 op)
{
	const u32 opcode = Opcode(op);
	if (opcode != 0x20 && opcode != 0x21 && opcode != 0x23 && opcode != 0x24 && opcode != 0x25 && opcode != 0x27)
		return false;
	const u32 address = static_cast<u32>(g_constants.Get(Rs(op))) + Imm(op);
	return g_constants.Has(Rs(op)) && (address & 0xffffe000) == 0x10000000;
}

static void CompileInstruction()
{
	const u32 pc = s_pc;
	EmitObserve(pc);

	if (EmuConfig.EnablePatches)
		Patch::ApplyDynamicPatches(pc);

	if (isBreakpointNeeded(pc) != 0)
	{
		EmitWritePc(pc);
		armEmitCall(reinterpret_cast<const void*>(dynarecCheckBreakpoint));
		armAsm->Mov(RWARG1, static_cast<u32>(BREAKPOINT_EE));
		armEmitCall(reinterpret_cast<const void*>(CBreakPoints::CommitClearSkipFirst));
	}

	const u32 op = ReadWord(pc);
	s_pc += 4;
	g_pCurInstInfo++;
	CountCycles(op);

	if (IsJump(op))
	{
		if (Opcode(op) == 3)
			EmitLink(31, pc + 8);
		CompileDelaySlot(pc + 4);
		EmitExit(JumpTarget(op, pc));
		s_pc += 4;
	}
	else if (IsRegisterJump(op))
	{
		CompileRegisterJump(op, pc);
		s_pc += 4;
	}
	else if (IsConditionalBranch(op))
	{
		CompileConditionalBranch(op, pc);
		s_pc += 4;
	}
	else if (IsSyscallOrBreak(op))
	{
		if (SkipsCacheFlush(op))
			return;
		EmitInterpreter(op, pc);
		EmitExitToPc();
	}
	else if (IsCop0(op, FunctERET) || IsCop0(op, FunctEI))
	{
		// What waited for the interrupts comes right after it.
		armAsm->Ldr(RXARG1, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
		armAsm->Str(RXARG1, a64::MemOperand(RESTATEPTR, EE_NEXTEVENTCYCLE_OFFSET));
		EmitInterpreter(op, pc);
		EmitExitToPc();
	}
	else if (IsCop0(op, FunctDI))
	{
		// It takes effect one instruction later. Several games do not start without that, says x86's iCOP0.cpp.
		const bool delayed = !EndsBlock(ReadWord(s_pc));
		if (delayed)
			CompileInstruction();
		if (!s_over)
			EmitDisableInterrupts();
	}
	else if (!EmitTrap(op, pc))
	{
		const bool timed = ReadsTimedRegister(op);
		EmitInstruction(op, pc);
		UpdateConstants(op);
		if (timed)
			EmitExit(s_pc);
	}
}

// --------------------------------------------------------------------------------------
//  Blocks
// --------------------------------------------------------------------------------------
// Finds where the block ends: s_end and s_branch_to.
static void FindEnd(const u32 startpc)
{
	s_branch_to = 0xffffffff;
	if (const int needed = isBreakpointNeeded(startpc); needed != 0)
	{
		s_end = startpc + needed * 4; // a breakpoint is a block of its own
		return;
	}

	for (u32 pc = startpc;; pc += 4)
	{
		s_end = pc;
		if (isBreakpointNeeded(pc) != 0)
			return;
		// An observed address starts a block, for the cycle count to be right there. A page's end ends it. A block that
		// exists does not, as it does on x86: each block rounds its cycles, so the PS2's clock would depend on which blocks
		// were thrown away before, and that on the size of this computer's pages.
		if (pc != startpc && (AVPE::NativeEeExecutionHooks::ShouldInstrumentEePc(pc) || (pc & 0xffc) == 0))
		{
			return;
		}

		const u32 op = ReadWord(pc);
		if (!EndsBlock(op))
			continue;

		s_end = pc + ((IsSyscallOrBreak(op) || IsCop0(op, FunctERET)) ? 4 : 8);
		if (IsJump(op))
		{
			s_branch_to = JumpTarget(op, pc);
		}
		else if (IsConditionalBranch(op))
		{
			s_branch_to = BranchTarget(op, pc);
			if (s_branch_to > startpc && s_branch_to < pc)
				s_end = s_branch_to; // the loop gets a block of its own
		}
		return;
	}
}

// A block that leads to its start waits for something when it does the same each time it runs: it does not write a
// register that it has read before, except from a constant or from memory, and changes nothing else.
static bool IsWaitLoop(const u32 startpc)
{
	if (s_branch_to != startpc)
		return false;

	u32 reads = 0, loads = 1;
	const auto Bit = [](u32 reg) { return 1u << reg; };
	for (u32 pc = startpc; pc < s_end; pc += 4)
	{
		if (pc == s_end - 8)
			continue;
		const u32 op = ReadWord(pc);
		const u32 opcode = Opcode(op);
		u32 sources, target;
		if (op == 0 || opcode == 057 || (opcode == 0 && Funct(op) == 017))
		{
			continue; // nop, cache, sync
		}
		else if ((opcode & 070) == 010 || (opcode & 076) == 030 || // with a constant
				 (opcode & 070) == 040 || (opcode & 076) == 032 || opcode == 067) // from memory
		{
			sources = Bit(Rs(op));
			target = Bit(Rt(op));
		}
		else if (opcode == 0 && (Funct(op) & 060) == 040 && (Funct(op) & 076) != 050)
		{
			sources = Bit(Rs(op)) | Bit(Rt(op));
			target = Bit(Rd(op));
		}
		else if ((opcode & 074) == 020 && Rs(op) < 4)
		{
			loads |= Bit(Rt(op));
			continue;
		}
		else
		{
			return false;
		}

		if ((loads & sources) == sources)
		{
			loads |= target;
			continue;
		}
		reads |= sources;
		if (reads & target)
			return false;
	}
	return true;
}

// The register that a loop counts down without doing anything else, or none.
static std::optional<u32> FindTimeoutLoop(const u32 startpc)
{
	if (!EmuConfig.Speedhacks.WaitLoop || s_branch_to != startpc)
		return std::nullopt;

	std::optional<u32> reg;
	for (u32 pc = startpc; pc < s_end; pc += 4)
	{
		const u32 op = ReadWord(pc);
		if (pc == s_end - 8)
		{
			if (Opcode(op) != 5 || !reg || *reg != Rs(op) || Rt(op) != 0)
				return std::nullopt;
		}
		else if (Opcode(op) == 8 || Opcode(op) == 9)
		{
			if (reg || Rs(op) != Rt(op) || Imm(op) >= 0)
				return std::nullopt;
			reg = Rs(op);
		}
		else if (op != 0)
		{
			return std::nullopt;
		}
	}
	return reg;
}

// Lets the loop's time pass at once, up to the next event, and leaves in the register what the loop would have.
static void EmitTimeoutLoop(u32 reg)
{
	const a64::Register cycle = a64::x9, next = a64::x10, count = a64::x11, now = a64::x12;
	armAsm->Ldr(cycle, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	armAsm->Ldr(next, a64::MemOperand(RESTATEPTR, EE_NEXTEVENTCYCLE_OFFSET));
	armAsm->Cmp(cycle, next);
	armEmitCondBranch(a64::hs, DispatcherEvent);

	armAsm->Ldr(count.W(), a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(reg)));
	armAsm->Add(now, cycle, a64::Operand(count, a64::LSL, 3));
	armAsm->Cmp(next, now);
	armAsm->Csel(now, next, now, a64::lo);
	armAsm->Str(now, a64::MemOperand(RESTATEPTR, EE_CYCLE_OFFSET));
	armAsm->Sub(now, now, cycle);
	armAsm->Subs(count.W(), count.W(), a64::Operand(now.W(), a64::LSR, 3));
	armAsm->Str(count.W(), a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(reg)));
	armEmitCondBranch(a64::ne, DispatcherEvent);
	EmitWritePc(s_end);
	s_blocks.EmitJump(HWADDR(s_end));
	s_over = true;
	s_pc = s_end;
}

// The fix that says a film is over when the game asks: lw reg, 0x40(a0); jr ra; lw v0, 0(reg)
static bool EmitSkippedFilm(const u32 startpc)
{
	if (!CHECK_SKIPMPEGHACK || s_end != startpc + 12 || ReadWord(startpc + 4) != 0x03e00008)
		return false;
	const u32 op = ReadWord(startpc);
	if ((op & 0xffe0ffff) != 0x8c800040 || ReadWord(startpc + 8) != (0x8c020000 | (op & 0x1f0000) << 5))
		return false;

	armAsm->Mov(RXARG1, 1);
	armAsm->Str(RXARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(2)));
	armAsm->Ldr(RWARG1, a64::MemOperand(RESTATEPTR, EE_GPR_OFFSET(31)));
	armAsm->Str(RWARG1, a64::MemOperand(RESTATEPTR, EE_PC_OFFSET));
	EmitExitToPc();
	s_pc = s_end;
	return true;
}

static void Analyze(const u32 startpc)
{
	bool has_cop2 = false;
	for (u32 pc = startpc; pc < s_end; pc += 4)
	{
		const u32 opcode = Opcode(ReadWord(pc));
		has_cop2 |= opcode == 022 || opcode == 066 || opcode == 076;
	}

	// One before the first, and some after the last for what is translated past the end.
	s_info.assign((s_end - startpc) / 4 + 4, EEINST{});
	if (has_cop2)
	{
		R5900::COP2MicroFinishPass().Run(startpc, s_end, s_info.data() + 1);
		if (EmuConfig.Speedhacks.vuFlagHack)
			R5900::COP2FlagHackPass().Run(startpc, s_end, s_info.data() + 1);
	}
	g_pCurInstInfo = s_info.data();
}

// The console's own loader starts the disc's program. Its functions are found when they are translated.
static void EmitLoaderHooks(const u32 start)
{
	const auto IsCall = [](u32 offset) { return Opcode(ReadWord(EELOAD_START + offset)) == 3; };
	if (start == EELOAD_START && IsCall(0x9c))
		g_eeloadMain = JumpTarget(ReadWord(EELOAD_START + 0x9c), EELOAD_START + 0x9c);

	if (g_eeloadMain && start == HWADDR(g_eeloadMain))
	{
		armEmitCall(reinterpret_cast<const void*>(eeloadHook));
		if (VMManager::Internal::IsFastBootInProgress())
		{
			// The function that calls ExecPS2() is at one of two places, by the BIOS version.
			if (IsCall(0x5b0) || IsCall(0x618) || IsCall(0x600))
				g_eeloadExec = EELOAD_START + 0x2b8;
			else if (IsCall(0x470))
				g_eeloadExec = EELOAD_START + 0x170;
			else
				Console.WriteLn("recRecompile: Could not enable launch arguments for fast boot mode; unidentified BIOS version! Please report this to the PCSX2 developers.");
		}
	}

	if (g_eeloadExec && start == HWADDR(g_eeloadExec))
		armEmitCall(reinterpret_cast<const void*>(eeloadHook2));
}

// Keeps the code that the block was made from, and drops the blocks whose code was written over since.
static void KeepWords(const u32 startpc)
{
	const u32 start = HWADDR(startpc);
	const u32 size = (s_pc - startpc) / 4;
	s_blocks.Keep(start, reinterpret_cast<const u32*>(PSM(startpc)), size);
	if (start + size * 4 > Ps2MemSize::ExposedRam)
		return;

	bool stale = false;
	s_blocks.ForOverlapping(start, start + size * 4, [&](const u32 other, const BlockTable::Words& old) {
		if (other != start)
			stale |= std::memcmp(old.data(), PSM(other), old.size() * 4) != 0;
	});
	if (stale)
		recClear(startpc, size);
}

static void recRecompile(const u32 startpc)
{
	AVPE::EECallShuttle::TryCompleteDeferredCall(startpc);
	pxAssert(startpc);

	if (HWADDR(startpc) == VMManager::Internal::GetCurrentELFEntryPoint())
		VMManager::Internal::EntryPointCompilingOnCPUThread();

	// The dispatchers come out the same at the same place, so this may return into them.
	if (eeRecNeedsReset || recPtr >= recPtrEnd - RECOMPILE_HEADROOM)
		recResetRaw();

	armSetAsmPtr(recPtr, recPtrEnd - recPtr, &s_const_pool);
	recPtr = armStartBlock();

	uptr* const slot = recPtrToBlock(startpc);
	pxAssert(*slot == reinterpret_cast<uptr>(JITCompile));
	s_compiling = HWADDR(startpc);
	s_blocks.Add(s_compiling, recPtr);

	s_pc = startpc;
	s_cycles = 0;
	s_over = false;
	g_constants.Forget();
	StartBlockCOP2();
	EmitLoaderHooks(s_compiling);

	FindEnd(startpc);
	s_wait_loop = IsWaitLoop(startpc);
	Analyze(startpc);
	recEmitManualProtection(startpc, (s_end - startpc) / 4);

	if (!EmitSkippedFilm(startpc))
	{
		if (const std::optional<u32> reg = FindTimeoutLoop(startpc))
			EmitTimeoutLoop(*reg);
		while (!s_over && s_pc < s_end)
			CompileInstruction();
	}

	if (!s_over)
	{
		// Split by a page's end, an observed address or a loop. A short one leaves the event test to that.
		if ((s_pc - startpc) / 4 > 6)
		{
			EmitExit(s_pc);
		}
		else
		{
			EmitWritePc(s_pc);
			EmitCommitCycles(RXARG1);
			s_blocks.EmitJump(HWADDR(s_pc));
		}
	}

	KeepWords(startpc);
	*slot = reinterpret_cast<uptr>(recPtr);

	const u8* const code = recPtr;
	recPtr = armEndBlock();
	Perf::ee.RegisterPC(code, static_cast<u32>(recPtr - code), startpc);
	s_compiling = NoBlock;
}

R5900cpu recCpu = {
	recReserve,
	recShutdown,

	recResetEE,
	recStep,
	recExecute,
	recExecuteUntil,

	recSafeExitExecution,
	recCancelInstruction,
	recClear};
