// The finer textures of the 3D world: made in the background, kept on disk, given to the texture cache. Fork-local.

#include "AVPE/WorldTextures.h"

#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/StringUtil.h"
#include "common/Threading.h"

#include <lucent/log.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#if defined(_WIN32)
#include "common/RedtapeWindows.h"
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace AVPE
{
	namespace
	{
		constexpr u32 FileMark = 0x54575641; // "AVWT"
		// More threads take a handheld's power from its graphics card, and the game falls below 60.
		constexpr u32 CoresPerWorker = 12;
		constexpr u32 MostWorkers = 2;

		struct FileHead
		{
			u32 mark;
			u16 width;
			u16 height;
			u8 least_alpha;
			u8 most_alpha;
			u16 levels;
		};

		// The game goes first wherever there are too few cores.
		void StepBack()
		{
#if defined(_WIN32)
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#elif defined(__linux__)
			constexpr int Nicest = 19;
			setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), Nicest);
#endif
		}
	} // namespace

	WorldTextures::~WorldTextures()
	{
		Stop();
	}

	void WorldTextures::Use(const std::string& folder, std::string network_file)
	{
		m_folder = Path::Combine(folder, std::to_string(Version));
		m_network_file = std::move(network_file);
		Error error;
		const bool can = FileSystem::EnsureDirectoryExists(m_folder.c_str(), true, &error);
		if (!can)
			lucent::error("avpe-textures", "no folder for the finer textures: {}", error.GetDescription());
		m_can.store(can, std::memory_order_relaxed);
		FileSystem::FindResultsArray versions;
		FileSystem::FindFiles(folder.c_str(), "*", FILESYSTEM_FIND_FOLDERS | FILESYSTEM_FIND_RELATIVE_PATHS, &versions);
		for (const FILESYSTEM_FIND_DATA& version : versions)
		{
			const std::optional<u32> number = StringUtil::FromChars<u32>(version.FileName);
			if (number && *number != Version && std::to_string(*number) == version.FileName)
				FileSystem::RecursiveDeleteDirectory(Path::Combine(folder, version.FileName).c_str());
		}
	}

	std::string WorldTextures::PathOf(const std::string& name) const
	{
		return Path::Combine(m_folder, name + ".tex");
	}

	std::vector<u8> WorldTextures::ToFile(const TextureMaker::Made& made)
	{
		const FileHead head{FileMark, static_cast<u16>(made.width), static_cast<u16>(made.height), made.alpha.first, made.alpha.second, TextureMaker::Levels};
		std::vector<u8> file(sizeof(head) + made.blocks.size());
		std::memcpy(file.data(), &head, sizeof(head));
		std::ranges::copy(made.blocks, file.begin() + sizeof(head));
		return file;
	}

	std::optional<TextureMaker::Made> WorldTextures::FromFile(std::vector<u8> file)
	{
		FileHead head{};
		if (file.size() < sizeof(head))
			return std::nullopt;
		std::memcpy(&head, file.data(), sizeof(head));
		constexpr u32 Times = TextureMaker::Times;
		if (head.mark != FileMark || head.levels != TextureMaker::Levels || head.width % Times != 0 || head.height % Times != 0 ||
			!TextureMaker::IsWorthIt(head.width / Times, head.height / Times) ||
			file.size() != sizeof(head) + TextureMaker::SizeOf(head.width / Times, head.height / Times))
			return std::nullopt;
		file.erase(file.begin(), file.begin() + sizeof(head));
		return TextureMaker::Made{.width = head.width, .height = head.height, .alpha = {head.least_alpha, head.most_alpha}, .blocks = std::move(file)};
	}

	std::optional<TextureMaker::Made> WorldTextures::Find(const std::string& name) const
	{
		std::optional<std::vector<u8>> file = FileSystem::ReadBinaryFile(PathOf(name).c_str());
		return file ? FromFile(std::move(*file)) : std::nullopt;
	}

	void WorldTextures::Ask(const std::string& name, TextureMaker::Texture texture)
	{
		if (!m_asked.insert(name).second)
			return;
		std::lock_guard lock(m_mutex);
		if (m_workers.empty())
		{
			m_stop.store(false, std::memory_order_relaxed);
			const u32 workers = std::clamp(std::thread::hardware_concurrency() / CoresPerWorker, 1u, MostWorkers);
			for (u32 worker = 0; worker < workers; worker++)
				m_workers.emplace_back([this] { Work(); });
		}
		m_last_asked = Clock::now();
		if (m_jobs.empty())
			m_first_asked = m_last_asked;
		m_jobs.push_back({name, std::move(texture)});
		m_wake.notify_one();
	}

	std::vector<WorldTextures::Finished> WorldTextures::TakeFinished()
	{
		std::lock_guard lock(m_mutex);
		return std::exchange(m_finished, {});
	}

	void WorldTextures::Rest(const std::chrono::seconds time)
	{
		// A long rest is not cut short by a late frame.
		const Clock::rep until = std::max(m_rest_until.load(std::memory_order_relaxed), (Clock::now() + time).time_since_epoch().count());
		m_rest_until.store(until, std::memory_order_relaxed);
	}

	bool WorldTextures::HasChanged()
	{
		return std::exchange(m_was_on, IsOn()) != IsOn();
	}

	std::shared_ptr<const TextureMaker> WorldTextures::Maker()
	{
		std::lock_guard lock(m_maker_mutex);
		if (m_maker)
			return m_maker;
		const std::optional<std::vector<u8>> file = FileSystem::ReadBinaryFile(m_network_file.c_str());
		std::optional<PictureNetwork> network = file ? PictureNetwork::Read(*file) : std::nullopt;
		if (!network)
		{
			lucent::error("avpe-textures", "no finer textures: {} is missing or damaged", m_network_file);
			m_can.store(false, std::memory_order_relaxed);
			return nullptr;
		}
		m_maker = std::make_shared<const TextureMaker>(std::move(*network));
		return m_maker;
	}

	void WorldTextures::Work()
	{
		Threading::SetNameOfCurrentThread("AVPE textures");
		StepBack();
		const auto stop = [this] { return m_stop.load(std::memory_order_relaxed); };
		while (true)
		{
			Job job;
			{
				std::unique_lock lock(m_mutex);
				m_wake.wait(lock, [this, &stop] { return stop() || !m_jobs.empty(); });
				const auto begin = [this] { return std::min(m_last_asked + Quiet, m_first_asked + LongestQuiet); };
				while (!stop() && Clock::now() < begin())
					m_wake.wait_until(lock, begin());
				if (stop())
					return;
				if (m_jobs.empty())
					continue;
				job = std::move(m_jobs.front());
				m_jobs.pop_front();
			}
			const std::shared_ptr<const TextureMaker> maker = Maker();
			if (!maker)
				return;
			const auto begun = Clock::now();
			// Asked in each row of a picture.
			std::optional<TextureMaker::Made> made = maker->Make(job.texture, [this, &stop] {
				constexpr std::chrono::milliseconds Nap{50};
				while (!stop() && Rests())
					std::this_thread::sleep_for(Nap);
				return stop();
			});
			if (!made)
				return;
			// Beside its place first: a half written file never has the name.
			const std::vector<u8> file = ToFile(*made);
			const std::string path = PathOf(job.name);
			const std::string beside = path + ".new";
			Error error;
			if (!FileSystem::WriteBinaryFile(beside.c_str(), file.data(), file.size()) || !FileSystem::RenamePath(beside.c_str(), path.c_str(), &error))
				lucent::warn("avpe-textures", "could not keep {}: {}", path, error.GetDescription());
			lucent::debug("avpe-textures", "{} made in {} ms", job.name,
				std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begun).count());
			std::lock_guard lock(m_mutex);
			m_finished.push_back({std::move(job.name), std::move(*made)});
		}
	}

	void WorldTextures::Stop()
	{
		{
			std::lock_guard lock(m_mutex);
			m_stop.store(true, std::memory_order_relaxed);
		}
		m_wake.notify_all();
		for (std::thread& worker : m_workers)
			worker.join();
		m_workers.clear();
		// What was not made is asked for again.
		m_jobs.clear();
		m_asked.clear();
	}

	WorldTextures& WorldTextures::Process()
	{
		static WorldTextures s_process_world_textures;
		return s_process_world_textures;
	}
} // namespace AVPE
