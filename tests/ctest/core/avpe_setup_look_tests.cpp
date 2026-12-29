#include "AVPE/SetupLook.h"

#include "Config.h"

#include "common/Image.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>

namespace
{
	// The files themselves are checked in the port's tests/test_setup_screen.py; these stand in for them.
	class SetupLookTest : public testing::Test
	{
	protected:
		void SetUp() override
		{
			const std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
			m_folder = std::filesystem::path(AVPE_TEST_SCRATCH_ROOT) / ("setup-look-" + name);
			std::filesystem::create_directories(m_folder / "avpe" / "setup");
			for (const char* const drawing : {"disc", "disc-bad", "disc-gone", "disc-start", "sky", "flare"})
				Write(std::string(drawing) + ".svg", Svg(120, 120));
			Write("land.svg", Svg(256, 56));
			Write("parts.svg", Svg(672, 192));
			Write("setup.rml", "{serial} {image-crc} {program} {program-crc}");
			Write("setup.rcss", "#disc { width: 1dp; }");
			m_resources = std::exchange(EmuFolders::Resources, m_folder.string());
		}

		void TearDown() override
		{
			EmuFolders::Resources = m_resources;
			std::filesystem::remove_all(m_folder);
		}

		static std::string Svg(const int width, const int height)
		{
			const std::string size = " width=\"" + std::to_string(width) + "\" height=\"" + std::to_string(height) + "\"";
			return "<svg xmlns=\"http://www.w3.org/2000/svg\"" + size + "><rect" + size + " fill=\"#ff8000\"/></svg>";
		}

		void Write(const std::string& name, const std::string& text) const
		{
			std::ofstream(m_folder / "avpe" / "setup" / name, std::ios::binary) << text;
		}

		static RGBA8Image Picture(const AVPE::SetupLook& look, const std::string& name)
		{
			RGBA8Image image;
			const auto found = std::ranges::find(look.pictures, name, &AVPE::SetupLook::File::name);
			if (found != look.pictures.end())
				image.LoadFromBuffer(name.c_str(), found->bytes.data(), found->bytes.size());
			return image;
		}

		std::filesystem::path m_folder;
		std::string m_resources;
	};

	TEST_F(SetupLookTest, TheDiscsNumbersStandInTheDocument)
	{
		const std::optional<AVPE::SetupLook> look = AVPE::SetupLook::Load(1200);
		ASSERT_TRUE(look.has_value());
		EXPECT_EQ(look->document, "SLUS-20147 466A3F61 SLUS_201.47 969C7BEA");
		EXPECT_EQ(look->stylesheet, "#disc { width: 1dp; }");
	}

	TEST_F(SetupLookTest, PicturesAreDrawnForTheScreenAndTheButtonsAreNot)
	{
		const std::optional<AVPE::SetupLook> look = AVPE::SetupLook::Load(1200);
		ASSERT_TRUE(look.has_value());
		// A tenth of the real file's size, so a tenth of the 960 the disc has there.
		const RGBA8Image disc = Picture(*look, "disc.png");
		ASSERT_EQ(disc.GetWidth(), 96u);
		EXPECT_EQ(disc.GetPixel(48, 48) & 0xFFFFFFu, 0x0080FFu);
		EXPECT_EQ(Picture(*look, "parts.png").GetWidth(), 672u);
	}

	TEST_F(SetupLookTest, WithoutAFileThereIsNoLook)
	{
		std::filesystem::remove(m_folder / "avpe" / "setup" / "disc-gone.svg");
		EXPECT_FALSE(AVPE::SetupLook::Load(1200).has_value());
	}
} // namespace
