// AVP:E menu-item discovery. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeMenuItems.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeAttractInput.h"
#include "AVPE/NativePromptKeys.h"

#include <array>
#include <string>

namespace AVPE::NativeMenuItems
{
	static constexpr u32 MISSION_GOALS_EXIT_VTABLE = Symbol::__vt__23GExitMissionGoalsButton;
	static constexpr u32 ACTIVATE_FOCUSED_ACTION = 0x21383159;
	static constexpr u32 OBJECT_HANDLE_OFFSET = 0x18;
	static constexpr u32 FIRST_CHILD_OFFSET = 0x08;
	static constexpr u32 PARENT_OFFSET = 0x0C;
	static constexpr u32 NEXT_SIBLING_OFFSET = 0x10;
	static constexpr u32 MAX_MENU_OBJECTS = 256;
	static constexpr u32 SLIDER_CONTROL_VTABLE = Symbol::__vt__14GSliderControl;
	static constexpr u32 SLIDER_INPUT_DOWN = Symbol::InputDown__14GSliderControlFP10CInputData;
	static constexpr u32 SLIDER_INPUT_UP = Symbol::InputUp__14GSliderControlFP10CInputData;
	static constexpr u32 OBJECT_NAME_OFFSET = 0x1C;
	static constexpr u32 MENU_ITEM_TEXT_OFFSET = 0x148;
	static constexpr u32 MAX_LABEL_WORDS = 12;

	static Status ReadMenuDescendants(const u32 menu,
		std::array<u32, MAX_MENU_OBJECTS>* descendants, u32* descendant_count, const char** error, const NativeInputCallbacks::Access& read)
	{
		*descendant_count = 0;
		std::array<u32, MAX_MENU_OBJECTS> pending{};
		u32 pending_count = 0;
		u32 first_child = 0;
		if (!read.word(menu + FIRST_CHILD_OFFSET, &first_child))
		{
			*error = "menu child list is unreadable";
			return Status::GuestMemoryError;
		}
		if (first_child != 0)
			pending[pending_count++] = first_child;

		while (pending_count != 0)
		{
			const u32 object = pending[--pending_count];
			bool already_visited = false;
			for (u32 index = 0; index < *descendant_count; ++index)
				already_visited = already_visited || (*descendants)[index] == object;
			if (already_visited)
				continue;
			if (*descendant_count >= descendants->size() || !read.is_object(object))
			{
				*error = "menu object tree is invalid or exceeds its bound";
				return Status::GuestMemoryError;
			}
			(*descendants)[(*descendant_count)++] = object;

			u32 child = 0;
			u32 sibling = 0;
			if (!read.word(object + FIRST_CHILD_OFFSET, &child) ||
				!read.word(object + NEXT_SIBLING_OFFSET, &sibling))
			{
				*error = "menu object tree is unreadable";
				return Status::GuestMemoryError;
			}
			const u32 additions = (child != 0 ? 1 : 0) + (sibling != 0 ? 1 : 0);
			if (pending_count + additions > pending.size())
			{
				*error = "menu object traversal exceeds its bound";
				return Status::GuestMemoryError;
			}
			if (sibling != 0)
				pending[pending_count++] = sibling;
			if (child != 0)
				pending[pending_count++] = child;
		}
		return Status::Success;
	}

	static bool IsSelectable(const u32 item, const NativeInputCallbacks::Access& read)
	{
		static constexpr u32 SHOWN = 0x4;
		static constexpr u32 SELECTABLE = 0x10;
		static constexpr u32 GREYED = 0x2000;
		u32 flags = 0;
		return read.word(item + ItemFlagsOffset, &flags) &&
		       (flags & (SHOWN | SELECTABLE | GREYED)) == (SHOWN | SELECTABLE);
	}

	static bool IsDecoration(const u32 item, const NativeInputCallbacks::Access& read)
	{
		u32 vtable = 0;
		u32 action = 0;
		u32 hotkey = 0;
		return read.word(item, &vtable) && vtable == Symbol::__vt__9GMenuItem &&
		       read.word(item + ItemActionOffset, &action) && action == 0 &&
		       read.word(item + ItemHotkeyOffset, &hotkey) && hotkey == 0;
	}

	Status ReadSelectableItems(const u32 menu, std::vector<PointTarget>* const items, const char** const error,
		const NativeInputCallbacks::Access& read)
	{
		items->clear();
		std::array<u32, MAX_MENU_OBJECTS> descendants{};
		u32 count = 0;
		const Status status = ReadMenuDescendants(menu, &descendants, &count, error, read);
		if (status != Status::Success)
			return status;
		for (u32 index = 0; index < count; ++index)
		{
			const u32 drawn = descendants[index];
			u32 item = drawn;
			if (!IsSelectable(drawn, read))
				continue;
			if (IsDecoration(drawn, read))
			{
				u32 vtable = 0;
				if (!read.word(drawn + PARENT_OFFSET, &item) || item == menu || !read.word(item, &vtable) ||
					vtable == Symbol::__vt__12GMenuListBox || !IsSelectable(item, read) || IsDecoration(item, read))
				{
					continue;
				}
			}
			items->push_back({.drawn = drawn, .item = item});
		}
		return Status::Success;
	}

	static bool ContainsValue(
		const std::array<u32, MAX_MENU_OBJECTS>& objects, const u32 count, const u32 object)
	{
		for (u32 index = 0; index < count; ++index)
		{
			if (objects[index] == object)
				return true;
		}
		return false;
	}

	static bool ReadDescendantHandles(const std::array<u32, MAX_MENU_OBJECTS>& descendants,
		const u32 descendant_count, std::array<u32, MAX_MENU_OBJECTS>* handles, const NativeInputCallbacks::Access& read)
	{
		for (u32 index = 0; index < descendant_count; ++index)
		{
			u32 resolved = 0;
			if (!read.word(descendants[index] + OBJECT_HANDLE_OFFSET, &(*handles)[index]))
			{
				return false;
			}
			// GInputDevice::Register takes an HGOBJECT, so a handle-less object such as
			// the order panel's GScrollingTextDisplay owns no callback.
			if ((*handles)[index] == 0)
			{
				continue;
			}
			if (!read.handle((*handles)[index], &resolved) || resolved != descendants[index])
			{
				return false;
			}
		}
		return true;
	}

	// A required item, by object or by a Back hotkey, selects that item's
	// registration instead of the focused one.
	struct RequiredItem
	{
		u32 object = 0;
		bool back = false;
		u32 hotkey = 0;

		bool Any() const { return object != 0 || back || hotkey != 0; }
	};

	static Status FindHotkeyCallback(const u32 entries, const u32 count, const u32 menu, const u32 focused,
		const RequiredItem required,
		NativeInputCallbacks::Target* target, const char** error, const NativeInputCallbacks::Access& read)
	{
		*target = {};
		if (count > NativeInputCallbacks::MaxCount)
		{
			*error = "menu callback registry exceeds its bound";
			return Status::GuestMemoryError;
		}
		const NativeAttractInput::Result attract = NativeAttractInput::FindCancellation(entries, count, read);
		if (attract.status != NativeAttractInput::Status::Absent)
		{
			*error = attract.status == NativeAttractInput::Status::Available ?
			             "title attract input owner must finish cancellation before menu activation" :
			             attract.error;
			return attract.status == NativeAttractInput::Status::Invalid ? Status::GuestMemoryError : Status::AmbiguousMenu;
		}
		std::array<u32, MAX_MENU_OBJECTS> descendants{};
		u32 descendant_count = 0;
		const Status tree_status =
			ReadMenuDescendants(menu, &descendants, &descendant_count, error, read);
		if (tree_status != Status::Success)
			return tree_status;
		std::array<u32, MAX_MENU_OBJECTS> descendant_handles{};
		if (!ReadDescendantHandles(descendants, descendant_count, &descendant_handles, read))
		{
			*error = "menu descendant handle is invalid or unreadable";
			return Status::GuestMemoryError;
		}

		NativeInputCallbacks::Target focused_target;
		for (u32 index = 0; index < count; ++index)
		{
			const u32 callback = entries + index * NativeInputCallbacks::Stride;
			u32 owner_handle = 0;
			u32 owner = 0;
			if (!read.word(callback + NativeInputCallbacks::OwnerOffset, &owner_handle))
			{
				*error = "menu hotkey callback owner handle is unreadable";
				return Status::GuestMemoryError;
			}
			if (owner_handle == 0 || !ContainsValue(descendant_handles, descendant_count, owner_handle))
				continue;
			if (!read.handle(owner_handle, &owner) ||
				!ContainsValue(descendants, descendant_count, owner))
			{
				*error = "menu hotkey callback owner does not resolve to its descendant";
				return Status::GuestMemoryError;
			}

			u32 item_action = 0;
			if (!read.word(owner + ItemActionOffset, &item_action))
			{
				*error = "menu hotkey item action is unreadable";
				return Status::GuestMemoryError;
			}
			if (required.object != 0 && owner != required.object)
				continue;
			if (required.back)
			{
				u32 item_hotkey = 0;
				if (!read.word(owner + ItemHotkeyOffset, &item_hotkey))
				{
					*error = "menu hotkey item hotkey is unreadable";
					return Status::GuestMemoryError;
				}
				if (!NativePromptKeys::IsBackItem(item_hotkey, item_action))
					continue;
			}
			else if (required.hotkey != 0)
			{
				u32 item_hotkey = 0;
				if (!read.word(owner + ItemHotkeyOffset, &item_hotkey))
				{
					*error = "menu hotkey item hotkey is unreadable";
					return Status::GuestMemoryError;
				}
				if (item_hotkey != required.hotkey)
					continue;
			}
			else if (!required.Any() && item_action != ACTIVATE_FOCUSED_ACTION && owner != focused)
				continue;

			u32 function = 0;
			if (!read.member(owner, callback + NativeInputCallbacks::MemberOffset, &function))
			{
				*error = "activation callback member is invalid or unreadable";
				return Status::GuestMemoryError;
			}
			if (function != NativeInputCallbacks::MenuItemHotKeyActivate)
				continue;
			if (!required.Any() && item_action != ACTIVATE_FOCUSED_ACTION)
			{
				if (focused_target.object == 0)
					focused_target = {.object = owner, .callback = callback, .function = function};
				continue;
			}
			if (target->object != 0 && target->object != owner)
			{
				*error = "more than one matching menu hotkey item is active";
				return Status::AmbiguousMenu;
			}
			if (target->object == 0)
				*target = {.object = owner, .callback = callback, .function = function};
		}

		if (target->object == 0)
			*target = focused_target;
		if (target->object == 0)
		{
			*error = "active menu has no registered activation hotkey or focused-item callback";
			return Status::FocusUnavailable;
		}
		return Status::Success;
	}

	Status FindActivationCallback(const u32 entries, const u32 count, const u32 menu, const u32 focused,
		NativeInputCallbacks::Target* target, const char** error, const NativeInputCallbacks::Access& read)
	{
		return FindHotkeyCallback(entries, count, menu, focused, {}, target, error, read);
	}

	Status FindItemCallback(const u32 entries, const u32 count, const u32 item,
		NativeInputCallbacks::Target* target, const char** error, const NativeInputCallbacks::Access& read)
	{
		*target = {};
		if (item == 0)
		{
			*error = "no menu item was named";
			return Status::FocusUnavailable;
		}
		// GMenuItem::Activate (001210C0) reports to this parent; the order panel
		// owns no navigation callbacks, so the item names its menu.
		u32 parent = 0;
		if (!read.is_object(item) || !read.word(item + PARENT_OFFSET, &parent) || !read.is_object(parent))
		{
			*error = "menu item or its parent is invalid or unreadable";
			return Status::GuestMemoryError;
		}
		return FindHotkeyCallback(entries, count, parent, 0, {.object = item}, target, error, read);
	}

	Status FindHotkeyItem(const u32 entries, const u32 count, const u32 menu, const u32 hotkey,
		NativeInputCallbacks::Target* target, const char** error, const NativeInputCallbacks::Access& read)
	{
		const Status status = FindHotkeyCallback(entries, count, menu, 0, {.hotkey = hotkey}, target, error, read);
		if (status == Status::FocusUnavailable)
			*error = "the menu has no registered item for this pad event";
		return status;
	}

	Status FindCancellationCallback(const u32 entries, const u32 count, const u32 menu,
		NativeInputCallbacks::Target* target, const char** error, const NativeInputCallbacks::Access& read)
	{
		// The pad's Back fires this item's HotKeyActivate; its menu's ItemActivated
		// owns closing, rollback and showing the parent again.
		const Status status = FindHotkeyCallback(entries, count, menu, 0, {.back = true}, target, error, read);
		if (status == Status::FocusUnavailable)
			*error = "active menu has no registered Back item";
		return status;
	}

	Status FindAdjustmentCallback(const u32 entries, const u32 count, const u32 menu,
		const u32 focused, const NativeMenuInput::Action action, NativeInputCallbacks::Target* target,
		const char** error, const NativeInputCallbacks::Access& read)
	{
		*target = {};
		using Action = NativeMenuInput::Action;
		if (action != Action::Left && action != Action::Right)
			return Status::FocusUnavailable;
		if (count > NativeInputCallbacks::MaxCount)
		{
			*error = "menu callback registry exceeds its bound";
			return Status::GuestMemoryError;
		}
		if (focused == 0)
			return Status::FocusUnavailable;
		u32 vtable = 0;
		if (!read.is_object(focused) || !read.word(focused, &vtable))
		{
			*error = "focused menu item is invalid or unreadable";
			return Status::GuestMemoryError;
		}
		if (vtable != SLIDER_CONTROL_VTABLE)
			return Status::FocusUnavailable;
		std::array<u32, MAX_MENU_OBJECTS> descendants{};
		u32 descendant_count = 0;
		const Status tree_status = ReadMenuDescendants(menu, &descendants, &descendant_count, error, read);
		if (tree_status != Status::Success)
			return tree_status;
		u32 focused_handle = 0;
		u32 resolved = 0;
		if (!ContainsValue(descendants, descendant_count, focused) ||
			!read.word(focused + OBJECT_HANDLE_OFFSET, &focused_handle) || focused_handle == 0 ||
			!read.handle(focused_handle, &resolved) || resolved != focused)
		{
			*error = "focused slider is not a valid menu descendant";
			return Status::GuestMemoryError;
		}
		// GSliderControl::Focus (001FD2C0) registers these original members;
		// its InputDown/InputUp own rate, clamping, and presentation callbacks.
		const u32 expected = action == Action::Left ? SLIDER_INPUT_DOWN : SLIDER_INPUT_UP;
		for (u32 index = 0; index < count; ++index)
		{
			const u32 callback = entries + index * NativeInputCallbacks::Stride;
			u32 owner_handle = 0;
			if (!read.word(callback + NativeInputCallbacks::OwnerOffset, &owner_handle))
			{
				*error = "slider callback owner handle is unreadable";
				return Status::GuestMemoryError;
			}
			if (owner_handle != focused_handle)
				continue;
			u32 function = 0;
			if (!read.member(focused, callback + NativeInputCallbacks::MemberOffset, &function))
			{
				*error = "slider callback member is invalid or unreadable";
				return Status::GuestMemoryError;
			}
			if (function == expected)
			{
				*target = {.object = focused, .callback = callback, .function = function};
				return Status::Success;
			}
		}
		*error = "focused slider has no registered adjustment callback";
		return Status::GuestMemoryError;
	}

	static bool ReadLabel(const u32 item, std::string* label, const NativeInputCallbacks::Access& read)
	{
		label->clear();
		u32 text = 0;
		if (!read.word(item + MENU_ITEM_TEXT_OFFSET, &text))
			return false;
		if (text == 0)
			return true;
		for (u32 index = 0; index < MAX_LABEL_WORDS; ++index)
		{
			u32 word = 0;
			if (!read.word(text + index * sizeof(u32), &word))
				return false;
			for (u32 shift = 0; shift < 32; shift += 8)
			{
				const char character = static_cast<char>((word >> shift) & 0xFF);
				if (character == 0)
					return true;
				label->push_back(character);
			}
		}
		return true;
	}

	Status FindCommandItem(const u32 entries, const u32 count, const u32 menu, const char letter,
		NativeInputCallbacks::Target* target, const char** error, const NativeInputCallbacks::Access& read)
	{
		*target = {};
		if (count > NativeInputCallbacks::MaxCount)
		{
			*error = "menu callback registry exceeds its bound";
			return Status::GuestMemoryError;
		}
		std::array<u32, MAX_MENU_OBJECTS> descendants{};
		u32 descendant_count = 0;
		const Status tree_status = ReadMenuDescendants(menu, &descendants, &descendant_count, error, read);
		if (tree_status != Status::Success)
			return tree_status;
		std::array<u32, MAX_MENU_OBJECTS> handles{};
		if (!ReadDescendantHandles(descendants, descendant_count, &handles, read))
		{
			*error = "menu descendant handle is invalid or unreadable";
			return Status::GuestMemoryError;
		}

		NativePromptKeys keys;
		for (u32 index = 0; index < count; ++index)
		{
			const u32 callback = entries + index * NativeInputCallbacks::Stride;
			u32 owner_handle = 0;
			u32 owner = 0;
			u32 function = 0;
			if (!read.word(callback + NativeInputCallbacks::OwnerOffset, &owner_handle))
			{
				*error = "command callback owner handle is unreadable";
				return Status::GuestMemoryError;
			}
			if (owner_handle == 0 || !ContainsValue(handles, descendant_count, owner_handle))
				continue;
			if (!read.handle(owner_handle, &owner) || !ContainsValue(descendants, descendant_count, owner) ||
				!read.member(owner, callback + NativeInputCallbacks::MemberOffset, &function))
			{
				*error = "command callback does not resolve to its descendant";
				return Status::GuestMemoryError;
			}
			if (function != NativeInputCallbacks::MenuItemHotKeyActivate)
				continue;
			std::string label;
			if (!ReadLabel(owner, &label, read))
			{
				*error = "command item label is unreadable";
				return Status::GuestMemoryError;
			}
			if (keys.NextLetter(label) == letter)
			{
				*target = {.object = owner, .callback = callback, .function = function};
				return Status::Success;
			}
		}
		*error = "the menu has no command for this letter";
		return Status::FocusUnavailable;
	}

	Status FindMissionGoalsExitItem(const u32 menu, u32* exit_item, const char** error, const NativeInputCallbacks::Access& read)
	{
		*exit_item = 0;
		std::array<u32, MAX_MENU_OBJECTS> descendants{};
		u32 descendant_count = 0;
		const Status tree_status =
			ReadMenuDescendants(menu, &descendants, &descendant_count, error, read);
		if (tree_status != Status::Success)
			return tree_status;
		for (u32 index = 0; index < descendant_count; ++index)
		{
			const u32 object = descendants[index];
			u32 vtable = 0;
			if (!read.word(object, &vtable))
			{
				*error = "mission-goals object vtable is unreadable";
				return Status::GuestMemoryError;
			}
			if (vtable == MISSION_GOALS_EXIT_VTABLE)
			{
				if (*exit_item != 0 && *exit_item != object)
				{
					*error = "more than one mission-goals exit item is active";
					return Status::AmbiguousMenu;
				}
				*exit_item = object;
			}
		}

		if (*exit_item == 0)
		{
			*error = "mission-goals exit item is not available";
			return Status::FocusUnavailable;
		}
		return Status::Success;
	}

	bool ReadItemName(u32 item, u32* name, const NativeInputCallbacks::Access& read)
	{
		*name = 0;
		return read.is_object(item) && read.word(item + OBJECT_NAME_OFFSET, name);
	}

} // namespace AVPE::NativeMenuItems
