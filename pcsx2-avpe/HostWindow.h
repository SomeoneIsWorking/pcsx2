// AVPE-owned product window. Fork-local; independent of the PCSX2 GUI.
#pragma once

#include "pcsx2-avpe/HostInputRouter.h"
#include "pcsx2-avpe/HostPointerInput.h"
#include "pcsx2-avpe/InputQueue.h"
#include "pcsx2-avpe/MouseHold.h"
#include "pcsx2-avpe/Opening.h"

#include "AVPE/GameCursor.h"

#include "common/WindowInfo.h"

#include <QtCore/QTimer>
#include <QtWidgets/QMainWindow>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

class QCloseEvent;
class QEvent;
class QKeyEvent;
class QMouseEvent;
class QObject;
class QWidget;

namespace AVPE
{
	class HostBackend;
	class RenderSurface;

	class HostWindow final : public QMainWindow
	{
		Q_OBJECT

	public:
		explicit HostWindow(HostBackend& backend, QWidget* parent = nullptr);
		~HostWindow() override;

		std::optional<WindowInfo> getWindowInfo();

		// Before the game starts, with the start's picture in it.
		void Open(bool fullscreen, Opening opening);

		// The game's thread, once a frame: what the player did since the last one, and what the port has to do in the game.
		void StepInput();
		// Any thread: done on the game's thread among the player's keys, in their order.
		void Do(std::function<void()> work);
		// The game's thread: what the mouse does in the game.
		HostPointerInput& Pointer() { return m_pointer_input; }
		// Any thread: a key for each letter, as if the keyboard of this window had been typed on.
		void Type(const std::string& text);

	public Q_SLOTS:
		std::optional<WindowInfo> AcquireRenderWindow(
			bool recreate_window, bool fullscreen, bool render_to_main, bool surfaceless);
		void ReleaseRenderWindow();
		void ResizeRenderWindow(qint32 width, qint32 height);
		void SetMouseMode(bool relative_mode, bool hide_cursor);
		void SetMouseLock(bool locked);

	protected:
		void closeEvent(QCloseEvent* event) override;
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		using Clock = std::chrono::steady_clock;

		void Tick();
		// Has the game's thread step also where it shows no frames.
		void StepWithoutFrames();
		// The mission's cursor, none for a controller, and the system's own anywhere else.
		void ShowCursor();
		bool HandleMouseButton(const QMouseEvent& event);
		// The game's thread. The form of a report has the keys and the mouse while it is open.
		void PressKey(const QKeyEvent& event);
		void ReleaseKey(const QKeyEvent& event);
		// A button that goes up under the form was the game's before, which hears of it once it goes on.
		void InTheGame(std::function<void()> release);
		void ToggleFullscreen();
		void createRenderSurface(bool fullscreen);
		void destroyRenderSurface();
		void DropScene();

		HostBackend& m_backend;
		RenderSurface* m_surface = nullptr;
		std::shared_ptr<const StartScene::Picture> m_scene;
		QWidget* m_surface_container = nullptr;
		InputQueue m_input_queue;
		// The game's thread.
		HostInputRouter m_input_router;
		HostPointerInput m_pointer_input;
		std::unordered_set<int> m_form_keys;
		std::vector<std::function<void()>> m_after_form;
		std::atomic_bool m_step_posted{false};
		std::atomic<Clock::time_point> m_last_step{Clock::time_point{}};
		// What is on the surface now.
		std::shared_ptr<const GameCursor::Picture> m_cursor;
		bool m_cursor_set = false;
		bool m_types = false;
		bool m_cursor_hidden = false;
		qreal m_cursor_scale = 0.0;
		MouseHold m_mouse_hold;
		QTimer m_input_timer;
		bool m_closing = false;
	};

	extern HostWindow* g_host_window;
} // namespace AVPE
