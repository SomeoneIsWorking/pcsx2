// Typing a new profile's name on the game's own "Create Profile?" screen. Fork-local.

#include "AVPE/NativeProfileName.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/MissionHudModel.h"

#include "vtlb.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>
#include <utility>

namespace AVPE
{
	namespace
	{
		NativeProfileName s_process_profile_name;
	}

	NativeProfileName::Guest NativeProfileName::Guest::Live()
	{
		return {
			.read = {},
			.write = [](const u32 address, const u32 value) { return vtlb_memSafeWriteBytes(address, &value, sizeof(value)); },
		};
	}

	bool NativeProfileName::IsAllowed(const char letter)
	{
		// The game prints the name as a format, so a % must stay out.
		return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9') ||
		       std::string_view(" -.'!").find(letter) != std::string_view::npos;
	}

	bool NativeProfileName::Type(const char letter)
	{
		std::lock_guard lock(m_mutex);
		if (m_menu == 0)
			return false;
		if (letter == Backspace || IsAllowed(letter))
			m_letters.push_back(letter);
		return true;
	}

	void NativeProfileName::Step(const Guest& guest, const bool keyboard)
	{
		std::lock_guard lock(m_mutex);
		u32 menu = 0;
		if (!guest.read.word(MenuInstance, &menu) || !guest.read.is_object(menu))
		{
			m_menu = 0;
			m_letters.clear();
			return;
		}
		const std::string current = MissionHudModel::ReadText(guest.read, NameAddress);
		if (menu != m_menu || current != m_written)
		{
			m_menu = menu;
			m_made_up = m_name = m_written = current;
			m_typed = false;
			m_shown = m_wanted = current;
			m_letters.clear();
		}
		for (const char letter : std::exchange(m_letters, {}))
		{
			if (!std::exchange(m_typed, true))
				m_name.clear();
			if (letter == Backspace)
			{
				if (!m_name.empty())
					m_name.pop_back();
			}
			else if (m_name.size() < MaxLength && !(letter == ' ' && m_name.empty()))
				m_name.push_back(letter);
		}
		const std::string kept = m_name.empty() ? m_made_up : m_name.substr(0, m_name.find_last_not_of(' ') + 1);
		if (kept != m_written)
		{
			std::array<char, MaxInTheGuest> bytes{};
			std::memcpy(bytes.data(), kept.data(), std::min(kept.size(), bytes.size() - 1));
			for (size_t offset = 0; offset < bytes.size(); offset += sizeof(u32))
			{
				u32 word = 0;
				std::memcpy(&word, bytes.data() + offset, sizeof(word));
				if (!guest.write(NameAddress + static_cast<u32>(offset), word))
				{
					lucent::warn("avpe-profile-name", "the name could not be written");
					return;
				}
			}
			m_written = kept;
		}
		m_wanted = keyboard ? m_name + "_" : kept;
	}

	std::pair<std::string, u32> NativeProfileName::Wanted()
	{
		std::lock_guard lock(m_mutex);
		return {m_wanted, m_wanted == m_shown ? 0 : m_menu};
	}

	std::vector<EECallShuttle::Request> NativeProfileName::ShowCalls(const std::string& shown, const u32 menu) const
	{
		if (menu == 0)
			return {};
		const auto still_there = [menu] {
			u32 current = 0;
			return GuestObjects::ReadWord(MenuInstance, &current) && current == menu;
		};
		EECallShuttle::Request text{.function = SetTextFunction, .arguments = {menu, 0, 0, 0}, .can_execute = still_there};
		text.buffer.assign(shown.begin(), shown.end());
		text.buffer.push_back(0);
		text.buffer_argument = 1;
		return {std::move(text), {.function = RedrawFunction, .arguments = {menu, 0, 0, 0}, .can_execute = still_there}};
	}

	void NativeProfileName::Tick()
	{
		const auto [shown, menu] = Wanted();
		std::vector<EECallShuttle::Request> calls = ShowCalls(shown, menu);
		if (calls.empty())
			return;
		bool accepted = false;
		EECallShuttle::RunTransaction([&](EECallShuttle::Transaction& transaction) {
			accepted = transaction.QueueDeferredInOrder(std::move(calls)).Accepted();
		});
		// Else tried again on the next tick.
		if (!accepted)
			return;
		std::lock_guard lock(m_mutex);
		m_shown = shown;
	}

	NativeProfileName& NativeProfileName::Process()
	{
		return s_process_profile_name;
	}
} // namespace AVPE
