#include "pcsx2/AVPE/NativeStanceKeys.h"

#include "pcsx2/AVPE/GuestSymbols.h"
#include "pcsx2/AVPE/NativeMenuItems.h"
#include "pcsx2/AVPE/NativePromptPlacement.h"
#include "pcsx2/AVPE/NativeUnitCommands.h"

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace
{
	using AVPE::NativeDrawnItems;
	using AVPE::NativeUnitCommands;

	std::map<u32, u8> g_memory;

	bool ReadFake(const u32 address, void* const destination, const u32 size)
	{
		auto* const bytes = static_cast<u8*>(destination);
		for (u32 index = 0; index < size; index++)
		{
			const auto found = g_memory.find(address + index);
			if (found == g_memory.end())
				return false;
			bytes[index] = found->second;
		}
		return true;
	}

	void Word(const u32 address, const u32 value)
	{
		for (u32 index = 0; index < 4; index++)
			g_memory[address + index] = static_cast<u8>(value >> (index * 8));
	}

	constexpr u32 Hud = 0x01000000;
	constexpr u32 Card = 0x01010000;
	constexpr u32 FirstItem = 0x01020000;
	constexpr u32 ItemSize = 0x1000;
	constexpr u32 Text = 0x01100000;

	void AddItem(const u32 index, const u32 vtable, const u32 hotkey, const u32 flags, const std::string& label, const bool last)
	{
		const u32 item = FirstItem + index * ItemSize;
		Word(item, vtable);
		Word(item + 0x10, last ? 0 : item + ItemSize);
		Word(item + AVPE::NativeMenuItems::ItemHotkeyOffset, hotkey);
		Word(item + AVPE::NativeMenuItems::ItemFlagsOffset, flags);
		Word(item + AVPE::NativePromptPlacement::ItemTextOffset, Text + index * 0x100);
		for (u32 offset = 0; offset <= label.size(); offset++)
			g_memory[Text + index * 0x100 + offset] = static_cast<u8>(label.c_str()[offset]);
	}

	void BuildCard()
	{
		g_memory.clear();
		Word(NativeUnitCommands::InGameMenuPointer, Hud);
		Word(Hud + NativeUnitCommands::CurrentMenuOffset, Card);
		Word(Card, NativeUnitCommands::CardVtable);
		Word(Card + 8, FirstItem);
		constexpr u32 button = AVPE::Symbol::__vt__18GCommandListButton;
		AddItem(0, button, NativeUnitCommands::GroupHotkeys[0], 0x1C, "Aggressive", false);
		AddItem(1, button, NativeUnitCommands::GroupHotkeys[1], 0x5C, "Defensive", false);
		AddItem(2, button, NativeUnitCommands::GroupHotkeys[2], 0x1C, "Stand Ground", false);
		AddItem(3, button, NativeUnitCommands::GroupHotkeys[3], 0x1C, "   No\nAttack", false);
		AddItem(4, AVPE::Symbol::__vt__9GMenuItem, 0, 0x14, "", true);
	}

	constexpr u32 LabelOf(const u32 index)
	{
		return FirstItem + index * ItemSize + NativeDrawnItems::LabelNodeOffset;
	}

	// The labels around a d-pad with its centre at 182, 302.
	const std::vector<NativeDrawnItems::Part> Drawn{
		{LabelOf(0), {140.0f, 262.0f, 224.0f, 276.0f}},
		{LabelOf(1), {210.0f, 295.0f, 280.0f, 309.0f}},
		{LabelOf(2), {130.0f, 328.0f, 234.0f, 342.0f}},
		{LabelOf(3), {100.0f, 288.0f, 154.0f, 316.0f}},
	};

	TEST(NativeStanceKeysTest, TheDPadBecomesOneKeyCapPerStance)
	{
		BuildCard();
		AVPE::NativePromptKeys keys;
		AVPE::PromptFrame frame{640.0f, 448.0f, {}, {}};
		AVPE::NativeStanceKeys::Add(Drawn, ReadFake, &keys, &frame);
		ASSERT_EQ(frame.covers.size(), 1u);
		ASSERT_EQ(frame.prompts.size(), 4u);
		EXPECT_EQ(frame.prompts[0].key.letter, 'A');
		EXPECT_EQ(frame.prompts[1].key.letter, 'D');
		EXPECT_EQ(frame.prompts[2].key.letter, 'S');
		EXPECT_EQ(frame.prompts[3].key.letter, 'N');
		EXPECT_FALSE(frame.prompts[0].active);
		EXPECT_TRUE(frame.prompts[1].active);
		EXPECT_EQ(frame.prompts[1].item, FirstItem + ItemSize);
		// Up, right, down and left of the d-pad's centre at 182, 302.
		EXPECT_LT(frame.prompts[0].bottom, 302.0f);
		EXPECT_GT(frame.prompts[1].left, 182.0f);
		EXPECT_GT(frame.prompts[2].top, 302.0f);
		EXPECT_LT(frame.prompts[3].right, 182.0f);
		EXPECT_FLOAT_EQ((frame.prompts[0].left + frame.prompts[0].right) * 0.5f, 182.0f);
		// Nothing covers a label.
		constexpr float Margin = AVPE::NativePromptOverlay::CoverMargin;
		EXPECT_GE(frame.prompts[0].top - Margin, 276.0f);
		EXPECT_LE(frame.prompts[1].right + Margin, 210.0f);
		EXPECT_LE(frame.prompts[2].bottom + Margin, 328.0f);
		EXPECT_GE(frame.prompts[3].left - Margin, 154.0f);
	}

	TEST(NativeStanceKeysTest, NothingWithoutTheCardOrItsLabels)
	{
		BuildCard();
		AVPE::NativePromptKeys keys;
		AVPE::PromptFrame frame{640.0f, 448.0f, {}, {}};
		AVPE::NativeStanceKeys::Add({}, ReadFake, &keys, &frame);
		Word(Card, AVPE::Symbol::__vt__9GMarineUI);
		AVPE::NativeStanceKeys::Add(Drawn, ReadFake, &keys, &frame);
		EXPECT_TRUE(frame.prompts.empty());
		EXPECT_TRUE(frame.covers.empty());
	}
} // namespace
