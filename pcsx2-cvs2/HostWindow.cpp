// The game's window.
#include "pcsx2-cvs2/HostWindow.h"

#include "pcsx2-cvs2/Settings.h"

#include "pcsx2-avpe/HostBackend.h"
#include "pcsx2-avpe/RenderSurface.h"
#include "pcsx2-qt/QtUtils.h"

#include "pcsx2/Input/InputManager.h"

#include <QtGui/QCloseEvent>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QPalette>

#include <utility>

namespace CVS2
{
	static bool IsFullscreenKey(const QKeyEvent& event)
	{
		return event.key() == Qt::Key_F11 || (event.key() == Qt::Key_Return && event.modifiers().testFlag(Qt::AltModifier));
	}

	HostWindow::HostWindow(AVPE::HostBackend& backend)
		: m_backend(backend)
		, m_input_queue({.asked = [] {}, .answered = [] {}})
	{
		setWindowTitle(QStringLiteral("Capcom vs. SNK 2"));
		resize(1280, 960);
		// Black until the first frame, not the desktop theme's colour.
		QPalette black = palette();
		black.setColor(QPalette::Window, Qt::black);
		setPalette(black);
	}

	HostWindow::~HostWindow()
	{
		DestroySurface();
	}

	void HostWindow::Open(const bool fullscreen)
	{
		CreateSurface(fullscreen);
		raise();
		activateWindow();
	}

	std::optional<WindowInfo> HostWindow::GetWindowInfo()
	{
		return m_backend.GetWindowInfo(*this);
	}

	void HostWindow::StepInput()
	{
		if (!m_input_queue.IsRunning())
			m_input_queue.Run();
	}

	void HostWindow::Do(std::function<void()> work)
	{
		m_input_queue.Add(std::move(work));
	}

	std::optional<WindowInfo> HostWindow::AcquireRenderWindow(const bool recreate_window, const bool fullscreen)
	{
		if (!m_surface || recreate_window)
		{
			DestroySurface();
			CreateSurface(fullscreen);
		}
		else if (fullscreen != isFullScreen())
		{
			fullscreen ? showFullScreen() : showNormal();
		}
		m_surface->SetFocus();
		return m_backend.GetWindowInfo(*m_surface);
	}

	void HostWindow::ReleaseRenderWindow()
	{
		DestroySurface();
	}

	void HostWindow::ResizeRenderWindow(const qint32 width, const qint32 height)
	{
		if (width > 0 && height > 0 && !isFullScreen())
			m_backend.ResizeWindow(*this, width, height);
	}

	void HostWindow::CreateSurface(const bool fullscreen)
	{
		m_surface = new AVPE::RenderSurface();
		m_surface_container = m_surface->CreateContainer(this);
		m_surface->installEventFilter(this);
		m_surface_container->installEventFilter(this);
		setCentralWidget(m_surface_container);
		m_backend.ConnectRenderSurface(*m_surface);
		fullscreen ? showFullScreen() : showNormal();
		QGuiApplication::sync();
	}

	void HostWindow::DestroySurface()
	{
		if (!m_surface_container)
			return;
		takeCentralWidget();
		m_surface_container->deleteLater();
		m_surface_container = nullptr;
		m_surface = nullptr;
	}

	void HostWindow::closeEvent(QCloseEvent* event)
	{
		if (!std::exchange(m_closing, true))
			m_backend.RequestExit();
		event->ignore();
	}

	bool HostWindow::HandleKey(const QKeyEvent& event, const bool pressed)
	{
		if (event.isAutoRepeat())
			return true;
		if (pressed && IsFullscreenKey(event))
		{
			const bool fullscreen = !isFullScreen();
			fullscreen ? showFullScreen() : showNormal();
			m_input_queue.Add([fullscreen] { Settings::KeepFullscreen(fullscreen); });
			return true;
		}
		m_input_queue.Add([key = QtUtils::KeyEventToCode(&event), pressed] {
			InputManager::InvokeEvents(InputManager::MakeHostKeyboardKey(key), pressed ? 1.0f : 0.0f);
		});
		return true;
	}

	bool HostWindow::eventFilter(QObject* watched, QEvent* event)
	{
		if ((watched == m_surface || watched == m_surface_container) && (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease))
			return HandleKey(*static_cast<const QKeyEvent*>(event), event->type() == QEvent::KeyPress);
		return QMainWindow::eventFilter(watched, event);
	}
} // namespace CVS2
