// The last seconds of the game, with picture and sound. Fork-local.

#include "AVPE/ClipRecorder.h"

#include "AVPE/FinishedPicture.h"
#include "SPU2/spu2.h"

#include <lucent/clip_recorder.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

namespace AVPE
{
	namespace
	{
		constexpr double Seconds = 12.0;
		constexpr int SoundRate = static_cast<int>(SPU2::SAMPLE_RATE) / 2;
		// How far the sound may be from the clock of the pictures. The game makes it in steps of a picture, and a slow moment is made up for.
		constexpr double MostApart = 0.1;
	} // namespace

	struct ClipRecorder::Recording
	{
		lucent::clip::Recorder recorder{{.seconds = Seconds, .rate = Rate, .audio_rate = SoundRate, .audio_channels = 1}};
		// The sound's thread: up to when there is sound, and whether some is left out until the clock is there too.
		std::optional<double> sound_until;
		bool is_ahead = false;
		// The time of all holds, and when the last one began. Changed only while no picture and no sound comes.
		std::atomic<double> held{0.0};
		std::atomic<double> hold_began{0.0};
		// The GS thread.
		std::vector<u8> rows;
	};

	ClipRecorder::ClipRecorder() = default;
	ClipRecorder::~ClipRecorder() = default;

	bool ClipRecorder::Start()
	{
		if (!FinishedPicture::Process().IsAllowed())
			return false;
		std::lock_guard lock(m_mutex);
		if (m_recording == nullptr)
			m_recording = std::make_shared<Recording>();
		m_on.store(true, std::memory_order_relaxed);
		return true;
	}

	void ClipRecorder::Stop()
	{
		std::shared_ptr<Recording> last;
		std::lock_guard lock(m_mutex);
		m_on.store(false, std::memory_order_relaxed);
		last = std::exchange(m_recording, nullptr);
	}

	void ClipRecorder::Hold()
	{
		std::lock_guard lock(m_mutex);
		if (m_on.exchange(false, std::memory_order_relaxed))
			m_recording->hold_began.store(Now(), std::memory_order_relaxed);
	}

	void ClipRecorder::GoOn()
	{
		std::lock_guard lock(m_mutex);
		if (m_recording == nullptr || m_on.load(std::memory_order_relaxed))
			return;
		m_recording->held.store(m_recording->held.load(std::memory_order_relaxed) + Now() - m_recording->hold_began.load(std::memory_order_relaxed), std::memory_order_relaxed);
		m_on.store(true, std::memory_order_relaxed);
	}

	std::shared_ptr<ClipRecorder::Recording> ClipRecorder::Current() const
	{
		std::lock_guard lock(m_mutex);
		return m_recording;
	}

	lucent::clip::Clip ClipRecorder::Kept() const
	{
		const std::shared_ptr<Recording> recording = Current();
		return recording != nullptr ? recording->recorder.clip() : lucent::clip::Clip();
	}

	double ClipRecorder::Now()
	{
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	bool ClipRecorder::IsPictureDue(const double now) const
	{
		const std::shared_ptr<Recording> recording = Current();
		return recording != nullptr && recording->recorder.due(now - recording->held.load(std::memory_order_relaxed));
	}

	void ClipRecorder::GivePicture(const u8* const rows, const u32 pitch, const u32 width, const u32 height, const double shown_at)
	{
		const std::shared_ptr<Recording> recording = Current();
		// One that was still on its way as the game stopped would come before those that are kept.
		if (recording == nullptr || shown_at < recording->hold_began.load(std::memory_order_relaxed))
			return;
		const size_t row = size_t{width} * sizeof(u32);
		std::span<const u8> pixels(rows, row * height);
		if (pitch != row)
		{
			recording->rows.resize(row * height);
			for (u32 y = 0; y < height; y++)
				std::memcpy(&recording->rows[y * row], rows + size_t{y} * pitch, row);
			pixels = recording->rows;
		}
		recording->recorder.add_picture({pixels, static_cast<int>(width), static_cast<int>(height), lucent::jpeg::Order::Rgba}, shown_at - recording->held.load(std::memory_order_relaxed));
	}

	void ClipRecorder::GiveSound(const std::span<const float> samples, const double clock)
	{
		const std::shared_ptr<Recording> recording = Current();
		if (recording == nullptr)
			return;
		const double now = clock - recording->held.load(std::memory_order_relaxed);
		// A pause has no sound, and a load runs ahead of the clock.
		double& until = recording->sound_until.has_value() ? *recording->sound_until : recording->sound_until.emplace(now);
		if (recording->is_ahead && until > now)
			return;
		recording->is_ahead = until > now + MostApart;
		if (recording->is_ahead)
			return;
		if (until < now - MostApart)
		{
			const std::vector<s16> silence(static_cast<size_t>(std::min(now - until, Seconds) * SoundRate));
			recording->recorder.add_audio(silence);
			until = now;
		}
		// Two moments of both sides make one of the clip.
		constexpr size_t Step = 4;
		std::array<s16, 256> mixed;
		for (size_t from = 0; from + Step <= samples.size();)
		{
			size_t count = 0;
			for (; count < mixed.size() && from + Step <= samples.size(); from += Step, count++)
			{
				const float sum = samples[from] + samples[from + 1] + samples[from + 2] + samples[from + 3];
				mixed[count] = static_cast<s16>(std::clamp(sum * (32767.0f / Step), -32768.0f, 32767.0f));
			}
			recording->recorder.add_audio(std::span(mixed).first(count));
			until += static_cast<double>(count) / SoundRate;
		}
	}

	ClipRecorder& ClipRecorder::Process()
	{
		static ClipRecorder process;
		return process;
	}
} // namespace AVPE
