// The files only the player can bring: the game's disc and the console's BIOS. Fork-local.

#include "AVPE/PlayerFiles.h"

#include "AVPE/GameIdentity.h"
#include "CDVD/CDVD.h"
#include "CDVD/CDVDcommon.h"
#include "ps2/BiosTools.h"

#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/StringUtil.h"

#include <fmt/format.h>

namespace AVPE::PlayerFiles
{
	// The largest console's own is 4 MB; a disc is never this small.
	static constexpr s64 LargestBios = 16 * 1024 * 1024;

	static bool IsConsoleBios(const std::string& path)
	{
		u32 version = 0;
		u32 region = 0;
		std::string description;
		std::string zone;
		return IsBIOS(path.c_str(), version, description, region, zone);
	}

	static Judgement JudgeDisc(const std::string& path, const std::string& name)
	{
		CDVD = &CDVDapi_Iso;
		Error error;
		if (!CDVD->open(path, &error))
			return {.reason = fmt::format("{} is neither a disc image this game can read nor a PS2 BIOS.", name)};
		std::string serial;
		u32 program_sum = 0;
		DoCDVDdetectDiskType();
		cdvdGetDiscInfo(&serial, nullptr, nullptr, &program_sum, nullptr);
		DoCDVDclose();

		const std::string refusal = WhyNotTheDisc(serial, program_sum);
		if (!refusal.empty())
			return {.reason = fmt::format("{}: {}", name, refusal)};
		return {.kind = Kind::Disc};
	}

	Judgement Judge(const std::string& path)
	{
		const std::string name(Path::GetFileName(path));
		const s64 size = FileSystem::GetPathFileSize(path.c_str());
		if (size <= 0)
			return {.reason = fmt::format("{} could not be read.", name)};

		const std::string ending = StringUtil::toLower(Path::GetExtension(path));
		if (ending == "cue")
			return {.reason = fmt::format("{} only describes the disc. Choose the .bin file beside it.", name)};
		if (ending == "zip" || ending == "7z" || ending == "rar")
			return {.reason = fmt::format("{} is an archive. Unpack it, then choose the disc image in it.", name)};

		if (size > LargestBios)
			return JudgeDisc(path, name);
		if (IsConsoleBios(path))
			return {.kind = Kind::Bios};
		return {.reason = fmt::format("{} is neither a disc image nor a PS2 BIOS.", name)};
	}

	std::string WhyNotTheDisc(const std::string_view serial, const u32 program_sum)
	{
		if (serial.empty())
			return "this is not a PS2 game disc.";
		if (serial != GameIdentity::Serial)
			return fmt::format("this disc is {}. The game needs {}, {}.", serial, GameIdentity::Serial, GameIdentity::Edition);
		if (program_sum != GameIdentity::ProgramSum)
			return fmt::format("this is {}, but its program was changed or is damaged. Use an unchanged copy of your disc.", serial);
		return {};
	}

	bool KeepBios(const std::string& source, const std::string& folder, std::string* const name, Error* const error)
	{
		*name = Path::GetFileName(source);
		const std::string kept = Path::Combine(folder, *name);
		if (Path::RealPath(kept) == Path::RealPath(source))
			return true;
		if (!FileSystem::EnsureDirectoryExists(folder.c_str(), true, error))
			return false;
		const std::optional<std::vector<u8>> bytes = FileSystem::ReadBinaryFile(source.c_str());
		if (!bytes.has_value())
		{
			Error::SetStringFmt(error, "{} could not be read", *name);
			return false;
		}
		if (!FileSystem::WriteBinaryFile(kept.c_str(), bytes->data(), bytes->size()))
		{
			Error::SetStringFmt(error, "{} could not be written", kept);
			return false;
		}
		return true;
	}
} // namespace AVPE::PlayerFiles
