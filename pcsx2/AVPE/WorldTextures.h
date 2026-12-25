// The finer textures of the 3D world: made in the background, kept on disk, given to the texture cache. Fork-local.

#pragma once

#include "AVPE/TextureMaker.h"

#include "common/Pcsx2Defs.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace AVPE
{
	// The game's textures are known by a name made of what is in them. Only those the 3D world is drawn with are asked for:
	// letters, panels and icons stay as they are.
	class WorldTextures final
	{
		using Clock = std::chrono::steady_clock;

	public:
		// A change of what is made, or how it is kept, needs a new number.
		static inline constexpr u32 Version = 4;
		static inline constexpr size_t MostGraphicsMemory = 512u * 1024 * 1024;

		struct Finished
		{
			std::string name;
			TextureMaker::Made made;
		};

		~WorldTextures();

		// Any thread. The file is the network's. What another version kept in the folder goes.
		void Use(const std::string& folder, std::string network_file);
		void TurnOn(bool on) { m_on.store(on, std::memory_order_relaxed); }
		bool IsOn() const { return m_on.load(std::memory_order_relaxed) && m_can.load(std::memory_order_relaxed); }

		// GS thread. What an earlier play made, from the disk.
		std::optional<TextureMaker::Made> Find(const std::string& name) const;
		bool IsAsked(const std::string& name) const { return m_asked.contains(name); }
		void Ask(const std::string& name, TextureMaker::Texture texture);
		std::vector<Finished> TakeFinished();
		// Whether the textures now on the graphics card, seen or not, may stay there.
		static bool Keeps(const size_t graphics_memory) { return graphics_memory < MostGraphicsMemory; }
		// Whether it was turned on or off since the last call.
		bool HasChanged();

		// Any thread. The game is late, or loads: nothing more is made for a while. A handheld that worked at its limit is slow
		// for seconds after, so work during a load would be paid for with the first frames of the mission.
		static inline constexpr float FullCard = 0.9f;
		static inline constexpr std::chrono::seconds RestWhenLate{2};
		static inline constexpr std::chrono::seconds RestAfterLoad{5};
		void Rest(std::chrono::seconds time);
		bool Rests() const { return Clock::now().time_since_epoch().count() < m_rest_until.load(std::memory_order_relaxed); }

		void Stop();

		static std::vector<u8> ToFile(const TextureMaker::Made& made);
		static std::optional<TextureMaker::Made> FromFile(std::vector<u8> file);

		static WorldTextures& Process();

	private:
		struct Job
		{
			std::string name;
			TextureMaker::Texture texture;
		};

		// A mission asks for most of its textures as it begins, when the game has much else to do.
		static inline constexpr std::chrono::seconds Quiet{3};
		static inline constexpr std::chrono::seconds LongestQuiet{15};

		std::string PathOf(const std::string& name) const;
		void Work();
		// Read by the first worker that needs it.
		std::shared_ptr<const TextureMaker> Maker();

		std::atomic<bool> m_on{false};
		std::atomic<bool> m_can{false};
		std::string m_folder;
		std::string m_network_file;

		// GS thread.
		std::set<std::string> m_asked;
		bool m_was_on = false;

		// The GS thread takes it in each frame: held for moments only.
		std::mutex m_mutex;
		std::condition_variable m_wake;
		std::deque<Job> m_jobs;
		// The first of these jobs, and the last.
		Clock::time_point m_first_asked;
		Clock::time_point m_last_asked;
		std::vector<Finished> m_finished;
		// Workers alone. Reading the network takes longer than a frame has.
		std::mutex m_maker_mutex;
		std::shared_ptr<const TextureMaker> m_maker;
		std::vector<std::thread> m_workers;
		std::atomic<bool> m_stop{false};
		std::atomic<Clock::rep> m_rest_until{0};
	};
} // namespace AVPE
