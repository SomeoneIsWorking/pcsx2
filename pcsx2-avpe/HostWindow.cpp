// AVPE-owned product window. Fork-local; independent of the PCSX2 GUI.
#include "pcsx2-avpe/HostWindow.h"

#include "AVPE/InputLayout.h"
#include "AVPE/MissionHud.h"
#include "AVPE/MissionPortraits.h"
#include "AVPE/NativeHostYield.h"
#include "AVPE/NativeProfileName.h"
#include "AVPE/PlayerSettings.h"
#include "AVPE/ProblemReport.h"
#include "AVPE/QuickSave.h"
#include "AVPE/ReportForm.h"
#include "AVPE/SettingsPage.h"
#include "AVPE/PresentedDisplay.h"

#include "pcsx2-avpe/HostBackend.h"
#include "pcsx2-avpe/RenderSurface.h"
#ifdef __APPLE__
#include "pcsx2-avpe/mac/StartingSign.h"
#endif

#include "common/Assertions.h"

#include <lucent/log.h>

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtGui/QCloseEvent>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QInputMethod>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPalette>
#include <QtGui/QPixmap>
#include <QtGui/QWheelEvent>
#include <QtWidgets/QWidget>

#include <utility>

#ifdef _WIN32
#include "common/RedtapeWindows.h"
#endif

namespace AVPE
{
	HostWindow* g_host_window = nullptr;

	static bool IsFullscreenKey(const QKeyEvent& event)
	{
		return event.key() == Qt::Key_F11 ||
		       (event.key() == Qt::Key_Return && event.modifiers().testFlag(Qt::AltModifier));
	}

	HostWindow::HostWindow(HostBackend& backend, QWidget* parent)
		: QMainWindow(parent)
		, m_backend(backend)
		, m_input_queue({.asked = NativeHostYield::Request, .answered = NativeHostYield::CompleteRequest})
	{
		pxAssert(!g_host_window);
		g_host_window = this;
		setWindowTitle(QStringLiteral("Aliens Versus Predator: Extinction"));
		resize(1280, 720);
		// Black until the first frame, not the desktop theme's colour.
		QPalette black = palette();
		black.setColor(QPalette::Window, Qt::black);
		setPalette(black);
		m_input_timer.setInterval(16);
		m_input_timer.setTimerType(Qt::PreciseTimer);
		connect(&m_input_timer, &QTimer::timeout, this, [this]() {
			StepWithoutFrames();
			ShowCursor();
			if (m_scene != nullptr && StartScene::Process().IsPresented())
				DropScene();
		});
		m_backend.ConnectWindow(*this);
	}

	HostWindow::~HostWindow()
	{
		destroyRenderSurface();
		g_host_window = nullptr;
	}

	void HostWindow::Open(const bool fullscreen, Opening opening)
	{
		m_scene = std::move(opening.scene);
		if (opening.place)
			setGeometry(*opening.place);
		if (opening.maximized)
			setWindowState(Qt::WindowMaximized);
		createRenderSurface(fullscreen);
		raise();
		activateWindow();
		if (opening.before != nullptr)
		{
			// The player's keys and clicks wait until the game is there for them.
			constexpr std::chrono::milliseconds Patience{500};
			for (const auto begun = Clock::now(); !m_surface->ShowsScene() && Clock::now() - begun < Patience;)
				QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
			opening.before.reset();
		}
		m_input_timer.start();
	}

	void HostWindow::DropScene()
	{
		m_scene.reset();
		if (m_surface)
			m_surface->SetScene(nullptr);
#ifdef __APPLE__
		StartingSign::Hide();
#endif
	}

	void HostWindow::Tick()
	{
		ProblemReport& report = ProblemReport::Process();
		const bool was_open = report.IsOpen();
		report.Step();
		if (report.IsOpen())
		{
			if (!was_open)
				m_input_router.LetGo();
			return;
		}
		for (const std::function<void()>& release : std::exchange(m_after_form, {}))
			release();
		m_input_router.Tick();
		m_pointer_input.Tick();
		MissionHud::Process().Tick();
		MissionPortraits::Process().Tick();
		NativeProfileName::Process().Tick();
		QuickSave::Process().Tick();
		SettingsPage::Process().Tick();
	}

	void HostWindow::StepInput()
	{
		// What an event or a tick has the game do may come here again.
		if (m_input_queue.IsRunning())
			return;
		m_last_step.store(Clock::now(), std::memory_order_relaxed);
		m_input_queue.Add([this] { Tick(); });
		m_input_queue.Run();
	}

	void HostWindow::Do(std::function<void()> work)
	{
		m_input_queue.Add(std::move(work));
		// Where the game shows no frames nothing else would look at the queue while it holds something.
		m_backend.RunOnGameThread([this] { StepInput(); });
	}

	void HostWindow::PressKey(const QKeyEvent& event)
	{
		if (ProblemReport::Process().IsOpen())
		{
			m_form_keys.insert(event.key());
			// With both, a keyboard gives the third sign of a key, as @ is on many.
			const bool control = event.modifiers().testFlag(Qt::ControlModifier) && !event.modifiers().testFlag(Qt::AltModifier);
			const bool types = !control && !event.modifiers().testFlag(Qt::MetaModifier);
			ProblemReport::Process().Form().Key(static_cast<u32>(event.key()), event.modifiers().testFlag(Qt::ShiftModifier), control,
				types ? event.text().toStdString() : std::string());
			return;
		}
		// Still held from the form.
		if (event.isAutoRepeat() && m_form_keys.contains(event.key()))
			return;
		m_form_keys.erase(event.key());
		m_input_router.HandleKeyPress(event);
	}

	void HostWindow::ReleaseKey(const QKeyEvent& event)
	{
		if (!event.isAutoRepeat())
			m_form_keys.erase(event.key());
		m_input_router.HandleKeyRelease(event);
	}

	void HostWindow::InTheGame(std::function<void()> release)
	{
		if (ProblemReport::Process().IsOpen())
			m_after_form.push_back(std::move(release));
		else
			release();
	}

	void HostWindow::Type(std::string text)
	{
		QMetaObject::invokeMethod(this, [this, text = QString::fromStdString(text)] {
			for (const QChar letter : text)
			{
				const int key = letter == QLatin1Char('\n') ? static_cast<int>(Qt::Key_Return) : letter == QLatin1Char('\t') ? static_cast<int>(Qt::Key_Tab) :
				                                                                                                             letter.toUpper().unicode();
				for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease})
				{
					QKeyEvent event(type, key, Qt::NoModifier, QString(letter));
					if (m_surface)
						QCoreApplication::sendEvent(m_surface, &event);
				}
			} }, Qt::QueuedConnection);
	}

	void HostWindow::StepWithoutFrames()
	{
		// The game shows none behind the form, which has a hand and a recording that moves.
		if (ProblemReport::Process().IsOpen())
		{
			if (!m_step_posted.exchange(true, std::memory_order_relaxed))
			{
				m_backend.RunOnGameThread([this] {
					m_step_posted.store(false, std::memory_order_relaxed);
					StepInput();
				});
			}
			return;
		}
		// Two frames of the PS2's thirty, and some.
		constexpr std::chrono::milliseconds LongestFrame{80};
		if (Clock::now() - m_last_step.load(std::memory_order_relaxed) < LongestFrame || !m_input_queue.IsEmpty())
			return;
		// The waiting event has the game's own waiting loops look here.
		m_input_queue.Add([] {});
		m_backend.RunOnGameThread([this] { StepInput(); });
	}

	void HostWindow::ShowCursor()
	{
		if (!m_surface)
			return;
		const bool controller = InputLayout::Process().IsController();
		const bool types = ProblemReport::Process().IsOpen();
		if (std::exchange(m_types, types) != types)
			QGuiApplication::inputMethod()->update(Qt::ImEnabled);
#ifdef _WIN32
		// With a second screen beside this one the cursor would run past the edge that scrolls. Windows forgets this by itself, with
		// each change of the active window for one.
		const bool stays = isFullScreen() && isActiveWindow() && !controller;
		if (RECT window; stays && GetWindowRect(reinterpret_cast<HWND>(winId()), &window))
			ClipCursor(&window);
		else if (m_cursor_stays)
			ClipCursor(nullptr);
		m_cursor_stays = stays;
#endif
		const std::shared_ptr<const GameCursor::Picture> picture = controller || types ? nullptr : GameCursor::Process().Shown();
		// It changes when the window goes to a screen with another scale.
		const qreal scale = m_surface->devicePixelRatio();
		if (m_cursor_set && picture == m_cursor && controller == m_cursor_hidden && scale == m_cursor_scale)
			return;
		m_cursor_set = true;
		m_cursor = picture;
		m_cursor_hidden = controller;
		m_cursor_scale = scale;
		if (picture == nullptr || picture->pixels.empty())
		{
			controller ? m_surface->setCursor(Qt::BlankCursor) : m_surface->unsetCursor();
			return;
		}
		// The hot spot counts in the desktop's units, the picture in the screen's.
		QPixmap pixmap = QPixmap::fromImage(QImage(reinterpret_cast<const uchar*>(picture->pixels.data()), picture->width, picture->height,
			picture->width * static_cast<int>(sizeof(u32)), QImage::Format_RGBA8888_Premultiplied));
		pixmap.setDevicePixelRatio(scale);
		m_surface->setCursor(QCursor(pixmap, qRound(picture->hot_x / scale), qRound(picture->hot_y / scale)));
	}

	std::optional<WindowInfo> HostWindow::getWindowInfo()
	{
		return m_backend.GetWindowInfo(*this);
	}

	std::optional<WindowInfo> HostWindow::AcquireRenderWindow(
		bool recreate_window, bool fullscreen, bool render_to_main, bool surfaceless)
	{
		Q_UNUSED(render_to_main);
		if (surfaceless)
		{
			destroyRenderSurface();
			return WindowInfo();
		}

		if (!m_surface || recreate_window)
		{
			destroyRenderSurface();
			createRenderSurface(fullscreen);
		}
		else if (fullscreen != isFullScreen())
		{
			fullscreen ? showFullScreen() : showNormal();
		}

		// Two that draw may not take turns on one surface of Wayland's.
		if (QGuiApplication::platformName() == QStringLiteral("wayland"))
			m_surface->SetScene(nullptr);
		m_surface->SetFocus();
		return m_backend.GetWindowInfo(*m_surface);
	}

	void HostWindow::createRenderSurface(bool fullscreen)
	{
		m_surface = new RenderSurface();
		m_surface_container = m_surface->CreateContainer(this);
		m_surface->installEventFilter(this);
		m_surface_container->installEventFilter(this);
		setCentralWidget(m_surface_container);
		m_backend.ConnectRenderSurface(*m_surface);
		m_cursor_set = false;
#ifndef __APPLE__
		m_surface->SetScene(m_scene);
#endif
		fullscreen ? showFullScreen() : (isMaximized() ? showMaximized() : showNormal());
		QGuiApplication::sync();
#ifdef __APPLE__
		if (!StartScene::Process().IsPresented())
			StartingSign::Show(m_surface->winId(), m_scene.get());
#endif
	}

	void HostWindow::ReleaseRenderWindow()
	{
		destroyRenderSurface();
	}

	void HostWindow::destroyRenderSurface()
	{
		if (!m_surface_container)
			return;

#ifdef __APPLE__
		StartingSign::Hide();
#endif
		takeCentralWidget();
		m_surface_container->deleteLater();
		m_surface_container = nullptr;
		m_surface = nullptr;
	}

	void HostWindow::ResizeRenderWindow(qint32 width, qint32 height)
	{
		if (width > 0 && height > 0 && !isFullScreen())
			m_backend.ResizeWindow(*this, width, height);
	}

	void HostWindow::SetMouseMode(bool relative_mode, bool hide_cursor)
	{
		if (!m_surface)
			return;
		m_surface->SetMouseMode(relative_mode, hide_cursor);
		// It puts the plain cursor back.
		m_cursor_set = false;
	}

	void HostWindow::SetMouseLock(bool locked)
	{
		lucent::info("avpe-host", "mouse lock request: {}", locked);
	}

	void HostWindow::ToggleFullscreen()
	{
		// The settings page shows it and Settings keeps it. The window itself may have started unlike the setting.
		const bool fullscreen = !isFullScreen();
		fullscreen ? showFullScreen() : showNormal();
		PlayerSettings::Process().Choose(PlayerSetting::FullScreen, fullscreen ? 1 : 0);
	}

	void HostWindow::closeEvent(QCloseEvent* event)
	{
		if (!m_closing)
		{
			m_closing = true;
			m_backend.RequestExit();
		}
		event->ignore();
	}

	bool HostWindow::HandleMouseButton(const QMouseEvent& event)
	{
		const QEvent::Type type = event.type();
		if (event.button() == Qt::MiddleButton)
		{
			InputLayout::Process().SeeKeyboardOrMouse();
			if (type == QEvent::MouseButtonRelease)
				m_input_queue.Add([this] { InTheGame([this] { m_pointer_input.EndTurn(); }); });
			else
				m_input_queue.Add([this] {
					if (!ProblemReport::Process().IsOpen())
						m_pointer_input.BeginTurn();
				});
			return true;
		}
		if (event.button() != Qt::LeftButton && event.button() != Qt::RightButton)
			return false;
		const HostPointerInput::Button button =
			event.button() == Qt::LeftButton ? HostPointerInput::Button::Primary : HostPointerInput::Button::Secondary;
		InputLayout::Process().SeeKeyboardOrMouse();
		NativeInput::SelectionMode selection = NativeInput::SelectionMode::Replace;
		if (event.modifiers().testFlag(Qt::ShiftModifier))
			selection = NativeInput::SelectionMode::Toggle;
		else if (event.modifiers().testFlag(Qt::ControlModifier))
			selection = NativeInput::SelectionMode::SameType;
		m_input_queue.Add([this, type, button, selection] {
			const bool is_release = type == QEvent::MouseButtonRelease;
			if (is_release)
				InTheGame([this, button, selection] { m_pointer_input.Release(button, selection); });
			if (ProblemReport::Process().IsOpen())
			{
				if (button == HostPointerInput::Button::Primary)
					ProblemReport::Process().Form().Button(!is_release);
			}
			else if (type == QEvent::MouseButtonDblClick)
				m_pointer_input.DoubleClick(button, selection);
			else if (!is_release)
				m_pointer_input.Press(button, selection);
		});
		return true;
	}

	bool HostWindow::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == m_surface || watched == m_surface_container)
		{
			if (event->type() == QEvent::KeyPress &&
				IsFullscreenKey(*static_cast<QKeyEvent*>(event)))
			{
				if (!static_cast<QKeyEvent*>(event)->isAutoRepeat())
					ToggleFullscreen();
				return true;
			}
			if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)
			{
				const std::shared_ptr<const QKeyEvent> key(static_cast<const QKeyEvent*>(event)->clone());
				if (event->type() == QEvent::KeyPress)
				{
					InputLayout::Process().SeeKeyboardOrMouse();
					m_input_queue.Add([this, key] { PressKey(*key); });
				}
				else
				{
					m_input_queue.Add([this, key] { ReleaseKey(*key); });
				}
				return true;
			}
			if (event->type() == QEvent::InputMethodQuery && ProblemReport::Process().IsOpen())
			{
				static_cast<QInputMethodQueryEvent*>(event)->setValue(Qt::ImEnabled, true);
				event->accept();
				return true;
			}
			if (event->type() == QEvent::InputMethod)
			{
				const std::string written = static_cast<const QInputMethodEvent*>(event)->commitString().toStdString();
				m_input_queue.Add([written] {
					if (!written.empty() && ProblemReport::Process().IsOpen())
						ProblemReport::Process().Form().Type(written);
				});
				return true;
			}
			if (event->type() == QEvent::FocusOut)
			{
				// Another window has the keyboard now, and hears of the key that goes up.
				m_input_queue.Add([this] { m_input_router.LetGo(); });
			}
			if (watched == m_surface && event->type() == QEvent::Leave)
			{
				MissionHud::Process().SeeHand(std::nullopt, false);
				m_input_queue.Add([this] {
					if (ProblemReport::Process().IsOpen())
						ProblemReport::Process().Form().Leave();
					m_pointer_input.Leave();
				});
			}
			if (watched == m_surface && event->type() == QEvent::MouseMove)
			{
				const QMouseEvent* const mouse_event = static_cast<QMouseEvent*>(event);
				InputLayout::Process().SeeKeyboardOrMouse();
				// The guest image is letterboxed inside the surface, in device pixels.
				const std::optional<DisplayRect> display = PresentedDisplay::Process().Load();
				const float scale = static_cast<float>(m_surface->devicePixelRatio());
				if (ProblemReport::Process().IsOpen())
				{
					m_input_queue.Move([x = static_cast<float>(mouse_event->position().x()) * scale, y = static_cast<float>(mouse_event->position().y()) * scale] {
						if (ProblemReport::Process().IsOpen())
							ProblemReport::Process().Form().Point(x, y);
					});
				}
				else if (display.has_value())
				{
					const NormalizedPoint point = PresentedDisplay::Normalize(*display,
						static_cast<float>(mouse_event->position().x()) * scale,
						static_cast<float>(mouse_event->position().y()) * scale);
					MissionHud::Process().SeeHand(point, mouse_event->buttons().testFlag(Qt::LeftButton));
					m_input_queue.Move([this, point] {
						if (!ProblemReport::Process().IsOpen())
							m_pointer_input.Move(point.x, point.y);
					});
				}
			}
			if (watched == m_surface &&
				(event->type() == QEvent::MouseButtonPress ||
					event->type() == QEvent::MouseButtonRelease ||
					event->type() == QEvent::MouseButtonDblClick) &&
				HandleMouseButton(*static_cast<const QMouseEvent*>(event)))
			{
				return true;
			}
			if (watched == m_surface && event->type() == QEvent::Wheel)
			{
				const float steps = static_cast<float>(static_cast<const QWheelEvent*>(event)->angleDelta().y()) / 120.0f;
				m_input_queue.Add([this, steps] { ProblemReport::Process().IsOpen() ? ProblemReport::Process().Form().Wheel(steps) : static_cast<void>(m_pointer_input.Wheel(steps)); });
				return true;
			}
		}
		return QMainWindow::eventFilter(watched, event);
	}
} // namespace AVPE
