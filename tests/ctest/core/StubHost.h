// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

namespace StubHost
{
	// Called by the console's thread once a frame. Nothing where no test wants it.
	extern void (*on_frame)();
} // namespace StubHost
