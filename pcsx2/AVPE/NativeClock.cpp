// The date and time the game puts on saves: the PC's. Fork-local.

#include "AVPE/NativeClock.h"

#include "R5900.h"
#include "vtlb.h"

namespace AVPE::NativeClock
{
	std::array<u8, 8> ClockOf(const std::tm& time)
	{
		const auto digits = [](const int value) { return static_cast<u8>(value / 10 % 10 * 16 + value % 10); };
		return {0, digits(time.tm_sec), digits(time.tm_min), digits(time.tm_hour), 0, digits(time.tm_mday),
			digits(time.tm_mon + 1), digits(time.tm_year % 100)};
	}

	void Install()
	{
		// jr $ra; nop
		constexpr std::array<u32, 2> ReturnAtOnce{0x03E00008, 0};
		vtlb_memSafeWriteBytes(LocalTimePc, ReturnAtOnce.data(), sizeof(ReturnAtOnce));
	}

	void Answer()
	{
		const std::time_t now = std::time(nullptr);
		std::tm parts{};
#ifdef _WIN32
		localtime_s(&parts, &now);
#else
		localtime_r(&now, &parts);
#endif
		const std::array<u8, 8> clock = ClockOf(parts);
		vtlb_memSafeWriteBytes(cpuRegs.GPR.n.a0.UL[0], clock.data(), sizeof(clock));
	}
} // namespace AVPE::NativeClock
