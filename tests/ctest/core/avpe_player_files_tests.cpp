#include "AVPE/GameIdentity.h"
#include "AVPE/PlayerDataFolder.h"
#include "AVPE/PlayerFiles.h"

#include "common/Error.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

namespace
{
	namespace PlayerFiles = AVPE::PlayerFiles;
	namespace GameIdentity = AVPE::GameIdentity;
	using PlayerFiles::Kind;

	std::filesystem::path FreshFolder()
	{
		const std::filesystem::path folder = std::filesystem::path(AVPE_TEST_SCRATCH_ROOT) / "player-files";
		std::filesystem::remove_all(folder);
		std::filesystem::create_directories(folder);
		return folder;
	}

	std::string Write(const std::filesystem::path& path, const std::string& bytes)
	{
		std::ofstream(path, std::ios::binary) << bytes;
		return path.string();
	}

	// One entry of the directory a console's ROM begins with.
	std::string RomEntry(const std::string& name, const u32 size)
	{
		std::string entry = name;
		entry.resize(12);
		for (u32 shift = 0; shift < 32; shift += 8)
			entry.push_back(static_cast<char>(size >> shift));
		return entry;
	}

	std::string SmallestBios()
	{
		std::string rom = RomEntry("RESET", 0x40) + RomEntry("ROMVER", 0x10) + RomEntry("", 0);
		rom.resize(0x40);
		return rom + "0160AC20020207\n";
	}

	TEST(PlayerFiles, OnlyTheUnchangedDiscOfThisEditionIsTaken)
	{
		EXPECT_EQ(PlayerFiles::WhyNotTheDisc(GameIdentity::Serial, GameIdentity::ProgramSum), "");
		EXPECT_NE(PlayerFiles::WhyNotTheDisc(GameIdentity::Serial, 1).find("changed"), std::string::npos);
		EXPECT_NE(PlayerFiles::WhyNotTheDisc("SLES-12345", GameIdentity::ProgramSum).find("SLES-12345"), std::string::npos);
		EXPECT_NE(PlayerFiles::WhyNotTheDisc("", 0), "");
	}

	TEST(PlayerFiles, ABiosIsKnownByWhatItHolds)
	{
		const std::filesystem::path folder = FreshFolder();
		EXPECT_EQ(PlayerFiles::Judge(Write(folder / "anything.dat", SmallestBios())).kind, Kind::Bios);
		const PlayerFiles::Judgement other = PlayerFiles::Judge(Write(folder / "bios.bin", std::string(64, 'x')));
		EXPECT_EQ(other.kind, Kind::Neither);
		EXPECT_NE(other.reason.find("bios.bin"), std::string::npos);
	}

	TEST(PlayerFiles, AFileThatOnlyLeadsToTheDiscSaysWhatToChoose)
	{
		const std::filesystem::path folder = FreshFolder();
		EXPECT_NE(PlayerFiles::Judge(Write(folder / "game.CUE", "FILE")).reason.find(".bin"), std::string::npos);
		EXPECT_NE(PlayerFiles::Judge(Write(folder / "game.zip", "PK")).reason.find("Unpack"), std::string::npos);
		EXPECT_NE(PlayerFiles::Judge((folder / "gone.chd").string()).reason, "");
	}

	TEST(PlayerFiles, TheBiosIsCopiedAndThePlayersFileLeftAlone)
	{
		const std::filesystem::path folder = FreshFolder();
		const std::string source = Write(folder / "mine.bin", SmallestBios());
		std::string name;
		Error error;
		ASSERT_TRUE(PlayerFiles::KeepBios(source, (folder / "kept").string(), &name, &error)) << error.GetDescription();
		EXPECT_EQ(name, "mine.bin");
		std::ifstream kept(folder / "kept" / name, std::ios::binary);
		EXPECT_EQ(std::string(std::istreambuf_iterator<char>(kept), {}), SmallestBios());
		EXPECT_TRUE(std::filesystem::exists(source));
		// A BIOS already in the folder is only named.
		EXPECT_TRUE(PlayerFiles::KeepBios((folder / "kept" / name).string(), (folder / "kept").string(), &name, &error));
		EXPECT_FALSE(PlayerFiles::KeepBios((folder / "gone.bin").string(), (folder / "kept").string(), &name, &error));
	}

	TEST(PlayerDataFolder, IsTheSystemsOwnUnlessALauncherNamesOne)
	{
		std::map<std::string, std::string> set;
		const auto environment = [&set](const char* const name) -> const char* {
			const auto found = set.find(name);
			return found == set.end() ? nullptr : found->second.c_str();
		};
		EXPECT_EQ(AVPE::PlayerDataFolder::Find(environment), "");
#ifdef __linux__
		set["HOME"] = "/home/player";
		EXPECT_EQ(AVPE::PlayerDataFolder::Find(environment), "/home/player/.local/share/AVPE");
		set["XDG_DATA_HOME"] = "not/absolute";
		EXPECT_EQ(AVPE::PlayerDataFolder::Find(environment), "/home/player/.local/share/AVPE");
		set["XDG_DATA_HOME"] = "/data";
		EXPECT_EQ(AVPE::PlayerDataFolder::Find(environment), "/data/AVPE");
		set["RECOMPLAUNCHER_DATA"] = "/launcher/recompdata";
		EXPECT_EQ(AVPE::PlayerDataFolder::Find(environment), "/launcher/recompdata");
#endif
	}
} // namespace
