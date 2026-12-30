// AVPE frontend ownership of the PCSX2 core lifecycle.
#include "pcsx2-avpe/EmulationThread.h"

#include "pcsx2-avpe/Runtime.h"
#include "pcsx2-avpe/Settings.h"

#include "pcsx2/AVPE/GuestClock.h"
#include "pcsx2/AVPE/LoadPace.h"
#include "pcsx2/AVPE/ProblemReport.h"
#include "pcsx2/GS/GS.h"
#include "pcsx2/Host.h"
#include "pcsx2/VMManager.h"

#include "common/Console.h"
#include "common/Error.h"

#include <lucent/log.h>

#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QMetaObject>
#include <QtCore/QtGlobal>

#include <array>

namespace AVPE
{
	EmulationThread::EmulationThread(QThread* ui_thread)
		: m_ui_thread(ui_thread)
	{
		setStackSize(VMManager::EMU_THREAD_STACK_SIZE);
	}

	EmulationThread::~EmulationThread() = default;

	void EmulationThread::Start(VMBootParameters boot_parameters)
	{
		m_boot_parameters = std::make_unique<VMBootParameters>(std::move(boot_parameters));
		QThread::start();
		m_started.acquire();
		moveToThread(this);
	}

	void EmulationThread::Stop()
	{
		if (!isRunning())
			return;
		QMetaObject::invokeMethod(this, [this]() { StopInThread(); }, Qt::QueuedConnection);
		wait();
	}

	void EmulationThread::Run(std::function<void()> function, const bool block)
	{
		if (IsCurrentThread())
		{
			function();
			return;
		}
		QMetaObject::invokeMethod(this, std::move(function),
			block ? Qt::BlockingQueuedConnection : Qt::QueuedConnection);
	}

	void EmulationThread::Post(std::function<void()> function)
	{
		QMetaObject::invokeMethod(this, std::move(function), Qt::QueuedConnection);
	}

	void EmulationThread::PumpEvents()
	{
		Q_ASSERT(IsCurrentThread());
		if (m_event_loop)
			m_event_loop->processEvents(QEventLoop::AllEvents);
	}

	void EmulationThread::Wake()
	{
		Run([this]() {
			if (m_event_loop)
				m_event_loop->quit();
		},
			false);
	}

	bool EmulationThread::IsCurrentThread() const
	{
		return QThread::currentThread() == this;
	}

	bool EmulationThread::BootCompletedSuccessfully() const
	{
		Q_ASSERT(IsCurrentThread());
		return m_boot_completed_successfully;
	}

	void EmulationThread::RequestShutdown()
	{
		if (!IsCurrentThread())
		{
			QMetaObject::invokeMethod(this, &EmulationThread::RequestShutdown, Qt::QueuedConnection);
			return;
		}

		const VMState state = VMManager::GetState();
		if (state == VMState::Paused && m_event_loop)
			m_event_loop->quit();
		if (state != VMState::Shutdown)
			VMManager::SetState(VMState::Stopping);
		else
			StopInThread();
	}

	void EmulationThread::StopInThread()
	{
		ProblemReport::Process().Abandon();
		if (VMManager::HasValidVM())
			VMManager::Shutdown(false);
		m_stop_requested.store(true, std::memory_order_release);
		if (m_event_loop)
			m_event_loop->quit();
	}

	static VMBootResult Boot(const VMBootParameters& parameters, Error* const error)
	{
#ifdef _WIN32
		if (const int kept = Host::GetBaseIntSettingValue("EmuCore/GS", "Renderer", static_cast<int>(GSRendererType::Auto)); kept != static_cast<int>(GSRendererType::Auto))
		{
			Console.WarningFmt("AVPE: {} is kept from an earlier start, where what comes before it failed. Without the line Renderer in PCSX2.ini all are tried again.",
				Pcsx2Config::GSOptions::GetRendererName(static_cast<GSRendererType>(kept)));
		}
#endif
		VMBootResult result = VMManager::Initialize(parameters, error);
		if (result == VMBootResult::StartupSuccess)
			Console.WriteLnFmt("AVPE: The pictures are drawn with {}.", Pcsx2Config::GSOptions::GetRendererName(GSGetCurrentRenderer()));
#if defined(_WIN32) || defined(__APPLE__)
#ifdef _WIN32
		constexpr std::array Renderers{GSRendererType::Auto, GSRendererType::VK, GSRendererType::DX11};
#else
		constexpr std::array Renderers{GSRendererType::Auto, GSRendererType::Metal};
#endif
		// Of the graphics systems the computer has, the core tries only the one it is set to, or the one it holds for the best. The next
		// that works is kept; when that one fails on a later start, a new graphics card for one, the search begins again.
		if (result != VMBootResult::StartupFailure)
			return result;
		const auto failed = static_cast<GSRendererType>(
			Host::GetBaseIntSettingValue("EmuCore/GS", "Renderer", static_cast<int>(GSRendererType::Auto)));
		for (const GSRendererType renderer : Renderers)
		{
			if (renderer == failed)
				continue;
			// In the log file, which a player can send.
			Console.WarningFmt("AVPE: No start: {} Trying {}.", error->GetDescription(), Pcsx2Config::GSOptions::GetRendererName(renderer));
			Host::SetBaseIntSettingValue("EmuCore/GS", "Renderer", static_cast<int>(renderer));
			result = VMManager::Initialize(parameters, error);
			if (result == VMBootResult::StartupSuccess)
			{
				Console.WriteLnFmt("AVPE: The pictures are drawn with {}, which is kept.", Pcsx2Config::GSOptions::GetRendererName(renderer));
				Host::CommitBaseSettingChanges();
				return result;
			}
		}
		Host::RemoveBaseSettingValue("EmuCore/GS", "Renderer");
#endif
		return result;
	}

	void EmulationThread::run()
	{
		QEventLoop event_loop;
		m_event_loop = &event_loop;
		m_started.release();

		if (!VMManager::Internal::CPUThreadInitialize())
		{
			lucent::error("avpe-core", "PCSX2 CPU-thread initialization failed");
			VMManager::Internal::CPUThreadShutdown();
			Runtime::RequestApplicationExit(EXIT_FAILURE);
			m_event_loop = nullptr;
			return;
		}

		Settings::PrepareSaves();
		LoadPace::Process().Enable();
		GuestClock::RunAtDeviceSpeed();
		Error error;
		const VMBootResult boot_result = Boot(*m_boot_parameters, &error);
		m_boot_parameters.reset();
		if (boot_result != VMBootResult::StartupSuccess)
		{
			lucent::error("avpe-core", "game boot failed: {}", error.GetDescription());
			Runtime::RequestApplicationExit(EXIT_FAILURE);
			m_stop_requested.store(true, std::memory_order_release);
		}
		else
		{
			m_boot_completed_successfully = true;
			VMManager::SetState(VMState::Running);
		}

		while (!m_stop_requested.load(std::memory_order_acquire))
		{
			switch (VMManager::GetState())
			{
				case VMState::Shutdown:
				case VMState::Paused:
					event_loop.exec();
					break;
				case VMState::Running:
					event_loop.processEvents(QEventLoop::AllEvents);
					VMManager::Execute();
					break;
				case VMState::Resetting:
					VMManager::Reset();
					break;
				case VMState::Stopping:
					ProblemReport::Process().Abandon();
					VMManager::Shutdown(false);
					break;
				case VMState::Initializing:
					break;
			}
		}

		VMManager::Internal::CPUThreadShutdown();
		m_event_loop = nullptr;
		moveToThread(m_ui_thread);
	}
} // namespace AVPE
