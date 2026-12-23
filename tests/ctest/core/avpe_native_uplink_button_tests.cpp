#include "pcsx2/AVPE/NativeUplinkButton.h"

#include "pcsx2/AVPE/GuestSymbols.h"
#include "pcsx2/AVPE/NativeStatPanel.h"
#include "pcsx2/AVPE/NativeUnitCommands.h"

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <vector>

namespace
{
	using AVPE::NativeDrawnItems;
	using AVPE::NativeStatPanel;
	using AVPE::NativeUnitCommands;

	std::map<u32, u32> g_words;

	bool ReadFake(const u32 address, void* const destination, const u32 size)
	{
		const auto found = g_words.find(address);
		if (found == g_words.end() || size != sizeof(u32))
			return false;
		std::memcpy(destination, &found->second, sizeof(u32));
		return true;
	}

	constexpr u32 Hud = 0x01000000;
	constexpr u32 Card = 0x01010000;
	constexpr u32 Credits = 0x01020000;
	constexpr u32 Pointer = 0x01030000;
	constexpr u32 Selection = 0x01040000;
	constexpr u32 Marks = 0x01050000;
	constexpr u32 Mark = 0x01060000;
	constexpr u32 Unit = 0x01070000;

	const std::vector<NativeDrawnItems::Part> Drawn{
		{Credits + NativeDrawnItems::PictureNodeOffset, {376.0f, 280.0f, 640.0f, 440.0f}},
		{Credits + NativeDrawnItems::LabelNodeOffset, {384.0f, 420.0f, 410.0f, 432.0f}}};

	void SelectCommTech()
	{
		g_words = {
			{NativeUnitCommands::InGameMenuPointer, Hud},
			{Hud + NativeUnitCommands::CurrentMenuOffset, Card},
			{Card, NativeUnitCommands::CardVtable},
			{Card + 8, Credits},
			{Credits, AVPE::Symbol::__vt__16GInterfaceButton},
			{Credits + 0x10, 0},
			{NativeStatPanel::PointerInstance, Pointer},
			{Pointer + NativeStatPanel::SelectionOffset, Selection},
			{Selection, Marks},
			{Selection + 4, 1},
			{Marks, Mark},
			{Mark + NativeStatPanel::MarkObjectOffset, Unit},
			{Unit, AVPE::Symbol::__vt__15GMarineCommTech},
		};
	}

	size_t Buttons()
	{
		AVPE::PromptFrame frame{640.0f, 448.0f, {}, {}};
		AVPE::NativeUplinkButton::Add(Drawn, ReadFake, &frame);
		return frame.prompts.size();
	}

	TEST(NativeUplinkButtonTest, ACommTechHasItAboveTheCredits)
	{
		SelectCommTech();
		AVPE::PromptFrame frame{640.0f, 448.0f, {}, {}};
		AVPE::NativeUplinkButton::Add(Drawn, ReadFake, &frame);
		ASSERT_EQ(frame.prompts.size(), 1u);
		EXPECT_EQ(frame.prompts[0].key.kind, AVPE::PromptKey::Kind::Special);
		EXPECT_FLOAT_EQ(frame.prompts[0].bottom, 388.0f);
		EXPECT_FLOAT_EQ((frame.prompts[0].left + frame.prompts[0].right) * 0.5f, 408.0f);
	}

	TEST(NativeUplinkButtonTest, OnlyOneCommTechOpensTheUplink)
	{
		SelectCommTech();
		g_words[Unit] = AVPE::Symbol::__vt__15GMarineInfantry;
		EXPECT_EQ(Buttons(), 0u);
		SelectCommTech();
		g_words[Selection + 4] = 2;
		EXPECT_EQ(Buttons(), 0u);
		SelectCommTech();
		g_words[Card] = AVPE::Symbol::__vt__13GOrderingMenu;
		EXPECT_EQ(Buttons(), 0u);
	}
} // namespace
