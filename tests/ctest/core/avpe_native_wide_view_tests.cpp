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
		for (const u32 window : {1u, 7u})
		{
			const u32 data = NativePromptPlacement::WindowDataBase + window * NativePromptPlacement::WindowDataStride;
			memory.Put(data + 0xC0, 1.0f / 320.0f);
			memory.Put(data + 0xC0 + 12 * 4, -1.0f);
			memory.Put(data + 0xC0 + 15 * 4, 1.0f);
			memory.Put(data + 0x1D0, std::array<float, 4>{320.0f, 320.0f, 240.0f, 240.0f});
		}
		view.EndFrame(memory.Guest());
		ASSERT_NEAR(view.Narrowing(), 2.0f / 3.0f, 1e-6f);
	}

	// The controller's HUD: one item at each side, and the menu itself with a picture of both.
	constexpr u32 Menu = 0x01000000;
	constexpr u32 LeftItem = 0x01001000;
	constexpr u32 RightItem = 0x01002000;

	void PutUplink(Memory& memory)
	{
		constexpr u32 hud = 0x00F00000;
		memory.Put<u32>(Symbol::pThe__11GInGameMenu, hud);
		memory.Put<u32>(hud + 0x27C, Menu);
		memory.Put<u32>(Menu, Symbol::__vt__13GOrderingMenu);
		memory.Put<u32>(Menu + 0x08, LeftItem);
		memory.Put<u32>(LeftItem + 0x10, RightItem);
		memory.Put(LeftItem + 0x1C0, 50.0f);
		memory.Put(RightItem + 0x1C0, 460.0f);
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
		// A window that only maps pixels keeps its slot: its pictures are narrowed one by one.
		view.EndFrame(memory.Guest());
		EXPECT_FLOAT_EQ(memory.Get<float>(Slot1 + 0x40), 320.0f);

		// One with depth is narrowed as a whole.
		memory.Put(NativePromptPlacement::WindowDataBase + NativePromptPlacement::WindowDataStride + 0xC0 + 11 * 4, 1.0f);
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
		EXPECT_NEAR(memory.Get<float>(packet + 0x3C), 20.0f + 320.0f / 3.0f, 1e-3f);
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

	TEST(NativeWideViewTest, NarrowsShapes)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		constexpr u32 stack = 0x00600000;
		PutShape(memory, 200.0f, 440.0f, 7);
		view.NarrowShape(stack, memory.Guest());
		EXPECT_NEAR(memory.Get<float>(Vertices), 240.0f, 1e-3f);

		// A fade covers the whole picture.
		PutShape(memory, 0.0f, 640.0f, 7);
		view.NarrowShape(stack, memory.Guest());
		EXPECT_FLOAT_EQ(memory.Get<float>(Vertices), 0.0f);

		// The selection disk is at its place in the world.
		PutShape(memory, 20.0f, 60.0f, 7);
		memory.Put<u32>(stack + 0x20, Symbol::Render__12CRendEllipseFP7CRender + 0x208);
		view.NarrowShape(stack, memory.Guest());
		EXPECT_FLOAT_EQ(memory.Get<float>(Vertices), 20.0f);
	}

	TEST(NativeWideViewTest, SpreadsTheUplinkToTheEdges)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		PutUplink(memory);
		view.EndFrame(memory.Guest());
		constexpr u32 stack = 0x00600000;
		memory.Put<u32>(NativePromptPlacement::CurrentWindowAddress, 7);
		memory.Put(stack + 0x160, 1.0f);

		// 50 pixels from the left edge in 4:3 is as far from the wide one, only narrower.
		view.BeginNode(LeftItem + 0x70, memory.Guest());
		memory.Put(stack + 0x190, 50.0f);
		view.NarrowMesh(0, stack, memory.Guest());
		EXPECT_NEAR(memory.Get<float>(stack + 0x160), 2.0f / 3.0f, 1e-4f);
		EXPECT_NEAR(memory.Get<float>(stack + 0x190), 50.0f * 2.0f / 3.0f, 1e-2f);
		EXPECT_NEAR(view.FlatSpread(LeftItem + 0x70), -160.0f, 1e-2f);

		view.BeginNode(RightItem + 0x70, memory.Guest());
		memory.Put(stack + 0x190, 460.0f);
		view.NarrowMesh(0, stack, memory.Guest());
		EXPECT_NEAR(memory.Get<float>(stack + 0x190), 640.0f - 180.0f * 2.0f / 3.0f, 1e-2f);

		// The rest of the game's screens stay in the middle.
		memory.Put<u32>(Menu, Symbol::__vt__10GPauseMenu);
		view.EndFrame(memory.Guest());
		EXPECT_FLOAT_EQ(view.FlatSpread(LeftItem + 0x70), 0.0f);
	}

	// As that of a load that failed, which comes while the mission's screens still are.
	TEST(NativeWideViewTest, AMessageDrawnAloneIsNotTornApart)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		PutUplink(memory);
		view.EndFrame(memory.Guest());
		constexpr u32 renderer = 0x00F10000;
		memory.Put<u32>(Symbol::pThe__9CRenderer, renderer);
		constexpr u32 packet = 0x00500000;
		// How far apart two letters of a line across the middle are.
		const auto apart = [&](const u32 whole) {
			memory.Put(renderer + NativeWideView::WholeFrameOffset, whole);
			for (const u32 letter : {packet, packet + 0x100})
			{
				memory.Put<u32>(letter + 0x10, 7);
				memory.Put(letter + 0x2C, 200.0f);
				memory.Put(letter + 0x3C, letter == packet ? 110.0f : 125.0f);
				view.NarrowSprites(letter, letter + 0x70, memory.Guest());
			}
			return memory.Get<float>(packet + 0x13C) - memory.Get<float>(packet + 0x3C);
		};
		EXPECT_GT(apart(1), 100.0f);
		EXPECT_NEAR(apart(0), 10.0f, 1e-2f);
	}

	TEST(NativeWideViewTest, MovesThePanelsOfOnePictureApart)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		PutUplink(memory);
		view.EndFrame(memory.Guest());
		constexpr u32 stack = 0x00600000;
		constexpr u32 submesh = 0x00700000;
		constexpr u32 frames = 0x00700100;
		constexpr u32 frame = 0x00700200;
		constexpr u32 places = frame + 4 + 0x1C + 0x10;
		memory.Put<u32>(submesh + 0x10, frames);
		memory.Put<u32>(frames, frame);
		memory.Put(frame, std::array<u16, 4>{8, 8, 0x1C, 0});
		memory.Put(frame + 8, 640.0f);
		// Two strips: 0 to 320, and 480 to 640. The first leaves a triangle out.
		constexpr std::array<s16, 8> across{0, 1000, 0, 1000, 16384, 24575, 32767, 32767};
		constexpr std::array<s16, 8> ends{0, 0, 1, 0, 1, 0, 0, 1};
		for (u32 index = 0; index < across.size(); index++)
		{
			memory.Put<s16>(places + index * 16, across[index]);
			memory.Put<s16>(places + index * 16 + 6, ends[index]);
		}
		// The picture goes on in a second block, with a strip at the left.
		constexpr u32 second = frame + 0x100;
		memory.Put<u16>(frame + 6, static_cast<u16>(second - frame - 6));
		memory.Put(second, std::array<u16, 4>{3, 3, 0x1C, 0});
		memory.Put(second + 8, 100.0f);
		for (u32 index = 0; index < 3; index++)
		{
			memory.Put<s16>(second + 0x30 + index * 16, 32767);
			memory.Put<s16>(second + 0x36 + index * 16, index == 2);
		}
		const auto place = [&](const u32 index) { return memory.Get<s16>(places + index * 16) / 32767.0f * memory.Get<float>(frame + 8); };
		const auto draw = [&] {
			memory.Put<u32>(NativePromptPlacement::CurrentWindowAddress, 7);
			memory.Put(stack + 0x160, 1.0f);
			memory.Put(stack + 0x190, 0.0f);
			view.BeginNode(Menu + 0x70, memory.Guest());
			view.NarrowMesh(submesh, stack, memory.Guest());
		};
		draw();
		draw();
		EXPECT_NEAR(place(0), -160.0f, 0.05f);
		EXPECT_NEAR(place(4), 160.0f, 0.05f);
		EXPECT_NEAR(place(6), 800.0f, 0.05f);
		EXPECT_NEAR(memory.Get<float>(stack + 0x190), 320.0f / 3.0f, 1e-2f);
		EXPECT_NEAR(memory.Get<s16>(second + 0x30) / 32767.0f * memory.Get<float>(second + 8), -60.0f, 0.05f);

		// As it was, once the window is 4:3 again.
		view.Present(NativeWideView::GuestShape);
		view.EndFrame(memory.Guest());
		draw();
		EXPECT_NEAR(place(0), 0.0f, 0.05f);
		EXPECT_NEAR(place(6), 640.0f, 0.05f);
	}

	TEST(NativeWideViewTest, CentresABriefingBesideItsPicture)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		memory.Put<u32>(Symbol::pThe__17GMissionGoalsMenu, Menu);
		constexpr float beside = (320.0f * 2.0f / 3.0f + 640.0f) / 2.0f;

		// "Press Enter", 90 pixels long: its first and last letters.
		constexpr u32 packet = 0x00500000;
		const auto draw_line = [&] {
			for (const u32 letter : {packet, packet + 0x100})
			{
				memory.Put<u32>(letter + 0x10, 7);
				memory.Put(letter + 0x2C, 384.0f);
				memory.Put(letter + 0x3C, letter == packet ? 0.0f : 80.0f);
				memory.Put<s16>(letter + 0x64, 10 * 16);
				view.NarrowSprites(letter, letter + 0x70, memory.Guest());
			}
		};
		draw_line();
		view.EndFrame(memory.Guest());
		draw_line();
		EXPECT_NEAR(memory.Get<float>(packet + 0x2C) + memory.Get<float>(packet + 0x3C) + 30.0f, beside, 1e-2f);
		EXPECT_NEAR(memory.Get<float>(packet + 0x13C) - memory.Get<float>(packet + 0x3C), 80.0f * 2.0f / 3.0f, 1e-2f);

		// The page, whose longest line is 248 pixels in a window of 265.
		constexpr u32 window = 5;
		const u32 slot = NativePromptPlacement::ViewportDataBase + window * NativePromptPlacement::ViewportDataStride;
		const u32 scissor = NativePromptPlacement::ViewportDataBase +
		                    NativePromptPlacement::ScissorWindow * NativePromptPlacement::ViewportDataStride + window * 8;
		memory.Put(NativePromptPlacement::WindowDataBase + window * NativePromptPlacement::WindowDataStride + 0x1D0,
			std::array<float, 4>{467.5f, 132.5f, 240.0f, 200.0f});
		memory.Put(slot + 0x40, 132.5f);
		memory.Put(slot + NativePromptPlacement::SlotDrawOriginOffset, NativePromptPlacement::GsPrimitiveCentre + 147.5f);
		memory.Put<u16>(scissor, 335);
		memory.Put<u16>(scissor + 2, 599);
		constexpr u32 page = 0x00501000;
		memory.Put<u32>(page + 0x10, window);
		memory.Put<s16>(page + 0x64, 248 * 16);
		view.NarrowSprites(page, page + 0x70, memory.Guest());
		view.EndFrame(memory.Guest());
		const float left = 320.0f + memory.Get<float>(slot + NativePromptPlacement::SlotDrawOriginOffset) -
		                   NativePromptPlacement::GsPrimitiveCentre - memory.Get<float>(slot + 0x40);
		EXPECT_NEAR(left + 124.0f * 2.0f / 3.0f, beside, 1e-2f);
		EXPECT_EQ(memory.Get<u16>(scissor), 213);
		EXPECT_EQ(memory.Get<u16>(scissor + 2), 639);

		// The black ground of the line, 480 to 600: over all that the picture leaves.
		constexpr u32 stack = 0x00600000;
		constexpr u32 submesh = 0x00700000;
		constexpr u32 frame = 0x00700200;
		memory.Put<u32>(submesh + 0x10, submesh + 0x100);
		memory.Put<u32>(submesh + 0x100, frame);
		memory.Put(frame, std::array<u16, 4>{3, 3, 0x1C, 0});
		memory.Put(frame + 8, 120.0f);
		memory.Put<s16>(frame + 0x30, 32767);
		memory.Put<u32>(NativePromptPlacement::CurrentWindowAddress, 7);
		memory.Put(stack + 0x160, 1.0f);
		memory.Put(stack + 0x190, 480.0f);
		view.BeginNode(Menu + 0x70, memory.Guest());
		view.NarrowMesh(submesh, stack, memory.Guest());
		EXPECT_NEAR(memory.Get<float>(stack + 0x190), 640.0f / 3.0f, 1e-2f);
		EXPECT_NEAR(memory.Get<float>(stack + 0x190) + 120.0f * memory.Get<float>(stack + 0x160), 640.0f, 1e-2f);

		// A tile of the picture, drawn before there is a menu.
		memory.Put<u32>(Symbol::pThe__17GMissionGoalsMenu, 0);
		memory.Put(packet + 0x2C, 0.0f);
		memory.Put(packet + 0x3C, 0.0f);
		memory.Put(packet + 0x60, std::array<s16, 4>{254 * 16, 0, 508 * 16, 254 * 16});
		view.SetBriefingPicture(true);
		view.NarrowSprites(packet, packet + 0x70, memory.Guest());
		EXPECT_NEAR(memory.Get<float>(packet + 0x3C), 0.0f, 1e-2f);
		EXPECT_EQ(memory.Get<s16>(packet + 0x60), 2709);
	}

	TEST(NativeWideViewTest, APictureOfTheWholeFrameCoversTheWindow)
	{
		Memory memory;
		NativeWideView view;
		Widen(view, memory);
		const u32 data = NativePromptPlacement::WindowDataBase + 7 * NativePromptPlacement::WindowDataStride;
		memory.Put(data + 0xC0 + 5 * 4, 1.0f / 240.0f);
		memory.Put(data + 0xC0 + 13 * 4, -1.0f);
		memory.Put<u32>(NativePromptPlacement::CurrentWindowAddress, 7);
		constexpr u32 stack = 0x00600000;
		constexpr u32 submesh = 0x00700000;
		constexpr u32 frames = 0x00700100;
		constexpr u32 frame = 0x00700200;
		memory.Put<u32>(submesh + 0x10, frames);
		memory.Put<u32>(frames, frame);
		memory.Put(frame, std::array<u16, 4>{3, 3, 0x1C, 0});
		memory.Put<s16>(frame + 0x30, 0);
		memory.Put<s16>(frame + 0x40, 32767);
		memory.Put<s16>(frame + 0x50, 32767);
		// Its left and right side, then what it is made larger by from the frame's middle downwards.
		const auto draw = [&](const float left, const float width) {
			memory.Put(frame + 8, width);
			memory.Put(stack + 0x160, 1.0f);
			memory.Put(stack + 0x160 + 5 * 4, 1.0f);
			memory.Put(stack + 0x190, left);
			memory.Put(stack + 0x194, 0.0f);
			view.NarrowMesh(submesh, stack, memory.Guest());
			const float scale = memory.Get<float>(stack + 0x160);
			const float moved = memory.Get<float>(stack + 0x190);
			EXPECT_NEAR(240.0f - memory.Get<float>(stack + 0x194), 240.0f * memory.Get<float>(stack + 0x160 + 5 * 4), 1e-2f);
			return std::array<float, 3>{moved, moved + scale * width, memory.Get<float>(stack + 0x160 + 5 * 4)};
		};
		const auto near = [](const std::array<float, 3>& got, const std::array<float, 3>& wanted) {
			for (size_t index = 0; index < got.size(); index++)
				EXPECT_NEAR(got[index], wanted[index], 1e-2f);
		};
		near(draw(0.0f, 640.0f), {0.0f, 640.0f, 1.5f});
		// Wide enough already, then not quite.
		near(draw(-160.0f, 960.0f), {0.0f, 640.0f, 1.0f});
		near(draw(-80.0f, 800.0f), {0.0f, 640.0f, 1.2f});
		// One that leaves a side of the frame free is no backdrop.
		near(draw(100.0f, 540.0f), {320.0f - 220.0f / 1.5f, 320.0f + 320.0f / 1.5f, 1.0f});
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
		memory.Put(ahead + 0x1D0, std::array<float, 4>{520.0f, 60.0f, 120.0f, 90.0f});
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
		EXPECT_NEAR(memory.Get<float>(Vertices), NativeWideView::ToFrame(460.0f, 2.0f / 3.0f), 1e-3f);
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
		                    NativePromptPlacement::ScissorWindow * NativePromptPlacement::ViewportDataStride + 3 * 8;
		memory.Put(scissor, std::array<u16, 4>{1, 639, 1, 447});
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
		EXPECT_FLOAT_EQ(AVPE::PresentedDisplay::Flat(AVPE::NormalizedPoint{1.0f, 0.25f}, 0.75f).x, 7.0f / 6.0f);
	}

	TEST(AVPENativeWideView, TheTitleIsKnownWhileItIsDrawn)
	{
		Memory memory;
		NativeWideView view;
		constexpr u32 title = 0x01000000;
		constexpr u32 picture = 0x01001000;
		memory.Put<u32>(title, Symbol::__vt__15GPressStartMenu);
		memory.Put<u32>(picture, Symbol::__vt__9GMenuItem);
		memory.Put<u32>(picture + 0x0C, title);
		for (const u32 node : {title + 0x1D0, picture + 0x70})
		{
			view.BeginNode(node, memory.Guest());
			EXPECT_FALSE(view.ShowsTitle());
			view.EndFrame(memory.Guest());
			EXPECT_TRUE(view.ShowsTitle());
			view.EndFrame(memory.Guest());
			EXPECT_FALSE(view.ShowsTitle());
		}
	}
} // namespace
