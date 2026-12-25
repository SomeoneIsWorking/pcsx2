// The game's memory card library, answered from a folder of files. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeSaveFolder.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <future>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace AVPE
{
	// The game starts a library call and then waits for it with sceMcSync. Here each one is done by the time it returns,
	// so nothing waits for a card, and there is no card to insert, format or fill.
	class NativeSaveCalls
	{
	public:
		struct Guest
		{
			bool (*read)(u32 address, void* destination, u32 size);
			bool (*write)(u32 address, const void* source, u32 size);

			static Guest Live();
		};

		// A call's arguments a0 to a3, t0 and t1.
		using Arguments = std::array<u32, 6>;

		// The library starts here, before the game uses anything else of it.
		static inline constexpr u32 StartPc = Symbol::sceMcInit;

		// Host thread, before the game runs; without it the library is left alone.
		void Use(std::filesystem::path root);
		bool ShouldInstrumentEePc(u32 pc) const;
		// CPU thread; null without one. Waits for a save that is still being written.
		const NativeSaveFolder* Folder();
		// Before the first mission is kept: taking this much from the system then would hold a frame up.
		void MakeRoom(size_t memory) { m_copy.resize(memory); }
		// EE thread, where the game would write its mission after what it has `begun` with: takes a copy of the mission, which
		// goes into the file the game closes next.
		void KeepMission(std::span<const u8> begun, std::span<const u8> memory);
		// CPU thread: whether the game goes on while the files it closes are written. Else its Close waits and tells how it went.
		void WriteBeside(bool beside);
		// How the files written beside the game went since then; nothing while one is being written.
		std::optional<bool> Written() const;
		// EE thread: makes the calls return at once; what they return is Answer's. Messages about them no longer wait.
		static void Install(const Guest& guest);
		// EE thread, at a call's first instruction.
		s32 Answer(u32 pc, const Arguments& arguments, const Guest& guest);

		static NativeSaveCalls& Process();

	private:
		void Finish();
		s32 Close(s32 file);
		s32 Start(u32 pc, const Arguments& arguments, const Guest& guest);
		s32 List(const Arguments& arguments, const Guest& guest);

		std::optional<NativeSaveFolder> m_folder;
		// Of the call sceMcSync is asked about next.
		std::optional<s32> m_result;
		std::vector<NativeSaveFolder::Entry> m_listed;
		size_t m_next_listed = 0;

		// The game's memory as it was, kept for the next save too.
		std::vector<u8> m_copy;
		std::optional<std::vector<u8>> m_begun;
		bool m_beside = false;
		// Files closed and not written yet, whether one of them is the mission in the copy, and whether one went wrong.
		std::atomic<u32> m_unwritten{0};
		std::atomic<bool> m_copy_unwritten{false};
		std::atomic<bool> m_failed{false};
		// The last of them, which waits for those before it. Uses the copy, so it is the first to go.
		std::future<void> m_writing;
	};
} // namespace AVPE
