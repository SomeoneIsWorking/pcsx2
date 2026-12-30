// The places in the game's program where the port has work to do. Fork-local.

#include "CVS2/GameSteps.h"

#include "CVS2/OptionMenu.h"
#include "CVS2/PictureSwap.h"
#include "CVS2/SilentSaves.h"
#include "CVS2/WideView.h"

namespace CVS2
{
	bool GameSteps::Has(const u32 pc)
	{
		return PictureSwap::IsStep(pc) || SilentSaves::IsStep(pc) || OptionMenu::IsStep(pc) || WideView::IsStep(pc);
	}

	void GameSteps::Take(const u32 pc)
	{
		if (PictureSwap::IsStep(pc))
			PictureSwap::Step(pc);
		else if (SilentSaves::IsStep(pc))
			SilentSaves::Process().Step(pc);
		else if (OptionMenu::IsStep(pc))
			OptionMenu::Process().Step(pc);
		else
			WideView::Process().Step(pc);
	}
} // namespace CVS2
