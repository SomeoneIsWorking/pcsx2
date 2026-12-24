#include "AVPE/TextureGate.h"

#include <gtest/gtest.h>

#include <map>

namespace
{
	TEST(TextureGate, EndsTheGapsOfTheGround)
	{
		std::map<u32, u32> written;
		AVPE::TextureGate::Install([&written](const u32 address, const u32 word) { written[address] = word; });
		// STCYCL 1, 1 in the word after the gate's MSCNT.
		EXPECT_EQ(written, (std::map<u32, u32>{{0x002D15F4, 0x01000101}}));
	}
} // namespace
