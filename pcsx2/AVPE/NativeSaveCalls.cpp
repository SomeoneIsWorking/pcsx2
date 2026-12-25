// The game's memory card library, answered from a folder of files. Fork-local.

#include "AVPE/NativeSaveCalls.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/MissionSave.h"
#include "vtlb.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace AVPE
{
	namespace
	{
		constexpr std::array Calls{
			Symbol::sceMcOpen, Symbol::sceMcClose, Symbol::sceMcRead, Symbol::sceMcWrite, Symbol::sceMcSeek, Symbol::sceMcMkdir,
			Symbol::sceMcDelete, Symbol::sceMcGetDir, Symbol::sceMcGetInfo, Symbol::sceMcFormat, Symbol::sceMcSync};
		// jr $ra; nop
		constexpr std::array<u32, 2> ReturnAtOnce{0x03E00008, 0};
		// Each loads the seconds a message such as "Creating Profile..." stays at least.
		constexpr std::array MessageSeconds{Symbol::GSavePacifyMenu_shown_seconds, Symbol::GRecoverProfilePacifyMenu_shown_seconds,
			Symbol::GCreateProfilePacifyMenu_shown_seconds};
		// lui $v0, 0
		constexpr u32 NoSeconds = 0x3C020000;
		constexpr s32 NoCallToWaitFor = -1;
		constexpr s32 CallDone = 1;
		constexpr u32 CardKind = 2;
		constexpr u32 FreeKilobytes = 8000;
		constexpr u32 LargestTransfer = 8 * 1024 * 1024;

		// sceMcTblGetDir
		struct FolderEntry
		{
			std::array<u8, 8> created;
			std::array<u8, 8> changed;
			u32 size;
			u16 attributes;
			u16 reserved;
			std::array<u32, 2> reserved_words;
			std::array<char, 32> name;
		};
		static_assert(sizeof(FolderEntry) == 64);
		constexpr u16 FolderAttributes = 0x8427;
		constexpr u16 FileAttributes = 0x8497;

		std::string ReadName(const NativeSaveCalls::Guest& guest, const u32 address)
		{
			constexpr u32 Longest = 1023;
			std::string name;
			char letter = 0;
			while (name.size() < Longest && guest.read(address + static_cast<u32>(name.size()), &letter, 1) && letter != 0)
				name.push_back(letter);
			return name;
		}

		void WriteWord(const NativeSaveCalls::Guest& guest, const u32 address, const u32 value)
		{
			if (address != 0)
				guest.write(address, &value, sizeof(value));
		}

		// {pad, second, minute, hour, day, month, year}
		std::array<u8, 8> CardTime(const std::time_t time)
		{
			std::tm parts{};
#ifdef _WIN32
			localtime_s(&parts, &time);
#else
			localtime_r(&time, &parts);
#endif
			const u16 year = static_cast<u16>(parts.tm_year + 1900);
			return {0, static_cast<u8>(parts.tm_sec), static_cast<u8>(parts.tm_min), static_cast<u8>(parts.tm_hour),
				static_cast<u8>(parts.tm_mday), static_cast<u8>(parts.tm_mon + 1), static_cast<u8>(year), static_cast<u8>(year >> 8)};
		}
	} // namespace

	NativeSaveCalls::Guest NativeSaveCalls::Guest::Live()
	{
		return {
			.read = GuestObjects::ReadBytes,
			.write = [](const u32 address, const void* const source, const u32 size) { return vtlb_memSafeWriteBytes(address, source, size); },
		};
	}

	void NativeSaveCalls::Use(std::filesystem::path root)
	{
		Finish();
		m_folder.emplace(std::move(root));
		m_result.reset();
		m_listed.clear();
	}

	bool NativeSaveCalls::ShouldInstrumentEePc(const u32 pc) const
	{
		return m_folder.has_value() && (pc == StartPc || std::ranges::find(Calls, pc) != Calls.end());
	}

	void NativeSaveCalls::Install(const Guest& guest)
	{
		for (const u32 call : Calls)
			guest.write(call, ReturnAtOnce.data(), sizeof(ReturnAtOnce));
		for (const u32 seconds : MessageSeconds)
			guest.write(seconds, &NoSeconds, sizeof(NoSeconds));
	}

	s32 NativeSaveCalls::Answer(const u32 pc, const Arguments& arguments, const Guest& guest)
	{
		if (pc != Symbol::sceMcSync)
		{
			m_result = Start(pc, arguments, guest);
			return 0;
		}
		if (!m_result.has_value())
			return NoCallToWaitFor;
		WriteWord(guest, arguments[2], static_cast<u32>(*std::exchange(m_result, std::nullopt)));
		return CallDone;
	}

	s32 NativeSaveCalls::Start(const u32 pc, const Arguments& arguments, const Guest& guest)
	{
		switch (pc)
		{
			case Symbol::sceMcOpen:
				// A new file takes nothing from the disk, so the game need not wait for the one it closed before.
				if ((arguments[3] & NativeSaveFolder::OpenAnew) == 0)
					Finish();
				return m_folder->Open(ReadName(guest, arguments[2]), arguments[3]);
			case Symbol::sceMcClose:
				return Close(static_cast<s32>(arguments[0]));
			case Symbol::sceMcSeek:
				return m_folder->Seek(static_cast<s32>(arguments[0]), static_cast<s32>(arguments[1]), arguments[2]);
			case Symbol::sceMcMkdir:
				Finish();
				return m_folder->MakeFolder(ReadName(guest, arguments[2]));
			case Symbol::sceMcDelete:
				Finish();
				return m_folder->Delete(ReadName(guest, arguments[2]));
			case Symbol::sceMcGetDir:
				return List(arguments, guest);
			case Symbol::sceMcRead:
			{
				std::vector<u8> bytes(std::min(arguments[2], LargestTransfer));
				const s32 count = m_folder->Read(static_cast<s32>(arguments[0]), bytes);
				if (count > 0 && !guest.write(arguments[1], bytes.data(), static_cast<u32>(count)))
					return NativeSaveFolder::Denied;
				return count;
			}
			case Symbol::sceMcWrite:
			{
				std::vector<u8> bytes(std::min(arguments[2], LargestTransfer));
				if (!bytes.empty() && !guest.read(arguments[1], bytes.data(), static_cast<u32>(bytes.size())))
					return NativeSaveFolder::Denied;
				return m_folder->Write(static_cast<s32>(arguments[0]), bytes);
			}
			case Symbol::sceMcGetInfo:
			{
				// The first slot always holds a formatted card with room; the second holds none.
				const bool first = arguments[0] == 0;
				WriteWord(guest, arguments[2], first ? CardKind : 0);
				WriteWord(guest, arguments[3], first ? FreeKilobytes : 0);
				WriteWord(guest, arguments[4], first ? 1 : 0);
				return 0;
			}
			default:
				return 0;
		}
	}

	const NativeSaveFolder* NativeSaveCalls::Folder()
	{
		Finish();
		return m_folder.has_value() ? &*m_folder : nullptr;
	}

	void NativeSaveCalls::KeepMission(const std::span<const u8> begun, const std::span<const u8> memory)
	{
		if (m_copy_unwritten)
			Finish();
		m_begun.emplace(begun.begin(), begun.end());
		m_copy.assign(memory.begin(), memory.end());
	}

	void NativeSaveCalls::WriteBeside(const bool beside)
	{
		m_beside = beside;
		if (beside)
			m_failed = false;
	}

	std::optional<bool> NativeSaveCalls::Written() const
	{
		return m_unwritten != 0 ? std::nullopt : std::optional(!m_failed);
	}

	void NativeSaveCalls::Finish()
	{
		if (m_writing.valid())
			m_writing.get();
	}

	s32 NativeSaveCalls::Close(const s32 file)
	{
		const bool mission = m_begun.has_value();
		NativeSaveFolder::Change change;
		if (mission)
		{
			change = [this, begun = *std::exchange(m_begun, std::nullopt)](std::vector<u8>& bytes) {
				bytes = MissionSave::SlotOf(std::span(bytes).first(std::min(bytes.size(), MissionSave::RecordSize)), begun, m_copy);
			};
		}
		std::function<s32()> write = m_folder->Release(file, std::move(change));
		if (!m_beside)
		{
			Finish();
			return write();
		}
		// The profile's record too: the disk can be busy for a tenth of a second and more.
		m_unwritten++;
		if (mission)
			m_copy_unwritten = true;
		m_writing = std::async(std::launch::async, [this, mission, before = std::move(m_writing), write = std::move(write)] {
			if (before.valid())
				before.wait();
			if (write() != 0)
				m_failed = true;
			if (mission)
				m_copy_unwritten = false;
			m_unwritten--;
		});
		return 0;
	}

	s32 NativeSaveCalls::List(const Arguments& arguments, const Guest& guest)
	{
		const bool continues = arguments[3] != 0;
		if (!continues)
		{
			Finish();
			m_listed = m_folder->List(ReadName(guest, arguments[2]));
			m_next_listed = 0;
		}
		s32 count = 0;
		for (; count < static_cast<s32>(arguments[4]) && m_next_listed < m_listed.size(); m_next_listed++, count++)
		{
			const NativeSaveFolder::Entry& entry = m_listed[m_next_listed];
			FolderEntry shown{};
			shown.created = CardTime(entry.changed);
			shown.changed = shown.created;
			shown.size = entry.size;
			shown.attributes = entry.folder ? FolderAttributes : FileAttributes;
			std::memcpy(shown.name.data(), entry.name.data(), std::min(entry.name.size(), shown.name.size() - 1));
			if (!guest.write(arguments[5] + static_cast<u32>(count) * sizeof(shown), &shown, sizeof(shown)))
				return NativeSaveFolder::Denied;
		}
		return count;
	}

	NativeSaveCalls& NativeSaveCalls::Process()
	{
		static NativeSaveCalls s_process_save_calls;
		return s_process_save_calls;
	}
} // namespace AVPE
