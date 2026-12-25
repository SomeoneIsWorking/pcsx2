#include "AVPE/PreparedPipelines.h"
#include "GS/Renderers/Vulkan/GSDeviceVK.h"
#include "common/FileSystem.h"

#include <gtest/gtest.h>

#include <atomic>
#include <future>

namespace
{
	using AVPE::PreparedPipelines;
	using Key = PreparedPipelines::Key;

	Key Numbered(const u8 number)
	{
		Key key{};
		key[0] = number;
		return key;
	}

	TEST(PreparedPipelines, TheListIsForOneLayout)
	{
		const std::string text = "# a note\nlayout 12ab\n" + PreparedPipelines::Write(Numbered(7)) + "\nabcd\n";
		const std::vector<Key> keys = PreparedPipelines::Read(text, 0x12ab);
		ASSERT_EQ(keys.size(), 1u);
		EXPECT_EQ(keys[0], Numbered(7));
		EXPECT_TRUE(PreparedPipelines::Read(text, 0x12ac).empty());
		EXPECT_TRUE(PreparedPipelines::Read("", 0x12ab).empty());
	}

	TEST(PreparedPipelines, OneInWorkIsWaitedForAndOneStillToComeIsTheCallers)
	{
		std::promise<void> begun;
		std::promise<void> go_on;
		std::atomic<u32> built{0};
		PreparedPipelines pipelines;
		pipelines.Start({Numbered(1), Numbered(2)}, [&](const Key& key) -> u64 {
			built++;
			if (key == Numbered(1))
			{
				begun.set_value();
				go_on.get_future().wait();
			}
			return key[0];
		});
		begun.get_future().wait();
		EXPECT_FALSE(pipelines.TakeReady(Numbered(1)).has_value());
		// Nobody builds it twice.
		EXPECT_FALSE(pipelines.Take(Numbered(2)).has_value());
		go_on.set_value();
		EXPECT_EQ(pipelines.Take(Numbered(1)), std::optional<u64>(1));
		EXPECT_FALSE(pipelines.Take(Numbered(1)).has_value());
		EXPECT_TRUE(pipelines.Stop().empty());
		EXPECT_EQ(built, 1u);
	}

	TEST(PreparedPipelines, OneAskedForIsBuiltAndWhatNobodyTookIsGivenBack)
	{
		PreparedPipelines pipelines;
		pipelines.Start({}, [](const Key& key) -> u64 { return key[0]; });
		EXPECT_TRUE(pipelines.Ask(Numbered(5)));
		std::optional<u64> ready;
		while (!ready)
		{
			// Asked for in each draw until it is there.
			pipelines.Ask(Numbered(5));
			ready = pipelines.TakeReady(Numbered(5));
		}
		EXPECT_EQ(ready, std::optional<u64>(5));
		std::promise<void> built;
		pipelines.Start({Numbered(6), Numbered(7)}, [&](const Key& key) -> u64 {
			if (key == Numbered(7))
				built.set_value();
			return key[0];
		});
		built.get_future().wait();
		EXPECT_EQ(pipelines.Stop(), (std::vector<u64>{6, 7}));
	}

	TEST(PreparedPipelines, OneThatCannotBeBuiltIsLeftToTheCaller)
	{
		PreparedPipelines pipelines;
		pipelines.Start({Numbered(1)}, [](const Key&) -> u64 { return 0; });
		EXPECT_FALSE(pipelines.Take(Numbered(1)).has_value());
		EXPECT_TRUE(pipelines.Ask(Numbered(2)));
		EXPECT_FALSE(pipelines.Take(Numbered(2)).has_value());
		EXPECT_FALSE(pipelines.Ask(Numbered(2)));
		EXPECT_TRUE(pipelines.Stop().empty());
	}

	TEST(PreparedPipelines, TwoAskedForInTurnDoNotPushEachOtherBack)
	{
		std::promise<void> go_on;
		std::vector<u8> order;
		std::promise<void> last;
		PreparedPipelines pipelines;
		pipelines.Start({Numbered(1), Numbered(2), Numbered(3), Numbered(4)}, [&](const Key& key) -> u64 {
			if (key == Numbered(1))
				go_on.get_future().wait();
			order.push_back(key[0]);
			if (order.size() == 4)
				last.set_value();
			return key[0];
		});
		EXPECT_TRUE(pipelines.Ask(Numbered(4)));
		EXPECT_TRUE(pipelines.Ask(Numbered(3)));
		EXPECT_FALSE(pipelines.Ask(Numbered(4)));
		go_on.set_value();
		last.get_future().wait();
		pipelines.Stop();
		EXPECT_EQ(order.size(), 4u);
		EXPECT_EQ(order.back(), 2);
	}

	// A change to the core's selectors makes the list worthless: record it anew with tools/known_pipelines.py.
	TEST(PreparedPipelines, TheShippedListIsForTheCoreAsItIs)
	{
		const std::optional<std::string> list = FileSystem::ReadFileToString(AVPE_TEST_RESOURCES "/avpe/known-pipelines.txt");
		ASSERT_TRUE(list.has_value());
		EXPECT_FALSE(PreparedPipelines::Read(*list, GSDeviceVK::PreparedLayout()).empty()) << "layout " << std::hex << GSDeviceVK::PreparedLayout();
	}
} // namespace
