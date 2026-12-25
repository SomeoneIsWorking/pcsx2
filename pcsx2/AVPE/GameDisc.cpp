// Tells the one disc this port runs from anything else. Fork-local.

#include "AVPE/GameDisc.h"

#include "AVPE/GameIdentity.h"
#include "CDVD/CDVD.h"
#include "CDVD/CDVDcommon.h"
#include "CDVD/IsoReader.h"
#include "ps2/BiosTools.h"

#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/StringUtil.h"

#include <fmt/format.h>

namespace AVPE::GameDisc
{
	// The largest console's own is 4 MB; a disc is never this small.
	static constexpr s64 LargestBios = 16 * 1024 * 1024;

	// Copies of a CD may lack the empty sectors behind the last track, 150 of them; a copy that broke off lacks far more.
	static constexpr u32 SectorsToSpare = 300;

	static bool IsConsoleBios(const std::string& path)
	{
		u32 version = 0;
		u32 region = 0;
		std::string description;
		std::string zone;
		return IsBIOS(path.c_str(), version, description, region, zone);
	}

	// The disc says how long it is. Its program can be whole in a copy that broke off later.
	static bool IsCutShort()
	{
		IsoReader reader;
		cdvdTD track{};
		return reader.Open() && CDVD->getTD(0, &track) == 0 && static_cast<u64>(track.lsn) + SectorsToSpare < reader.GetPVD().total_sectors_le;
	}

	static std::string JudgeDisc(const std::string& path, const std::string& name)
	{
		CDVD = &CDVDapi_Iso;
		Error error;
		if (!CDVD->open(path, &error))
			return fmt::format("{} is no disc image this game can read.", name);
		std::string serial;
		u32 program_sum = 0;
		DoCDVDdetectDiskType();
		cdvdGetDiscInfo(&serial, nullptr, nullptr, &program_sum, nullptr);
		const std::string refusal = IsCutShort() ? "this copy of the disc is not whole. Copy it again." : WhyNotTheDisc(serial, program_sum);
		DoCDVDclose();
		return refusal.empty() ? refusal : fmt::format("{}: {}", name, refusal);
	}

	std::string WhyNotTheDisc(const std::string& path)
	{
		const std::string name(Path::GetFileName(path));
		const s64 size = FileSystem::GetPathFileSize(path.c_str());
		if (size <= 0)
			return fmt::format("{} could not be read.", name);

		const std::string ending = StringUtil::toLower(Path::GetExtension(path));
		if (ending == "cue")
			return fmt::format("{} only describes the disc. Choose the .bin file beside it.", name);
		if (ending == "zip" || ending == "7z" || ending == "rar")
			return fmt::format("{} is an archive. Unpack it, then choose the disc image in it.", name);

		if (size > LargestBios)
			return JudgeDisc(path, name);
		if (IsConsoleBios(path))
			return fmt::format("{} is a PS2 BIOS. Only the game disc is needed.", name);
		return fmt::format("{} is no disc image.", name);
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
} // namespace AVPE::GameDisc
