// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/WindowInfo.h"

#include <optional>
#include <vector>

// A window for the whole console, on a Mac only: elsewhere there is none.
namespace TestWindow
{
	// As large as the program's own at its start. On the first thread. It does not take the keyboard from another program.
	bool Open();
	// A view in no window, of so many pixels: drawn and handed over all the same, and nobody sees it. On the first thread.
	void OpenUnseen(u32 width, u32 height);
	// Any thread, the window or the view, nothing where none was opened.
	std::optional<WindowInfo> Get();
	// Lets the system work for this long; on the first thread.
	void Pump(double seconds);
	// Whether the system shows any of it: what is covered is not drawn at full speed.
	bool IsSeen();
	struct Picture
	{
		u32 width, height;
		std::vector<u32> pixels; // blue lowest
	};
	// What the system shows in the window, without the title; any thread.
	std::optional<Picture> Look();
	void Close();
} // namespace TestWindow
