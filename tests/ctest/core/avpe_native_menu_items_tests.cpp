#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeMenuItems.h"
#include "AVPE/NativeAttractInput.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>

namespace
{
	using AVPE::NativeMenuItems::Status;

	class NativeMenuItemsTest : public testing::Test
	{
	protected:
		static constexpr u32 menu = 0x01000000;
		static constexpr u32 first = 0x01001000;
		static constexpr u32 second = 0x01002000;
		static constexpr u32 callbacks = 0x01003000;
		static constexpr u32 hotkey = AVPE::Symbol::HotKeyActivate__9GMenuItemFP10CInputData;
		std::map<u32, u32> words;
		std::map<u32, u32> handles;
		std::map<std::pair<u32, u32>, u32> members;
		AVPE::NativeInputCallbacks::Access access;
		AVPE::NativeInputCallbacks::Target target;
		const char* error = "";

		void SetUp() override
		{
			words[menu + 8] = first;
			AddItem(first, 1, second);
			AddItem(second, 2, 0);
			AddCallback(0, first, 1);
			AddCallback(1, second, 2);
			access.word = [this](const u32 address, u32* value) { return Lookup(words, address, value); };
			access.is_object = [this](const u32 address) { return words.contains(address); };
			access.handle = [this](const u32 handle, u32* value) { return Lookup(handles, handle, value); };
			access.member = [this](const u32 owner, const u32 member, u32* value) {
				return Lookup(members, std::pair{owner, member}, value);
			};
		}

		template <typename Key>
		static bool Lookup(const std::map<Key, u32>& values, const Key key, u32* value)
		{
			const auto found = values.find(key);
			if (found == values.end())
				return false;
			*value = found->second;
			return true;
		}

		void AddItem(const u32 object, const u32 handle, const u32 sibling)
		{
			words[object] = AVPE::Symbol::__vt__11GMenuButton;
			words[object + 8] = 0;
			words[object + 0x10] = sibling;
			words[object + 0x18] = handle;
			words[object + 0x110] = 0x807F1E5F;
			handles[handle] = object;
		}

		void AddCallback(const u32 index, const u32 owner, const u32 handle, const u32 function = hotkey)
		{
			const u32 callback = callbacks + index * 0x18;
			words[callback + 8] = handle;
			words[callback + 0x14] = function;
			members[{owner, callback + 0xC}] = function;
		}

		Status Find(const u32 focused, const u32 count = 2)
		{
			return AVPE::NativeMenuItems::FindActivationCallback(
				callbacks, count, menu, focused, &target, &error, access);
		}
	};

	TEST_F(NativeMenuItemsTest, SelectsOnlyCurrentFocusedRegisteredDescendant)
	{
		EXPECT_EQ(Find(first), Status::Success);
		EXPECT_EQ(target.object, first);
		EXPECT_EQ(target.callback, callbacks);
		EXPECT_EQ(target.function, hotkey);
		EXPECT_EQ(Find(second), Status::Success);
		EXPECT_EQ(target.object, second);
		EXPECT_EQ(target.callback, callbacks + 0x18);
		EXPECT_EQ(Find(0), Status::FocusUnavailable);
		EXPECT_EQ(Find(menu), Status::FocusUnavailable);
	}

	TEST_F(NativeMenuItemsTest, PreservesActivateFocusedHotkeyPrecedenceAndAmbiguity)
	{
		words[second + 0x110] = 0x21383159;
		EXPECT_EQ(Find(first), Status::Success);
		EXPECT_EQ(target.object, second);
		words[first + 0x110] = 0x21383159;
		EXPECT_EQ(Find(first), Status::AmbiguousMenu);
	}

	TEST_F(NativeMenuItemsTest, RoutesHorizontalActionsOnlyToFocusedRegisteredSlider)
	{
		using Action = AVPE::NativeMenuInput::Action;
		words[first] = AVPE::Symbol::__vt__14GSliderControl;
		AddCallback(0, first, 1, AVPE::Symbol::InputDown__14GSliderControlFP10CInputData);
		AddCallback(1, first, 1, AVPE::Symbol::InputUp__14GSliderControlFP10CInputData);
		for (const auto action : {Action::Left, Action::Right})
		{
			EXPECT_EQ(AVPE::NativeMenuItems::FindAdjustmentCallback(
						  callbacks, 2, menu, first, action, &target, &error, access),
				Status::Success);
			EXPECT_EQ(target.object, first);
			EXPECT_EQ(target.function, action == Action::Left ? 0x001FD400u : 0x001FD420u);
		}
		for (const auto action : {Action::Up, Action::Down, Action::Activate, Action::Cancel})
			EXPECT_EQ(AVPE::NativeMenuItems::FindAdjustmentCallback(
						  callbacks, 2, menu, first, action, &target, &error, access),
				Status::FocusUnavailable);
		EXPECT_EQ(AVPE::NativeMenuItems::FindAdjustmentCallback(
					  callbacks, 2, menu, second, Action::Left, &target, &error, access),
			Status::FocusUnavailable);
	}

	TEST_F(NativeMenuItemsTest, RefusesStaleUnregisteredAndForeignSliderCallbacks)
	{
		using Action = AVPE::NativeMenuInput::Action;
		words[first] = AVPE::Symbol::__vt__14GSliderControl;
		const auto find = [&]() {
			return AVPE::NativeMenuItems::FindAdjustmentCallback(
				callbacks, 2, menu, first, Action::Left, &target, &error, access);
		};
		EXPECT_EQ(find(), Status::GuestMemoryError);
		AddCallback(0, first, 1, AVPE::Symbol::InputDown__14GSliderControlFP10CInputData);
		EXPECT_EQ(find(), Status::Success);
		handles[1] = second;
		EXPECT_EQ(find(), Status::GuestMemoryError);
		handles[1] = first;
		words[menu + 8] = second;
		EXPECT_EQ(find(), Status::GuestMemoryError);
		words[menu + 8] = first;
		members.erase({first, callbacks + 0xC});
		EXPECT_EQ(find(), Status::GuestMemoryError);
		EXPECT_EQ(AVPE::NativeMenuItems::FindAdjustmentCallback(
					  callbacks, 257, menu, first, Action::Left, &target, &error, access),
			Status::GuestMemoryError);
		EXPECT_EQ(target.object, 0u);
	}

	TEST_F(NativeMenuItemsTest, CancelFiresTheMenusRegisteredBackItem)
	{
		// GLoadProfileMenu: generic Cancel hides it without showing Load/New again.
		words[menu] = AVPE::Symbol::__vt__16GLoadProfileMenu;
		words[first + 0x118] = 0x39504A77;
		words[second + 0x118] = 0xC5AA0E7F;
		const auto find = [&]() {
			return AVPE::NativeMenuItems::FindCancellationCallback(
				callbacks, 2, menu, &target, &error, access);
		};
		EXPECT_EQ(find(), Status::Success);
		EXPECT_EQ(target.object, second);
		EXPECT_EQ(target.callback, callbacks + 0x18);
		EXPECT_EQ(target.function, hotkey);
		words[first + 0x118] = 0x2E16A928;
		EXPECT_EQ(find(), Status::AmbiguousMenu);
		words[first + 0x118] = 0;
		members[{second, callbacks + 0x18 + 0xC}] = AVPE::Symbol::FocusKeyActivate__9GMenuItemFP10CInputData;
		EXPECT_EQ(find(), Status::FocusUnavailable);
		words[second + 0x118] = 0;
		EXPECT_EQ(find(), Status::FocusUnavailable);
		EXPECT_EQ(target.object, 0u);
	}

	TEST_F(NativeMenuItemsTest, ADecorationStandsForTheRowThatHoldsIt)
	{
		constexpr u32 frame = 0x01230000;
		std::vector<AVPE::NativeMenuItems::PointTarget> items;
		const auto drawn_for = [&items](const u32 drawn) {
			const auto found = std::ranges::find(items, drawn, &AVPE::NativeMenuItems::PointTarget::drawn);
			return found == items.end() ? 0 : found->item;
		};
		AddItem(frame, 3, 0);
		words[first] = AVPE::Symbol::__vt__11GMenuButton;
		words[first + 8] = frame;
		words[frame + 0x0C] = first;
		words[second + 0x0C] = menu;
		for (const u32 item : {first, second, frame})
		{
			words[item + 0x10C] = 0x14;
			words[item + 0x110] = 0;
			words[item + 0x118] = 0;
		}
		words[second] = words[frame] = AVPE::Symbol::__vt__9GMenuItem;
		ASSERT_EQ(AVPE::NativeMenuItems::ReadSelectableItems(menu, &items, &error, access), Status::Success);
		EXPECT_EQ(drawn_for(first), first);
		EXPECT_EQ(drawn_for(frame), first);
		EXPECT_EQ(drawn_for(second), 0u);
		// With a command it is an item of its own.
		words[second + 0x110] = 0x1234;
		words[first + 0x10C] = 0x2014;
		ASSERT_EQ(AVPE::NativeMenuItems::ReadSelectableItems(menu, &items, &error, access), Status::Success);
		EXPECT_EQ(drawn_for(second), second);
		EXPECT_EQ(items.size(), 1u);
	}

	TEST_F(NativeMenuItemsTest, AStateStandsForItsButton)
	{
		constexpr u32 state = 0x01230000;
		std::vector<AVPE::NativeMenuItems::PointTarget> items;
		AddItem(state, 3, 0);
		words[first] = AVPE::Symbol::__vt__18GDifficultyControl;
		words[first + 8] = state;
		words[first + 0x10C] = 0x14;
		words[state] = AVPE::Symbol::__vt__9GMenuItem;
		words[state + 0x0C] = first;
		words[state + 0x10C] = 0x114;
		words[state + 0x110] = 0x1234;
		words[second + 0x10C] = 0;
		ASSERT_EQ(AVPE::NativeMenuItems::ReadSelectableItems(menu, &items, &error, access), Status::Success);
		ASSERT_EQ(items.size(), 2u);
		EXPECT_EQ(items[0].item, first);
		EXPECT_EQ(items[1].item, first);
		words[first + 0x10C] = 0x2014;
		ASSERT_EQ(AVPE::NativeMenuItems::ReadSelectableItems(menu, &items, &error, access), Status::Success);
		EXPECT_TRUE(items.empty());
	}

	TEST_F(NativeMenuItemsTest, ActivatesANamedItemThroughItsOwnParent)
	{
		// GCommandListMenu: no navigation callbacks, so the item names its menu.
		words[menu] = 0x00342BA0;
		words[first + 0xC] = menu;
		words[second + 0xC] = menu;
		// The panel's GScrollingTextDisplay has no handle and owns no callback.
		constexpr u32 text = 0x01004000;
		words[text] = AVPE::Symbol::__vt__21GScrollingTextDisplay;
		words[text + 8] = 0;
		words[text + 0x10] = first;
		words[text + 0x18] = 0;
		words[menu + 8] = text;
		const auto find = [&](const u32 item) {
			return AVPE::NativeMenuItems::FindItemCallback(callbacks, 2, item, &target, &error, access);
		};
		EXPECT_EQ(find(second), Status::Success);
		EXPECT_EQ(target.object, second);
		EXPECT_EQ(target.callback, callbacks + 0x18);
		// An ActivateFocused sibling does not take over a named activation.
		words[first + 0x110] = 0x21383159;
		EXPECT_EQ(find(second), Status::Success);
		EXPECT_EQ(target.object, second);
		EXPECT_EQ(find(0), Status::FocusUnavailable);
		EXPECT_EQ(find(0x01800000), Status::GuestMemoryError);
		// A greyed item has no registered hotkey, as GMenuItem::AttachHotkeys skips it.
		words[callbacks + 0x18 + 8] = 7;
		EXPECT_EQ(find(second), Status::FocusUnavailable);
		words[callbacks + 0x18 + 8] = 2;
		// A parent that does not hold the item refuses it.
		words[second + 0xC] = first;
		EXPECT_EQ(find(second), Status::FocusUnavailable);
		words[second + 0xC] = 0x01900000;
		EXPECT_EQ(find(second), Status::GuestMemoryError);
		EXPECT_EQ(target.object, 0u);
	}

	TEST_F(NativeMenuItemsTest, CoalescesEquivalentPhysicalBindingsForTheSameItem)
	{
		AddCallback(1, first, 1);
		EXPECT_EQ(Find(first), Status::Success);
		EXPECT_EQ(target.object, first);
		EXPECT_EQ(target.callback, callbacks);
	}

	TEST_F(NativeMenuItemsTest, NeverBypassesRegisteredTitleAttractCancellation)
	{
		constexpr u32 attract = 0x01765D10;
		handles[3] = attract;
		words[attract] = AVPE::GuestObjects::AttractExitVtable;
		AddCallback(2, attract, 3, AVPE::Symbol::Input__12GAttractExitFP10CInputData);
		EXPECT_EQ(Find(first, 3), Status::AmbiguousMenu);
		AddCallback(3, attract, 3, AVPE::Symbol::InputAnalog__12GAttractExitFP10CInputData);
		words[second + 0x110] = 0x21383159;
		EXPECT_EQ(Find(first, 4), Status::AmbiguousMenu);
		// The title removes the attract registration through its own lifecycle.
		EXPECT_EQ(Find(first, 2), Status::Success);
		EXPECT_EQ(target.object, second);
	}

	TEST_F(NativeMenuItemsTest, PreservesUnrelatedExpiredRegistryEntries)
	{
		AddCallback(2, 0x01800000, 99);
		words[callbacks + 2 * 0x18 + 0x14] = AVPE::Symbol::InputAnalog__5GMenuFP10CInputData;
		EXPECT_EQ(Find(first, 3), Status::Success);
		EXPECT_EQ(target.object, first);
		words[callbacks + 2 * 0x18 + 0x14] = AVPE::Symbol::Input__12GAttractExitFP10CInputData;
		EXPECT_EQ(Find(first, 3), Status::GuestMemoryError);
	}

	TEST_F(NativeMenuItemsTest, RejectsUnregisteredOutsideAndWrongFunctionTargets)
	{
		EXPECT_EQ(Find(first, 0), Status::FocusUnavailable);
		members[{first, callbacks + 0xC}] = AVPE::Symbol::InputAnalog__5GMenuFP10CInputData;
		EXPECT_EQ(Find(first), Status::FocusUnavailable);
		members.erase({first, callbacks + 0xC});
		EXPECT_EQ(Find(first), Status::GuestMemoryError);
		words[menu + 8] = second;
		EXPECT_EQ(Find(first), Status::FocusUnavailable);
	}

	TEST_F(NativeMenuItemsTest, RejectsUnreadableTreeRegistryAndMismatchedHandles)
	{
		const auto valid_words = words;
		for (const u32 address : {menu + 8, first + 8, first + 0x10,
				 first + 0x18, first + 0x110, callbacks + 8})
		{
			words.erase(address);
			EXPECT_EQ(Find(first), Status::GuestMemoryError) << address;
			words = valid_words;
		}
		handles[1] = second;
		EXPECT_EQ(Find(first), Status::GuestMemoryError);
		EXPECT_EQ(Find(first, 257), Status::GuestMemoryError);
	}

	TEST_F(NativeMenuItemsTest, PreservesExactUniqueMissionGoalsExitDiscovery)
	{
		u32 exit = 0;
		EXPECT_EQ(AVPE::NativeMenuItems::FindMissionGoalsExitItem(menu, &exit, &error, access),
			Status::FocusUnavailable);
		words[first] = AVPE::Symbol::__vt__23GExitMissionGoalsButton;
		EXPECT_EQ(AVPE::NativeMenuItems::FindMissionGoalsExitItem(menu, &exit, &error, access),
			Status::Success);
		EXPECT_EQ(exit, first);
		words[second] = AVPE::Symbol::__vt__23GExitMissionGoalsButton;
		EXPECT_EQ(AVPE::NativeMenuItems::FindMissionGoalsExitItem(menu, &exit, &error, access),
			Status::AmbiguousMenu);
	}

	TEST_F(NativeMenuItemsTest, EnforcesExactDescendantBound)
	{
		constexpr u32 start = 0x01200000;
		words[menu + 8] = start;
		for (u32 index = 0; index < 256; ++index)
			AddItem(start + index * 0x1000, index + 1, index == 255 ? 0 : start + (index + 1) * 0x1000);
		AddCallback(0, start, 1);
		EXPECT_EQ(Find(start, 1), Status::Success);
		words[start + 255 * 0x1000 + 0x10] = start + 256 * 0x1000;
		AddItem(start + 256 * 0x1000, 257, 0);
		EXPECT_EQ(Find(start, 1), Status::GuestMemoryError);
	}

	class NativeAttractInputTest : public NativeMenuItemsTest
	{
	protected:
		static constexpr u32 attract = 0x01765D10;
		static constexpr u32 button_input = AVPE::Symbol::Input__12GAttractExitFP10CInputData;
		static constexpr u32 analog_input = AVPE::Symbol::InputAnalog__12GAttractExitFP10CInputData;

		void SetUp() override
		{
			NativeMenuItemsTest::SetUp();
			handles[3] = attract;
			words[attract] = AVPE::GuestObjects::AttractExitVtable;
			AddCallback(2, attract, 3, analog_input);
			AddCallback(3, attract, 3, button_input);
		}

		AVPE::NativeAttractInput::Result Cancel(const u32 count = 4)
		{
			return AVPE::NativeAttractInput::FindCancellation(callbacks, count, access);
		}
	};

	TEST_F(NativeAttractInputTest, SelectsButtonOnlyAndCoalescesSameOwnerAliasesWithoutAMenu)
	{
		words.erase(menu + 8);
		AddCallback(4, attract, 3, button_input);
		const auto result = Cancel(5);
		EXPECT_EQ(result.status, AVPE::NativeAttractInput::Status::Available);
		EXPECT_EQ(result.target.object, attract);
		EXPECT_EQ(result.target.function, button_input);
		EXPECT_EQ(result.target.callback, callbacks + 3 * 0x18);
	}

	TEST_F(NativeAttractInputTest, AbsentAndAnalogOnlyAreDifferentResults)
	{
		EXPECT_EQ(Cancel(2).status, AVPE::NativeAttractInput::Status::Absent);
		const auto result = Cancel(3);
		EXPECT_EQ(result.status, AVPE::NativeAttractInput::Status::Invalid);
		EXPECT_EQ(result.target.object, 0u);
		EXPECT_NE(result.error[0], char{});
	}

	TEST_F(NativeAttractInputTest, RejectsInvalidOwnersDescriptorsAndUnreadableRegistry)
	{
		const auto valid_words = words;
		for (const u32 address : {callbacks + 0x14, callbacks + 2 * 0x18 + 8, attract})
		{
			words.erase(address);
			EXPECT_EQ(Cancel().status, AVPE::NativeAttractInput::Status::Invalid) << address;
			words = valid_words;
		}
		members[{attract, callbacks + 3 * 0x18 + 0xC}] = hotkey;
		EXPECT_EQ(Cancel().status, AVPE::NativeAttractInput::Status::Invalid);
		EXPECT_EQ(Cancel(257).status, AVPE::NativeAttractInput::Status::Invalid);
	}

	TEST_F(NativeAttractInputTest, RejectsCompetingOwnersAndIgnoresUnrelatedExpiredEntries)
	{
		AddCallback(4, 0x01800000, 99, hotkey);
		EXPECT_EQ(Cancel(5).status, AVPE::NativeAttractInput::Status::Available);
		handles[4] = 0x01800000;
		words[0x01800000] = AVPE::GuestObjects::AttractExitVtable;
		AddCallback(4, 0x01800000, 4, button_input);
		EXPECT_EQ(Cancel(5).status, AVPE::NativeAttractInput::Status::Ambiguous);
	}
	TEST_F(NativeMenuItemsTest, ReadsTheGuestNameHashThatDistinguishesSiblingItems)
	{
		// Sibling items may report an identical action value, so the action
		// cannot identify them; the guest's own name hash can.
		words[second + 0x110] = words[first + 0x110];
		words[first + 0x1C] = 0x6449F1DE;
		words[second + 0x1C] = 0x36D11C7B;

		u32 first_name = 0;
		u32 second_name = 0;
		EXPECT_TRUE(AVPE::NativeMenuItems::ReadItemName(first, &first_name, access));
		EXPECT_TRUE(AVPE::NativeMenuItems::ReadItemName(second, &second_name, access));
		EXPECT_EQ(first_name, 0x6449F1DEu);
		EXPECT_EQ(second_name, 0x36D11C7Bu);
		EXPECT_NE(first_name, second_name);
	}

	TEST_F(NativeMenuItemsTest, RejectsImplausibleItemsAndClearsTheNameOnFailure)
	{
		words[first + 0x1C] = 0x6449F1DE;
		u32 name = 0xDEADBEEF;
		EXPECT_FALSE(AVPE::NativeMenuItems::ReadItemName(0x00001000, &name, access));
		EXPECT_EQ(name, 0u);

		const auto valid_words = words;
		words.erase(first + 0x1C);
		name = 0xDEADBEEF;
		EXPECT_FALSE(AVPE::NativeMenuItems::ReadItemName(first, &name, access));
		EXPECT_EQ(name, 0u);
		words = valid_words;
	}
} // namespace
