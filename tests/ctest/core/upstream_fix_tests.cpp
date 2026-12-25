// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// What PCSX2 has mended since our base and we have taken over: each case fails without its fix.

#include "EeMachine.h"

#include "pcsx2/Gif_Unit.h"
#include "pcsx2/MTVU.h"
#include "pcsx2/R3000A.h"
#include "pcsx2/SPU2/defs.h"
#include "pcsx2/SPU2/spu2.h"
#include "pcsx2/VUmicro.h"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

namespace
{
	// A program for the second vector unit that lasts until it is let go, or a second where the writer waits for it.
	class SlowUnit final : public BaseVUmicroCPU
	{
	public:
		const char* GetShortName() const override { return "slow"; }
		const char* GetLongName() const override { return "slow"; }
		void Shutdown() override {}
		void Reset() override {}
		void SetStartPC(u32) override {}
		void Step() override {}
		void Clear(u32, u32) override {}
		void Execute(u32) override
		{
			running = true;
			for (u32 i = 0; i < 1000 && !let_go; i++)
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		std::atomic_bool running = false;
		std::atomic_bool let_go = false;
	};
} // namespace

// 08745a627: the vector unit's thread has read nothing yet when the writer comes to the end of the ring and begins anew at its
// start: a ring full to the last word looked like an empty one, and all in it was lost.
TEST(UpstreamFixes, AFullRingForTheVectorUnitIsNotTakenForAnEmptyOne)
{
	if (!EeMachine::Get())
		GTEST_SKIP() << "no memory for the console";
	BaseVUmicroCPU* const unit = CpuVU1;
	SlowUnit slow;
	CpuVU1 = &slow;
	vu1Thread.Open();
	vu1Thread.ExecuteVU(0, 0, 0, 0);
	while (!slow.running)
		std::this_thread::yield();

	// Packets of five words, as the first one's, so that both rounds of the ring lie on the same places.
	constexpr u32 RingWords = _1mb * 16 / sizeof(u32); // VU_Thread::buffer_size
	constexpr u32 Packets = RingWords / 5 + 100, Slots = 1024;
	const std::vector<u8> before(VU1.Mem, VU1.Mem + Slots * 8); // the other tests count on what is there
	for (u32 i = 0; i < Packets; i++)
	{
		const std::array<u32, 2> data = {i, ~i};
		vu1Thread.WriteDataMem((i % Slots) * 8, data.data(), sizeof(data));
	}
	slow.let_go = true;
	vu1Thread.WaitVU();
	vu1Thread.Close();
	CpuVU1 = unit;
	vu1Thread.semaXGkick.TryWait();
	gifUnit.gifPath[GIF_PATH_1].PopGSPacketMTVU();

	std::vector<std::array<u32, 2>> after(Slots);
	std::memcpy(after.data(), VU1.Mem, before.size());
	std::memcpy(VU1.Mem, before.data(), before.size());
	for (u32 slot = 0; slot < Slots; slot++)
	{
		const std::array<u32, 2>& found = after[slot];
		const u32 last = Packets - 1 - (Packets - 1 - slot) % Slots;
		ASSERT_EQ(found[0], last) << slot;
		ASSERT_EQ(found[1], ~last) << slot;
	}
}

// cf68d5193: voices switched on by two writes between two samples both sound, and the register reads back as it was written.
TEST(UpstreamFixes, VoicesSwitchedOnTogetherAllSound)
{
	constexpr u32 KeyOn = 0x1F9001A0, KeyOff = 0x1F9001A4;
	EmuConfig.SPU2.Backend = AudioBackend::Null; // no sound device is opened
	SPU2::Reset(false);
	lClocks = psxRegs.cycle;
	SPU2write(KeyOn, 1);
	SPU2write(KeyOn, 4);
	SPU2write(KeyOn + 2, 2);
	EXPECT_EQ(SPU2read(KeyOn), 4);
	SPU2write(KeyOff, 8);
	SPU2write(KeyOff, 16);
	psxRegs.cycle += 768 * 2;
	SPU2async();
	for (const u32 voice : {0u, 2u, 17u})
		EXPECT_NE(Cores[0].Voices[voice].ADSR.Phase, V_ADSR::PHASE_STOPPED) << voice;
	EXPECT_EQ(Cores[0].Voices[1].ADSR.Phase, V_ADSR::PHASE_STOPPED);
}

// 29ea20f06: the instruction leaves the upper half of the register alone unless it loads the whole word.
TEST(UpstreamFixes, LwrKeepsTheUpperWord)
{
	EeMachine* const machine = EeMachine::Get();
	if (!machine)
		GTEST_SKIP() << "no memory for the console";
	machine->Reset();
	EeMachine::State start = machine->Blank();
	start.cpu.GPR.r[4].UD[0] = EeMachine::DataBase + 1;
	start.cpu.GPR.r[2].UD[0] = 0x1122334455667788;
	for (u32 i = 0; i < 4; i++)
		start.data[i] = static_cast<u8>(0xA0 + i);
	const std::vector<u32> words = {(0x26u << 26) | (4u << 21) | (2u << 16)};
	const EeMachine::State end = machine->RunRecompiler(machine->Place(words), start);
	EXPECT_EQ(end.cpu.GPR.r[2].UD[0], 0x1122334455A3A2A1u);
}
