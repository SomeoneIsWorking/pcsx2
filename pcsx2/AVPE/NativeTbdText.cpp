// PC wording for AVP:E's PS2-specific TBD strings. Fork-local.

#include "AVPE/NativeTbdText.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/NativeKeyLabels.h"

#include "vtlb.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace AVPE
{
	namespace
	{
		constexpr u32 MaxBuckets = 4096;
		constexpr u32 MaxBucketEntries = 4096;
		// Enough of a string to tell that it is none of the originals.
		constexpr size_t PrefixSize = 8;

		struct Bucket
		{
			u32 entries;
			s32 last;
			u32 capacity;
		};

		struct Entry
		{
			u32 value;
			u32 crc;
			u32 label;
		};

		// 0xAC is the registered sign in the menus' font.
		constexpr std::array WordingTable = std::to_array<NativeTbdText::Wording>({
			// In this font 0xAC is the Cross button.
			{"Press  \xac  to Skip Intro",
				"Press {key} to Skip"},
			{"Create Profile?",
				"Profile Name:"},
			{"Press START button",
				"Press {key}"},
			{"    The controller in controller port 1\n      has been removed. Reinsert the\n    controller into controller port 1\n        and press the START button\n         to continue with the game.",
				"The controller is gone.\nConnect it again and press {key}\nto continue with the game."},
			{"Error Loading Level\nPress START button to continue",
				"Error Loading Level\nPress {key} to continue"},
			{"Error Loading Level!\nA memory card (8MB) (for PlayStation\xac""2)\nis not inserted into MEMORY CARD slot 1\nPress START button to continue",
				"Error Loading Level!\nYour saved games were not found.\nPress {key} to continue"},
			{"There is insufficient space on the\nmemory card (8MB) (for PlayStation\xac""2).\nAt least %d KB is needed to save \nthis game data. \nDo you want to start?",
				"There is no room for more saved games.\nAt least %d KB is needed to save \nthis game data. \nDo you want to start?"},
			{"Format failed. Memory card (8MB) (for PlayStation\xac""2)\nis already formatted!",
				"The save file is already set up!"},
			{"Memory card (8MB) (for PlayStation\xac""2)\nis not inserted in MEMORY CARD slot 1",
				"Your saved games were not found."},
			{"Load Failed!\nA memory card (8MB) (for PlayStation\xac""2)\n is not inserted in MEMORY CARD slot 1",
				"Load Failed!\nYour saved games were not found."},
			{"A memory card (8MB) (for PlayStation\xac""2)\n is not inserted in MEMORY CARD slot 1",
				"Your saved games were not found."},
			{"Memory card (8MB) (for PlayStation\xac""2) is unformatted. \nDo you want to format?",
				"The save file is empty.\nDo you want to set it up?"},
			{"Memory card (8MB) (for PlayStation\xac""2) is unformatted.\nDo you want to format?",
				"The save file is empty.\nDo you want to set it up?"},
			{"Formatting memory card (8MB) (for PlayStation\xac""2)\ninserted in MEMORY CARD slot 1",
				"Setting up the save file"},
			{"Memory card (8MB) (for PlayStation\xac""2) is not\ninserted into MEMORY CARD slot 1.",
				"Your saved games were not found."},
			{"Please do not remove memory card (8MB)\n (for PlayStation\xac""2).\nPlease do not power off or reset the console.",
				"Please do not close the game."},
			{"Memory card (8MB) (for PlayStation\xac""2) had been changed!\nPlease go back and retry.",
				"The save file has been changed!\nPlease go back and retry."},
			{"Memory card (8MB) (for PlayStation\xac""2)\n is not inserted into MEMORY CARD slot 1.",
				"Your saved games were not found."},
			{"Saving %s.\n\nPlease do not remove memory card (8MB)\n (for PlayStation\xac""2).\nPlease do not power off or reset the console.",
				"Saving %s.\n\nPlease do not close the game."},
			{"Loading %s.\n\nPlease do not remove memory card (8MB) (for PlayStation\xac""2).\nPlease do not power off or reset the console.",
				"Loading %s.\n\nPlease do not close the game."},
			{"Save Failed!\nMemory card (8MB) (for PlayStation\xac""2) has been changed.",
				"Save Failed!\nThe save file has been changed."},
			{"An error occured while formatting\na memory card (8MB) (for PlayStation\xac""2)\nin MEMORY CARD slot 1",
				"The save file could not be set up."},
			{"Save Failed!\nThere is insufficient space on the\nmemory card (8MB) (for PlayStation\xac""2).\nAt least %d KB is needed to save\nthis game data.",
				"Save Failed!\nThere is no room for more saved games.\nAt least %d KB is needed to save\nthis game data."},
			{"Profiles do not match.\nWould you like to overwrite the profile\non the memory card (8MB) (for PlayStation\xac""2)?",
				"Profiles do not match.\nWould you like to overwrite\nthe saved profile?"},
			{"Overwriting profile\nPlease do not turn off or reset the console.\nPlease do not remove memory card (8MB) (for PlayStation\xac""2).",
				"Overwriting profile\nPlease do not close the game."},
			{"No profile exists.\nWould you like to create a profile\non the memory card (8MB) (for PlayStation\xac""2)?",
				"No profile exists.\nWould you like to create a profile?"},
			{"Creating profile and saving game.\nPlease do not turn off or reset the console.\nPlease do not remove memory card (8MB) (for PlayStation\xac""2).",
				"Creating profile and saving game.\nPlease do not close the game."},
			{"Memory card (8MB) (for PlayStation\xac""2)\nhas been removed.",
				"The save file has been removed."},
			{"Memory card (8MB) (for PlayStation\xac""2) is not formatted.\nAt least 2075KB is needed to save this game data.\nDo you want to start?",
				"The save file is not set up.\nYour game cannot be saved.\nDo you want to start?"},
			{"Memory card (8MB) (for PlayStation\xac""2) is not inserted.\nAt least 2075KB is needed to save this game data.\nDo you want to start?",
				"The save file is missing.\nYour game cannot be saved.\nDo you want to start?"},
			{"Memory card (8MB) (for PlayStation\xac""2) is not formatted.",
				"The save file is not set up."},
			{"Creating Profile...\nPlease do not turn off or reset the console.\nPlease do not remove memory card (8MB) (for PlayStation\xac""2).",
				"Creating Profile...\nPlease do not close the game."},
			{"Deleting Profile...\nPlease do not turn off or reset the console.\nPlease do not remove memory card (8MB) (for PlayStation\xac""2).",
				"Deleting Profile...\nPlease do not close the game."},
		});

		static_assert(std::ranges::all_of(WordingTable, [](const NativeTbdText::Wording& wording) {
			return wording.original.size() >= PrefixSize && wording.replacement.size() <= wording.original.size();
		}));

		bool RewriteText(const u32 text, const std::string_view confirm_label, const NativeTbdText::Access& access)
		{
			std::array<char, PrefixSize> prefix{};
			if (!GuestObjects::IsPlausibleAddress(text) || !access.read(text, prefix.data(), PrefixSize))
				return false;
			for (const NativeTbdText::Wording& wording : WordingTable)
			{
				if (!wording.original.starts_with(std::string_view(prefix.data(), PrefixSize)))
					continue;
				std::vector<char> held(wording.original.size() + 1);
				if (!access.read(text, held.data(), static_cast<u32>(held.size())) || held.back() != '\0' ||
					std::string_view(held.data(), held.size() - 1) != wording.original)
				{
					continue;
				}
				std::string replacement(wording.replacement);
				if (const size_t key = replacement.find(NativeTbdText::ConfirmToken); key != std::string::npos)
				{
					if (confirm_label.empty())
						return false;
					replacement.replace(key, NativeTbdText::ConfirmToken.size(), confirm_label);
				}
				if (replacement.size() >= held.size())
					return false;
				replacement.resize(held.size(), '\0');
				return access.write(text, replacement.data(), static_cast<u32>(replacement.size()));
			}
			return false;
		}
	} // namespace

	constinit const std::span<const NativeTbdText::Wording> NativeTbdText::Wordings = WordingTable;

	NativeTbdText::Access NativeTbdText::Access::Guest()
	{
		return {
			.read = [](const u32 address, void* destination, const u32 size) { return vtlb_memSafeReadBytes(address, destination, size); },
			.write = [](const u32 address, const void* source, const u32 size) { return vtlb_memSafeWriteBytes(address, source, size); },
		};
	}

	std::optional<u32> NativeTbdText::Rewrite(const std::string_view confirm_label, const Access& access)
	{
		u32 table = 0;
		std::array<u32, 2> header{};
		if (!access.read(SymbolTablePointer, &table, sizeof(table)) || table == 0 ||
			!access.read(table, header.data(), sizeof(header)) || header[0] >= MaxBuckets)
		{
			return std::nullopt;
		}
		u32 rewritten = 0;
		std::vector<Entry> entries;
		for (u32 index = 0; index <= header[0]; ++index)
		{
			Bucket bucket{};
			if (!access.read(header[1] + index * static_cast<u32>(sizeof(Bucket)), &bucket, sizeof(bucket)))
				return std::nullopt;
			if (bucket.last < 0)
				continue;
			entries.resize(static_cast<size_t>(bucket.last) + 1);
			if (bucket.last >= static_cast<s32>(std::min(bucket.capacity, MaxBucketEntries)) ||
				!access.read(bucket.entries, entries.data(), static_cast<u32>(entries.size() * sizeof(Entry))))
			{
				return std::nullopt;
			}
			for (const Entry& entry : entries)
				rewritten += RewriteText(entry.value, confirm_label, access);
		}
		return rewritten;
	}

	void NativeTbdText::ObserveSetupPublicsExit()
	{
		const std::optional<u32> rewritten =
			Rewrite(NativeKeyLabels::Process().Get(NativeMenuInput::Action::Activate), Access::Guest());
		if (!rewritten.has_value())
			lucent::warn("avpe-text", "the game's symbol table is unreadable; its PS2 texts stay");
		else if (*rewritten != 0)
			lucent::info("avpe-text", "gave {} PS2 texts their PC wording", *rewritten);
	}
} // namespace AVPE
