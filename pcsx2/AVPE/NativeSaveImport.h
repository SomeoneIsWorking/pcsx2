// Takes the game's saves out of a memory card image. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace AVPE::NativeSaveImport
{
	struct File
	{
		std::string folder;
		std::string name;
		std::vector<u8> bytes;
	};

	// Every file in the game's own folders, or nothing when the image is damaged or not a card.
	std::optional<std::vector<File>> ReadCard(std::span<const u8> image);

	// Fills the folder from the card if there is a card and no folder yet. The card is left as it is.
	void ImportOnce(const std::filesystem::path& card, const std::filesystem::path& folder);

	// Adds the profiles of a card the player names. A profile that is there already is not touched; false if
	// anything was not taken over.
	bool ImportCard(const std::filesystem::path& card, const std::filesystem::path& folder);
} // namespace AVPE::NativeSaveImport
