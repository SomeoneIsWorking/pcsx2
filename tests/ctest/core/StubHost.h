// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/WindowInfo.h"

#include <thread>

namespace StubHost
{
	// Called by the console's thread once a frame. Nothing where no test wants it.
	extern void (*on_frame)();
	// Set with it.
	extern std::thread::id cpu_thread;
	// What the graphics draw into.
	extern WindowInfo window;
} // namespace StubHost
