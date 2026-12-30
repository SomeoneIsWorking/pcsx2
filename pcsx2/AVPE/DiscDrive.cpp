// The console's disc drive without the time a drive takes. Fork-local.

#include "AVPE/DiscDrive.h"

#include "CVS2/GameIdentity.h"
#include "VMManager.h"

#include <algorithm>

namespace AVPE::DiscDrive
{
	// Long enough for the guest to leave the handler that asked; a sector is ready before its transfer.
	static constexpr u32 SectorCycles = 400;
	static constexpr u32 TransferCycles = 600;

	static bool IsTheGame()
	{
		return VMManager::GetDiscSerial() == CVS2::GameIdentity::Serial;
	}

	u32 Wait(const u32 console_cycles, const bool sector)
	{
		return IsTheGame() ? std::min(console_cycles, sector ? SectorCycles : TransferCycles) : console_cycles;
	}
} // namespace AVPE::DiscDrive
