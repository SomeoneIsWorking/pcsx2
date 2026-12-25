#include "AVPE/Firmware.h"
#include "AVPE/RomCover.h"

#include <gtest/gtest.h>

TEST(Firmware, AServiceTheRomLacksIsNamed)
{
	using AVPE::Firmware::ComplaintIn;
	EXPECT_EQ(ComplaintIn("[openbios:ee] unsupported syscall=00000040 epc=002bc000\n"),
		"[openbios:ee] unsupported syscall=00000040 epc=002bc000 (CreateSema)");
	// From an interrupt, by its negative number.
	EXPECT_NE(ComplaintIn("[openbios:ee] unsupported syscall=ffffffc0 epc=0\n")->find("(CreateSema)"), std::string::npos);
	EXPECT_NE(ComplaintIn("[openbios:ee] unsupported syscall=00000130 epc=0\n")->find("(unknown)"), std::string::npos);
	EXPECT_EQ(ComplaintIn("[openbios:iop] fatal: no runnable thread\n"), "[openbios:iop] fatal: no runnable thread");
}

TEST(Firmware, WhatTheGamePrintsIsNoComplaint)
{
	EXPECT_FALSE(AVPE::Firmware::ComplaintIn("[openbios:ee] OpenPS2BIOS 0.8 ready\n").has_value());
	EXPECT_FALSE(AVPE::Firmware::ComplaintIn("unsupported texture\n").has_value());
}

TEST(RomCover, TheRomsOwnScreenIsKnownByItsFirstLookAtTheDrive)
{
	using AVPE::RomCover;
	EXPECT_TRUE(RomCover::IsItsOwnScreen("[openbios:osd] drive 000000ff\n"));
	EXPECT_FALSE(RomCover::IsItsOwnScreen("[openbios:ee] starting EELOAD\n"));
	EXPECT_FALSE(RomCover::IsItsOwnScreen("a game that prints drive 0\n"));
}
