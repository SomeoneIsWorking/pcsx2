#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeTbdText.h"

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>

namespace
{
	using AVPE::NativeTbdText;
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
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access), 1u);
		EXPECT_EQ(Read(text, 19), std::string("Press Enter") + std::string(8, '\0'));
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access), 0u);
	}

	TEST_F(NativeTbdTextTest, GivesEveryPs2TextItsPcWordingWhateverItsSymbol)
	{
		constexpr u32 other = 0x009F1E4C;
		for (const NativeTbdText::Wording& wording : NativeTbdText::Wordings)
		{
			Text(text, std::string("DEMO MODE") + '\0');
			Publish(0x12345600, other, wording.original);
			EXPECT_EQ(NativeTbdText::Rewrite("Enter", access), 1u) << wording.original;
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
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access), 1u);
		EXPECT_EQ(Read(AVPE::Symbol::CProfile_DescribeTarget_Slot1, 16), "Your saved games");
	}

	TEST_F(NativeTbdTextTest, AControllerKeepsTheTutorialsWords)
	{
		constexpr std::string_view tutorial = "Press \xad to cloak this predator.";
		Text(text, std::string(tutorial) + '\0');
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access, false), 0u);
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access), 1u);
		EXPECT_EQ(Read(text, 16), "Press Q to cloak");
	}

	TEST_F(NativeTbdTextTest, AControllerIsToldOfItsOwnButton)
	{
		EXPECT_EQ(NativeTbdText::Rewrite(NativeTbdText::ControllerConfirm, access, false), 1u);
		EXPECT_EQ(Read(text, 12), std::string("Press START") + '\0');
		Text(text, std::string("Press  \xac  to Skip Intro") + '\0');
		EXPECT_EQ(NativeTbdText::Rewrite(NativeTbdText::ControllerConfirm, access, false), 1u);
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
				EXPECT_EQ(NativeTbdText::Rewrite("Enter", access, true, keys), 1u) << wording.replacement;
			}
		}
		AVPE::KeyBindings keys;
		keys.Bind(AVPE::KeyBindings::For(AVPE::HudCommand::Special), 'T');
		keys.Bind(AVPE::GameKey::ScrollUp, 'I');
		Publish(0x12345600, other, "Press \xad to cloak this predator.");
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access, true, keys), 1u);
		EXPECT_EQ(Read(other, 17), std::string("Press T to cloak."));
		Publish(0x12345600, other, "Use the left analog stick to move the Gameplay Camera\n\nto the highlighted area. ");
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access, true, keys), 1u);
		EXPECT_EQ(Read(other, 21), std::string("Use I Left Down Right"));
	}

	TEST_F(NativeTbdTextTest, LeavesOtherTextAndABrokenTableAlone)
	{
		Text(text, std::string("Press START") + '\0');
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access), 0u);
		EXPECT_EQ(Read(text, 12), std::string("Press START") + '\0');
		Word(buckets + (symbol & 0xFF) * 12 + 8, 1);
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access), std::nullopt);
		Word(NativeTbdText::SymbolTablePointer, 0);
		EXPECT_EQ(NativeTbdText::Rewrite("Enter", access), std::nullopt);
	}

	TEST_F(NativeTbdTextTest, NeverGrowsTheStringOrWritesWithoutALabel)
	{
		EXPECT_EQ(NativeTbdText::Rewrite("", access), 0u);
		EXPECT_EQ(NativeTbdText::Rewrite("Very Long Key", access), 0u);
		EXPECT_EQ(Read(text, 18), "Press START button");
	}
} // namespace
