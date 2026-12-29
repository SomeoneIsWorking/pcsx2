// Which disc the program starts, or what it asks the player instead. Fork-local.

#pragma once

#include "AVPE/DiscRefusal.h"

#include <functional>
#include <string>
#include <utility>

namespace AVPE
{
	struct DiscToStart
	{
		// Empty where the player has to choose one.
		std::string disc;
		// What was wrong with the last one then, for the setup screen; if there was one.
		DiscRefusal refusal;

		// `named` came with the program's start, `kept` is the one of the last time; either may be empty. Every one is judged, as a
		// file may have been replaced or damaged since. `why_not` says why a file is not the disc, if it is not.
		static DiscToStart Find(const std::string& named, const std::string& kept, const std::function<bool(const std::string&)>& exists,
			const std::function<DiscRefusal(const std::string&)>& why_not)
		{
			if (named.empty() && kept.empty())
				return {};
			const std::string& disc = named.empty() ? kept : named;
			if (named.empty() && !exists(kept))
				return {.refusal = {.reason = "The game disc is no longer at " + kept + ".", .kind = DiscRefusal::Kind::Gone}};
			DiscRefusal refusal = why_not(disc);
			return refusal ? DiscToStart{.refusal = std::move(refusal)} : DiscToStart{.disc = disc};
		}
	};
} // namespace AVPE
