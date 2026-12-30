// How far each stage goes on past the sides of the original picture. Fork-local.

#pragma once

#include "CVS2/WideFrame.h"

namespace CVS2::StageSides
{
	// The widest frame up to `margin` that this stage fills wherever its camera is. Near the camera's ends one side of a stage is short and
	// the other goes on, so the frame shows a place that far towards the middle; the fight and its camera know nothing of it.
	WideFrame Fit(int margin, int stage, float camera);
} // namespace CVS2::StageSides
