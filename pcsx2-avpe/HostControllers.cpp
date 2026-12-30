// Gives the connected controllers to the game's players.
#include "pcsx2-avpe/HostControllers.h"

#include "pcsx2/Host.h"
#include "pcsx2/SIO/Pad/Pad.h"
#include "pcsx2/VMManager.h"

#include "common/MemorySettingsInterface.h"

#include <lucent/log.h>

#include <algorithm>

namespace AVPE
{
	namespace
	{
		HostControllers s_process_host_controllers;

		const Pad::ControllerInfo& Controller()
		{
			return *Pad::GetControllerInfo(Pad::GetDefaultPadType(0));
		}

		// The first player's is always there, for the keyboard.
		void PlugIn(const u32 port, const bool connected)
		{
			if (port == 0)
				return;
			const Pad::ControllerInfo* const none = Pad::GetControllerInfo(Pad::ControllerType::NotConnected);
			Host::SetBaseStringSettingValue(Pad::GetConfigSection(port).c_str(), "Type", connected ? Controller().name : none->name);
		}

		void Apply(const u32 port)
		{
			Host::CommitBaseSettingChanges();
			if (port == 0)
				VMManager::ReloadInputBindings();
			else if (VMManager::HasValidVM())
				VMManager::ApplySettings();
		}
	} // namespace

	void HostControllers::Bind(const std::string_view identifier, const InputManager::GenericInputBindingMapping& buttons)
	{
		u32 port = 0;
		if (m_seats.size() > 1)
		{
			auto seat = std::ranges::find(m_seats, identifier);
			if (seat == m_seats.end())
				seat = std::ranges::find(m_seats, std::string());
			if (seat == m_seats.end())
			{
				lucent::info("avpe-input", "{} has no player left", identifier);
				return;
			}
			port = static_cast<u32>(seat - m_seats.begin());
		}

		const std::string section = Pad::GetConfigSection(port);
		MemorySettingsInterface found;
		found.SetStringValue(section.c_str(), "Type", Controller().name);
		if (!Pad::MapController(found, port, buttons))
		{
			lucent::warn("avpe-input", "the buttons of {} are not known", identifier);
			return;
		}

		bool changed = false;
		for (const InputBindingInfo& binding : Controller().bindings)
		{
			const std::string control = found.GetStringValue(section.c_str(), binding.name);
			// The guide button would switch the sticks off, as the console controller's Analog button does.
			if (control.empty() || binding.generic_mapping == GenericInputBinding::System)
				continue;
			if (binding.bind_type == InputBindingInfo::Type::Motor)
				Host::SetBaseStringSettingValue(section.c_str(), binding.name, control.c_str());
			else
				changed |= Host::AddBaseValueToStringList(section.c_str(), binding.name, control.c_str());
		}
		if (m_seats.size() > 1)
		{
			m_seats[port] = identifier;
			PlugIn(port, true);
			lucent::info("avpe-input", "{} is player {}'s", identifier, port + 1);
		}
		if (changed)
			Apply(port);
	}

	void HostControllers::Release(const std::string_view identifier)
	{
		const auto seat = std::ranges::find(m_seats, identifier);
		if (m_seats.size() < 2 || seat == m_seats.end())
			return;
		seat->clear();
		const u32 port = static_cast<u32>(seat - m_seats.begin());
		const std::string section = Pad::GetConfigSection(port);
		for (const InputBindingInfo& binding : Controller().bindings)
		{
			for (const std::string& control : Host::GetBaseStringListSetting(section.c_str(), binding.name))
			{
				if (std::string_view(control).substr(0, control.find('/')) == identifier)
					Host::RemoveBaseValueFromStringList(section.c_str(), binding.name, control.c_str());
			}
		}
		PlugIn(port, false);
		Apply(port);
	}

	HostControllers& HostControllers::Process()
	{
		return s_process_host_controllers;
	}
} // namespace AVPE
