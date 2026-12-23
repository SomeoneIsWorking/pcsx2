// Typing a new profile's name on the game's own "Create Profile?" screen. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"

#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace AVPE
{
	class NativeProfileName final
	{
	public:
		// The GNewProfileMenu on the screen, 0 when there is none.
		static constexpr u32 MenuInstance = Symbol::pThe__15GNewProfileMenu;
		// The name "Create Profile" takes; the menu puts one it made up here when it is shown.
		static constexpr u32 NameAddress = Symbol::ProfileName__15GNewProfileMenu;
		static constexpr u32 SetTextFunction = Symbol::SetTextf__9GMenuItemFPCce;
		static constexpr u32 RedrawFunction = Symbol::Redraw__9GMenuItemFv;
		// What fits a row of the profile list.
		static constexpr size_t MaxLength = 16;
		static constexpr char Backspace = '\b';

		struct Guest
		{
			NativeInputCallbacks::Access read;
			std::function<bool(u32 address, u32 value)> write;

			static Guest Live();
		};

		// Whether the screen is there to take it; a letter a name cannot have is taken and dropped.
		bool Type(char letter);
		// EE thread, once a frame.
		void Step(const Guest& guest, bool keyboard);

		// Host thread: shows the name so far. The guest takes no calls from inside a frame's hook.
		void Tick();
		// The calls Tick makes; none when the screen shows the name already.
		std::vector<EECallShuttle::Request> ShowCalls(const std::string& shown, u32 menu) const;
		// What the screen should show, and the menu that shows it.
		std::pair<std::string, u32> Wanted();

		static NativeProfileName& Process();

	private:
		// The size of the guest's buffer.
		static constexpr size_t MaxInTheGuest = 0x80;

		static bool IsAllowed(char letter);

		std::mutex m_mutex;
		// Typed and not yet seen by the guest.
		std::string m_letters;
		u32 m_menu = 0;
		std::string m_made_up;
		std::string m_name;
		// The made-up name stands until the first letter replaces it.
		bool m_typed = false;
		std::string m_written;
		std::string m_wanted;
		std::string m_shown;
	};
} // namespace AVPE
