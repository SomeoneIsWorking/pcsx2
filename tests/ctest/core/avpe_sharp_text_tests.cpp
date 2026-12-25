// The game's text and panels, taken from what the guest draws. Fork-local.

#include "AVPE/MenuPanels.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/SharpText.h"
#include "AVPE/TextKeys.h"

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <map>
#include <optional>
#include <string_view>

namespace
{
	using AVPE::MenuPanels;
	using AVPE::NativePromptPlacement;
	using AVPE::SharpText;

	struct Memory
	{
		std::map<u32, u8> bytes;

		template <typename T>
		void Put(const u32 address, const T value)
		{
			std::array<u8, sizeof(T)> raw{};
			std::memcpy(raw.data(), &value, sizeof(T));
			for (u32 index = 0; index < sizeof(T); index++)
				bytes[address + index] = raw[index];
		}

		template <typename T>
		T Get(const u32 address)
		{
			T value{};
			Guest().read(address, &value, sizeof(T));
			return value;
		}

		SharpText::Guest Guest()
		{
			return {
				.read = [this](const u32 address, void* const destination, const u32 size) {
					for (u32 index = 0; index < size; index++)
						static_cast<u8*>(destination)[index] = bytes[address + index];
					return true; },
				.write = [this](const u32 address, const void* const source, const u32 size) {
					for (u32 index = 0; index < size; index++)
						bytes[address + index] = static_cast<const u8*>(source)[index];
					return true; },
			};
		}
	};

	constexpr u32 Window = 7;
	constexpr u32 Slot = NativePromptPlacement::ViewportDataBase + Window * NativePromptPlacement::ViewportDataStride;
	constexpr u32 Data = NativePromptPlacement::WindowDataBase + Window * NativePromptPlacement::WindowDataStride;

	// A window over the whole frame whose units are pixels.
	void PutWindow(Memory& memory)
	{
		memory.Put<u32>(NativePromptPlacement::CurrentWindowAddress, Window);
		memory.Put(Slot + 0x40, std::array<float, 2>{320.0f, 224.0f});
		memory.Put(Slot + 0x50, std::array<float, 2>{2048.0f, 2048.0f});
		memory.Put(Data + NativePromptPlacement::WindowCentreXOffset, std::array<float, 4>{320.0f, 320.0f, 224.0f, 224.0f});
		memory.Put(Data + NativePromptPlacement::WindowProjectionOffset, std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
		memory.Put(NativePromptPlacement::ViewportDataBase + NativePromptPlacement::ScissorWindow * NativePromptPlacement::ViewportDataStride + Window * 8,
			std::array<u16, 4>{0, 639, 0, 447});
	}

	constexpr u32 Packet = 0x100000;
	constexpr u32 Element = 0x200000;
	constexpr u32 Key = 0x201000;
	constexpr u32 Font = 0x202000;

	void PutButtons(Memory& memory, const u8 first)
	{
		for (u32 index = 0; index < AVPE::PadButtons::Count; index++)
			memory.Put<u8>(Font + 0x24 + AVPE::PadButtons::FirstLetter + index, first == 0xFF ? 0xFF : static_cast<u8>(first + index));
	}

	// One letter of 8 by 8 texels, whose sheet is 16 by 16.
	void PutLetter(Memory& memory)
	{
		constexpr u32 Texture = 0x300000;
		constexpr u32 Picture = 0x300100;
		memory.Put(Texture + 4, Picture);
		memory.Put(Picture, std::array<u32, 4>{0, 0x310000, 0x320000, (2u << 3) | 3u});
		// The 9th colour of the palette is kept where the 17th would be.
		memory.Put<u8>(0x310000 + 16 + 2, 8);
		memory.Put<u32>(0x320000 + 16 * 4, 0x80ABCDEF);
		memory.Put(Key + 0x0C, Texture);
		memory.Put(Packet + 0x10, Window);
		PutButtons(memory, 0xFF);
		memory.Put(Packet + 0x2C, std::array<float, 4>{0.0f, 0.0f, -1.0f, 1.0f});
		memory.Put(Packet + 0x3C, std::array<float, 4>{100.0f, 50.0f, 0.0f, 1.0f});
		memory.Put(Packet + 0x4C, std::array<float, 4>{127.0f, 63.5f, 0.0f, 127.0f});
		memory.Put(Packet + 0x60, std::array<s16, 8>{16, 32, 144, 160, 24, 25, 152, 152});
	}

	TEST(SharpTextTest, TheLettersOfATextAreTaken)
	{
		Memory memory;
		PutWindow(memory);
		PutLetter(memory);
		std::optional<SharpText::Frame> frame;
		SharpText text([&](SharpText::Frame made) { frame = std::move(made); });
		text.BeginText(Element, Element + 0x18, Font, memory.Guest());
		text.TakeLetters(Packet, Packet + 0x70, Element, Key, memory.Guest());
		EXPECT_EQ(memory.Get<u64>(Packet + 0x60), 0u);
		text.EndFrame(memory.Guest(), 1.0f);
		ASSERT_TRUE(frame.has_value());
		ASSERT_EQ(frame->letters.size(), 1u);
		const SharpText::Letter& letter = frame->letters.front();
		EXPECT_FLOAT_EQ(letter.left, 101.0f);
		EXPECT_FLOAT_EQ(letter.top, 52.0f);
		EXPECT_EQ(letter.box, (SharpText::Box{1, 1, 9, 9}));
		EXPECT_EQ(letter.colour, (std::array<float, 4>{1.0f, 0.5f, 0.0f, 1.0f}));
		ASSERT_EQ(letter.sheet->size, 16);
		EXPECT_EQ(letter.sheet->texels[16 + 2], 0x80ABCDEFu);
	}

	TEST(SharpTextTest, AButtonsPictureIsKnown)
	{
		Memory memory;
		PutWindow(memory);
		PutLetter(memory);
		memory.Put<u16>(Element, 73);
		std::optional<SharpText::Frame> frame;
		SharpText text([&](SharpText::Frame made) { frame = std::move(made); });
		const auto button = [&] {
			text.BeginText(Element, Element + 0x18, Font, memory.Guest());
			text.TakeLetters(Packet, Packet + 0x70, Element, Key, memory.Guest());
			text.EndFrame(memory.Guest(), 1.0f);
			return frame->letters.at(0).button;
		};
		EXPECT_FALSE(button().has_value());
		PutLetter(memory);
		PutButtons(memory, 70);
		EXPECT_EQ(button(), AVPE::PadButton::Cross);
	}

	TEST(SharpTextTest, AButtonStandsInTheMiddleOfItsLine)
	{
		Memory memory;
		PutWindow(memory);
		std::optional<SharpText::Frame> frame;
		SharpText text([&](SharpText::Frame made) { frame = std::move(made); });
		const auto take = [&](const u16 glyph, const float down, const s16 height) {
			PutLetter(memory);
			PutButtons(memory, 70);
			memory.Put<u16>(Element, glyph);
			memory.Put(Packet + 0x40, down);
			memory.Put<s16>(Packet + 0x60 + 14, static_cast<s16>(25 + (height - 1) * 16 + 15));
			text.BeginText(Element, Element + 0x18, Font, memory.Guest());
			text.TakeLetters(Packet, Packet + 0x70, Element, Key, memory.Guest());
		};
		take(3, 50.0f, 8);
		take(73, 55.0f, 4);
		// A line further down.
		take(3, 70.0f, 8);
		text.EndFrame(memory.Guest(), 1.0f);
		ASSERT_EQ(frame->letters.size(), 3u);
		// Only the first of the letter's 8 rows has ink.
		EXPECT_FLOAT_EQ(frame->letters[1].top, frame->letters[0].top + 0.5f - 2.0f);
	}

	TEST(SharpTextTest, AKeysLettersMakeOneCap)
	{
		Memory memory;
		PutWindow(memory);
		std::optional<SharpText::Frame> frame;
		SharpText text([&](SharpText::Frame made) { frame = std::move(made); });
		PutLetter(memory);
		text.BeginText(Element, Element + 3 * 0x18, Font, memory.Guest(), {{"Up", Element + 0x18, Element + 3 * 0x18}});
		for (u32 index = 0; index < 3; index++)
		{
			PutLetter(memory);
			// The last one is lower.
			memory.Put(Packet + 0x3C, std::array<float, 2>{100.0f + 10.0f * static_cast<float>(index), index == 2 ? 53.0f : 50.0f});
			text.TakeLetters(Packet, Packet + 0x70, Element + index * 0x18, Key, memory.Guest());
		}
		text.EndFrame(memory.Guest(), 1.0f);
		ASSERT_EQ(frame->letters.size(), 1u);
		ASSERT_EQ(frame->caps.size(), 1u);
		const SharpText::KeyCap& cap = frame->caps.front();
		EXPECT_EQ(cap.label, "Up");
		EXPECT_FLOAT_EQ(cap.left, 111.0f);
		EXPECT_FLOAT_EQ(cap.right, 129.0f);
		EXPECT_FLOAT_EQ(cap.middle, 52.5f);
		EXPECT_FLOAT_EQ(cap.alpha, 1.0f);
	}

	TEST(TextKeysTest, TheRestOfTheLineMakesRoom)
	{
		constexpr std::string_view Words = "a Up b\nc";
		constexpr std::string_view Drawn = "aUpbc";
		Memory memory;
		for (u32 character = 0; character < 256; character++)
			memory.Put<u8>(Font + 0x24 + character, static_cast<u8>(character));
		const auto lay_out = [&] {
			for (u32 index = 0; index < Drawn.size(); index++)
			{
				memory.Put<u16>(Element + index * 0x18, static_cast<u8>(Drawn[index]));
				memory.Put(Element + index * 0x18 + 4, 10.0f);
			}
		};
		const u32 end = Element + static_cast<u32>(Drawn.size()) * 0x18;
		lay_out();
		const auto keys = AVPE::TextKeys::Place(Words, {{2, 2}}, Element, end, Font, memory.Guest());
		ASSERT_EQ(keys.size(), 1u);
		EXPECT_EQ(keys[0].label, "Up");
		EXPECT_EQ(keys[0].first, Element + 0x18);
		EXPECT_EQ(keys[0].end, Element + 3 * 0x18);
		constexpr float Padding = AVPE::TextKeys::Padding;
		const std::array<float, 5> places{10.0f, 10.0f + Padding, 10.0f + Padding, 10.0f + 2.0f * Padding, 10.0f};
		for (u32 index = 0; index < places.size(); index++)
			EXPECT_FLOAT_EQ(memory.Get<float>(Element + index * 0x18 + 4), places[index]) << index;
		// Letters of something else.
		lay_out();
		EXPECT_TRUE(AVPE::TextKeys::Place("x Up", {{2, 2}}, Element, end, Font, memory.Guest()).empty());
		EXPECT_FLOAT_EQ(memory.Get<float>(Element + 0x18 + 4), 10.0f);
	}

	TEST(SharpTextTest, OtherSpritesStayTheGames)
	{
		Memory memory;
		PutWindow(memory);
		PutLetter(memory);
		std::optional<SharpText::Frame> frame;
		SharpText text([&](SharpText::Frame made) { frame = std::move(made); });
		text.BeginText(Element + 0x18, Element + 0x30, Font, memory.Guest());
		text.TakeLetters(Packet, Packet + 0x70, Element, Key, memory.Guest());
		EXPECT_NE(memory.Get<u64>(Packet + 0x60), 0u);
		text.EndFrame(memory.Guest(), 1.0f);
		EXPECT_TRUE(frame->letters.empty());
	}

	constexpr u32 SubMesh = 0x400000;
	constexpr u32 Stack = 0x500000;
	constexpr u32 Material = 0x420000;

	// A square of 20 units at (30, 40).
	void PutPanel(Memory& memory, const u32 name)
	{
		memory.Put<u32>(SubMesh + 4, 0x410000);
		memory.Put<u32>(0x410000, 0);
		memory.Put<u32>(0x410004, Material);
		memory.Put(Material, name);
		memory.Put(Material + 0x24, std::array<float, 3>{0.5f, 0.25f, 0.0f});
		memory.Put<s16>(SubMesh + 8, 1);
		memory.Put<u32>(SubMesh + 0x10, 0x430000);
		memory.Put<u32>(0x430000, 0x440000);
		memory.Put(0x440000, std::array<u16, 4>{4, 0, 0x10, 0});
		memory.Put(0x440008, std::array<float, 3>{20.0f, 20.0f, 1.0f});
		const std::array<std::array<s16, 8>, 4> strip{{{0, 0, 0, 0}, {32767, 0, 0, 0}, {0, 32767, 0, 1}, {32767, 32767, 0, 1}}};
		memory.Put(0x440000 + 4 + 0x10 + 0x10, strip);
		memory.Put(Stack + 0x160, std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 30, 40, 0, 1});
	}

	TEST(MenuPanelsTest, AGroundStaysAndIsDarker)
	{
		Memory memory;
		PutWindow(memory);
		PutPanel(memory, 0x195241D4);
		MenuPanels::Frame frame;
		MenuPanels panels([&](MenuPanels::Frame made) { frame = std::move(made); });
		panels.Take(SubMesh, 0.0f, Stack, memory.Guest());
		EXPECT_EQ(memory.Get<float>(Stack + 0x160), 1.0f);
		EXPECT_LT(memory.Get<float>(Material + 0x24), 0.25f);
		// The game draws what is chosen twice.
		panels.Take(SubMesh, 0.0f, Stack, memory.Guest());
		panels.EndFrame(memory.Guest());
		ASSERT_EQ(frame.size(), 1u);
		EXPECT_TRUE(frame[0].chosen);
		EXPECT_EQ(frame[0].kind, MenuPanels::Kind::Ground);
		EXPECT_FLOAT_EQ(frame[0].place.x, 30.0f);
		EXPECT_FLOAT_EQ(frame[0].place.y, 40.0f);
		EXPECT_FLOAT_EQ(frame[0].colour[0], 0.5f);
		ASSERT_EQ(frame[0].outline->shape.loops.size(), 1u);
	}

	TEST(MenuPanelsTest, ARimIsTakenOverAndOtherMeshesAreNot)
	{
		Memory memory;
		PutWindow(memory);
		PutPanel(memory, 0x00BB424C);
		MenuPanels::Frame frame;
		MenuPanels panels([&](MenuPanels::Frame made) { frame = std::move(made); });
		panels.Take(SubMesh, 0.0f, Stack, memory.Guest());
		EXPECT_EQ(memory.Get<float>(Stack + 0x160), 0.0f);
		EXPECT_EQ(memory.Get<float>(Material + 0x24), 0.5f);
		PutPanel(memory, 0xC25556F4);
		panels.Take(SubMesh, 0.0f, Stack, memory.Guest());
		EXPECT_EQ(memory.Get<float>(Stack + 0x160), 1.0f);
		panels.EndFrame(memory.Guest());
		ASSERT_EQ(frame.size(), 1u);
		EXPECT_EQ(frame[0].kind, MenuPanels::Kind::Rim);
	}

	// A slider's level is its mesh's animation frame.
	TEST(MenuPanelsTest, AMeshBetweenTwoFramesIsBlended)
	{
		Memory memory;
		PutWindow(memory);
		PutPanel(memory, 0x00BB424C);
		memory.Put<s16>(SubMesh + 8, 2);
		memory.Put<u32>(0x430004, 0x450000);
		memory.Put(0x450000, std::array<u16, 4>{4, 0, 0x10, 0});
		memory.Put(0x450008, std::array<float, 3>{40.0f, 20.0f, 1.0f});
		memory.Put(0x450000 + 4 + 0x10 + 0x10, memory.Get<std::array<std::array<s16, 8>, 4>>(0x440000 + 4 + 0x10 + 0x10));
		const auto width = [&](const float pose) {
			MenuPanels::Frame frame;
			MenuPanels panels([&](MenuPanels::Frame made) { frame = std::move(made); });
			memory.Put(Stack + 0x160, std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 30, 40, 0, 1});
			panels.Take(SubMesh, pose, Stack, memory.Guest());
			panels.EndFrame(memory.Guest());
			return frame.size() == 1 ? frame[0].outline->shape.Size().x : 0.0f;
		};
		EXPECT_FLOAT_EQ(width(0.0f), 20.0f);
		EXPECT_FLOAT_EQ(width(0.5f), 30.0f);
		EXPECT_FLOAT_EQ(width(1.0f), 40.0f);
		EXPECT_FLOAT_EQ(width(7.0f), 40.0f);
	}
} // namespace
