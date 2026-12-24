// The console ROM this port runs on: its own, built from OpenPS2BIOS. Fork-local.

#include "AVPE/Firmware.h"

#include "AVPE/NativeBiosTrace.h"

#include <lucent/log.h>

#include <fmt/format.h>

#include <charconv>
#include <utility>

namespace AVPE::Firmware
{
	static std::string s_rom;
	static std::string s_state;

	void Use(std::string rom, std::string state)
	{
		s_rom = std::move(rom);
		s_state = std::move(state);
	}

	const std::string& Rom()
	{
		return s_rom;
	}

	const std::string& State()
	{
		return s_state;
	}

	std::optional<std::string> ComplaintIn(std::string_view line)
	{
		constexpr std::string_view Speaker = "[openbios:";
		constexpr std::string_view Syscall = "unsupported syscall=";
		const size_t start = line.find(Speaker);
		if (start == std::string_view::npos ||
			(line.find("fatal", start) == std::string_view::npos && line.find("unsupported", start) == std::string_view::npos))
		{
			return std::nullopt;
		}
		line = line.substr(start, line.find_last_not_of("\r\n") + 1 - start);
		const size_t named = line.find(Syscall);
		if (named == std::string_view::npos)
			return std::string(line);
		u32 number = 0;
		const char* const digits = line.data() + named + Syscall.size();
		std::from_chars(digits, line.data() + line.size(), number, 16);
		// A negative number is the same service called from an interrupt.
		const u32 service = static_cast<s32>(number) < 0 ? 0u - number : number;
		return fmt::format("{} ({})", line, service <= 0xFF ? NativeBiosTrace::EeSyscallName(static_cast<u8>(service)) : "unknown");
	}

	void Hear(const std::string_view line)
	{
		if (const std::optional<std::string> complaint = ComplaintIn(line))
			lucent::error("avpe-console-rom", "{}", *complaint);
	}
} // namespace AVPE::Firmware
