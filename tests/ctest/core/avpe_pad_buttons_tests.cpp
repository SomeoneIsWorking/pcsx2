#include "AVPE/PadButtons.h"

#include <gtest/gtest.h>

namespace
{
	using AVPE::PadButton;
	using AVPE::PadButtons;
	using AVPE::PadFamily;

	TEST(PadButtonsTest, EachButtonHasTheNameThatStandsThere)
	{
		// The one nearest the player confirms on all of them.
		EXPECT_EQ(PadButtons::Label(PadButton::Cross, PadFamily::Xbox), "A");
		EXPECT_EQ(PadButtons::Label(PadButton::Cross, PadFamily::Nintendo), "B");
		EXPECT_EQ(PadButtons::Label(PadButton::Cross, PadFamily::PlayStation), "");
		EXPECT_EQ(PadButtons::Label(PadButton::R2, PadFamily::Xbox360), "RT");
		EXPECT_EQ(PadButtons::Label(PadButton::R2, PadFamily::Nintendo), "ZR");
		EXPECT_EQ(PadButtons::Label(PadButton::R2, PadFamily::PlayStation3), "R2");
		EXPECT_EQ(PadButtons::Label(PadButton::Left, PadFamily::Xbox), "");
	}

	TEST(PadButtonsTest, AnUnknownControllerCountsAsTheMostCommon)
	{
		EXPECT_EQ(PadButtons::FamilyOf(SDL_GAMEPAD_TYPE_UNKNOWN), PadFamily::Xbox360);
		EXPECT_EQ(PadButtons::FamilyOf(SDL_GAMEPAD_TYPE_PS5), PadFamily::PlayStation);
		PadButtons::See(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO);
		EXPECT_EQ(PadButtons::StartName(PadButtons::Family()), "+");
		PadButtons::See(SDL_GAMEPAD_TYPE_UNKNOWN);
	}
} // namespace
