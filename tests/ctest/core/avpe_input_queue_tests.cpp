#include "pcsx2-avpe/InputQueue.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace
{
	using AVPE::InputQueue;

	class InputQueueTest : public testing::Test
	{
	protected:
		std::string done;
		int asked = 0;
		int answered = 0;
		std::unique_ptr<InputQueue> queue = std::make_unique<InputQueue>(InputQueue::Host{[this] { asked++; }, [this] { answered++; }});

		InputQueue::Event Note(const char what)
		{
			return [this, what] { done += what; };
		}
	};

	TEST_F(InputQueueTest, OnlyTheLastOfMovesWithNothingBetweenCounts)
	{
		queue->Move(Note('1'));
		queue->Move(Note('2'));
		queue->Add(Note('p'));
		queue->Move(Note('3'));
		queue->Move(Note('4'));
		queue->Add(Note('r'));
		EXPECT_FALSE(queue->IsEmpty());
		queue->Run();
		EXPECT_EQ(done, "2p4r");
		EXPECT_EQ(asked, 4);
		EXPECT_EQ(answered, 4);
		EXPECT_TRUE(queue->IsEmpty());
	}

	TEST_F(InputQueueTest, AnEventThatComesHereAgainIsDoneBeforeTheNext)
	{
		queue->Add([this] {
			queue->Add(Note('b'));
			queue->Run();
			done += 'a';
		});
		queue->Run();
		EXPECT_EQ(done, "ab");
		EXPECT_FALSE(queue->IsRunning());
	}

	TEST_F(InputQueueTest, WhatIsLeftAtTheEndIsAnsweredNotDone)
	{
		queue->Add(Note('a'));
		queue->Move(Note('b'));
		queue.reset();
		EXPECT_EQ(answered, asked);
		EXPECT_TRUE(done.empty());
	}
} // namespace
