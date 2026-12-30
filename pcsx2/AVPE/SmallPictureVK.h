// The window's picture made small for ClipRecorder, by the graphics card with Vulkan. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <memory>
#include <optional>

class GSDownloadTextureVK;
class GSTextureVK;

namespace AVPE
{
	// GS thread. Nothing here waits for the card: a picture is given when it has come, and until then no other is made.
	class SmallPictureVK final
	{
	public:
		SmallPictureVK();
		~SmallPictureVK();

		// With the finished picture, before it is handed to the window.
		void Take(GSTextureVK& shown);
		void Destroy();

	private:
		std::unique_ptr<GSTextureVK> m_twice; // on the way down, so that thin lines and letters stay
		std::unique_ptr<GSTextureVK> m_small;
		std::unique_ptr<GSDownloadTextureVK> m_copy;
		// Of the one that is on its way: when it was shown, and the card's work that makes it.
		std::optional<double> m_shown_at;
		u64 m_made_with = 0;
	};
} // namespace AVPE
