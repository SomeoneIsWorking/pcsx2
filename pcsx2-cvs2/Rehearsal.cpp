// A fight played by a written list of buttons, each at its frame, for the port's own checks: the same list gives the same fight.
#include "pcsx2-cvs2/Rehearsal.h"

#include "pcsx2/vtlb.h"

#include <charconv>
#include <optional>
#include <sstream>

namespace CVS2
{
	namespace
	{
		constexpr u32 MainMemory = 0x2000000;

		std::optional<std::string> BytesOf(const std::string_view hex)
		{
			std::string bytes;
			for (size_t at = 0; at + 1 < hex.size(); at += 2)
			{
				u8 byte = 0;
				if (std::from_chars(hex.data() + at, hex.data() + at + 2, byte, 16).ptr != hex.data() + at + 2)
					return std::nullopt;
				bytes.push_back(static_cast<char>(byte));
			}
			return hex.empty() || hex.size() % 2 != 0 ? std::nullopt : std::optional(bytes);
		}
	} // namespace

	std::string Rehearsal::Read(const std::string_view list)
	{
		std::istringstream lines{std::string(list)};
		for (std::string line; std::getline(lines, line);)
		{
			std::istringstream words(line);
			std::string what;
			if (!(words >> what))
				continue;
			char at = 0;
			bool understood = false;
			if (what == "press")
			{
				Press press{};
				std::string name;
				words >> at >> press.frame >> press.player >> name >> press.frames;
				const std::optional<u32> button = PadHold::ButtonNamed(name);
				understood = words && at == '@' && button && press.player < 2;
				press.button = button.value_or(0);
				m_presses.push_back(press);
			}
			else if (what == "write")
			{
				Write write{};
				std::string hex;
				words >> at >> write.frame >> std::hex >> write.address >> hex >> std::dec >> write.frames;
				const std::optional<std::string> bytes = BytesOf(hex);
				understood = words && at == '@' && bytes && write.address < MainMemory && bytes->size() <= MainMemory - write.address;
				write.bytes = bytes.value_or("");
				m_writes.push_back(std::move(write));
			}
			else if (what == "watch")
			{
				Watch watch{};
				words >> std::hex >> watch.address >> std::dec >> watch.size;
				understood = words && watch.address < MainMemory && watch.size <= MainMemory - watch.address;
				m_watched.push_back(watch);
			}
			else if (what == "until")
			{
				understood = static_cast<bool>(words >> m_end);
			}
			if (!understood)
				return "not understood: " + line;
		}
		return m_end == 0 ? "until FRAME is missing" : "";
	}

	bool Rehearsal::Record(const std::string& file)
	{
		if (file.empty())
			return true;
		m_record.open(file, std::ios::binary);
		return m_record.is_open();
	}

	void Rehearsal::Step(PadHold& pads)
	{
		if (!IsRunning())
			return;
		for (const Press& press : m_presses)
		{
			if (press.frame == m_frame)
				pads.Press(press.player, press.button, press.frames);
		}
		for (const Write& write : m_writes)
		{
			if (m_frame >= write.frame && m_frame - write.frame < write.frames)
				vtlb_memSafeWriteBytes(write.address, write.bytes.data(), static_cast<u32>(write.bytes.size()));
		}
		std::string seen;
		for (const Watch& watch : m_watched)
		{
			seen.resize(watch.size);
			vtlb_memSafeReadBytes(watch.address, seen.data(), watch.size);
			m_record.write(seen.data(), watch.size);
		}
		if (++m_frame == m_end)
			m_record.close();
	}
} // namespace CVS2
