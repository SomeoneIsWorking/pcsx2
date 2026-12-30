#include "pcsx2-avpe/MouseHold.h"

#include <QtGui/QWindow>

#include <utility>

#if defined(_WIN32)
#include "common/RedtapeWindows.h"
#elif defined(__APPLE__)
#include <QtCore/QCoreApplication>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>

#include <ApplicationServices/ApplicationServices.h>

#include <algorithm>
#else
#include <lucent/log.h>

#include <QtGui/QGuiApplication>
#include <QtWaylandClient/QWaylandClientExtensionTemplate>
#include <qpa/qplatformnativeinterface.h>

#include "qwayland-pointer-constraints-unstable-v1.h"

#include <array>

// Its macros break what comes after it.
#include <X11/Xlib.h>
#endif

namespace AVPE
{
#if defined(_WIN32)
	struct MouseHold::System
	{
		static bool Keep(QWindow& window, QWindow&)
		{
			RECT place;
			return GetWindowRect(reinterpret_cast<HWND>(window.winId()), &place) && ClipCursor(&place);
		}
		static void LetGo() { ClipCursor(nullptr); }
	};
#elif defined(__APPLE__)
	struct MouseHold::System
	{
		// The Mac has no public call that keeps the cursor in a place.
		static bool Keep(QWindow&, QWindow& surface)
		{
			const QPoint corner = surface.mapToGlobal(QPoint());
			const QPoint cursor = QCursor::pos();
			const QPoint inside(std::clamp(cursor.x(), corner.x(), corner.x() + std::max(surface.width() - 1, 0)),
				std::clamp(cursor.y(), corner.y(), corner.y() + std::max(surface.height() - 1, 0)));
			if (cursor == inside)
				return true;
			CGWarpMouseCursorPosition(CGPointMake(inside.x(), inside.y()));
			// Without this the mouse stands still for a moment after it.
			CGAssociateMouseAndMouseCursorPosition(true);
			// The system tells nobody of the move.
			QMouseEvent moved(QEvent::MouseMove, surface.mapFromGlobal(inside), inside, Qt::NoButton, QGuiApplication::mouseButtons(),
				QGuiApplication::keyboardModifiers());
			QCoreApplication::sendEvent(&surface, &moved);
			return true;
		}
		static void LetGo() {}
	};
#else
	namespace
	{
		class Constraints final : public QWaylandClientExtensionTemplate<Constraints>, public QtWayland::zwp_pointer_constraints_v1
		{
		public:
			Constraints()
				: QWaylandClientExtensionTemplate(1)
			{
			}
			~Constraints() override
			{
				if (isActive())
					destroy();
			}
		};

		class Confined final : public QtWayland::zwp_confined_pointer_v1
		{
		public:
			using QtWayland::zwp_confined_pointer_v1::zwp_confined_pointer_v1;
			~Confined() override { destroy(); }

		private:
			void zwp_confined_pointer_v1_confined() override { lucent::info("avpe-host", "the compositor keeps the mouse on the game's screen"); }
			void zwp_confined_pointer_v1_unconfined() override { lucent::info("avpe-host", "the compositor lets the mouse go"); }
		};
	} // namespace

	struct MouseHold::System
	{
		std::unique_ptr<Constraints> constraints;
		std::array<std::unique_ptr<Confined>, 2> confined;
		::wl_pointer* pointer = nullptr;
		WId grabbed = 0;

		System()
		{
			if (qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
				constraints = std::make_unique<Constraints>();
		}

		static ::wl_surface* SurfaceOf(QWindow& window)
		{
			return static_cast<::wl_surface*>(QGuiApplication::platformNativeInterface()->nativeResourceForWindow("surface", &window));
		}

		bool Confine(::wl_pointer* mouse, QWindow& window, QWindow& surface)
		{
			if (mouse == pointer)
				return pointer != nullptr;
			LetGo();
			::wl_surface* const outer = SurfaceOf(window);
			::wl_surface* const inner = SurfaceOf(surface);
			if (!constraints->isActive() || !mouse || !outer || !inner)
				return false;
			// KWin looks at the window's own surface, others at the one under the cursor.
			constexpr uint32_t Lasting = QtWayland::zwp_pointer_constraints_v1::lifetime_persistent;
			confined[0] = std::make_unique<Confined>(constraints->confine_pointer(outer, mouse, nullptr, Lasting));
			if (inner != outer)
				confined[1] = std::make_unique<Confined>(constraints->confine_pointer(inner, mouse, nullptr, Lasting));
			pointer = mouse;
			return true;
		}

		bool Grab(Display* display, const WId window)
		{
			// Qt's platform without a screen says that it is X11, and has none.
			if (!display)
				return false;
			if (window == grabbed)
				return true;
			// Refused while another program has the mouse, which keeps it. Our own windows get their events as without it.
			if (XGrabPointer(display, window, True, 0, GrabModeAsync, GrabModeAsync, window, None, CurrentTime) != GrabSuccess)
				return false;
			grabbed = window;
			lucent::info("avpe-host", "the X server keeps the mouse on the game's screen");
			return true;
		}

		bool Keep(QWindow& window, QWindow& surface)
		{
			if (auto* const wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
				return Confine(wayland->pointer(), window, surface);
			if (auto* const x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>())
				return Grab(x11->display(), surface.winId());
			return false;
		}

		void LetGo()
		{
			confined = {};
			pointer = nullptr;
			auto* const x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
			if (std::exchange(grabbed, 0) == 0 || !x11)
				return;
			XUngrabPointer(x11->display(), CurrentTime);
			XFlush(x11->display());
			lucent::info("avpe-host", "the X server lets the mouse go");
		}
	};
#endif

	MouseHold::MouseHold()
		: m_system(std::make_unique<System>())
	{
	}

	MouseHold::~MouseHold()
	{
		LetGo();
	}

	void MouseHold::Keep(QWindow& window, QWindow& surface)
	{
		m_held = m_system->Keep(window, surface);
	}

	void MouseHold::LetGo()
	{
		if (std::exchange(m_held, false))
			m_system->LetGo();
	}
} // namespace AVPE
