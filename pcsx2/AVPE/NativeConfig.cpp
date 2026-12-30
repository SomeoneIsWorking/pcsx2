// The one reader of the process environment. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeConfig.h"

#include <cstdlib>

namespace AVPE::NativeConfig
{
	const char* HostVariable(const char* const name)
	{
		return std::getenv(name);
	}
} // namespace AVPE::NativeConfig
