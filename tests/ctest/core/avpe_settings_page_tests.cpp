#include "AVPE/KeyBindings.h"
#include "AVPE/MissionHud.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/SettingsPage.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <map>
#include <string>
#include <vector>

namespace
{
	using AVPE::MissionHudModel;
	using AVPE::NativeDrawnItems;
	using AVPE::PlayerSetting;
	using AVPE::PlayerSettings;
	using AVPE::SettingsPage;
	namespace Symbol = AVPE::Symbol;

	constexpr u32 Front = 0x01000000;
	constexpr u32 Opener = 0x01001000;
	constexpr u32 Options = 0x01002000;
	constexpr u32 Back = 0x01003000;
	constexpr u32 Audio = 0x01004000;
	constexpr u32 Cheats = 0x01005000;
	constexpr u32 Made = 0x01006000;
	constexpr u32 Page = 0x01007000;
	constexpr u32 OptionsData = 0x01010000;
	constexpr u32 OptionsFields = 0x01011000;
	constexpr u32 AudioData = 0x01012000;
	constexpr u32 AudioFields = 0x01013000;
	constexpr u32 OptionsName = 0xFEF3D2A9;

	class SettingsPageTest : public testing::Test
	{
	protected:
		void Item(const u32 item, const u32 next, const u32 vtable, const u32 name, const float y, const bool shown = true)
		{
			words[item] = vtable;
			words[item + SettingsPage::NameOffset] = name;
			words[item + MissionHudModel::NextSiblingOffset] = next;
			words[item + SettingsPage::PosOffset] = std::bit_cast<u32>(410.0f);
			words[item + SettingsPage::PosOffset + 4] = std::bit_cast<u32>(y);
			words[item + SettingsPage::FlagsOffset] = shown ? 0x81C : 0x818;
		}

		SettingsPageTest()
		{
			words[Front + MissionHudModel::FirstChildOffset] = Opener;
			words[Opener + SettingsPage::ActionDataOffset] = OptionsData;
			words[OptionsData + SettingsPage::DataNameOffset] = OptionsName;
			words[OptionsData + SettingsPage::DataFieldsOffset] = OptionsFields;
			// A field of the menu's own, eight bytes long, then the Audio item.
			words[OptionsFields] = 0x1234;
			words[OptionsFields + 4] = 0x04000008;
			words[OptionsFields + 16] = SettingsPage::ChildField;
			words[OptionsFields + 20] = 0x01000004;
			words[OptionsFields + 24] = AudioData;
			words[AudioData + SettingsPage::DataNameOffset] = SettingsPage::AudioName;
			words[AudioData + SettingsPage::DataClassOffset] = 0xE1E24F29;
			words[AudioData + SettingsPage::DataFieldsOffset] = AudioFields;
			words[Options + SettingsPage::NameOffset] = OptionsName;
			words[Options + SettingsPage::ParentOffset] = Front;
			words[Options + MissionHudModel::FirstChildOffset] = Cheats;
			Item(Cheats, Back, Symbol::__vt__12GCheatButton, 1, 225.0f, false);
			Item(Back, Audio, Symbol::__vt__20GNonCursorableButton, 2, 375.0f);
			words[Back + SettingsPage::PosOffset] = 0;
			Item(Audio, 0, Symbol::__vt__11GMenuButton, SettingsPage::AudioName, 185.0f);
		}

		// As the item opens it.
		void OpenPage()
		{
			words[Page + SettingsPage::NameOffset] = OptionsName;
			words[Page + SettingsPage::ParentOffset] = Options;
			words[Page + MissionHudModel::FirstChildOffset] = Cheats;
			page.Step(guest, Page, true);
		}

		static AVPE::NormalizedPoint At(const size_t target, const float share)
		{
			const AVPE::DisplayRect area = SettingsPage::Targets(Display)[target].area;
			return {(area.left + share * (area.right - area.left)) / 1280.0f, (area.top + area.bottom) / 1440.0f};
		}

		static constexpr AVPE::DisplayRect Display{0.0f, 0.0f, 1280.0f, 720.0f};
		std::map<u32, u32> words;
		SettingsPage::Guest guest{
			.read = {.word = [this](const u32 address, u32* value) { *value = words[address]; return true; },
				.is_object = [](const u32 address) { return address != 0; },
				.is_address = [](const u32 address) { return address != 0; }},
			.write = [this](const u32 address, const u32 value) { words[address] = value; return true; }};
		PlayerSettings settings;
		u32 reports = 0;
		SettingsPage page{settings, [this] { reports++; }};
	};

	TEST_F(SettingsPageTest, TheOptionsMenuGetsAnItemMadeAsItsAudioItemIs)
	{
		page.Step(guest, Options, true);
		EXPECT_FALSE(page.IsShown());
		ASSERT_EQ(page.Wanted().size(), 1u);
		EXPECT_EQ(page.Wanted()[0].function, Symbol::Create__7GObjectFUiP16EditableFillData);
		EXPECT_EQ(page.Wanted()[0].arguments, (std::array<u64, 4>{Options, 0xFFFFFFFFE1E24F29, AudioFields, 0}));

		words[Audio + MissionHudModel::NextSiblingOffset] = Made;
		Item(Made, 0, Symbol::__vt__11GMenuButton, 0, 185.0f);
		page.Step(guest, Options, true);
		ASSERT_EQ(page.Wanted().size(), 3u);
		// Below the last item there is to see, and opening this menu again.
		EXPECT_EQ(words[Made + SettingsPage::LocalPosOffset + 4], std::bit_cast<u32>(225.0f));
		EXPECT_EQ(words[Made + SettingsPage::ActionDataOffset], OptionsData);
		EXPECT_EQ(words[Made + SettingsPage::NameOffset], SettingsPage::OwnName);
		EXPECT_EQ(std::string(page.Wanted()[1].buffer.begin(), page.Wanted()[1].buffer.end() - 1), SettingsPage::Label);
	}

	TEST_F(SettingsPageTest, WhatTheGameDidNotDoIsAskedForAgain)
	{
		page.Step(guest, Options, true);
		EXPECT_EQ(page.TakeWanted().size(), 1u);
		page.Step(guest, Options, true);
		EXPECT_TRUE(page.Wanted().empty());
		for (u32 frame = 0; frame < SettingsPage::Patience; frame++)
			page.Step(guest, Options, true);
		EXPECT_EQ(page.TakeWanted().size(), 1u);

		// Made and named, but its calls were dropped.
		words[Audio + MissionHudModel::NextSiblingOffset] = Made;
		Item(Made, 0, Symbol::__vt__11GMenuButton, 0, 185.0f, false);
		page.Step(guest, Options, true);
		EXPECT_EQ(page.TakeWanted().size(), 3u);
		page.Step(guest, Options, true);
		EXPECT_TRUE(page.Wanted().empty());
		for (u32 frame = 0; frame < SettingsPage::Patience; frame++)
			page.Step(guest, Options, true);
		EXPECT_EQ(page.TakeWanted().size(), 3u);

		words[Made + SettingsPage::FlagsOffset] |= SettingsPage::ShownFlag;
		for (u32 frame = 0; frame < 2 * SettingsPage::Patience; frame++)
			page.Step(guest, Options, true);
		EXPECT_TRUE(page.Wanted().empty());
	}

	TEST_F(SettingsPageTest, SoDoesTheMainMenusWhereAudioHasAnotherName)
	{
		words[Audio + SettingsPage::NameOffset] = SettingsPage::FrontAudioName;
		words[AudioData + SettingsPage::DataNameOffset] = SettingsPage::FrontAudioName;
		page.Step(guest, Options, true);
		EXPECT_EQ(page.Wanted().size(), 1u);
	}

	TEST_F(SettingsPageTest, AMenuWithoutAudioIsLeftAlone)
	{
		words[Audio + SettingsPage::NameOffset] = 3;
		page.Step(guest, Options, true);
		EXPECT_TRUE(page.Wanted().empty());
		page.Step(guest, 0, true);
		EXPECT_FALSE(page.IsShown());
	}

	TEST_F(SettingsPageTest, TheSameMenuOverItselfShowsTheSettingsForItsItems)
	{
		OpenPage();
		EXPECT_TRUE(page.IsShown());
		EXPECT_TRUE(page.Replaces(Audio + NativeDrawnItems::LabelNodeOffset));
		EXPECT_FALSE(page.Replaces(Back + NativeDrawnItems::LabelNodeOffset));
		EXPECT_TRUE(page.Wanted().empty());
		page.Step(guest, Options, true);
		EXPECT_FALSE(page.IsShown());
		EXPECT_FALSE(page.Replaces(Audio + NativeDrawnItems::LabelNodeOffset));
	}

	TEST_F(SettingsPageTest, APauseGetsTheControlsTooForKeyboardAndMouse)
	{
		words[Audio + MissionHudModel::NextSiblingOffset] = Made;
		Item(Made, 0, Symbol::__vt__11GMenuButton, SettingsPage::OwnName, 225.0f);
		page.Step(guest, Options, true);
		// The main menu has its own.
		EXPECT_TRUE(page.Wanted().empty());
		words[Front] = Symbol::__vt__10GPauseMenu;
		page.Step(guest, Options, false);
		EXPECT_TRUE(page.Wanted().empty());
		page.Step(guest, Options, true);
		EXPECT_EQ(page.TakeWanted().size(), 1u);

		constexpr u32 Second = 0x01008000;
		words[Made + MissionHudModel::NextSiblingOffset] = Second;
		Item(Second, 0, Symbol::__vt__11GMenuButton, 0, 185.0f, false);
		page.Step(guest, Options, true);
		const auto calls = page.TakeWanted();
		ASSERT_EQ(calls.size(), 3u);
		EXPECT_EQ(words[Second + SettingsPage::LocalPosOffset + 4], std::bit_cast<u32>(265.0f));
		EXPECT_EQ(std::string(calls[1].buffer.begin(), calls[1].buffer.end() - 1), SettingsPage::ControlsLabel);
		words[Second + SettingsPage::FlagsOffset] |= SettingsPage::ShownFlag;
		EXPECT_FALSE(page.ControlsOf().has_value());

		// Which of the two opened the page is which had the focus.
		words[Made + MissionHudModel::ObjectHandleOffset] = 0x10001;
		words[Second + MissionHudModel::ObjectHandleOffset] = 0x20001;
		words[Options + SettingsPage::FocusedOffset] = 0x20001;
		words[Options + MissionHudModel::FirstChildOffset] = Made;
		OpenPage();
		EXPECT_FALSE(page.IsShown());
		EXPECT_TRUE(page.ControlsOf().has_value());
		EXPECT_TRUE(page.Replaces(Audio + NativeDrawnItems::LabelNodeOffset));
		EXPECT_EQ(page.Input(Page, 4, false), SettingsPage::NoAction);
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 0u);
		words[Options + SettingsPage::FocusedOffset] = 0x10001;
		OpenPage();
		EXPECT_TRUE(page.IsShown());
		EXPECT_FALSE(page.ControlsOf().has_value());
	}

	TEST_F(SettingsPageTest, PadAndKeyboardMoveThroughTheMenusOwnInput)
	{
		SettingsPage::Clock::time_point now{std::chrono::hours{1}};
		EXPECT_EQ(page.Input(Options, 1, true, now), 1u);
		OpenPage();
		EXPECT_EQ(page.Input(Page, 1, true, now), SettingsPage::NoAction);
		// A held stick, a frame later.
		page.Input(Page, 1, true, now + std::chrono::milliseconds{33});
		page.Input(Page, 4, false, now);
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 1u);
		// Up twice from the second is the button that gives the defaults, and above it the report.
		page.Input(Page, 0, true, now += SettingsPage::RepeatDelay);
		page.Input(Page, 0, true, now += SettingsPage::RepeatDelay);
		page.Input(Page, 4, false, now);
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 0u);
		EXPECT_EQ(reports, 0u);
		page.Input(Page, 0, true, now += SettingsPage::RepeatDelay);
		page.Input(Page, 4, false, now);
		EXPECT_EQ(reports, 1u);
	}

	TEST_F(SettingsPageTest, LeftAndRightChangeTheChosenSetting)
	{
		constexpr u32 Device = 0x01020000;
		constexpr u32 Pad = 0x01021000;
		words[AVPE::NativeInputCallbacks::InputDeviceSingleton] = Device;
		words[Device + AVPE::MissionHud::PadOffset] = Pad;
		u32& report = words[Pad + AVPE::MissionHud::PadReportOffset];
		EXPECT_FALSE(page.Key(AVPE::KeyBindings::Right));
		// Right is still held from before.
		report = 0xFFDF7300;
		OpenPage();
		page.Input(Page, 1, false);
		page.Step(guest, Page, true);
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 0u);
		report = 0xFFFF7300;
		page.Step(guest, Page, true);
		report = 0xFFDF7300;
		page.Step(guest, Page, true);
		page.Step(guest, Page, true);
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 1u);
		EXPECT_TRUE(page.Key(AVPE::KeyBindings::Left));
		EXPECT_TRUE(page.Key(AVPE::KeyBindings::Left));
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), PlayerSettings::Choices(PlayerSetting::Resolution) - 1);
		EXPECT_FALSE(page.Key(AVPE::KeyBindings::Up));
	}

	TEST_F(SettingsPageTest, AClickChangesTheSettingUnderIt)
	{
		EXPECT_FALSE(page.Press(At(1, 0.2f), Display));
		OpenPage();
		EXPECT_TRUE(page.Press(At(1, 0.2f), Display));
		EXPECT_TRUE(page.Press(At(1, 0.98f), Display));
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 2u);
		EXPECT_TRUE(page.Press(At(1, 0.58f), Display));
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 1u);
		EXPECT_TRUE(page.Press(At(SettingsPage::ReportRow, 0.5f), Display));
		EXPECT_EQ(reports, 1u);
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 1u);
		EXPECT_TRUE(page.Press(At(SettingsPage::DefaultsButton, 0.5f), Display));
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 0u);
		EXPECT_FALSE(page.Press({0.5f, 0.97f}, Display));
	}

	TEST(PlayerSettings, OnlyAChangeIsApplied)
	{
		PlayerSettings settings;
		std::vector<PlayerSetting> applied;
		settings.OnChange([&applied](const PlayerSetting setting) { applied.push_back(setting); });
		settings.Choose(PlayerSetting::Autosaves, 1);
		settings.Choose(PlayerSetting::Autosaves, 2);
		EXPECT_TRUE(applied.empty());
		settings.Turn(PlayerSetting::Autosaves, true);
		EXPECT_FALSE(settings.IsOn(PlayerSetting::Autosaves));
		settings.Reset();
		EXPECT_EQ(applied, (std::vector{PlayerSetting::Autosaves, PlayerSetting::Autosaves}));
	}

	TEST(PlayerSettings, ASavedChoiceThereIsNotGivesTheDefault)
	{
		PlayerSettings settings;
		settings.Load([](PlayerSetting, u32) { return 7u; });
		EXPECT_EQ(settings.ValueOf(PlayerSetting::Resolution), 7u);
		EXPECT_EQ(settings.ValueOf(PlayerSetting::FullScreen), 1u);
		EXPECT_EQ(settings.ValueOf(PlayerSetting::TextureFilter), 4u);
	}

	TEST(PlayerSettings, ThePS2sLookSetsItsPartsAsideAndKeepsTheirChoices)
	{
		PlayerSettings settings;
		settings.Choose(PlayerSetting::TextureFilter, 2);
		settings.Choose(PlayerSetting::Look, 0);
		EXPECT_EQ(settings.InForce(PlayerSetting::TextureFilter), 0u);
		EXPECT_EQ(settings.InForce(PlayerSetting::FinerTextures), 0u);
		EXPECT_EQ(settings.InForce(PlayerSetting::FrameRate), 1u);
		settings.Choose(PlayerSetting::Look, 1);
		EXPECT_EQ(settings.InForce(PlayerSetting::TextureFilter), 2u);
	}

	TEST(PlayerSettings, WithoutVulkanLightAndMistSayWhatTheyNeedAndKeepTheirChoice)
	{
		PlayerSettings settings;
		EXPECT_EQ(settings.Shown(PlayerSetting::Light), "On");
		settings.CanLight(false);
		for (const PlayerSetting setting : {PlayerSetting::Light, PlayerSetting::SoftMist, PlayerSetting::KeepSeconds})
		{
			EXPECT_EQ(settings.Shown(setting), "Needs Vulkan");
			EXPECT_NE(settings.Advice(setting).find("Vulkan"), std::string_view::npos);
			settings.Turn(setting, true);
			EXPECT_TRUE(settings.IsOn(setting));
		}
		EXPECT_EQ(settings.Shown(PlayerSetting::FinerTextures), "On");
	}
} // namespace
