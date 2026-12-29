// The setup screen's own look: a document, its stylesheet and pictures, from the program's resources. Fork-local.

#pragma once

#include <optional>
#include <string>
#include <vector>

namespace AVPE
{
	struct SetupLook
	{
		struct File
		{
			// As the stylesheet has it.
			std::string name;
			std::string bytes;
		};

		// What setup-ui takes as a title's own design (its docs/design.md).
		std::string document;
		std::string stylesheet;
		// PNG files, drawn from the SVG files of the resources for a screen of this height.
		std::vector<File> pictures;

		// Nothing when a file is missing or cannot be drawn. `screen_height` is in pixels.
		static std::optional<SetupLook> Load(int screen_height);
	};
} // namespace AVPE
