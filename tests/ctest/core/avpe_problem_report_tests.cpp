#include "AVPE/ProblemReport.h"

#include <gtest/gtest.h>

#include <string>

// A long evening's log goes along with how the program began and with what it wrote last, and without where the player keeps the disc.
TEST(ProblemReportTest, TheLogKeepsBothEndsAndNotWhereTheDiscIs)
{
	std::string log = "Loading /mnt/games of mine/Extinction.chd\n";
	while (log.size() < 3 * 1024 * 1024)
		log += "a line of the game\n";
	log += "the last line\n";
	const std::string part = AVPE::ProblemReport::PartsOf(log, "/mnt/games of mine/Extinction.chd");
	EXPECT_TRUE(part.starts_with("Loading Extinction.chd\na line of the game\n"));
	EXPECT_TRUE(part.ends_with("a line of the game\nthe last line\n"));
	EXPECT_LT(part.size(), 1200u * 1024);

	EXPECT_EQ(AVPE::ProblemReport::PartsOf(R"(C:\Mine\E.chd and C:/Mine/E.chd)", R"(C:\Mine\E.chd)"), "E.chd and E.chd");
}
