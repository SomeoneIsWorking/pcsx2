// Which controls the player uses now, and so which HUD and prompts AVP:E shows. Fork-local.

#pragma once

#include <atomic>

namespace AVPE
{
	// Follows the last device touched. A keyboard and mouse player gets the PC HUD and key names;
	// a controller player gets the original HUD and prompts.
	class InputLayout final
	{
	public:
		void SeeKeyboardOrMouse() { m_controller.store(false, std::memory_order_relaxed); }
		void SeeController() { m_controller.store(true, std::memory_order_relaxed); }
		bool IsController() const { return m_controller.load(std::memory_order_relaxed); }

		static InputLayout& Process();

	private:
		std::atomic<bool> m_controller{false};
	};
} // namespace AVPE
