// Standalone AVPE frontend composition around the PCSX2 core library.
#pragma once

#include "pcsx2-avpe/HostBackend.h"
#include "pcsx2-avpe/Opening.h"
#include "pcsx2/VMManager.h"

#include <QtCore/QObject>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>

class QApplication;
class QWidget;
class QWindow;

namespace AVPE
{
	class ControlChannel;
	class EmulationThread;
	class HostTermination;
	class HostWindow;
	class RenderSurface;

	class Runtime final : public QObject, public HostBackend
	{
		Q_OBJECT

	public:
		explicit Runtime(QApplication& application);
		~Runtime() override;

		static Runtime* Get();
		static void RequestApplicationExit(int exit_code);

		void Start(VMBootParameters boot_parameters, Opening opening);
		// After the start, as a command needs the game's thread: opens the channel for the port's own checks and agents, which this file tells of. Whether it is open.
		bool TakeCommands(const std::string& file);
		void Stop();
		// After it stopped: the console started, but not the game.
		bool FoundNoGame() const { return m_found_no_game.load(std::memory_order_relaxed); }
		EmulationThread& GetEmulationThread();

		std::optional<WindowInfo> AcquireRenderWindow(bool recreate_window);
		void ReleaseRenderWindow();
		std::optional<WindowInfo> GetTopLevelWindowInfo();
		void RequestResize(s32 width, s32 height);
		void RequestMouseMode(bool relative_mode, bool hide_cursor);
		void RequestMouseLock(bool locked);
		bool IsFullscreen() const;
		void SetFullscreen(bool fullscreen);

		void ConnectWindow(HostWindow& window) override;
		void ConnectRenderSurface(RenderSurface& surface) override;
		std::optional<WindowInfo> GetWindowInfo(QWindow& window) const override;
		std::optional<WindowInfo> GetWindowInfo(QWidget& window) const override;
		void ResizeWindow(QWidget& window, s32 width, s32 height) const override;
		void RequestExit() override;
		void RunOnGameThread(std::function<void()> function) override;
		// The game's thread, once a frame.
		void PumpInput();

	private:
		std::unique_ptr<EmulationThread> m_emulation_thread;
		std::unique_ptr<HostWindow> m_window;
		std::unique_ptr<HostTermination> m_termination;
		std::unique_ptr<ControlChannel> m_control;
		std::atomic_bool m_found_no_game{false};
	};
} // namespace AVPE
