// The game's memory card library, answered from a folder of files. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeSaveFolder.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <filesystem>
#include <optional>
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
		// CPU thread; null without one.
		const NativeSaveFolder* Folder() const { return m_folder.has_value() ? &*m_folder : nullptr; }
		// EE thread: makes the calls return at once; what they return is Answer's. Messages about them no longer wait.
		static void Install(const Guest& guest);
		// EE thread, at a call's first instruction.
		s32 Answer(u32 pc, const Arguments& arguments, const Guest& guest);

		static NativeSaveCalls& Process();

	private:
		s32 Start(u32 pc, const Arguments& arguments, const Guest& guest);
		s32 List(const Arguments& arguments, const Guest& guest);

		std::optional<NativeSaveFolder> m_folder;
		// Of the call sceMcSync is asked about next.
		std::optional<s32> m_result;
		std::vector<NativeSaveFolder::Entry> m_listed;
		size_t m_next_listed = 0;
	};
} // namespace AVPE
