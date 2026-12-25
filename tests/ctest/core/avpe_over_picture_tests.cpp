// What the port draws over the game's picture comes, stays, fades and goes with that picture. Fork-local.

#include "AVPE/MissionPortraits.h"
#include "AVPE/OverPicture.h"

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <map>
#include <string>

namespace
{
	using AVPE::MissionPortraits;
	using AVPE::OverPicture;
	using AVPE::SharpText;
	using AVPE::Veil;
	using Colour = std::array<float, 4>;

	constexpr u32 Api = 0x100000;
	constexpr u32 Renderer = 0x200000;
	constexpr u32 Layers = 0x300000;
	constexpr u32 World = 0;
	constexpr u32 Top = OverPicture::TopLayer;
	constexpr Colour Black{0.0f, 0.0f, 0.0f, 1.0f};

	struct Game
	{
		std::map<u32, u8> bytes;
		OverPicture::Shown shown;
		int published = 0;
		OverPicture over{[this](OverPicture::Shown frame) { shown = std::move(frame); published++; }};

		Game()
		{
			Put(AVPE::Symbol::pRendAPI, Api);
			Put(AVPE::Symbol::pThe__9CRenderer, Renderer);
			Put<u32>(Api + OverPicture::LayerCountOffset, 8);
			Put(Api + MissionPortraits::LayersOffset, Layers);
			SetWhole(true);
			for (u32 layer = 0; layer < 8; layer++)
				Put(Layer(layer) + MissionPortraits::LayerPlaceOffset, Colour{0.0f, 1.0f, 0.0f, 1.0f});
		}

		static u32 Layer(const u32 layer) { return Layers + layer * MissionPortraits::LayerStride; }
		void Before(const u32 layer, const Colour& colour) { Put(Layer(layer) + OverPicture::LayerPreEffectOffset, colour); }
		void After(const u32 layer, const Colour& colour) { Put(Layer(layer) + OverPicture::LayerPostEffectOffset, colour); }

		template <typename T>
		void Put(const u32 address, const T value)
		{
			std::array<u8, sizeof(T)> raw{};
			std::memcpy(raw.data(), &value, sizeof(T));
			for (u32 index = 0; index < sizeof(T); index++)
				bytes[address + index] = raw[index];
		}

		bool whole = true;
		void SetWhole(const bool wiped)
		{
			whole = wiped;
			Put<u32>(Renderer + AVPE::NativeWideView::WholeFrameOffset, wiped);
		}

		OverPicture::Guest Guest()
		{
			return {
				.read = [this](const u32 address, void* const destination, const u32 size) {
					for (u32 index = 0; index < size; index++)
						static_cast<u8*>(destination)[index] = bytes[address + index];
					return true; },
				.write = [](u32, const void*, u32) { return false; },
			};
		}

		// A frame of the world and the top layer, or of the top one alone, with this text or without any.
		void Draw(const std::string& text, const u32 layer = Top, const bool bar = false)
		{
			if (whole)
				over.BeginLayer(World, Guest());
			over.BeginLayer(Top, Guest());
			SharpText::Frame frame;
			if (!text.empty())
				frame.caps.push_back({.label = text, .layer = layer});
			over.Take(std::move(frame));
			over.EndFrame(bar, Guest());
		}

		const Veil& OverText() const { return shown->text.caps.at(0).veil; }
		std::string Text() const { return !shown || shown->text.caps.empty() ? std::string() : shown->text.caps[0].label; }
	};

	TEST(OverPictureTest, ATextIsShownWithThePictureItWasDrawnFor)
	{
		Game game;
		game.Draw("LOADING");
		EXPECT_EQ(game.Text(), "");
		game.Draw("PRESS START");
		EXPECT_EQ(game.Text(), "LOADING");
		game.Draw("");
		EXPECT_EQ(game.Text(), "PRESS START");
		game.Draw("");
		EXPECT_EQ(game.Text(), "");
	}

	TEST(OverPictureTest, ATextStaysUnderWhatIsDrawnOverItsPicture)
	{
		Game game;
		// The briefing is drawn into both pictures, then the loading sign over them.
		game.Draw("BRIEFING");
		game.Draw("BRIEFING");
		game.SetWhole(false);
		for (int frame = 0; frame < 6; frame++)
		{
			game.Draw("");
			EXPECT_EQ(game.Text(), "BRIEFING") << frame;
		}
		// The next one with a wiped picture has only its own.
		game.SetWhole(true);
		game.Draw("");
		EXPECT_EQ(game.Text(), "BRIEFING");
		game.Draw("");
		EXPECT_EQ(game.Text(), "");
	}

	TEST(OverPictureTest, ATextDrawnOverAPictureTakesThePlaceOfTheOneThere)
	{
		Game game;
		game.Draw("BRIEFING");
		game.Draw("BRIEFING");
		game.SetWhole(false);
		game.Draw("PRESS START");
		EXPECT_EQ(game.Text(), "BRIEFING");
		game.Draw("");
		EXPECT_EQ(game.Text(), "PRESS START");
	}

	TEST(OverPictureTest, TheBarStandsInItsOwnPictureOnly)
	{
		Game game;
		game.Draw("BRIEFING");
		game.Draw("", Top, true);
		EXPECT_EQ(game.Text(), "BRIEFING");
		EXPECT_FALSE(game.shown->bar);
		game.Draw("");
		EXPECT_TRUE(game.shown->bar);
		game.Draw("");
		EXPECT_FALSE(game.shown->bar);
	}

	TEST(OverPictureTest, TheGamesFadeLiesOverWhatIsDrawn)
	{
		Game game;
		game.Put(Api + OverPicture::FadeOffset, Colour{0.0f, 0.0f, 0.0f, 0.75f});
		game.Draw("8990", World, true);
		game.Put(Api + OverPicture::FadeOffset, Colour{});
		game.Draw("8990");
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.75f);
		EXPECT_TRUE(game.shown->bar);
		EXPECT_FLOAT_EQ(game.shown->own.strength, 0.75f);
		EXPECT_EQ(game.OverText().Over(IM_COL32(200, 100, 40, 128)), IM_COL32(50, 25, 10, 128));
		game.Draw("8990");
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.0f);
	}

	TEST(OverPictureTest, UnderABlackSceneNothingOfItIsSeen)
	{
		Game game;
		game.After(Top, Black);
		game.Draw("%d", World, true);
		game.Draw("");
		EXPECT_EQ(game.OverText().Over(IM_COL32(255, 255, 255, 255)), IM_COL32(0, 0, 0, 255));
		EXPECT_FLOAT_EQ(game.shown->own.strength, 1.0f);
	}

	// The flash as a Predator blows itself up lies over the world and its texts, and not over the mission's figures and our bar.
	TEST(OverPictureTest, ALayersFadeLiesOverItAndThoseBelowOnly)
	{
		Game game;
		game.After(World, {1.0f, 1.0f, 1.0f, 1.0f});
		game.Draw("BATTLE IN PROGRESS", World, true);
		game.Draw("8990", Top);
		EXPECT_FLOAT_EQ(game.OverText().strength, 1.0f);
		EXPECT_TRUE(game.shown->bar);
		EXPECT_FLOAT_EQ(game.shown->own.strength, 0.0f);
		// What is drawn gives way to a colour.
		EXPECT_EQ(game.OverText().Over(IM_COL32(200, 100, 40, 255)), IM_COL32(200, 100, 40, 0));
		game.Draw("");
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.0f);
	}

	TEST(OverPictureTest, ALayersGroundLiesOverThoseBelowOnly)
	{
		Game game;
		game.Before(Top, {0.0f, 0.0f, 0.0f, 0.5f});
		game.Draw("MENU", World);
		game.Draw("QUESTION", Top);
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.5f);
		game.Draw("");
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.0f);
	}

	TEST(OverPictureTest, ALayerWithAPartOfThePictureCoversNothing)
	{
		Game game;
		game.Put(Game::Layer(Top) + MissionPortraits::LayerPlaceOffset, Colour{0.25f, 0.5f, 0.25f, 0.5f});
		game.Before(Top, Black);
		game.Draw("MENU", World);
		game.Draw("");
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.0f);
	}

	// As those of a missing controller and of a load that failed.
	TEST(OverPictureTest, AMessageOnBlackLeavesNothingOfThePictureBelow)
	{
		Game game;
		for (int frame = 0; frame < 2; frame++)
		{
			game.over.Take(AVPE::PromptFrame{.prompts = {{}}});
			game.over.Take(AVPE::MenuPanels::Frame{{}});
			game.Draw("8990", World, true);
		}
		game.SetWhole(false);
		game.Before(Top, Black);
		for (int frame = 0; frame < 4; frame++)
			game.Draw("ERROR", Top, true);
		EXPECT_EQ(game.Text(), "ERROR");
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.0f);
		EXPECT_TRUE(game.shown->prompts.prompts.empty());
		EXPECT_TRUE(game.shown->panels.empty());
		EXPECT_FALSE(game.shown->bar);
		EXPECT_FLOAT_EQ(game.shown->own.strength, 1.0f);
	}

	TEST(OverPictureTest, WhatStaysIsFadedOnWithItsPicture)
	{
		Game game;
		game.Draw("BRIEFING");
		game.Draw("BRIEFING");
		game.SetWhole(false);
		game.Before(Top, {0.0f, 0.0f, 0.0f, 0.5f});
		game.Draw("");
		game.Draw("");
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.5f);
		game.Draw("");
		game.Draw("");
		EXPECT_FLOAT_EQ(game.OverText().strength, 0.75f);
	}

	TEST(OverPictureTest, TwoFadesAreAsStrongAsOneAfterTheOther)
	{
		const Veil red{{1.0f, 0.0f, 0.0f}, 0.5f};
		const Veil black{{0.0f, 0.0f, 0.0f}, 0.5f};
		const Veil both = red.Under(black);
		EXPECT_FLOAT_EQ(both.strength, 0.75f);
		EXPECT_NEAR(both.colour[0], 1.0f / 3.0f, 1e-6f);
		EXPECT_FLOAT_EQ(Veil{}.Under({}).strength, 0.0f);
	}

	TEST(OverPictureTest, NothingIsLeftAfterAClear)
	{
		Game game;
		game.Draw("BRIEFING");
		game.Draw("BRIEFING");
		game.over.Clear();
		EXPECT_EQ(game.Text(), "");
		game.SetWhole(false);
		game.Draw("");
		game.Draw("");
		EXPECT_EQ(game.Text(), "");
		// What is empty is not sent again and again.
		const int published = game.published;
		game.Draw("");
		game.over.Clear();
		EXPECT_EQ(game.published, published);
	}
} // namespace
