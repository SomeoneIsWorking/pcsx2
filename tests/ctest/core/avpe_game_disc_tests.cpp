#include "AVPE/GameIdentity.h"
#include "AVPE/PlayerDataFolder.h"
#include "AVPE/DiscToStart.h"
#include "AVPE/GameDisc.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

namespace
{
	namespace GameDisc = AVPE::GameDisc;
	namespace GameIdentity = AVPE::GameIdentity;

	std::filesystem::path FreshFolder()
	{
		const std::filesystem::path folder = std::filesystem::path(AVPE_TEST_SCRATCH_ROOT) / "game-disc";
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

	TEST(GameDisc, OnlyTheUnchangedDiscOfThisEditionIsTaken)
	{
		EXPECT_EQ(GameDisc::WhyNotTheDisc(GameIdentity::Serial, GameIdentity::ProgramSum), "");
		EXPECT_NE(GameDisc::WhyNotTheDisc(GameIdentity::Serial, 1).find("changed"), std::string::npos);
		EXPECT_NE(GameDisc::WhyNotTheDisc("SLES-12345", GameIdentity::ProgramSum).find("SLES-12345"), std::string::npos);
		EXPECT_NE(GameDisc::WhyNotTheDisc("", 0), "");
	}

	TEST(GameDisc, WhatIsNoDiscIsRefusedByWhatItHolds)
	{
		const std::filesystem::path folder = FreshFolder();
		EXPECT_NE(GameDisc::WhyNotTheDisc(Write(folder / "anything.dat", SmallestBios())).reason.find("Only the game disc"), std::string::npos);
		EXPECT_NE(GameDisc::WhyNotTheDisc(Write(folder / "disc.iso", std::string(64, 'x'))).reason.find("disc.iso"), std::string::npos);
	}

	TEST(GameDisc, AFileThatOnlyLeadsToTheDiscSaysWhatToChoose)
	{
		const std::filesystem::path folder = FreshFolder();
		EXPECT_NE(GameDisc::WhyNotTheDisc(Write(folder / "game.CUE", "FILE")).reason.find(".bin"), std::string::npos);
		EXPECT_NE(GameDisc::WhyNotTheDisc(Write(folder / "game.zip", "PK")).reason.find("Unpack"), std::string::npos);
		EXPECT_TRUE(GameDisc::WhyNotTheDisc((folder / "gone.chd").string()));
	}

	TEST(DiscToStart, EveryDiscIsJudgedAndARefusalSaysWhy)
	{
		using AVPE::DiscRefusal;
		using AVPE::DiscToStart;
		const auto exists = [](const std::string& disc) { return disc != "gone.chd"; };
		const auto why_not = [](const std::string& disc) { return DiscRefusal{.reason = disc == "good.chd" ? "" : disc + " is no disc image."}; };
		const auto find = [&](const std::string& named, const std::string& kept) { return DiscToStart::Find(named, kept, exists, why_not); };

		EXPECT_EQ(find("good.chd", "bad.chd").disc, "good.chd");
		EXPECT_EQ(find("", "good.chd").disc, "good.chd");
		// A bad file on the program's icon is not passed over in silence for the one of the last time.
		EXPECT_EQ(find("bad.iso", "good.chd").disc, "");
		EXPECT_EQ(find("bad.iso", "good.chd").refusal.reason, "bad.iso is no disc image.");
		// One that was replaced since.
		EXPECT_EQ(find("", "bad.chd").disc, "");
		EXPECT_EQ(find("", "bad.chd").refusal.reason, "bad.chd is no disc image.");
		EXPECT_EQ(find("", "gone.chd").refusal.reason, "The game disc is no longer at gone.chd.");
		EXPECT_EQ(find("", "gone.chd").refusal.kind, DiscRefusal::Kind::Gone);
		EXPECT_EQ(find("", "bad.chd").refusal.kind, DiscRefusal::Kind::Wrong);
		EXPECT_EQ(find("", "").disc, "");
		EXPECT_EQ(find("", "").refusal.reason, "");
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
