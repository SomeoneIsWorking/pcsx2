// The console takes a frame's drawing list to its end before the game goes on. Fork-local.

#include "AVPE/DrawListWait.h"

namespace AVPE
{
	namespace
	{
		// daddu $a0, $zero, $zero: sceGsSyncPath's "wait". The other way to the return comes with $a0 = 0 already.
		constexpr u32 AskToWait = 0x0000202D;

		constexpr u32 JumpTo(const u32 address)
		{
			return 0x08000000 | ((address >> 2) & 0x03FFFFFF);
		}
	} // namespace

	void DrawListWait::Install(const WriteWord& write)
	{
		// EndFrame returns 0, and so does a finished sceGsSyncPath.
		write(Symbol::CRendAPI_EndFrame_result, AskToWait);
		write(Symbol::CRendAPI_EndFrame_return, JumpTo(Symbol::sceGsSyncPath));
	}
} // namespace AVPE
