// AVPE presentation surface. Fork-local; independent of PCSX2's DisplaySurface.

#include "pcsx2-avpe/RenderSurface.h"

#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QResizeEvent>
#include <QtGui/QWindowStateChangeEvent>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cmath>
#include <utility>

namespace AVPE
{
	RenderSurface::RenderSurface()
	{
		m_resize_timer.setSingleShot(true);
		m_resize_timer.setTimerType(Qt::PreciseTimer);
		connect(&m_resize_timer, &QTimer::timeout, this,
			[this]() { emit WindowResized(m_surface_width, m_surface_height, m_surface_scale); });
	}

	QWidget* RenderSurface::CreateContainer(QWidget* parent)
	{
		m_container = QWidget::createWindowContainer(this, parent);
		m_container->setFocusPolicy(Qt::StrongFocus);
		return m_container;
	}

	void RenderSurface::SetFocus()
	{
		m_container ? m_container->setFocus() : requestActivate();
	}

	void RenderSurface::SetMouseMode(const bool relative, const bool hidden)
	{
		if (m_hidden != hidden)
		{
			m_hidden = hidden;
			hidden ? setCursor(Qt::BlankCursor) : unsetCursor();
		}
		if (m_relative == relative)
			return;

		m_relative = relative;
		if (relative)
		{
			m_relative_start = QCursor::pos();
			UpdateCenterPosition();
			setMouseGrabEnabled(true);
		}
		else
		{
			setMouseGrabEnabled(false);
			QCursor::setPos(m_relative_start);
		}
	}

	void RenderSurface::UpdateCenterPosition()
	{
		if (!m_relative)
			return;
		m_relative_center = mapToGlobal(QPoint((width() + 1) / 2, (height() + 1) / 2));
		QCursor::setPos(m_relative_center);
		m_relative_center = QCursor::pos();
	}

	void RenderSurface::RecordSurfaceSize()
	{
		const qreal scale = devicePixelRatio();
		const u32 width = static_cast<u32>(
			std::max(static_cast<int>(std::round(static_cast<qreal>(this->width()) * scale)), 1));
		const u32 height = static_cast<u32>(
			std::max(static_cast<int>(std::round(static_cast<qreal>(this->height()) * scale)), 1));
		if (width == m_surface_width && height == m_surface_height &&
			static_cast<float>(scale) == m_surface_scale)
		{
			return;
		}

		m_surface_width = width;
		m_surface_height = height;
		m_surface_scale = static_cast<float>(scale);
		m_resize_timer.start(100);
	}

	void RenderSurface::SetScene(std::shared_ptr<const StartScene::Picture> scene)
	{
		m_scene = std::move(scene);
		if (m_scene == nullptr)
			m_painted.reset();
		PaintScene();
	}

	void RenderSurface::PaintScene()
	{
		if (m_scene == nullptr || !isExposed() || StartScene::Process().IsPresented())
			return;
		if (m_painted == nullptr)
			m_painted = std::make_unique<QBackingStore>(this);
		const QRect whole(QPoint(), size());
		m_painted->resize(size());
		m_painted->beginPaint(whole);
		{
			const QImage picture(reinterpret_cast<const uchar*>(m_scene->pixels.data()), static_cast<int>(m_scene->width),
				static_cast<int>(m_scene->height), static_cast<int>(m_scene->width * sizeof(u32)), QImage::Format_RGBX8888);
			const StartScene::Part part = StartScene::Filling(m_scene->width, m_scene->height, static_cast<float>(width()), static_cast<float>(height()));
			const QRectF seen(QPointF(part.left * picture.width(), part.top * picture.height()),
				QPointF(part.right * picture.width(), part.bottom * picture.height()));
			QPainter painter(m_painted->paintDevice());
			painter.setRenderHint(QPainter::SmoothPixmapTransform);
			painter.drawImage(QRectF(whole), picture, seen);
		}
		m_painted->endPaint();
		m_painted->flush(whole);
		m_shows_scene = true;
	}

	bool RenderSurface::event(QEvent* event)
	{
		switch (event->type())
		{
			case QEvent::DevicePixelRatioChange:
			case QEvent::Resize:
				QWindow::event(event);
				RecordSurfaceSize();
				UpdateCenterPosition();
				PaintScene();
				return true;
			case QEvent::Expose:
				PaintScene();
				break;
			case QEvent::Move:
				UpdateCenterPosition();
				break;
			case QEvent::WindowStateChange:
				if (static_cast<QWindowStateChangeEvent*>(event)->oldState() & Qt::WindowMinimized)
					emit WindowRestored();
				break;
			default:
				break;
		}
		return QWindow::event(event);
	}
} // namespace AVPE
