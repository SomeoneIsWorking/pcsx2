#include "AVPE/ClipRecorder.h"
#include "AVPE/FinishedPicture.h"

#include <lucent/jpeg.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

// Else the shots in a player's report are heard at another moment than they are seen, once there was a pause or a load.
TEST(ClipRecorderTest, SoundStaysWithThePictureOverAPauseAndALoad)
{
	constexpr u32 Width = 32, Height = 32;
	constexpr double Shot = 6.0, ShotEnds = 6.5;
	AVPE::FinishedPicture::Process().Allow();
	AVPE::ClipRecorder clip;
	ASSERT_TRUE(clip.Start());

	double now = 100.0;
	const auto pass = [&](const double until, const double speed) {
		std::array<float, 128> sound;
		while (now < 100.0 + until)
		{
			now += 64.0 / 48000.0 / std::max(speed, 1.0);
			const bool shot = now >= 100.0 + Shot && now < 100.0 + ShotEnds;
			sound.fill(shot ? 0.5f : 0.0f);
			if (speed > 0.0)
				clip.GiveSound(sound, now);
			if (!clip.IsPictureDue(now))
				continue;
			const std::vector<u8> rows(size_t{Width} * Height * 4, shot ? 255 : 0);
			clip.GivePicture(rows.data(), Width * 4, Width, Height, now);
			clip.Kept(); // it is packed by then
		}
	};
	pass(2.0, 1.0);
	pass(4.0, 0.0);
	pass(4.5, 10.0);
	pass(8.0, 1.0);

	const lucent::clip::Clip kept = clip.Kept();
	EXPECT_NEAR(kept.seconds, 8.0, 0.2);
	ASSERT_GT(kept.audio_rate, 0);
	const auto seen = std::ranges::find_if(kept.frames, [](const lucent::clip::Frame& frame) {
		const auto picture = lucent::jpeg::decode(frame.jpeg);
		return picture.has_value() && picture->rgba.front() > 128;
	});
	const auto heard = std::ranges::find_if(kept.audio, [](const s16 sample) { return std::abs(sample) > 8000; });
	ASSERT_NE(seen, kept.frames.end());
	ASSERT_NE(heard, kept.audio.end());
	EXPECT_NEAR(seen->at, static_cast<double>(heard - kept.audio.begin()) / kept.audio_rate, 0.2);

	clip.Stop();
	EXPECT_TRUE(clip.Kept().frames.empty());
}
