// How the game's window begins, so that it takes the place of the setup window unseen.
#pragma once

#include "pcsx2/AVPE/StartScene.h"

#include <QtCore/QRect>

#include <memory>
#include <optional>

namespace AVPE
{
	struct Opening
	{
		// What the setup window showed last. Without it one is drawn for the game's window.
		std::shared_ptr<const StartScene::Picture> scene;
		// Where that window was, without its frame, in the desktop's units.
		std::optional<QRect> place;
		bool maximized = false;
		// The window itself, open until the game's covers it.
		std::shared_ptr<void> before;
	};
} // namespace AVPE
