// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "EeMachine.h"

#include "pcsx2/CDVD/CDVDcommon.h"
#include "pcsx2/Counters.h"
#include "pcsx2/Memory.h"
#include "pcsx2/R3000A.h"
#include "pcsx2/VUmicro.h"
#include "pcsx2/vtlb.h"

#include "common/FPControl.h"

#ifdef ARCH_X86
#include "common/emitter/x86emitter.h"

#include "cpuinfo.h"
#endif

#include <cstring>

namespace
{
	constexpr u32 JumpTo(u32 address) { return 0x08000000 | ((address >> 2) & 0x03FFFFFF); }

	// The second processor stands still while the first one is tested.
	R3000Acpu s_idle_iop = {[] {}, [] {}, [](s32) -> s32 { return 0; }, [](u32, u32) {}, [] {}};
} // namespace

EeMachine* EeMachine::Get()
{
	static EeMachine machine;
	static const bool open = machine.Open();
	return open ? &machine : nullptr;
}

bool EeMachine::Open()
{
	if (!SysMemory::Allocate())
		return false;

#ifdef ARCH_X86
	x86Emitter::use_avx = cpuinfo_initialize() && cpuinfo_has_x86_avx(); // as VMManager does
#endif
	m_open = true;
	recCpu.Reserve();
	CpuMicroVU0.Reserve();
	CpuMicroVU1.Reserve();
	Cpu = &recCpu;
	psxCpu = &s_idle_iop;
	CpuVU0 = &CpuMicroVU0;
	CpuVU1 = &CpuMicroVU1;
	CDVDsys_ChangeSource(CDVD_SourceType::NoDisc);
	SysMemory::Reset();
	cpuReset();
	CpuVU0->Reset();
	CpuVU1->Reset();
	Reset();

	// The end, and where an exception goes, turn in place.
	for (const u32 address : {Done, 0x80u, 0x180u, 0x200u})
	{
		Write(address, JumpTo(address));
		Write(address + 4, 0);
	}
	return true;
}

EeMachine::~EeMachine()
{
	if (!m_open)
		return;
	CpuMicroVU1.Shutdown();
	CpuMicroVU0.Shutdown();
	recCpu.Shutdown();
	SysMemory::Release();
}

void EeMachine::Reset()
{
	mmap_ResetBlockTracking();
	recCpu.Reset();
	vtlb_ResetFastmem();
	m_next_code = CodeBase;
}

EeMachine::State EeMachine::Blank() const
{
	State state{};
	state.cpu.CP0.n.Config = 0x440;
	state.cpu.CP0.n.Status.val = 0x70000000; // no interrupts, and exceptions go to the memory
	state.cpu.CP0.n.PRid = 0x2e20;
	state.fpu.fprc[0] = 0x2e30;
	state.fpu.fprc[31] = 0x01000001;
	return state;
}

void EeMachine::Write(const u32 address, const u32 word)
{
	std::memcpy(&eeMem->Main[address], &word, sizeof(word));
}

u32 EeMachine::Place(const std::span<const u32> words)
{
	const u32 size = static_cast<u32>(words.size() + 2) * 4;
	if (m_next_code + size > CodeBase + CodeSize)
		Reset();
	const u32 pc = m_next_code;
	std::memcpy(&eeMem->Main[pc], words.data(), words.size_bytes());
	Write(pc + size - 8, JumpTo(Done));
	Write(pc + size - 4, 0);
	m_next_code += size;
	return pc;
}

void EeMachine::StartPage()
{
	constexpr u32 Page = 0x1000, Room = 0x10000;
	m_next_code = (m_next_code + Page - 1) & ~(Page - 1);
	if (m_next_code + Room > CodeBase + CodeSize)
		Reset();
}

void EeMachine::Load(const u32 pc, const State& start)
{
	cpuRegs = start.cpu;
	fpuRegs = start.fpu;
	cpuRegs.pc = pc;
	cpuRegs.cycle = StartCycle;
	cpuRegs.nextEventCycle = EventCycle;
	nextStartCounter = static_cast<u32>(cpuRegs.cycle);
	nextDeltaCounter = 0x1000000;
	EEsCycle = 0;
	EEoCycle = cpuRegs.cycle;
	psxRegs.iopNextEventCycle = psxRegs.cycle + 0x1000000;
	psxNextStartCounter = psxRegs.cycle;
	psxNextDeltaCounter = 0x1000000;
	std::memcpy(&eeMem->Main[DataBase], start.data.data(), DataSize);
	FPControlRegister::SetCurrent(EmuConfig.Cpu.FPUFPCR);
	m_finished = false;
}

EeMachine::State EeMachine::Save()
{
	m_finished = cpuRegs.pc == Done;
	State state{cpuRegs, fpuRegs, {}};
	std::memcpy(state.data.data(), &eeMem->Main[DataBase], DataSize);
	return state;
}

EeMachine::State EeMachine::RunRecompiler(const u32 pc, const State& start)
{
	Load(pc, start);
	// It is asked to stop before it begins, and stops at the end of a block.
	for (u32 turns = 0; cpuRegs.pc != Done && turns < 1000; turns++)
	{
		recCpu.ExitExecution();
		recCpu.Execute();
	}
	return Save();
}

EeMachine::State EeMachine::RunLinked(const u32 pc, const State& start)
{
	Load(pc, start);
	// Some instructions make an event of their own, which ends a turn.
	for (u32 turns = 0; cpuRegs.pc != Done && cpuRegs.cycle < EventCycle && turns < 100; turns++)
	{
		recCpu.ExitExecution();
		cpuRegs.nextEventCycle = EventCycle;
		recCpu.Execute();
	}
	return Save();
}

EeMachine::State EeMachine::RunInterpreter(const u32 pc, const State& start)
{
	Load(pc, start);
	Cpu = &intCpu;
	intCpu.ExecuteUntil(Done, 2000);
	Cpu = &recCpu;
	return Save();
}
