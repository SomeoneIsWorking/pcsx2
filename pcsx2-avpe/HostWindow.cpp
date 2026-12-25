// AVPE-owned product window. Fork-local; independent of the PCSX2 GUI.
#include "pcsx2-avpe/HostWindow.h"

#include "AVPE/InputLayout.h"
#include "AVPE/MissionHud.h"
#include "AVPE/MissionPortraits.h"
#include "AVPE/NativeProfileName.h"
#include "AVPE/PlayerSettings.h"
#include "AVPE/QuickSave.h"
#include "AVPE/SettingsPage.h"
#include "AVPE/PresentedDisplay.h"

#include "pcsx2-avpe/HostBackend.h"
#include "pcsx2-avpe/RenderSurface.h"
#ifdef __APPLE__
#include "AVPE/LoadPace.h"
#include "pcsx2-avpe/mac/StartingSign.h"
#endif

#include "common/Assertions.h"

#include <lucent/log.h>

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtGui/QCloseEvent>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPalette>
#include <QtGui/QWheelEvent>
#include <QtWidgets/QWidget>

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
	{
		pxAssert(!g_host_window);
		g_host_window = this;
		setWindowTitle(QStringLiteral("Aliens Versus Predator: Extinction"));
		resize(960, 672);
		// Black until the first frame, not the desktop theme's colour.
		QPalette black = palette();
		black.setColor(QPalette::Window, Qt::black);
		setPalette(black);
		m_input_timer.setInterval(16);
		m_input_timer.setTimerType(Qt::PreciseTimer);
		connect(&m_input_timer, &QTimer::timeout, this, [this]() {
			m_input_router.Tick();
			m_pointer_input.Tick();
			MissionHud::Process().Tick();
			MissionPortraits::Process().Tick();
			NativeProfileName::Process().Tick();
			QuickSave::Process().Tick();
			SettingsPage::Process().Tick();
#ifdef __APPLE__
			if (LoadPace::Process().HasPicture())
				StartingSign::Hide();
#endif
		});
		m_input_timer.start();
		m_backend.ConnectWindow(*this);
	}

	HostWindow::~HostWindow()
	{
		destroyRenderSurface();
		g_host_window = nullptr;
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
		fullscreen ? showFullScreen() : showNormal();
		QGuiApplication::sync();
#ifdef __APPLE__
		if (!LoadPace::Process().HasPicture())
			StartingSign::Show(m_surface->winId());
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
			if (event->type() == QEvent::KeyPress &&
				m_input_router.HandleKeyPress(*static_cast<QKeyEvent*>(event)))
			{
				return true;
			}
			if (event->type() == QEvent::KeyRelease &&
				m_input_router.HandleKeyRelease(*static_cast<QKeyEvent*>(event)))
			{
				return true;
			}
			if (watched == m_surface && event->type() == QEvent::Leave)
			{
				m_pointer_input.Leave();
			}
			if (watched == m_surface && event->type() == QEvent::MouseMove)
			{
				const QMouseEvent* const mouse_event = static_cast<QMouseEvent*>(event);
				InputLayout::Process().SeeKeyboardOrMouse();
				// The guest image is letterboxed inside the surface, in device pixels.
				const std::optional<DisplayRect> display = PresentedDisplay::Process().Load();
				const float scale = static_cast<float>(m_surface->devicePixelRatio());
				if (display.has_value())
				{
					const NormalizedPoint point = PresentedDisplay::Normalize(*display,
						static_cast<float>(mouse_event->position().x()) * scale,
						static_cast<float>(mouse_event->position().y()) * scale);
					if (m_pointer_input.Move(point.x, point.y))
					{
						return true;
					}
				}
			}
			if (watched == m_surface &&
				(event->type() == QEvent::MouseButtonPress ||
					event->type() == QEvent::MouseButtonRelease ||
					event->type() == QEvent::MouseButtonDblClick))
			{
				const QMouseEvent* const mouse_event = static_cast<QMouseEvent*>(event);
				if (mouse_event->button() == Qt::MiddleButton)
				{
					InputLayout::Process().SeeKeyboardOrMouse();
					if (event->type() == QEvent::MouseButtonRelease)
						m_pointer_input.EndTurn();
					else
						m_pointer_input.BeginTurn();
					return true;
				}
				std::optional<HostPointerInput::Button> button;
				if (mouse_event->button() == Qt::LeftButton)
					button = HostPointerInput::Button::Primary;
				else if (mouse_event->button() == Qt::RightButton)
					button = HostPointerInput::Button::Secondary;
				if (button.has_value())
				{
					InputLayout::Process().SeeKeyboardOrMouse();
					NativeInput::SelectionMode selection = NativeInput::SelectionMode::Replace;
					if (mouse_event->modifiers().testFlag(Qt::ShiftModifier))
						selection = NativeInput::SelectionMode::Toggle;
					else if (mouse_event->modifiers().testFlag(Qt::ControlModifier))
						selection = NativeInput::SelectionMode::SameType;
					if (event->type() == QEvent::MouseButtonDblClick)
						return m_pointer_input.DoubleClick(*button, selection);
					if (event->type() == QEvent::MouseButtonPress)
						return m_pointer_input.Press(*button, selection);
					return m_pointer_input.Release(*button, selection);
				}
			}
			if (watched == m_surface && event->type() == QEvent::Wheel)
			{
				const QWheelEvent* const wheel_event = static_cast<QWheelEvent*>(event);
				const float steps = static_cast<float>(wheel_event->angleDelta().y()) / 120.0f;
				if (m_pointer_input.Wheel(steps))
					return true;
			}
		}
		return QMainWindow::eventFilter(watched, event);
	}
} // namespace AVPE
