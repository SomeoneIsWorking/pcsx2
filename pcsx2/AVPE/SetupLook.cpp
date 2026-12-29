// The setup screen's own look: a document, its stylesheet and pictures, from the program's resources. Fork-local.

#include "AVPE/SetupLook.h"

#include "AVPE/GameIdentity.h"
#include "AVPE/SvgArt.h"
#include "Config.h"

#include "common/FileSystem.h"
#include "common/Image.h"
#include "common/Path.h"
#include "common/StringUtil.h"

#include <fmt/format.h>
#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <future>
#include <utility>

namespace AVPE
{
	namespace
	{
		struct Drawing
		{
			const char* name;
			// The picture's height of the screen's, as setup.rcss shows it. Zero for what is always drawn in its own units:
			// the stylesheet counts the pixels of the sheet with the buttons.
			float share;
			// In the file's units.
			float height;
			// Beyond this no more is seen in it.
			float most;
		};
		constexpr std::array Drawings = {
			Drawing{"disc", 0.8f, 1200.0f, 2.0f},
			Drawing{"disc-bad", 0.8f, 1200.0f, 2.0f},
			Drawing{"disc-gone", 0.8f, 1200.0f, 2.0f},
			Drawing{"disc-start", 0.8f, 1200.0f, 2.0f},
			Drawing{"land", 0.519f, 560.0f, 2.0f},
			Drawing{"sky", 1.0f, 1080.0f, 1.0f},
			Drawing{"flare", 1.3f, 1200.0f, 0.5f},
			Drawing{"parts", 0.0f, 192.0f, 1.0f},
		};

		std::optional<std::string> Read(const std::string& name)
		{
			return FileSystem::ReadFileToString(Path::Combine(EmuFolders::Resources, "avpe/setup/" + name).c_str());
		}

		std::optional<SetupLook::File> Draw(const Drawing& drawing, const int screen_height)
		{
			const float scale = drawing.share == 0.0f ? 1.0f : std::min(drawing.most, drawing.share * static_cast<float>(screen_height) / drawing.height);
			const std::optional<std::string> svg = Read(fmt::format("{}.svg", drawing.name));
			std::optional<SvgArt::Pixels> pixels = SvgArt::Rasterize(svg.value_or(std::string()), scale);
			if (!pixels.has_value())
				return std::nullopt;
			SetupLook::File file{.name = fmt::format("{}.png", drawing.name)};
			const RGBA8Image image(static_cast<u32>(pixels->width), static_cast<u32>(pixels->height), std::move(pixels->data));
			// Nobody keeps the file: it is not packed, which would take longer than drawing it.
			const std::optional<std::vector<u8>> png = image.SaveToBuffer(file.name.c_str(), 0);
			if (!png.has_value())
				return std::nullopt;
			file.bytes.assign(png->begin(), png->end());
			return file;
		}
	} // namespace

	std::optional<SetupLook> SetupLook::Load(const int screen_height)
	{
		std::array<std::future<std::optional<File>>, Drawings.size()> drawn;
		std::transform(Drawings.begin(), Drawings.end(), drawn.begin(),
			[screen_height](const Drawing& drawing) { return std::async(std::launch::async, Draw, drawing, screen_height); });

		SetupLook look;
		look.document = Read("setup.rml").value_or(std::string());
		look.stylesheet = Read("setup.rcss").value_or(std::string());
		bool whole = !look.document.empty() && !look.stylesheet.empty();
		for (auto& file : drawn)
		{
			std::optional<File> picture = file.get();
			whole = whole && picture.has_value();
			if (picture.has_value())
				look.pictures.push_back(std::move(*picture));
		}
		if (!whole)
		{
			lucent::error("avpe-setup", "the setup screen's own look is not whole");
			return std::nullopt;
		}
		const std::array words = {
			std::pair{"{serial}", std::string(GameIdentity::Serial)},
			std::pair{"{program}", std::string(GameIdentity::ProgramName)},
			std::pair{"{image-crc}", fmt::format("{:08X}", GameIdentity::ImageCrc32)},
			std::pair{"{program-crc}", fmt::format("{:08X}", GameIdentity::ProgramCrc32)},
		};
		for (const auto& [place, word] : words)
			StringUtil::ReplaceAll(&look.document, place, word);
		return look;
	}
} // namespace AVPE
