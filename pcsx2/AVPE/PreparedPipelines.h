// The graphics card's programs, built before the game needs them. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace AVPE
{
	// A graphics driver takes 10 to 300 ms for a new combination of shader and state, and the game stands still for it. The
	// combinations are known by the raw bytes of the core's selector; the list of those the game uses is shipped with the program.
	class PreparedPipelines final
	{
	public:
		static inline constexpr size_t KeySize = 32;
		using Key = std::array<u8, KeySize>;
		using Pipeline = u64;
		// Called on the worker, or 0 for one that cannot be built.
		using Build = std::function<Pipeline(const Key& key)>;

		PreparedPipelines() = default;
		~PreparedPipelines();
		PreparedPipelines(const PreparedPipelines&) = delete;
		PreparedPipelines& operator=(const PreparedPipelines&) = delete;

		// The list as text: a line "layout" with the mark of the selector's layout, then one combination a line in hex digits. A list
		// for another layout gives nothing.
		static std::vector<Key> Read(std::string_view text, u64 layout);
		static std::string Write(const Key& key);

		// In the order given, on a thread of the lowest priority.
		void Start(std::vector<Key> keys, Build build);
		// The pipeline, which is then the caller's; nothing when the caller has to build it. Waits for one that is being built.
		std::optional<Pipeline> Take(const Key& key);
		// Without waiting; one that is still to be built stays in its turn.
		std::optional<Pipeline> TakeReady(const Key& key);
		// Next in turn. False when it was asked for before: a draw asks in each frame, and may not push the others back.
		bool Ask(const Key& key);
		// Ends the thread and gives back what nobody took.
		std::vector<Pipeline> Stop();

	private:
		void Work(const Build& build);

		std::mutex m_mutex;
		std::condition_variable m_wake;
		std::condition_variable m_done;
		std::deque<Key> m_waiting;
		std::optional<Key> m_in_work;
		std::map<Key, Pipeline> m_ready;
		std::set<Key> m_asked;
		std::thread m_worker;
		bool m_stop = false;
	};
} // namespace AVPE
