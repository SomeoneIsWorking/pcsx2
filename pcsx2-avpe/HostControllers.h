// Lets every connected controller play as the game's own controller.
#pragma once

#include <string_view>

namespace AVPE::HostControllers
{
	// Emulation thread. Binds the first port to this controller, beside those it already has.
	void Bind(std::string_view identifier);
} // namespace AVPE::HostControllers
