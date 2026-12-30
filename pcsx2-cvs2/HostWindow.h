// The game's window.
#pragma once

#include "pcsx2-avpe/InputQueue.h"

#include "common/WindowInfo.h"

#include <QtWidgets/QMainWindow>

#include <functional>
#include <optional>

class QKeyEvent;

namespace AVPE
{
	class HostBackend;
	class RenderSurface;
} // namespace AVPE

namespace CVS2
{
	class HostWindow final : public QMainWindow
	{
		Q_OBJECT

	public:
		explicit HostWindow(AVPE::HostBackend& backend);
		~HostWindow() override;

		void Open(bool fullscreen);
		std::optional<WindowInfo> GetWindowInfo();

		// The game's thread, once a frame.
		void StepInput();
		// Any thread: done on the game's thread at its next frame, in order.
		void Do(std::function<void()> work);

	public Q_SLOTS:
		std::optional<WindowInfo> AcquireRenderWindow(bool recreate_window, bool fullscreen);
		void ReleaseRenderWindow();
		void ResizeRenderWindow(qint32 width, qint32 height);

	protected:
		void closeEvent(QCloseEvent* event) override;
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		bool HandleKey(const QKeyEvent& event, bool pressed);
		void CreateSurface(bool fullscreen);
		void DestroySurface();

		AVPE::HostBackend& m_backend;
		AVPE::RenderSurface* m_surface = nullptr;
		QWidget* m_surface_container = nullptr;
		AVPE::InputQueue m_input_queue;
		bool m_closing = false;
	};
} // namespace CVS2
