// The graphics card's programs, built before the game needs them. Fork-local.

#include "AVPE/PreparedPipelines.h"

#include "AVPE/BackgroundThread.h"

#include "common/StringUtil.h"
#include "common/Threading.h"

#include <lucent/log.h>

#include <algorithm>
#include <chrono>

namespace AVPE
{
	namespace
	{
		constexpr std::string_view LayoutWord = "layout ";
	}

	PreparedPipelines::~PreparedPipelines()
	{
		Stop();
	}

	std::vector<PreparedPipelines::Key> PreparedPipelines::Read(const std::string_view text, const u64 layout)
	{
		std::vector<Key> keys;
		bool fits = false;
		for (const std::string_view line : StringUtil::SplitString(text, '\n', true))
		{
			if (line.starts_with('#'))
				continue;
			if (line.starts_with(LayoutWord))
			{
				fits = StringUtil::FromChars<u64>(line.substr(LayoutWord.size()), 16) == layout;
				continue;
			}
			const std::optional<std::vector<u8>> bytes = StringUtil::DecodeHex(line);
			if (!fits || !bytes || bytes->size() != KeySize)
				continue;
			Key key;
			std::ranges::copy(*bytes, key.begin());
			keys.push_back(key);
		}
		return keys;
	}

	std::string PreparedPipelines::Write(const Key& key)
	{
		return StringUtil::EncodeHex(key.data(), static_cast<int>(key.size()));
	}

	void PreparedPipelines::Start(std::vector<Key> keys, Build build)
	{
		Stop();
		m_stop = false;
		m_waiting.assign(keys.begin(), keys.end());
		m_worker = std::thread([this, build = std::move(build)] { Work(build); });
	}

	std::optional<PreparedPipelines::Pipeline> PreparedPipelines::Take(const Key& key)
	{
		{
			std::unique_lock lock(m_mutex);
			std::erase(m_waiting, key);
			m_done.wait(lock, [this, &key] { return m_in_work != key; });
		}
		return TakeReady(key);
	}

	std::optional<PreparedPipelines::Pipeline> PreparedPipelines::TakeReady(const Key& key)
	{
		const std::lock_guard lock(m_mutex);
		const auto ready = m_ready.find(key);
		// One that could not be built stays noted, so that it is not asked for again in each draw.
		if (ready == m_ready.end() || ready->second == 0)
			return std::nullopt;
		const Pipeline pipeline = ready->second;
		m_ready.erase(ready);
		return pipeline;
	}

	bool PreparedPipelines::Ask(const Key& key)
	{
		{
			const std::lock_guard lock(m_mutex);
			if (!m_asked.insert(key).second || m_in_work == key || m_ready.contains(key))
				return false;
			std::erase(m_waiting, key);
			m_waiting.push_front(key);
		}
		m_wake.notify_one();
		return true;
	}

	std::vector<PreparedPipelines::Pipeline> PreparedPipelines::Stop()
	{
		{
			const std::lock_guard lock(m_mutex);
			m_stop = true;
		}
		m_wake.notify_all();
		if (m_worker.joinable())
			m_worker.join();
		std::vector<Pipeline> left;
		for (const auto& [key, pipeline] : m_ready)
		{
			if (pipeline != 0)
				left.push_back(pipeline);
		}
		m_ready.clear();
		m_waiting.clear();
		m_asked.clear();
		return left;
	}

	void PreparedPipelines::Work(const Build& build)
	{
		Threading::SetNameOfCurrentThread("AVPE pipelines");
		StepBack();
		const auto begun = std::chrono::steady_clock::now();
		std::unique_lock lock(m_mutex);
		const size_t known = m_waiting.size();
		bool told = false;
		while (true)
		{
			if (m_waiting.empty() && !told && known > 0)
			{
				told = true;
				lucent::info("avpe-pipelines", "{} prepared in {} ms", known,
					std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begun).count());
			}
			m_wake.wait(lock, [this] { return m_stop || !m_waiting.empty(); });
			if (m_stop)
				return;
			const Key key = m_waiting.front();
			m_waiting.pop_front();
			m_in_work = key;
			lock.unlock();
			const Pipeline pipeline = build(key);
			lock.lock();
			m_in_work.reset();
			m_ready.emplace(key, pipeline);
			m_done.notify_all();
		}
	}
} // namespace AVPE
