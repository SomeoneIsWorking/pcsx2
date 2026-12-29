// The window's keys and mouse on their way to the game's thread. Fork-local; not for upstream PCSX2.

#include "pcsx2-avpe/InputQueue.h"

#include <optional>
#include <utility>

namespace AVPE
{
	InputQueue::InputQueue(Host host)
		: m_host(std::move(host))
	{
	}

	InputQueue::~InputQueue()
	{
		for (size_t left = m_waiting.size(); left > 0; left--)
			m_host.answered();
	}

	void InputQueue::Add(Event event)
	{
		{
			std::lock_guard lock(m_mutex);
			m_waiting.push_back({std::move(event), false});
		}
		m_host.asked();
	}

	void InputQueue::Move(Event event)
	{
		{
			std::lock_guard lock(m_mutex);
			if (!m_waiting.empty() && m_waiting.back().is_move)
			{
				m_waiting.back().event = std::move(event);
				return;
			}
			m_waiting.push_back({std::move(event), true});
		}
		m_host.asked();
	}

	bool InputQueue::IsEmpty() const
	{
		std::lock_guard lock(m_mutex);
		return m_waiting.empty();
	}

	void InputQueue::Run()
	{
		if (std::exchange(m_running, true))
			return;
		const auto next = [this]() -> std::optional<Event> {
			std::lock_guard lock(m_mutex);
			if (m_waiting.empty())
				return std::nullopt;
			Event event = std::move(m_waiting.front().event);
			m_waiting.pop_front();
			return event;
		};
		while (const std::optional<Event> event = next())
		{
			(*event)();
			m_host.answered();
		}
		m_running = false;
	}
} // namespace AVPE
