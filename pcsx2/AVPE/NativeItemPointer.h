// Mouse on AVP:E's menu and HUD items by where they were drawn. Fork-local.

#pragma once

#include "AVPE/NativeMenuInput.h"

namespace AVPE::NativeItemPointer
{
	enum class Status : u8
	{
		Success,
		// Nothing there answers the mouse.
		NoItem,
		GuestMemoryError,
		ShuttleFailure,
	};

	struct Result
	{
		Status status = Status::NoItem;
		u32 item = 0;
		// The item had the focus already; otherwise it gets it at the next safe boundary.
		bool focused = false;
		const char* error = "";
	};

	// Points are normalized to the presented image.
	// Focuses the item of this menu under the point, as moving to it with the pad does.
	Result Point(u32 menu, float normalized_x, float normalized_y);
	// Arms the order of a card item that needs a place on the ground; false for any other.
	bool ArmPlacedOrder(u32 item);
	// Fires the item of the shown HUD menu under the point, as its pad button does. A greyed
	// order there takes the click and does nothing.
	Result ClickHud(float normalized_x, float normalized_y);
} // namespace AVPE::NativeItemPointer
