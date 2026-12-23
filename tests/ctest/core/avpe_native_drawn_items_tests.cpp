#include "pcsx2/AVPE/NativeDrawnItems.h"
#include "pcsx2/AVPE/NativePromptGap.h"
#include "pcsx2/AVPE/NativePromptPlacement.h"

#include <gtest/gtest.h>

#include <cstring>
#include <map>

namespace
{
	using AVPE::NativeDrawnItems;
	using Placement = AVPE::NativePromptPlacement;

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

	template <typename T>
	void Write(const u32 address, const T value)
	{
		u8 bytes[sizeof(T)];
		std::memcpy(bytes, &value, sizeof(T));
		for (u32 index = 0; index < sizeof(T); index++)
			g_memory[address + index] = bytes[index];
	}

	constexpr u32 Window = 7;
	constexpr u32 Row = 0x01300000;
	constexpr u32 Other = 0x01310000;
	constexpr u32 Font = 0x01320000;
	constexpr u32 Glyphs = 0x01321000;
	constexpr u32 Letters = 0x01FF0050;

	// A 640 x 448 screen whose window centre is drawn at its own centre.
	void BuildScreen()
	{
		g_memory.clear();
		Write<s32>(Placement::ResolutionWidthAddress, 640);
		Write<s32>(Placement::ResolutionHeightAddress, 448);
		Write<u32>(Placement::CurrentWindowAddress, Window);
		const u32 window = Placement::WindowDataBase + Window * Placement::WindowDataStride;
		Write<float>(window + Placement::WindowCentreXOffset, 320.0f);
		Write<float>(window + Placement::WindowCentreYOffset, 224.0f);
		const u32 slot =
			Placement::ViewportDataBase + Window * Placement::ViewportDataStride + Placement::SlotDrawOriginOffset;
		Write<float>(slot, 320.0f + 1728.0f);
		Write<float>(slot + 4, 224.0f + 1824.0f);
		// Glyph 0: 16 x 24 pixels at (0, 0).
		Write<u32>(Font + NativeDrawnItems::FontGlyphsOffset, Glyphs);
		Write<u64>(Glyphs + 16, 0);
		Write<s16>(Glyphs + 16 + 4, 16 * 16);
		Write<s16>(Glyphs + 16 + 6, 24 * 16);
	}

	void WriteLetter(const u32 index, const float x, const float y)
	{
		const u32 letter = Letters + index * NativeDrawnItems::LetterStride;
		Write<u32>(letter, 0);
		Write<float>(letter + 4, x);
		Write<float>(letter + 8, y);
	}

	bool WriteFake(const u32 address, const void* const source, const u32 size)
	{
		const auto* const bytes = static_cast<const u8*>(source);
		for (u32 index = 0; index < size; index++)
			g_memory[address + index] = bytes[index];
		return true;
	}

	float LetterX(const u32 index)
	{
		float x = 0.0f;
		ReadFake(Letters + index * NativeDrawnItems::LetterStride + NativeDrawnItems::LetterXOffset, &x, sizeof(x));
		return x;
	}

	TEST(NativeDrawnItemsTest, LettersMakeRoomForAWiderKeyCapInsideTheirLine)
	{
		using AVPE::NativePromptGap;
		BuildScreen();
		// Two letters around a 20 pixel gap at the centre, and one on the next line.
		WriteLetter(0, 294.0f, 224.0f);
		WriteLetter(1, 330.0f, 224.0f);
		WriteLetter(2, 294.0f, 254.0f);
		const u32 end = Letters + 3 * NativeDrawnItems::LetterStride;
		AVPE::PromptFrame frame{640.0f, 448.0f, {}};
		frame.prompts.push_back({{AVPE::PromptKey::Kind::Confirm, 0}, Row, 311.0f, 226.0f, 329.0f, 246.0f});
		const NativePromptGap::Access access{ReadFake, WriteFake};
		NativePromptGap::MakeRoom({Font, 0, Letters, end}, frame, 40.0f, access);
		EXPECT_FLOAT_EQ(LetterX(0), 280.0f);
		EXPECT_FLOAT_EQ(LetterX(1), 344.0f);
		EXPECT_FLOAT_EQ(LetterX(2), 294.0f);

		// A cap beside its label moves nothing.
		BuildScreen();
		WriteLetter(0, 325.0f, 224.0f);
		NativePromptGap::MakeRoom({Font, 0, Letters, Letters + NativeDrawnItems::LetterStride}, frame, 40.0f, access);
		EXPECT_FLOAT_EQ(LetterX(0), 325.0f);
	}

	TEST(NativeDrawnItemsTest, ARowIsItsPictureItsLabelAndTheGapBetween)
	{
		BuildScreen();
		NativeDrawnItems items;
		WriteLetter(0, 220.0f, 224.0f);
		WriteLetter(1, 236.0f, 224.0f);
		items.ObservePicture(Row + NativeDrawnItems::PictureNodeOffset, Window, {180.0f, 220.0f, 200.0f, 240.0f});
		items.ObserveLabel(
			Row + NativeDrawnItems::LabelNodeOffset, {Font, 0, Letters, Letters + 2 * NativeDrawnItems::LetterStride}, ReadFake);
		items.FinishFrame(ReadFake);

		const u32 rows[] = {Row};
		EXPECT_EQ(items.ItemAt(rows, 185.0f / 640.0f, 230.0f / 448.0f), Row);
		EXPECT_EQ(items.ItemAt(rows, 210.0f / 640.0f, 230.0f / 448.0f), Row);
		EXPECT_EQ(items.ItemAt(rows, 250.0f / 640.0f, 245.0f / 448.0f), Row);
		EXPECT_EQ(items.ItemAt(rows, 253.0f / 640.0f, 230.0f / 448.0f), 0u);
	}

	TEST(NativeDrawnItemsTest, ALabelInTheWorldIsProjectedByItsWindow)
	{
		constexpr u32 Place = 0x01330000;
		BuildScreen();
		// x' = 400 x + 320 w, y' = 300 y + 224 w, w' = z.
		const float projection[16] = {400, 0, 0, 0, 0, 300, 0, 0, 320, 224, 1, 1, 0, 0, 0, 0};
		const u32 window = Placement::WindowDataBase + Window * Placement::WindowDataStride;
		for (u32 index = 0; index < 16; index++)
			Write<float>(window + Placement::WindowProjectionOffset + index * 4, projection[index]);
		Write<float>(Place, 1.0f);
		Write<float>(Place + 4, -1.0f);
		Write<float>(Place + 8, 4.0f);
		WriteLetter(0, 10.0f, 0.0f);
		NativeDrawnItems items;
		items.ObserveLabel(Row + NativeDrawnItems::LabelNodeOffset,
			{Font, Place, Letters, Letters + NativeDrawnItems::LetterStride}, ReadFake);
		items.FinishFrame(ReadFake);

		// The place is at (420, 149), the letter 16 x 24 and 10 pixels to its right.
		const u32 rows[] = {Row};
		EXPECT_EQ(items.ItemAt(rows, 431.0f / 640.0f, 150.0f / 448.0f), Row);
		EXPECT_EQ(items.ItemAt(rows, 429.0f / 640.0f, 150.0f / 448.0f), 0u);
		EXPECT_EQ(items.ItemAt(rows, 445.0f / 640.0f, 172.0f / 448.0f), Row);
	}

	TEST(NativeDrawnItemsTest, TheSmallestOfTheAskedItemsWins)
	{
		BuildScreen();
		NativeDrawnItems items;
		items.ObservePicture(Other + NativeDrawnItems::PictureNodeOffset, Window, {0.0f, 0.0f, 640.0f, 448.0f});
		items.ObservePicture(Row + NativeDrawnItems::PictureNodeOffset, Window, {100.0f, 100.0f, 200.0f, 200.0f});
		items.FinishFrame(ReadFake);

		const u32 both[] = {Other, Row};
		const u32 panel[] = {Other};
		EXPECT_EQ(items.ItemAt(both, 150.0f / 640.0f, 150.0f / 448.0f), Row);
		EXPECT_EQ(items.ItemAt(both, 300.0f / 640.0f, 150.0f / 448.0f), Other);
		EXPECT_EQ(items.ItemAt(panel, 150.0f / 640.0f, 150.0f / 448.0f), Other);
	}

	TEST(NativeDrawnItemsTest, AFinishedFrameReplacesTheLastOne)
	{
		BuildScreen();
		NativeDrawnItems items;
		items.ObservePicture(Row + NativeDrawnItems::PictureNodeOffset, Window, {100.0f, 100.0f, 200.0f, 200.0f});
		items.FinishFrame(ReadFake);
		items.FinishFrame(ReadFake);

		const u32 rows[] = {Row};
		EXPECT_EQ(items.ItemAt(rows, 150.0f / 640.0f, 150.0f / 448.0f), 0u);
	}
} // namespace
