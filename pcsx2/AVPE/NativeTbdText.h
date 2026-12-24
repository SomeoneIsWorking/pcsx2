// PC wording for AVP:E's PS2-specific TBD strings. Fork-local.

#pragma once

#include "AVPE/KeyBindings.h"
#include "AVPE/GuestSymbols.h"
#include "common/Pcsx2Defs.h"

#include <functional>
#include <optional>
#include <span>
#include <string_view>

namespace AVPE
{
	// Rewrites published TBD strings in place as each file loads, before its objects
	// read them. The same text is published under another symbol by every menu that has
	// it, so a string is known by its words. A replacement never grows the string.
	class NativeTbdText final
	{
	public:
		// CTbdFile::SetupPublics epilogue; InitTypes and object creation follow.
		static inline constexpr u32 SetupPublicsExit = Symbol::CTbdFile_SetupPublics_exit;
		// CTbdFixupManager::pSymbolTable: {mask, buckets}; a bucket is
		// {entries, last index, capacity}; an entry is {value, crc, label}.
		static inline constexpr u32 SymbolTablePointer = Symbol::pSymbolTable__16CTbdFixupManager;

		struct Access
		{
			std::function<bool(u32, void*, u32)> read;
			std::function<bool(u32, const void*, u32)> write;

			static Access Guest();
		};

		struct Wording
		{
			std::string_view original;
			// ConfirmToken stands for the confirm key's name, ScrollToken for the camera's keys, and a
			// default key in braces for the one the player has in its place.
			std::string_view replacement;
			// Tells of keys and the mouse, so a controller keeps the original.
			bool keyboard_only = false;
		};
		static inline constexpr std::string_view ConfirmToken = "{key}";
		// The controller button that does what those texts say.
		static inline constexpr std::string_view ControllerConfirm = "START";
		static inline constexpr std::string_view ScrollToken = "{scroll}";
		static const std::span<const Wording> Wordings;

		// Gives every published PS2 text its PC wording; returns how many changed, or
		// nothing when the symbol table is unreadable.
		static std::optional<u32> Rewrite(std::string_view confirm_label, const Access& access, bool keyboard = true,
			const KeyBindings& keys = KeyBindings::Process());
		static void ObserveSetupPublicsExit();
	};
} // namespace AVPE
