// Lets every connected controller play as the game's own controller.
#include "pcsx2-avpe/HostControllers.h"

#include "pcsx2/Host.h"
#include "pcsx2/Input/InputManager.h"
#include "pcsx2/SIO/Pad/Pad.h"
#include "pcsx2/VMManager.h"

#include "common/MemorySettingsInterface.h"

#include <lucent/log.h>

#include <string>

namespace AVPE::HostControllers
{
	static constexpr u32 PlayerPort = 0;

	void Bind(const std::string_view identifier)
	{
		const Pad::ControllerInfo* const info = Pad::GetControllerInfo(Pad::GetDefaultPadType(PlayerPort));
		const std::string section = Pad::GetConfigSection(PlayerPort);
		MemorySettingsInterface found;
		if (!info || !Pad::MapController(found, PlayerPort, InputManager::GetGenericBindingMapping(identifier)))
		{
			lucent::warn("avpe-input", "the buttons of {} are not known", identifier);
			return;
		}

		bool changed = false;
		for (const InputBindingInfo& binding : info->bindings)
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
		if (!changed)
			return;
		Host::CommitBaseSettingChanges();
		VMManager::ReloadInputBindings();
	}
} // namespace AVPE::HostControllers
