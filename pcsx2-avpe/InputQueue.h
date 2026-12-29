// The window's keys and mouse on their way to the game's thread. Fork-local; not for upstream PCSX2.
#pragma once

#include <deque>
#include <functional>
#include <mutex>

namespace AVPE
{
	// What a key or the mouse does needs calls into the game, which has time for them once a frame. A window that waited for each
	// would take the next event only then, so a quick mouse fell behind by a frame or two for every move.
	class InputQueue final
	{
	public:
		using Event = std::function<void()>;

		struct Host
		{
			// An event waits; and it is done or gone.
			std::function<void()> asked;
			std::function<void()> answered;
		};

		explicit InputQueue(Host host);
		~InputQueue();

		// Any thread.
		void Add(Event event);
		// As Add, but of moves without anything between them only the last counts.
		void Move(Event event);

		// The game's thread: all that wait, in their order. A call into the game may come here again; what waits then stays for later.
		void Run();
		bool IsRunning() const { return m_running; }
		// Any thread.
		bool IsEmpty() const;

	private:
		struct Waiting
		{
			Event event;
			bool is_move;
		};

		Host m_host;
		mutable std::mutex m_mutex;
		std::deque<Waiting> m_waiting;
		// The game's thread.
		bool m_running = false;
	};
} // namespace AVPE
