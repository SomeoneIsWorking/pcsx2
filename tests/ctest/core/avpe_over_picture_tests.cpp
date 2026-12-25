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

	constexpr u32 Api = 0x100000;
	constexpr u32 Renderer = 0x200000;
	constexpr u32 Layers = 0x300000;
	constexpr u32 Top = Layers + OverPicture::TopLayer * MissionPortraits::LayerStride;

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
		}

		template <typename T>
		void Put(const u32 address, const T value)
		{
			std::array<u8, sizeof(T)> raw{};
			std::memcpy(raw.data(), &value, sizeof(T));
			for (u32 index = 0; index < sizeof(T); index++)
				bytes[address + index] = raw[index];
		}

		void SetWhole(const bool whole) { Put<u32>(Renderer + OverPicture::WholeFrameOffset, whole); }

		// A frame with this text, or without any.
		void Draw(const std::string& text)
		{
			SharpText::Frame frame;
			if (!text.empty())
				frame.caps.push_back({.label = text});
			over.Take(std::move(frame));
			over.EndFrame({
				.read = [this](const u32 address, void* const destination, const u32 size) {
					for (u32 index = 0; index < size; index++)
						static_cast<u8*>(destination)[index] = bytes[address + index];
					return true; },
				.write = [](u32, const void*, u32) { return false; },
			});
		}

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
		game.over.TakeBar(true);
		game.Draw("");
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
		game.Put(Api + OverPicture::FadeOffset, std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.75f});
		game.Draw("8990");
		game.Put(Api + OverPicture::FadeOffset, std::array<float, 4>{});
		game.Draw("8990");
		EXPECT_FLOAT_EQ(game.shown->veil.strength, 0.75f);
		EXPECT_EQ(game.shown->veil.Over(IM_COL32(200, 100, 40, 128)), IM_COL32(50, 25, 10, 128));
		game.Draw("8990");
		EXPECT_FLOAT_EQ(game.shown->veil.strength, 0.0f);
	}

	TEST(OverPictureTest, UnderABlackSceneNothingOfItIsSeen)
	{
		Game game;
		const std::array<float, 4> black{0.0f, 0.0f, 0.0f, 1.0f};
		game.Put(Top + OverPicture::LayerPostEffectOffset, black);
		game.Draw("%d");
		// A layer that is off fades nothing.
		game.Put(Top + MissionPortraits::LayerFlagsOffset, MissionPortraits::LayerEnabled);
		game.Draw("%d");
		EXPECT_FLOAT_EQ(game.shown->veil.strength, 0.0f);
		game.Draw("%d");
		EXPECT_FLOAT_EQ(game.shown->veil.strength, 1.0f);
		EXPECT_EQ(game.shown->veil.Over(IM_COL32(255, 255, 255, 255)), IM_COL32(0, 0, 0, 255));
	}

	TEST(OverPictureTest, TwoFadesAreAsStrongAsOneAfterTheOther)
	{
		const OverPicture::Veil red{{1.0f, 0.0f, 0.0f}, 0.5f};
		const OverPicture::Veil black{{0.0f, 0.0f, 0.0f}, 0.5f};
		const OverPicture::Veil both = red.Under(black);
		EXPECT_FLOAT_EQ(both.strength, 0.75f);
		EXPECT_NEAR(both.colour[0], 1.0f / 3.0f, 1e-6f);
		EXPECT_FLOAT_EQ(OverPicture::Veil{}.Under({}).strength, 0.0f);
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
