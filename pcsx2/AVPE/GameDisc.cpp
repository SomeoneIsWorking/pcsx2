// Tells the one disc this port runs from anything else. Fork-local.

#include "AVPE/GameDisc.h"

#include "CVS2/GameIdentity.h"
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

	static DiscRefusal JudgeDisc(const std::string& path, const std::string& name)
	{
		CDVD = &CDVDapi_Iso;
		Error error;
		if (!CDVD->open(path, &error))
			return {.reason = fmt::format("{} is no disc image this game can read.", name)};
		std::string serial;
		u32 program_sum = 0;
		DoCDVDdetectDiskType();
		cdvdGetDiscInfo(&serial, nullptr, nullptr, &program_sum, nullptr);
		const bool cut_short = IsCutShort();
		DoCDVDclose();
		if (cut_short)
			return {.reason = fmt::format("{}: this copy of the disc is not whole. Copy it again.", name), .kind = DiscRefusal::Kind::NotWhole};
		const std::string reason = WhyNotTheDisc(serial, program_sum);
		return reason.empty() ? DiscRefusal{} : DiscRefusal{.reason = fmt::format("{}: {}", name, reason)};
	}

	DiscRefusal WhyNotTheDisc(const std::string& path)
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
			return {.reason = fmt::format("{} is a PS2 BIOS. Only the game disc is needed.", name)};
		return {.reason = fmt::format("{} is no disc image.", name)};
	}

	std::string WhyNotTheDisc(const std::string_view serial, const u32 program_sum)
	{
		if (serial.empty())
			return "this is not a PS2 game disc.";
		if (serial != CVS2::GameIdentity::Serial)
			return fmt::format("this disc is {}. The game needs {}, {}.", serial, CVS2::GameIdentity::Serial, CVS2::GameIdentity::Edition);
		if (program_sum != CVS2::GameIdentity::ProgramSum)
			return fmt::format("this is {}, but its program was changed or is damaged. Use an unchanged copy of the disc.", serial);
		return {};
	}
} // namespace AVPE::GameDisc
