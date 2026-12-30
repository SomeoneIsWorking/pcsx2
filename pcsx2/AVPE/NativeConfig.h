// The one reader of the process environment. Fork-local; not for upstream PCSX2.

#pragma once

namespace AVPE::NativeConfig
{
	// The desktop's and the launcher's own variables, such as HOME; null when unset.
	const char* HostVariable(const char* name);
} // namespace AVPE::NativeConfig
