// The start's picture in the window while the graphics are not ready to draw it themselves. Fork-local.

#pragma once

#include "pcsx2/AVPE/StartScene.h"

#include <QtGui/qwindowdefs.h>

namespace AVPE::StartingSign
{
	// A Mac translates the shaders at the program's first start, for some seconds, with nothing in the window. Main thread.
	// Without a picture it is the word "Loading".
	void Show(WId window, const StartScene::Picture* scene);
	void Hide();
} // namespace AVPE::StartingSign
