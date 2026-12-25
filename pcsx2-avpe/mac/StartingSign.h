// "Loading" in the window while the graphics are not ready to draw it themselves. Fork-local.

#pragma once

#include <QtGui/qwindowdefs.h>

namespace AVPE::StartingSign
{
	// A Mac translates the shaders at the program's first start, for some seconds, with nothing in the window. Main thread.
	void Show(WId window);
	void Hide();
} // namespace AVPE::StartingSign
