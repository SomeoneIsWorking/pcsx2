// The window that asks a player for the game's disc.
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2-avpe/ControlChannel.h"

#include "pcsx2/AVPE/GameDisc.h"
#include "pcsx2/AVPE/SetupLook.h"
#include "pcsx2/Config.h"

#include "common/FileSystem.h"
#include "common/Timer.h"

#include <SDL3/SDL.h>
#include <lucent/log.h>
#include <setup_ui/setup_ui.h>

#include <QtCore/QDir>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace AVPE::SetupScreen
{
	namespace
	{
		constexpr const char* DiscKey = "disc";
		constexpr auto FrameTime = std::chrono::milliseconds(16);
		constexpr int Width = 1280;
		constexpr int Height = 720;

		// The window and what it shows, for as long as it is open.
		struct Screen
		{
			DiscRefusal refused;
			std::string disc;
			std::optional<setup_ui::Session> session;
			std::optional<setup_ui::View> view;
		};

		// Lets commands give the window a file, for as long as it is open.
		class Hatch
		{
		public:
			explicit Hatch(ControlChannel* const control)
				: m_control(control)
			{
				if (control == nullptr)
					return;
				control->Use(ControlChannel::Setup{
					.give = [this](std::string file) {
						std::lock_guard lock(m_mutex);
						m_waiting = std::move(file);
						m_refused.clear(); },
					.refused = [this] {
						std::lock_guard lock(m_mutex);
						return m_refused; },
					.quit = [] {
						SDL_Event event{};
						event.type = SDL_EVENT_QUIT;
						SDL_PushEvent(&event); },
				});
			}
			~Hatch()
			{
				if (m_control != nullptr)
					m_control->UseNone();
			}
			Hatch(const Hatch&) = delete;
			Hatch& operator=(const Hatch&) = delete;

			// Drops the file that waits on the window, whose next frame takes it as the desktop's.
			void Drop()
			{
				std::lock_guard lock(m_mutex);
				if (!m_waiting.has_value())
					return;
				// SDL reads the name until that frame is over.
				m_dropped = *std::exchange(m_waiting, std::nullopt);
				for (const SDL_EventType type : {SDL_EVENT_DROP_BEGIN, SDL_EVENT_DROP_FILE, SDL_EVENT_DROP_COMPLETE})
				{
					SDL_Event event{};
					event.type = type;
					event.drop.data = type == SDL_EVENT_DROP_FILE ? m_dropped.c_str() : nullptr;
					SDL_PushEvent(&event);
				}
			}
			void Tell(const std::string& refused)
			{
				std::lock_guard lock(m_mutex);
				if (!m_waiting.has_value())
					m_refused = refused;
			}

		private:
			ControlChannel* const m_control;
			std::mutex m_mutex;
			std::optional<std::string> m_waiting;
			std::string m_dropped;
			std::string m_refused;
		};

		std::filesystem::path NativePath(const QString& name)
		{
#ifdef _WIN32
			return std::filesystem::path(name.toStdWString());
#else
			return std::filesystem::path(name.toStdString());
#endif
		}

		// With the system's own separators, which Qt does not use and a long name on Windows needs.
		std::string Utf8Of(std::filesystem::path path)
		{
			const std::u8string name = path.make_preferred().u8string();
			return std::string(name.begin(), name.end());
		}

		setup_ui::Config Describe(DiscRefusal* const refused)
		{
			setup_ui::Config config;
			config.title = "Choose the game disc";
			config.message = "Pick a copy of the USA disc, or drop it here.";
			config.placement = setup_ui::Placement::Adopt;
			config.refused_title = "This file won\u2019t work";
			config.accepted_title = "Starting the game";
			config.accepted_message = "This disc works. Have fun!";
			config.footer = "The disc stays on this computer.";
			config.files.push_back({DiscKey, "the game disc", "Game disc"});
			// The look has a table of its own for this.
			config.hint = "Disc image: .chd, .iso, .bin, .cso or .zso";
			config.details_label = "Show file details";
			config.details_hide_label = "Hide file details";
			config.browse_label = "Choose file";
			config.identify = [refused](const std::filesystem::path& path, std::string& reason) -> std::string {
				*refused = GameDisc::WhyNotTheDisc(Utf8Of(path));
				reason = refused->reason;
				return *refused ? "" : DiscKey;
			};
			return config;
		}

		void Show(setup_ui::Session& session, const DiscRefusal& refusal)
		{
			setup_ui::Refusal look;
			switch (refusal.kind)
			{
				case DiscRefusal::Kind::Gone:
					look = {.title = "The disc isn\u2019t there", .mark = "moved"};
					break;
				case DiscRefusal::Kind::NotWhole:
					look.title = "This copy isn\u2019t whole";
					break;
				case DiscRefusal::Kind::NotStarted:
					look.title = "The game didn\u2019t start";
					break;
				case DiscRefusal::Kind::Wrong:
					break;
			}
			session.refuse(refusal.reason, std::move(look));
		}

		std::string Font(const char* const name)
		{
			return EmuFolders::GetOverridableResourcePath(std::string("fonts" FS_OSPATH_SEPARATOR_STR) + name);
		}

		// As fine as a window as large as the screen needs it.
		std::future<std::optional<SetupLook>> DrawLook()
		{
			const QScreen* const display = QGuiApplication::primaryScreen();
			const double height = display != nullptr ? display->size().height() * display->devicePixelRatio() : Height;
			return std::async(std::launch::async, &SetupLook::Load, static_cast<int>(std::lround(height)));
		}

		// The first one, which DrawAhead began.
		std::future<std::optional<SetupLook>> s_drawn_ahead;

		// The screen in the port's own look; setup-ui's plain one where the program's files are not whole.
		setup_ui::ViewOptions Dress()
		{
			setup_ui::ViewOptions options;
			options.window_title = "AVP: Extinction";
			options.width = Width;
			options.height = Height;
			options.font_path = Font("Roboto-Regular.ttf");
			std::optional<SetupLook> look = (s_drawn_ahead.valid() ? std::move(s_drawn_ahead) : DrawLook()).get();
			if (!look.has_value())
				return options;
			options.bold_font_path = Font("ChakraPetch-SemiBold.ttf");
			options.design.document = std::move(look->document);
			options.design.stylesheet = std::move(look->stylesheet);
			for (SetupLook::File& picture : look->pictures)
				options.design.files.push_back({std::move(picture.name), std::move(picture.bytes)});
			return options;
		}

		// Set by our test runs: a window of the system's would open on somebody's desktop.
		constexpr const char* OwnFileWindow = "AVPE_OWN_FILE_WINDOW";

		// A desktop that has a file window but cannot open it says so as if the player had closed it, only sooner than anyone can.
		constexpr auto SoonestDismissal = std::chrono::milliseconds(400);

		// The desktop's own file picker, or Qt's, beside the screen rather than instead of it.
		std::unique_ptr<QFileDialog> OpenPicker(setup_ui::Session& session, const bool of_qt)
		{
			auto picker = std::make_unique<QFileDialog>(nullptr, QStringLiteral("Choose the game disc"));
			picker->setOption(QFileDialog::DontUseNativeDialog, of_qt);
			picker->setDirectory(QDir::homePath());
			picker->setFileMode(QFileDialog::ExistingFile);
			picker->setNameFilters({QStringLiteral("Disc images (*.chd *.iso *.bin *.cso *.zso *.gz *.img *.mdf *.CHD *.ISO *.BIN)"),
				QStringLiteral("All files (*)")});
			QObject::connect(picker.get(), &QFileDialog::filesSelected, picker.get(), [&session](const QStringList& names) {
				std::vector<std::filesystem::path> paths;
				for (const QString& name : names)
					paths.push_back(NativePath(name));
				std::string refusal;
				session.add_selected(paths, refusal);
				if (!refusal.empty())
					lucent::info("avpe-setup", "{}", refusal);
			});
			picker->open();
			return picker;
		}

		// Where the setup window is now.
		Opening Place()
		{
			Opening opening;
			int count = 0;
			SDL_Window** const windows = SDL_GetWindows(&count);
			SDL_Window* const window = count > 0 ? windows[0] : nullptr;
			SDL_free(windows);
			int x = 0, y = 0, width = 0, height = 0;
			if (window == nullptr || !SDL_GetWindowSize(window, &width, &height) || width <= 0 || height <= 0)
				return opening;
			opening.maximized = (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
			// Wayland says no places.
			const bool placed = std::string_view(SDL_GetCurrentVideoDriver()) != "wayland" && SDL_GetWindowPosition(window, &x, &y);
			QRect place(x, y, width, height);
#ifndef __APPLE__
			// SDL counts a window in the screen's pixels, Qt in the desktop's units from the screen's own corner.
			for (const QScreen* const screen : QGuiApplication::screens())
			{
				const QPoint corner = screen->geometry().topLeft();
				const qreal scale = screen->devicePixelRatio();
				if (placed && QRect(corner, screen->size() * scale).contains(place.center()))
				{
					place = QRect(corner + (place.topLeft() - corner) / scale, place.size() / scale);
					break;
				}
			}
#endif
			opening.place = place;
			return opening;
		}

		std::shared_ptr<const StartScene::Picture> Capture(setup_ui::View& view)
		{
			std::vector<std::uint32_t> pixels;
			int width = 0, height = 0;
			if (!view.capture(pixels, width, height))
				return nullptr;
			// Blue is lowest there.
			for (std::uint32_t& pixel : pixels)
				pixel = 0xFF000000u | (pixel & 0x00FF00u) | ((pixel & 0xFFu) << 16) | ((pixel >> 16) & 0xFFu);
			return std::make_shared<const StartScene::Picture>(
				StartScene::Picture{.width = static_cast<u32>(width), .height = static_cast<u32>(height), .pixels = std::move(pixels)});
		}
	} // namespace

	void DrawAhead()
	{
		s_drawn_ahead = DrawLook();
	}

	Answer Ask(QApplication& application, const DiscRefusal& refusal, ControlChannel* const control)
	{
		const Common::Timer timer;
		const auto screen = std::make_shared<Screen>();
		DiscRefusal& refused = screen->refused;
		setup_ui::Session& session = screen->session.emplace(Describe(&refused), setup_ui::SessionOptions{}, [screen = screen.get()](const std::vector<setup_ui::StagedFile>& chosen) {
			screen->disc = Utf8Of(chosen.front().path);
			return std::string();
		});
		if (refusal)
			Show(session, refusal);
		setup_ui::ViewOptions options = Dress();
		const double dressed = timer.GetTimeMilliseconds();
		setup_ui::View& view = screen->view.emplace(session, std::move(options));
		if (!view.open())
		{
			lucent::error("avpe-setup", "the setup window could not open: {}", view.last_error());
			return {};
		}
		view.frame();
		lucent::info("avpe-setup", "the setup window is open after {:.0f} ms, {:.0f} of them for its look", timer.GetTimeMilliseconds(), dressed);

		Hatch hatch(control);
		std::unique_ptr<QFileDialog> picker;
		std::chrono::steady_clock::time_point asked;
		bool of_qt = qEnvironmentVariableIsSet(OwnFileWindow);
		while (view.running())
		{
			for (const setup_ui::Request& request : view.poll())
			{
				if (request.kind == setup_ui::RequestKind::Cancel)
					return {.outcome = Outcome::Dismissed};
				if (request.kind == setup_ui::RequestKind::Browse && !(picker && picker->isVisible()))
				{
					asked = std::chrono::steady_clock::now();
					picker = OpenPicker(session, of_qt);
				}
			}
			application.processEvents();
			if (!of_qt && picker && !picker->isVisible() && picker->result() == QDialog::Rejected &&
				std::chrono::steady_clock::now() - asked < SoonestDismissal)
			{
				lucent::warn("avpe-setup", "the desktop did not open its file window");
				of_qt = true;
				picker = OpenPicker(session, of_qt);
			}
			// One chosen or dropped here has only its reason so far.
			if (refused && session.selection_refused())
				Show(session, std::exchange(refused, {}));
			hatch.Tell(session.selection_refused() ? session.message() : std::string());
			hatch.Drop();
			view.frame();
			if (session.status() == setup_ui::Status::Accepted)
			{
				view.frame();
				Answer answer{.outcome = Outcome::Chosen, .disc = screen->disc, .opening = Place()};
				answer.opening.scene = Capture(view);
				answer.opening.before = screen;
				return answer;
			}
			std::this_thread::sleep_for(FrameTime);
		}
		return {.outcome = Outcome::Dismissed};
	}

	std::shared_ptr<const StartScene::Picture> Starting(const std::string& disc, const QSize size, const float scale)
	{
		const Common::Timer timer;
		setup_ui::Config config = Describe(nullptr);
		config.identify = [](const std::filesystem::path&, std::string&) { return std::string(DiscKey); };
		setup_ui::Session session(std::move(config), {}, [](const std::vector<setup_ui::StagedFile>&) { return std::string(); });
		std::string refusal;
		session.add_selected({NativePath(QString::fromStdString(disc))}, refusal);
		session.validate_if_ready();
		setup_ui::ViewOptions options = Dress();
		const double dressed = timer.GetTimeMilliseconds();
		options.width = size.width();
		options.height = size.height();
		options.density_ratio = scale;
		options.offscreen = true;
		setup_ui::View view(session, std::move(options));
		std::shared_ptr<const StartScene::Picture> picture = view.open() ? Capture(view) : nullptr;
		if (picture == nullptr)
			lucent::error("avpe-setup", "the start has no picture: {}{}", refusal, view.last_error());
		else
			lucent::info("avpe-setup", "the start's picture was drawn in {:.0f} ms, {:.0f} of them for its look", timer.GetTimeMilliseconds(), dressed);
		return picture;
	}
} // namespace AVPE::SetupScreen
