// AVP:E's picture in a wide window. Fork-local.

#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/PresentedDisplay.h"

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <map>
#include <utility>

namespace
{
	using AVPE::NativePromptPlacement;
	using AVPE::NativeWideView;
	namespace Symbol = AVPE::Symbol;

	struct Memory
	{
		std::map<u32, u8> bytes;

		template <typename T>
		void Put(const u32 address, const T value)
		{
			u8 raw[sizeof(T)];
			std::memcpy(raw, &value, sizeof(T));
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

		NativeWideView::Guest Guest()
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

	constexpr u32 Slot1 = NativePromptPlacement::ViewportDataBase + NativePromptPlacement::ViewportDataStride;
	constexpr u32 Vertices = Symbol::WorkSpace + 0x2E6C;

	void PutShape(Memory& memory, const float left, const float right, const u32 window)
	{
		memory.Put<u32>(NativePromptPlacement::CurrentWindowAddress, window);
		memory.Put<u32>(Symbol::WorkSpace + 0x3FEC, 2);
		memory.Put(Vertices, left);
		memory.Put(Vertices + 0x38, right);
	}

	// Half as wide again as 4:3, so everything flat gets two thirds of its width.
	void Widen(NativeWideView& view, Memory& memory)
	{
		EXPECT_FLOAT_EQ(view.Present(2.0f), 2.0f);
		view.EndFrame(memory.Guest());
		ASSERT_NEAR(view.Narrowing(), 2.0f / 3.0f, 1e-6f);
	}

	TEST(NativeWideViewTest, KeepsTheGuestsShapeInANarrowWindowAndForFilms)
	{
		NativeWideView view;
		EXPECT_FLOAT_EQ(view.Present(1.0f), NativeWideView::GuestShape);
		view.SetFilm(true);
		EXPECT_FLOAT_EQ(view.Present(2.0f), NativeWideView::GuestShape);
		view.SetFilm(false);
		EXPECT_FLOAT_EQ(view.Present(2.0f), 2.0f);
	}

	TEST(NativeWideViewTest, WidensTheCameraAndNarrowsFlatWindows)
	{
		Memory memory;
		NativeWideView view;
		const u32 camera = NativePromptPlacement::WindowDataBase + 0x40;
		memory.Put(camera, 1.5f);
		memory.Put(camera + 5 * 4, 2.0f);
		memory.Put(camera + 11 * 4, 1.0f);
		memory.Put(Slot1 + 0x40, 320.0f);
		memory.Put(Slot1 + 0x50, 2048.0f);
		Widen(view, memory);
		EXPECT_FLOAT_EQ(memory.Get<float>(camera), 1.0f);
		// This frame's flat pictures were still drawn for the old shape.
		EXPECT_FLOAT_EQ(memory.Get<float>(Slot1 + 0x40), 320.0f);

		view.EndFrame(memory.Guest());
		EXPECT_NEAR(memory.Get<float>(Slot1 + 0x40), 640.0f / 3.0f, 1e-3f);
		EXPECT_FLOAT_EQ(memory.Get<float>(Slot1 + 0x50), 2048.0f);
		EXPECT_FLOAT_EQ(memory.Get<float>(camera), 1.0f);

		view.Present(NativeWideView::GuestShape);
		view.EndFrame(memory.Guest());
		EXPECT_FLOAT_EQ(memory.Get<float>(camera), 1.5f);
	}

	TEST(NativeWideViewTest, NarrowsLettersWithinTheirWindow)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		constexpr u32 packet = 0x00500000;
		memory.Put<u32>(packet + 0x10, 1);
		memory.Put(packet + 0x2C, 200.0f);
		memory.Put(packet + 0x3C, 30.0f);
		memory.Put<s16>(packet + 0x60, 3);
		memory.Put<s16>(packet + 0x64, 96);
		memory.Put<s16>(packet + 0x66, 160);
		view.NarrowSprites(packet, packet + 0x70, memory.Guest());
		EXPECT_NEAR(memory.Get<float>(packet + 0x2C), 400.0f / 3.0f, 1e-3f);
		EXPECT_NEAR(memory.Get<float>(packet + 0x3C), 20.0f, 1e-3f);
		EXPECT_EQ(memory.Get<s16>(packet + 0x60), 2);
		EXPECT_EQ(memory.Get<s16>(packet + 0x64), 64);
		EXPECT_EQ(memory.Get<s16>(packet + 0x66), 160);
	}

	TEST(NativeWideViewTest, LeavesARingAtItsPlaceInTheWorld)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		constexpr u32 packet = 0x00500000;
		memory.Put<u32>(packet + 0x10, 0);
		memory.Put(packet + 0x34, -1.0f);
		memory.Put(packet + 0x38, 1.0f);
		memory.Put(packet + 0x3C, 261.0f);
		memory.Put<s16>(packet + 0x64, 96);
		view.NarrowSprites(packet, packet + 0x70, memory.Guest());
		EXPECT_FLOAT_EQ(memory.Get<float>(packet + 0x3C), 261.0f);
		EXPECT_EQ(memory.Get<s16>(packet + 0x64), 64);
	}

	// Where a shape's corner at this pixel lands, across and down.
	std::pair<float, float> Placed(Memory& memory, const float x, const float y)
	{
		const u32 matrix = Symbol::gSFXState + 0x40;
		const u32 ahead = NativePromptPlacement::WindowDataBase + 6 * NativePromptPlacement::WindowDataStride;
		const float depth = memory.Get<float>(matrix + 14 * 4);
		const float view_x = x * memory.Get<float>(matrix) + memory.Get<float>(matrix + 12 * 4);
		const float view_y = y * memory.Get<float>(matrix + 5 * 4) + memory.Get<float>(matrix + 13 * 4);
		return {320.0f + view_x * memory.Get<float>(ahead + 0xC0) / depth * 320.0f,
			224.0f + view_y * memory.Get<float>(ahead + 0xC0 + 5 * 4) / depth * 224.0f};
	}

	TEST(NativeWideViewTest, PlacesShapesInAMission)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		const u32 ahead = NativePromptPlacement::WindowDataBase + 6 * NativePromptPlacement::WindowDataStride;
		memory.Put(ahead + 0xC0, 2.6f);
		memory.Put(ahead + 0xC0 + 5 * 4, 5.2f);
		memory.Put(ahead + 0xC0 + 11 * 4, 1.0f);
		memory.Put(ahead + 0x1D0, std::array<float, 4>{320.0f, 320.0f, 224.0f, 224.0f});
		constexpr u32 stack = 0x00600000;

		PutShape(memory, -160.0f, 20.0f, 7);
		view.NarrowShape(stack, memory.Guest());
		EXPECT_EQ(memory.Get<u32>(Symbol::gSFXState + 0x10), 6u);
		EXPECT_NEAR(Placed(memory, -160.0f, 400.0f).first, 0.0f, 1e-2f);
		EXPECT_NEAR(Placed(memory, -160.0f, 400.0f).second, 400.0f, 1e-2f);

		// The quad that clears the picture's depth stays behind the world, in window 7.
		memory.Put<u32>(Symbol::gSFXState + 0x10, 7);
		PutShape(memory, 0.0f, 639.0f, 7);
		view.NarrowShape(stack, memory.Guest());
		EXPECT_EQ(memory.Get<u32>(Symbol::gSFXState + 0x10), 7u);
		EXPECT_NEAR(memory.Get<float>(Vertices), -160.0f, 1e-3f);

		// What window 7 can show stays there too.
		PutShape(memory, 200.0f, 440.0f, 7);
		view.NarrowShape(stack, memory.Guest());
		EXPECT_EQ(memory.Get<u32>(Symbol::gSFXState + 0x10), 7u);
		EXPECT_FLOAT_EQ(memory.Get<float>(Vertices), 200.0f);

		// The selection disk, at the picture's left.
		PutShape(memory, 20.0f, 60.0f, 7);
		memory.Put<u32>(stack + 0x20, Symbol::Render__12CRendEllipseFP7CRender + 0x208);
		view.NarrowShape(stack, memory.Guest());
		EXPECT_EQ(memory.Get<u32>(Symbol::gSFXState + 0x10), 6u);
		EXPECT_NEAR(Placed(memory, 20.0f, 0.0f).first, 20.0f, 1e-2f);
	}

	TEST(NativeWideViewTest, NarrowsAModelsPanel)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		const u32 ahead = NativePromptPlacement::WindowDataBase + 6 * NativePromptPlacement::WindowDataStride;
		const u32 slot = NativePromptPlacement::ViewportDataBase + 6 * NativePromptPlacement::ViewportDataStride;
		memory.Put(ahead + 0x40, 2.6f);
		memory.Put(ahead + 0x40 + 5 * 4, 5.2f);
		memory.Put(ahead + 0x40 + 11 * 4, 1.0f);
		memory.Put(ahead + 0x1D0, std::array<float, 4>{320.0f, 320.0f, 224.0f, 224.0f});
		view.EndFrame(memory.Guest());
		memory.Put(ahead + 0x1D0, std::array<float, 4>{520.0f, 60.0f, 120.0f, 90.0f});
		memory.Put<u32>(Symbol::pThe__18GOrdering3dDisplay, 0x01000000);
		memory.Put(slot + 0x40, 60.0f);
		memory.Put(slot + 0x50, 2048.0f + 200.0f);
		view.EndFrame(memory.Guest());
		EXPECT_NEAR(memory.Get<float>(ahead + 0x40), 5.2f * 1.5f, 1e-3f);
		EXPECT_NEAR(memory.Get<float>(slot + 0x40), 40.0f, 1e-3f);
		EXPECT_NEAR(memory.Get<float>(slot + 0x50), 2048.0f + 200.0f * 2.0f / 3.0f, 1e-2f);

		// The quad that clears it is narrowed with it.
		PutShape(memory, 460.0f, 580.0f, 6);
		memory.Put<u32>(0x00600020, Symbol::BeginLayer__8CRendAPIFi + 0x178);
		view.NarrowShape(0x00600000, memory.Guest());
		EXPECT_FLOAT_EQ(memory.Get<float>(Vertices), 460.0f);

		// The whole window comes back when the screen has closed.
		memory.Put<u32>(Symbol::pThe__18GOrdering3dDisplay, 0);
		view.EndFrame(memory.Guest());
		EXPECT_FLOAT_EQ(memory.Get<float>(ahead + 0x1D4), 320.0f);
		EXPECT_NEAR(memory.Get<float>(ahead + 0x40), 5.2f / 2.0f, 1e-3f);
	}

	TEST(NativeWideViewTest, WidensBackdropsWithoutAMission)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		PutShape(memory, 0.0f, 640.0f, 7);
		view.NarrowShape(0x00600000, memory.Guest());
		EXPECT_NEAR(memory.Get<float>(Vertices), -160.0f, 1e-3f);
		PutShape(memory, 200.0f, 440.0f, 7);
		view.NarrowShape(0x00600000, memory.Guest());
		EXPECT_FLOAT_EQ(memory.Get<float>(Vertices), 200.0f);
	}

	TEST(NativeWideViewTest, NarrowsTheScissorOfASmallWindow)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		const u32 scissor = NativePromptPlacement::ViewportDataBase +
		                    NativePromptPlacement::ScissorWindow * NativePromptPlacement::ViewportDataStride + 5 * 8;
		memory.Put<u16>(scissor, 335);
		memory.Put<u16>(scissor + 2, 599);
		view.EndFrame(memory.Guest());
		EXPECT_EQ(memory.Get<u16>(scissor), 330);
		EXPECT_EQ(memory.Get<u16>(scissor + 2), 506);
	}

	TEST(NativeWideViewTest, OpensTheScissorOfAFullWindow)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		const u32 scissor = NativePromptPlacement::ViewportDataBase +
		                    NativePromptPlacement::ScissorWindow * NativePromptPlacement::ViewportDataStride + 6 * 8;
		memory.Put(scissor, std::array<u16, 4>{1, 639, 1, 431});
		view.EndFrame(memory.Guest());
		EXPECT_EQ((memory.Get<std::array<u16, 4>>(scissor)), (std::array<u16, 4>{0, 639, 0, 447}));
	}

	TEST(NativeWideViewTest, PlacesTheCursorOnFlatPictures)
	{
		const AVPE::DisplayRect flat = AVPE::PresentedDisplay::Flat({0.0f, 0.0f, 1600.0f, 900.0f});
		EXPECT_FLOAT_EQ(flat.left, 200.0f);
		EXPECT_FLOAT_EQ(flat.right, 1400.0f);
		EXPECT_FLOAT_EQ(AVPE::PresentedDisplay::Flat(AVPE::NormalizedPoint{0.5f, 0.25f}, 0.75f).x, 0.5f);
		EXPECT_NEAR(AVPE::PresentedDisplay::Flat(AVPE::NormalizedPoint{0.125f, 0.25f}, 0.75f).x, 0.0f, 1e-6f);
		EXPECT_FLOAT_EQ(AVPE::PresentedDisplay::Flat(AVPE::NormalizedPoint{1.0f, 0.25f}, 0.75f).x, 1.0f);
	}
} // namespace
