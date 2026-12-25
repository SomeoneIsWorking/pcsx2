#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeTbdText.h"
#include "AVPE/TextKeys.h"

#include <gtest/gtest.h>

#include <bit>
#include <cstring>
#include <map>
#include <string>

namespace
{
	using AVPE::NativeTbdText;
	using Controls = NativeTbdText::Controls;

	class NativeTbdTextTest : public testing::Test
	{
	protected:
		static constexpr u32 table = AVPE::Symbol::SymbolTable_639;
		static constexpr u32 buckets = 0x01000000;
		static constexpr u32 entries = 0x01100000;
		static constexpr u32 text = 0x015474B0;
		static constexpr u32 symbol = 0x9BD83674;
		std::map<u32, u8> memory;
		NativeTbdText::Access access;
		NativeTbdText texts;

		void SetUp() override
		{
			Word(NativeTbdText::SymbolTablePointer, table);
			Word(table, 0xFF);
			Word(table + 4, buckets);
			const u32 bucket = buckets + (symbol & 0xFF) * 12;
			for (u32 index = 0; index <= 0xFF; ++index)
			{
				Word(buckets + index * 12, 0);
				Word(buckets + index * 12 + 4, 0xFFFFFFFF);
				Word(buckets + index * 12 + 8, 0);
			}
			Word(bucket, entries);
			Word(bucket + 4, 1);
			Word(bucket + 8, 0x4B);
			Word(entries, 0x01200000);
			Word(entries + 4, 0x12345678);
			Word(entries + 8, 0);
			Word(entries + 12, text);
			Word(entries + 16, symbol);
			Word(entries + 20, 0);
			Text(text, std::string("Press START button") + '\0');
			access.read = [this](const u32 address, void* destination, const u32 size) {
				auto* bytes = static_cast<u8*>(destination);
				for (u32 index = 0; index < size; ++index)
				{
					const auto found = memory.find(address + index);
					if (found == memory.end())
						return false;
					bytes[index] = found->second;
				}
				return true;
			};
			access.write = [this](const u32 address, const void* source, const u32 size) {
				const auto* bytes = static_cast<const u8*>(source);
				for (u32 index = 0; index < size; ++index)
					memory[address + index] = bytes[index];
				return true;
			};
		}

		void Word(const u32 address, const u32 value)
		{
			for (u32 index = 0; index < 4; ++index)
				memory[address + index] = static_cast<u8>(value >> (index * 8));
		}

		void Text(const u32 address, const std::string& value)
		{
			for (u32 index = 0; index < value.size(); ++index)
				memory[address + index] = static_cast<u8>(value[index]);
		}

		void Publish(const u32 crc, const u32 address, const std::string_view value)
		{
			const u32 bucket = buckets + (crc & 0xFF) * 12;
			const u32 entry = entries + 0x1000;
			Word(bucket, entry);
			Word(bucket + 4, 0);
			Word(bucket + 8, 1);
			Word(entry, address);
			Word(entry + 4, crc);
			Word(entry + 8, 0);
			Text(address, std::string(value) + '\0');
		}

		std::string Read(const u32 address, const u32 size)
		{
			std::string value(size, '\0');
			for (u32 index = 0; index < size; ++index)
				value[index] = static_cast<char>(memory[address + index]);
			return value;
		}
	};

	TEST_F(NativeTbdTextTest, NamesTheConfirmKeyInTheTitlePrompt)
	{
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter"), access), 1u);
		EXPECT_EQ(Read(text, 19), std::string("Press Enter") + std::string(8, '\0'));
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter"), access), 0u);
	}

	TEST_F(NativeTbdTextTest, GivesEveryPs2TextItsPcWordingWhateverItsSymbol)
	{
		constexpr u32 other = 0x009F1E4C;
		for (const NativeTbdText::Wording& wording : NativeTbdText::Wordings)
		{
			Text(text, std::string("DEMO MODE") + '\0');
			Publish(0x12345600, other, wording.original);
			EXPECT_EQ(texts.Rewrite(Controls::Of("Enter"), access), 1u) << wording.original;
			const std::string held = Read(other, static_cast<u32>(wording.original.size()) + 1);
			const std::string shown = held.substr(0, held.find('\0'));
			for (const char* const console : {"PlayStation", "Xbox", "Pocketstation", "MEMORY CARD", "emory card", "console", "START", "\xac", "{"})
				EXPECT_EQ(shown.find(console), std::string::npos) << shown;
		}
	}

	TEST_F(NativeTbdTextTest, TheProgramsOwnTextsGetTheirWordingToo)
	{
		Text(text, std::string("DEMO MODE") + '\0');
		Text(AVPE::Symbol::CProfile_DescribeTarget_Slot1, std::string("Memory card (8MB) (for PlayStation\xae"
																	  "2)\nMEMORY CARD slot 1") +
															  '\0');
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter"), access), 1u);
		EXPECT_EQ(Read(AVPE::Symbol::CProfile_DescribeTarget_Slot1, 16), "Your saved games");
	}

	TEST_F(NativeTbdTextTest, AControllerKeepsTheTutorialsWords)
	{
		constexpr std::string_view tutorial = "Press \xad to cloak this predator.";
		Text(text, std::string(tutorial) + '\0');
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter", false), access), 0u);
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter"), access), 1u);
		EXPECT_EQ(Read(text, 16), "Press Q to cloak");
	}

	TEST_F(NativeTbdTextTest, AControllerIsToldOfItsOwnButton)
	{
		EXPECT_EQ(texts.Rewrite(Controls::Of("START", false), access), 1u);
		EXPECT_EQ(Read(text, 12), std::string("Press START") + '\0');
		Text(text, std::string("Press  \xac  to Skip Intro") + '\0');
		EXPECT_EQ(texts.Rewrite(Controls::Of("START", false), access), 1u);
		EXPECT_EQ(Read(text, 20), std::string("Press START to Skip") + '\0');
	}

	TEST_F(NativeTbdTextTest, TutorialsNameTheKeysThePlayerChose)
	{
		constexpr u32 other = 0x009F1E4C;
		// The longest names there are, one on every action in turn.
		for (size_t index = 0; index < AVPE::KeyBindings::Count; index++)
		{
			AVPE::KeyBindings keys;
			keys.Bind(static_cast<AVPE::GameKey>(index), AVPE::KeyBindings::Backspace);
			for (const NativeTbdText::Wording& wording : NativeTbdText::Wordings)
			{
				Text(text, std::string("DEMO MODE") + '\0');
				Publish(0x12345600, other, wording.original);
				EXPECT_EQ(texts.Rewrite(Controls::Of("Enter", true, keys), access), 1u) << wording.replacement;
			}
		}
		AVPE::KeyBindings keys;
		keys.Bind(AVPE::KeyBindings::For(AVPE::HudCommand::Special), 'T');
		keys.Bind(AVPE::GameKey::ScrollUp, 'I');
		Publish(0x12345600, other, "Press \xad to cloak this predator.");
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter", true, keys), access), 1u);
		EXPECT_EQ(Read(other, 17), std::string("Press T to cloak."));
		Publish(0x12345600, other, "Use the left analog stick to move the Gameplay Camera\n\nto the highlighted area. ");
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter", true, keys), access), 1u);
		EXPECT_EQ(Read(other, 21), std::string("Use I Left Down Right"));
	}

	TEST_F(NativeTbdTextTest, TheKeysInATextAreKnown)
	{
		constexpr u32 other = 0x009F1E4C;
		AVPE::KeyBindings keys;
		keys.Bind(AVPE::KeyBindings::For(AVPE::HudCommand::Special), 'T');
		const Controls keyboard = Controls::Of("Enter", true, keys);
		const auto named = [&](const std::string_view original, const Controls& controls) {
			Publish(0x12345600, other, original);
			memory[other + 255] = 0;
			for (u32 index = 0; index < 256; index++)
				memory.try_emplace(other + index, 0);
			texts.ObserveTexts(controls, access);
			const NativeTbdText::Words words = texts.KeysIn(other, access);
			std::string found;
			for (const NativeTbdText::KeyName& key : words.keys)
				found += words.text.substr(key.first, key.size) + '|';
			return found;
		};
		EXPECT_EQ(named("Press \xad to cloak this predator.", keyboard), "T|");
		EXPECT_EQ(named("Press \xad to cloak this predator.", Controls::Of("Menu", false)), "");
		EXPECT_EQ(named("While \xb0 is pressed, press any directional button.", keyboard), "Ctrl|1|2|3|4|");
		EXPECT_EQ(named("Exit the Shrine menu by pressing \xad.", keyboard), "Esc|");
		EXPECT_EQ(named("Another text.", keyboard), "");
	}

	TEST_F(NativeTbdTextTest, LeavesOtherTextAndABrokenTableAlone)
	{
		Text(text, std::string("Press START") + '\0');
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter"), access), 0u);
		EXPECT_EQ(Read(text, 12), std::string("Press START") + '\0');
		Word(buckets + (symbol & 0xFF) * 12 + 8, 1);
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter"), access), std::nullopt);
		Word(NativeTbdText::SymbolTablePointer, 0);
		EXPECT_EQ(texts.Rewrite(Controls::Of("Enter"), access), std::nullopt);
	}

	TEST_F(NativeTbdTextTest, NeverGrowsTheStringOrWritesWithoutALabel)
	{
		EXPECT_EQ(texts.Rewrite(Controls::Of(""), access), 0u);
		EXPECT_EQ(texts.Rewrite(Controls::Of("Very Long Key"), access), 0u);
		EXPECT_EQ(Read(text, 18), "Press START button");
	}

	TEST_F(NativeTbdTextTest, TheWordsFollowTheDeviceInHand)
	{
		constexpr u32 other = 0x009F1E4C;
		constexpr u32 copy = 0x01300000;
		const Controls keyboard = Controls::Of("Enter");
		const Controls pad = Controls::Of("Menu", false);
		const std::string cloak = "Press \xad to cloak this predator.";
		Publish(0x12345600, other, cloak);
		EXPECT_EQ(texts.Rewrite(keyboard, access), 2u);
		Text(copy, Read(other, 34) + std::string(256, '\0'));
		EXPECT_FALSE(texts.InPlaceOf(copy, access).has_value());

		EXPECT_TRUE(texts.Follow(pad, access));
		EXPECT_FALSE(texts.Follow(pad, access));
		EXPECT_EQ(Read(other, static_cast<u32>(cloak.size()) + 1), cloak + '\0');
		EXPECT_EQ(Read(text, 11), std::string("Press Menu") + '\0');
		EXPECT_EQ(texts.InPlaceOf(copy, access), other);

		EXPECT_TRUE(texts.Follow(keyboard, access));
		EXPECT_FALSE(texts.InPlaceOf(copy, access).has_value());
		Text(copy, cloak + '\0');
		EXPECT_EQ(texts.InPlaceOf(copy, access), other);

		// Its file is gone, and something else is there.
		Text(other, std::string("Another text altogether, and long.") + '\0');
		EXPECT_FALSE(texts.InPlaceOf(copy, access).has_value());
		EXPECT_TRUE(texts.Follow(pad, access));
		EXPECT_EQ(Read(other, 12), "Another text");
	}

	TEST_F(NativeTbdTextTest, NoTwoTextsOfTheControlsAreAlike)
	{
		std::map<std::string_view, std::string_view> said;
		for (const NativeTbdText::Wording& wording : NativeTbdText::Wordings)
		{
			if (wording.keyboard_only)
				EXPECT_TRUE(said.emplace(wording.replacement, wording.original).second) << wording.replacement;
		}
	}

	TEST_F(NativeTbdTextTest, TheTutorialsTextsStandUnderEachOther)
	{
		constexpr u32 manager = 0x01400000;
		constexpr u32 list = 0x01400100;
		constexpr u32 first = 0x01400200;
		constexpr u32 second = 0x01400300;
		Word(AVPE::Symbol::pThe__21GScrollingTextManager, manager);
		Word(manager + 0x34, list);
		Word(manager + 0x38, 2);
		Word(manager + 0x48, std::bit_cast<u32>(100.0f));
		Word(manager + 0x54, std::bit_cast<u32>(10.0f));
		Word(list, first);
		Word(list + 4, second);
		Word(first + 0x7C, 0x01401000);
		Word(second + 0x7C, 0x01402000);
		Text(0x01401000, "one\n\ntwo" + std::string(256, '\0'));
		Text(0x01402000, "three" + std::string(256, '\0'));
		NativeTbdText::AlignTutorialTexts(access);
		const auto place = [this](const u32 entry) {
			float value = 0.0f;
			access.read(entry + 0x70, &value, sizeof(value));
			return value;
		};
		EXPECT_FLOAT_EQ(place(first), 100.0f);
		EXPECT_FLOAT_EQ(place(second), 130.0f);
	}

	TEST_F(NativeTbdTextTest, AShorterTextKeepsTheMiddle)
	{
		constexpr u32 font = 0x01500000;
		constexpr u32 glyphs = 0x01501000;
		Word(font + 4, 5);
		Word(font + 8, 1);
		Word(font + 0x20, glyphs);
		for (u32 letter = 0; letter < 0x100; letter++)
			memory[font + 0x24 + letter] = 0;
		Word(glyphs + 0x14, 9 * 16);
		Text(text + 19, std::string(256, '\0'));
		const Controls keyboard = Controls::Of("Enter");
		texts.Follow(keyboard, access);
		texts.Rewrite(keyboard, access);
		texts.Follow(Controls::Of("START", false), access);
		// Without " button", a space and six letters of ten, but with room for the cap.
		EXPECT_FLOAT_EQ(texts.CentreShift(text, font, access), 32.5f - AVPE::TextKeys::Padding);
		EXPECT_FLOAT_EQ(texts.CentreShift(font, font, access), 0.0f);
	}
} // namespace
