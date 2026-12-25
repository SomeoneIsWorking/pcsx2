#include "AVPE/BlockCompression.h"
#include "AVPE/PictureNetwork.h"
#include "AVPE/TextureMaker.h"
#include "AVPE/WorldTextures.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <numeric>
#include <set>

namespace
{
	using AVPE::PictureNetwork;
	using AVPE::TextureMaker;
	using AVPE::TextureUse;
	using AVPE::WorldTextures;
	using AVPE::BlockCompression::Colour;

	const std::function<bool()> Never = [] { return false; };

	std::vector<u8> NetworkFile()
	{
		std::ifstream file(AVPE_TEST_RESOURCES "/avpe/picture-network.dat", std::ios::binary);
		return {std::istreambuf_iterator<char>(file), {}};
	}

	TextureMaker Maker()
	{
		return TextureMaker(PictureNetwork::Read(NetworkFile()).value());
	}

	// Waves that go on at the other side.
	TextureMaker::Texture Waves(const u32 side)
	{
		TextureMaker::Texture texture{.width = side, .height = side, .pixels = {}};
		for (u32 y = 0; y < side; y++)
		{
			for (u32 x = 0; x < side; x++)
			{
				const double across = 2.0 * std::numbers::pi * x / side;
				const double down = 2.0 * std::numbers::pi * y / side;
				texture.pixels.push_back({static_cast<u8>(110 + 60 * std::sin(across * 3 + down)), static_cast<u8>(100 + 50 * std::cos(down * 2)), static_cast<u8>(90 + 40 * std::sin(across + down * 4)), 128});
			}
		}
		return texture;
	}

	TEST(BlockCompression, SmoothColoursAndASolidAlphaSurvive)
	{
		std::array<Colour, 16> block;
		for (u32 pixel = 0; pixel < block.size(); pixel++)
			block[pixel] = {static_cast<u8>(40 + pixel * 5), static_cast<u8>(60 + pixel * 3), static_cast<u8>(200 - pixel * 4), 128};
		const std::array<Colour, 16> back = AVPE::BlockCompression::UnpackBlock(AVPE::BlockCompression::PackBlock(block));
		for (u32 pixel = 0; pixel < block.size(); pixel++)
		{
			for (u32 colour = 0; colour < 3; colour++)
				EXPECT_NEAR(back[pixel][colour], block[pixel][colour], 4);
			EXPECT_EQ(back[pixel][3], 128);
		}
	}

	TEST(BlockCompression, BlackStaysBlackAndClearStaysClear)
	{
		std::array<Colour, 16> block{};
		EXPECT_EQ(AVPE::BlockCompression::UnpackBlock(AVPE::BlockCompression::PackBlock(block)), block);
	}

	TEST(PictureNetwork, TakesOnlyItsOwnFile)
	{
		std::vector<u8> file = NetworkFile();
		ASSERT_EQ(file.size(), PictureNetwork::FileSize());
		file.pop_back();
		EXPECT_FALSE(PictureNetwork::Read(file).has_value());
	}

	// The same picture through PyTorch gave these.
	TEST(PictureNetwork, GivesWhatTheOriginalGives)
	{
		PictureNetwork::Picture picture{.width = 7, .height = 5, .colours = {}};
		for (u32 at = 0; at < 7 * 5 * 3; at++)
			picture.colours.push_back(static_cast<float>(at * 37 % 101) / 100.0f);
		const std::optional<PictureNetwork::Picture> made = PictureNetwork::Read(NetworkFile())->Enlarge(picture, Never);
		ASSERT_TRUE(made.has_value());
		ASSERT_EQ(made->width, 28u);
		ASSERT_EQ(made->height, 20u);
		EXPECT_NEAR(made->colours[(0 * 28 + 0) * 3 + 0], 0.0221f, 0.01f);
		EXPECT_NEAR(made->colours[(3 * 28 + 9) * 3 + 1], 0.3817f, 0.01f);
		EXPECT_NEAR(made->colours[(10 * 28 + 14) * 3 + 2], 0.3016f, 0.01f);
		EXPECT_NEAR(made->colours[(19 * 28 + 27) * 3 + 0], 0.6219f, 0.01f);
		EXPECT_NEAR(made->colours[(7 * 28 + 20) * 3 + 1], 0.4192f, 0.01f);
	}

	TEST(PictureNetwork, StopsWhenAsked)
	{
		const PictureNetwork::Picture picture{.width = 4, .height = 4, .colours = std::vector<float>(48)};
		EXPECT_FALSE(PictureNetwork::Read(NetworkFile())->Enlarge(picture, [] { return true; }).has_value());
	}

	TEST(TextureMaker, KeepsTheColourOfEveryPlaceAndHasNoSeam)
	{
		const TextureMaker::Texture texture = Waves(32);
		const std::vector<Colour> made = Maker().Enlarge(texture, Never).value();
		constexpr u32 Side = 32 * TextureMaker::Times;
		ASSERT_EQ(made.size(), Side * Side);
		int seam = 0;
		int inside = 0;
		for (u32 y = 0; y < Side; y++)
		{
			seam = std::max(seam, std::abs(made[y * Side][0] - made[y * Side + Side - 1][0]));
			for (u32 x = 0; x < Side; x++)
				EXPECT_EQ(made[y * Side + x][3], 128);
			for (u32 x = 1; x < Side; x++)
				inside = std::max(inside, std::abs(made[y * Side + x][0] - made[y * Side + x - 1][0]));
		}
		EXPECT_LE(seam, inside);
		for (u32 top = 0; top < 32; top += 8)
		{
			for (u32 left = 0; left < 32; left += 8)
			{
				double was = 0;
				double is = 0;
				for (u32 y = 0; y < 8; y++)
					for (u32 x = 0; x < 8; x++)
						was += texture.pixels[(top + y) * 32 + left + x][0] / 64.0;
				for (u32 y = 0; y < 32; y++)
					for (u32 x = 0; x < 32; x++)
						is += made[(top * 4 + y) * Side + left * 4 + x][0] / 1024.0;
				EXPECT_NEAR(was, is, 3.0);
			}
		}
	}

	TEST(TextureMaker, LeavesTakeNoColourFromWhatIsClear)
	{
		TextureMaker::Texture texture{.width = 16, .height = 16, .pixels = {}};
		for (u32 at = 0; at < 256; at++)
			texture.pixels.push_back(at % 16 < 8 ? Colour{20, 90, 20, 128} : Colour{255, 0, 255, 0});
		texture.use.cut_out = true;
		const std::vector<Colour> made = Maker().Enlarge(texture, Never).value();
		for (const Colour& pixel : made)
		{
			if (pixel[3] != 0)
				EXPECT_LE(pixel[0], 24);
		}
	}

	TEST(TextureMaker, GroundKeepsWhatIsUnderItsClearParts)
	{
		// A patch, solid in the middle and clear around. The game also draws it whole.
		constexpr u32 Side = 64;
		TextureMaker::Texture patch = Waves(Side);
		TextureMaker::Texture whole = patch;
		for (u32 at = 0; at < patch.pixels.size(); at++)
		{
			const bool inside = at % Side >= 16 && at % Side < 48 && at / Side >= 16 && at / Side < 48;
			patch.pixels[at][3] = inside ? 128 : 0;
		}
		const std::vector<Colour> made = Maker().Enlarge(patch, Never).value();
		const std::vector<Colour> as_whole = Maker().Enlarge(whole, Never).value();
		for (size_t at = 0; at < made.size(); at++)
			ASSERT_TRUE(std::equal(made[at].begin(), made[at].begin() + 3, as_whole[at].begin())) << at;
	}

	TEST(TextureUse, OneTextureUsedInTwoWaysIsTwo)
	{
		GIFRegCLAMP repeats{};
		GIFRegCLAMP ends{};
		ends.WMS = CLAMP_CLAMP;
		ends.WMT = CLAMP_CLAMP;
		GIFRegTEST leaves{};
		leaves.ATE = 1;
		leaves.ATST = ATST_GREATER;
		leaves.AREF = AVPE::LeafEdges::Half;
		leaves.AFAIL = AFAIL_FB_ONLY;
		std::set<u32> numbers{TextureUse::None};
		for (const GIFRegCLAMP& clamp : {repeats, ends})
			for (const GIFRegTEST& test : {GIFRegTEST{}, leaves})
				numbers.insert(TextureUse::Of(clamp, test).Number());
		EXPECT_EQ(numbers.size(), 5u);
	}

	TEST(TextureMaker, OnlyWhatRepeatsTakesFromTheOtherSide)
	{
		// Dark on the left, bright on the right.
		TextureMaker::Texture texture{.width = 32, .height = 32, .pixels = {}};
		for (u32 at = 0; at < 32 * 32; at++)
			texture.pixels.push_back(at % 32 < 16 ? Colour{20, 20, 20, 128} : Colour{220, 220, 220, 128});
		const auto left_side = [&texture] {
			const std::vector<Colour> made = Maker().Enlarge(texture, Never).value();
			return made[static_cast<size_t>(64) * 128][0];
		};
		const int repeating = left_side();
		texture.use.repeats_across = false;
		EXPECT_GT(repeating, left_side());
	}

	TEST(WorldTextures, WhatAnotherVersionKeptGoes)
	{
		const std::filesystem::path folder = AVPE_TEST_SCRATCH_ROOT "/world-textures-of-old";
		std::filesystem::remove_all(folder);
		const std::string now = std::to_string(WorldTextures::Version);
		for (const std::string& name : {std::string("3"), now, std::string("the-players")})
		{
			std::filesystem::create_directories(folder / name);
			std::ofstream(folder / name / "a.tex") << "a";
		}
		WorldTextures textures;
		textures.Use(folder.string(), AVPE_TEST_RESOURCES "/avpe/picture-network.dat");
		EXPECT_FALSE(std::filesystem::exists(folder / "3"));
		EXPECT_TRUE(std::filesystem::exists(folder / now / "a.tex"));
		EXPECT_TRUE(std::filesystem::exists(folder / "the-players" / "a.tex"));
	}

	TEST(WorldTextures, AFileComesBackAsItWasAndADamagedOneDoesNot)
	{
		const TextureMaker::Made made = Maker().Make(Waves(16), Never).value();
		EXPECT_EQ(made.blocks.size(), TextureMaker::SizeOf(16, 16));
		EXPECT_EQ(made.alpha, (std::pair<u8, u8>{128, 128}));
		std::vector<u8> file = WorldTextures::ToFile(made);
		const std::optional<TextureMaker::Made> back = WorldTextures::FromFile(file);
		ASSERT_TRUE(back.has_value());
		EXPECT_EQ(back->blocks, made.blocks);
		file.pop_back();
		EXPECT_FALSE(WorldTextures::FromFile(file).has_value());
		EXPECT_FALSE(WorldTextures::FromFile({}).has_value());
	}

	TEST(WorldTextures, WhatWasAskedForIsMadeAndKept)
	{
		const std::string folder = AVPE_TEST_SCRATCH_ROOT "/world-textures";
		std::filesystem::remove_all(folder);
		WorldTextures textures;
		textures.Use(folder, AVPE_TEST_RESOURCES "/avpe/picture-network.dat");
		textures.TurnOn(true);
		EXPECT_FALSE(textures.Find("waves").has_value());
		textures.Ask("waves", Waves(16));
		EXPECT_TRUE(textures.IsAsked("waves"));
		// While the game is late it is only put off.
		textures.Rest(WorldTextures::RestWhenLate);
		EXPECT_TRUE(textures.Rests());
		std::vector<WorldTextures::Finished> finished;
		for (u32 wait = 0; wait < 1000 && finished.empty(); wait++)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			finished = textures.TakeFinished();
		}
		ASSERT_EQ(finished.size(), 1u);
		EXPECT_EQ(finished[0].name, "waves");
		EXPECT_EQ(textures.Find("waves")->blocks, finished[0].made.blocks);
	}
} // namespace
