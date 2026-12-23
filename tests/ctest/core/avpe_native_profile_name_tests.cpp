#include "AVPE/NativeProfileName.h"

#include <gtest/gtest.h>

#include <cstring>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace
{
	using AVPE::NativeProfileName;

	class NativeProfileNameTest : public testing::Test
	{
	protected:
		static constexpr u32 Menu = 0x01000000;

		std::map<u32, u32> words;
		NativeProfileName name;
		NativeProfileName::Guest guest;

		void SetUp() override
		{
			guest.read.word = [this](const u32 address, u32* value) { *value = words[address]; return true; };
			guest.read.is_object = [](const u32 address) { return address == Menu; };
			guest.read.is_address = [](const u32 address) { return address != 0; };
			guest.write = [this](const u32 address, const u32 value) { words[address] = value; return true; };
			Open("Extinction 2");
		}

		void Open(const std::string& made_up)
		{
			words[NativeProfileName::MenuInstance] = Menu;
			for (size_t offset = 0; offset <= made_up.size(); offset += 4)
			{
				u32 word = 0;
				std::memcpy(&word, made_up.c_str() + offset, std::min<size_t>(4, made_up.size() - offset));
				words[NativeProfileName::NameAddress + static_cast<u32>(offset)] = word;
			}
			name.Step(guest, true);
		}

		void Type(const std::string& letters)
		{
			for (const char letter : letters)
				EXPECT_TRUE(name.Type(letter));
			name.Step(guest, true);
		}

		std::string Kept() const
		{
			std::string text;
			for (u32 address = NativeProfileName::NameAddress;; address += 4)
			{
				char bytes[4];
				std::memcpy(bytes, &words.at(address), 4);
				for (const char byte : bytes)
				{
					if (byte == 0)
						return text;
					text.push_back(byte);
				}
			}
		}
	};

	TEST_F(NativeProfileNameTest, TheFirstLetterReplacesTheMadeUpName)
	{
		EXPECT_EQ(name.Wanted().first, "Extinction 2_");
		Type("Rip");
		EXPECT_EQ(name.Wanted().first, "Rip_");
		EXPECT_EQ(Kept(), "Rip");
		Type("ley ");
		EXPECT_EQ(name.Wanted().first, "Ripley _");
		EXPECT_EQ(Kept(), "Ripley");
	}

	TEST_F(NativeProfileNameTest, TheMenuSetsAndRedrawsItsText)
	{
		Type("Rip");
		const auto [text, menu] = name.Wanted();
		const auto calls = name.ShowCalls(text, menu);
		ASSERT_EQ(calls.size(), 2u);
		EXPECT_EQ(calls[0].function, NativeProfileName::SetTextFunction);
		EXPECT_EQ(calls[0].arguments[0], Menu);
		EXPECT_STREQ(reinterpret_cast<const char*>(calls[0].buffer.data()), "Rip_");
		EXPECT_EQ(calls[1].function, NativeProfileName::RedrawFunction);
		EXPECT_TRUE(name.ShowCalls(text, 0).empty());
	}

	TEST_F(NativeProfileNameTest, AnEmptyNameKeepsTheMadeUpOne)
	{
		Type("R\b\b");
		EXPECT_EQ(name.Wanted().first, "_");
		EXPECT_EQ(Kept(), "Extinction 2");
	}

	TEST_F(NativeProfileNameTest, WhatTheGameCannotPrintIsDropped)
	{
		Type(" 100%s\n");
		EXPECT_EQ(Kept(), "100s");
		Type("abcdefghijklmnopqrstuvwxyz");
		EXPECT_EQ(Kept().size(), NativeProfileName::MaxLength);
	}

	TEST_F(NativeProfileNameTest, LettersBelongToTheScreenOnly)
	{
		Type("Rip");
		words[NativeProfileName::MenuInstance] = 0;
		name.Step(guest, true);
		EXPECT_FALSE(name.Type('x'));
		Open("Extinction 3");
		EXPECT_EQ(Kept(), "Extinction 3");
		EXPECT_EQ(name.Wanted().first, "Extinction 3_");
	}
} // namespace
