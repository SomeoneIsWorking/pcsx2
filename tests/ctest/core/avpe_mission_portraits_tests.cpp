#include "AVPE/MissionPortraits.h"

#include <gtest/gtest.h>

#include <bit>
#include <cstring>
#include <map>

namespace
{
	using AVPE::MissionPortraits;
	namespace Symbol = AVPE::Symbol;

	std::map<u32, u32> s_memory;

	void Put(const u32 address, const float value) { s_memory[address] = std::bit_cast<u32>(value); }

	MissionPortraits::Guest FakeGuest()
	{
		s_memory.clear();
		return {
			.read = [](const u32 address, void* const destination, const u32 size) {
				for (u32 offset = 0; offset < size; offset += 4)
				{
					const auto word = s_memory.find(address + offset);
					if (word == s_memory.end())
						return false;
					std::memcpy(static_cast<u8*>(destination) + offset, &word->second, 4);
				}
				return true;
			},
			.write = [](const u32 address, const void* const source, const u32 size) {
				for (u32 offset = 0; offset < size; offset += 4)
					std::memcpy(&s_memory[address + offset], static_cast<const u8*>(source) + offset, 4);
				return true;
			},
		};
	}

	void PutBone(const u32 bone, const u32 points, const u32 name, const u32 child)
	{
		s_memory[bone + MissionPortraits::BoneCountOffset] = 1;
		s_memory[bone + MissionPortraits::BonePointsOffset] = points;
		s_memory[bone + MissionPortraits::BoneChildrenOffset] = points + 0x10;
		for (u32 axis = 0; axis < 3; axis++)
			Put(points + axis * 4, static_cast<float>(axis));
		s_memory[points + 0xC] = name;
		s_memory[points + 0x10] = child;
		for (u32 cell = 0; cell < 16; cell++)
			Put(bone + MissionPortraits::BoneMatrixOffset + cell * 4, cell % 5 == 0 ? 1.0f : cell >= 12 ? 10.0f : 0.0f);
	}

	TEST(MissionPortraitsTest, FindsTheHeadAmongTheBones)
	{
		constexpr u32 Instance = 0x1000;
		constexpr u32 Head = 0x1234;
		const MissionPortraits::Guest guest = FakeGuest();
		s_memory[MissionPortraits::HeadPointName] = Head;
		PutBone(Instance + MissionPortraits::InstanceBonesOffset, 0x2000, 1, 0x3000);
		PutBone(0x3000, 0x4000, Head, 0);
		EXPECT_EQ(MissionPortraits::ReadReach(guest, Instance).value().head, (MissionPortraits::Vector{10.0f, 11.0f, 12.0f}));
		// A building has none, and bones that go in a circle end.
		s_memory[0x400C] = 2;
		s_memory[0x4010] = 0x3000;
		EXPECT_FALSE(MissionPortraits::ReadReach(guest, Instance).value().head.has_value());
	}

	TEST(MissionPortraitsTest, TheReachHoldsEveryAttachmentPoint)
	{
		constexpr u32 Instance = 0x1000;
		const MissionPortraits::Guest guest = FakeGuest();
		s_memory[MissionPortraits::HeadPointName] = 0x1234;
		PutBone(Instance + MissionPortraits::InstanceBonesOffset, 0x2000, 1, 0x3000);
		PutBone(0x3000, 0x4000, 2, 0);
		Put(0x3000 + MissionPortraits::BoneMatrixOffset + 14 * 4, 25.0f);
		const auto reach = MissionPortraits::ReadReach(guest, Instance).value();
		EXPECT_EQ(reach.min, (MissionPortraits::Vector{10.0f, 11.0f, 12.0f}));
		EXPECT_EQ(reach.max, (MissionPortraits::Vector{10.0f, 11.0f, 27.0f}));
	}

	TEST(MissionPortraitsTest, ABiggerSubjectStandsFartherAway)
	{
		const auto head = MissionPortraits::StandingPlace({0.25f, 0.0f, 1.75f}, 1.0f);
		EXPECT_FLOAT_EQ(head[0], -0.25f);
		EXPECT_GT(MissionPortraits::StandingPlace({0.25f, 0.0f, 1.75f}, 2.0f)[1], head[1]);
		const auto whole = MissionPortraits::StandingPlace({-1.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 1.0f});
		EXPECT_FLOAT_EQ(whole[2], -0.5f);
		EXPECT_GT(MissionPortraits::StandingPlace({-3.0f, -1.0f, 0.0f}, {3.0f, 1.0f, 1.0f})[1], whole[1]);
	}

	TEST(MissionPortraitsTest, TheGuestIsCalledOnlyWhileItWaitsForTheScreen)
	{
		std::vector<AVPE::EECallShuttle::Request> calls = MissionPortraits::ShowCalls(0x1000, 0x2000, 0x3000);
		ASSERT_EQ(calls.size(), 3u);
		EXPECT_EQ(calls.back().function, Symbol::Show__18GOrdering3dDisplayFP13CRendResourcei);
		EXPECT_EQ(MissionPortraits::ShowCalls(0x1000, 0, 0x3000).size(), 1u);
		calls.push_back(MissionPortraits::CreateCall());
		EXPECT_FALSE(calls.back().buffer.empty());
		for (const AVPE::EECallShuttle::Request& call : calls)
		{
			EXPECT_TRUE(AVPE::EECallShuttle::CanInstallDeferredContext(Symbol::VSync, 0x01FFFFF0, false, call));
			EXPECT_FALSE(AVPE::EECallShuttle::CanInstallDeferredContext(Symbol::Process__9CRendererFv, 0x01FFFFF0, false, call));
		}
	}

	TEST(MissionPortraitsTest, ADisplayMadeAfterTheSelectionIsGoneLeavesNoSquareBehind)
	{
		const MissionPortraits::Guest guest = FakeGuest();
		constexpr u32 Display = 0x10000;
		constexpr u32 Api = 0x20000;
		constexpr u32 Layers = 0x30000;
		constexpr u32 Flags = Layers + MissionPortraits::Layer * MissionPortraits::LayerStride + MissionPortraits::LayerFlagsOffset;
		s_memory[Symbol::pRendAPI] = Api;
		s_memory[Api + MissionPortraits::LayersOffset] = Layers;
		s_memory[MissionPortraits::DisplayInstance] = Display;
		s_memory[Display] = Symbol::__vt__18GOrdering3dDisplay;
		s_memory[Flags] = MissionPortraits::LayerEnabled | MissionPortraits::LayerClearsDepth;
		// The ordering menu's own display, then ours.
		Put(Display + MissionPortraits::ViewBoxLeftOffset, 0.0f);
		MissionPortraits portraits;
		portraits.Step(guest, true, {}, {}, {});
		EXPECT_NE(s_memory[Flags] & MissionPortraits::LayerEnabled, 0u);
		s_memory[MissionPortraits::DisplayInstance] = 0;
		portraits.Step(guest, true, {}, {}, {});
		s_memory[MissionPortraits::DisplayInstance] = Display;
		Put(Display + MissionPortraits::ViewBoxLeftOffset, 101.0f);
		portraits.Step(guest, true, {}, {}, {});
		EXPECT_EQ(s_memory[Flags], MissionPortraits::LayerClearsDepth);
	}
} // namespace
