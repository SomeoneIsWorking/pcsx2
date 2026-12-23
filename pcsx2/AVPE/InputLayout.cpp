// Which controls the player uses now, and so which HUD and prompts AVP:E shows. Fork-local.

#include "AVPE/InputLayout.h"

namespace AVPE
{
	InputLayout& InputLayout::Process()
	{
		static InputLayout s_process_layout;
		return s_process_layout;
	}
} // namespace AVPE
