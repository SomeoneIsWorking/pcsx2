// The window that asks a player for the game's disc.
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2/AVPE/GameDisc.h"
#include "pcsx2/AVPE/SetupLook.h"
#include "pcsx2/Config.h"

#include "common/FileSystem.h"
#include "common/Timer.h"

#include <lucent/log.h>
#include <setup_ui/setup_ui.h>

#include <QtCore/QDir>
#include <QtGui/QScreen>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace AVPE::SetupScreen
{
	namespace
	{
		constexpr const char* DiscKey = "disc";
		constexpr auto FrameTime = std::chrono::milliseconds(16);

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
			config.title = "Choose your game disc";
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
					look = {.title = "Your disc isn\u2019t there", .mark = "moved"};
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

		// The screen in the port's own look; setup-ui's plain one where the program's files are not whole.
		setup_ui::ViewOptions Dress(const QApplication& application)
		{
			setup_ui::ViewOptions options;
			options.window_title = "AVP: Extinction";
			options.width = 1280;
			options.height = 720;
			options.font_path = Font("Roboto-Regular.ttf");
			// The window can be made as large as the screen.
			const QScreen* const screen = application.primaryScreen();
			const double height = screen != nullptr ? screen->size().height() * screen->devicePixelRatio() : options.height;
			std::optional<SetupLook> look = SetupLook::Load(static_cast<int>(std::lround(height)));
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
	} // namespace

	Outcome Ask(QApplication& application, const DiscRefusal& refusal, std::string* const disc)
	{
		const Common::Timer timer;
		DiscRefusal refused;
		setup_ui::Session session(Describe(&refused), {}, [disc](const std::vector<setup_ui::StagedFile>& chosen) {
			*disc = Utf8Of(chosen.front().path);
			return std::string();
		});
		if (refusal)
			Show(session, refusal);
		setup_ui::ViewOptions options = Dress(application);
		const double dressed = timer.GetTimeMilliseconds();
		setup_ui::View view(session, std::move(options));
		if (!view.open())
		{
			lucent::error("avpe-setup", "the setup window could not open: {}", view.last_error());
			return Outcome::Unavailable;
		}
		view.frame();
		lucent::info("avpe-setup", "the setup window is open after {:.0f} ms, {:.0f} of them for its look", timer.GetTimeMilliseconds(), dressed);

		std::unique_ptr<QFileDialog> picker;
		std::chrono::steady_clock::time_point asked;
		bool of_qt = qEnvironmentVariableIsSet(OwnFileWindow);
		while (view.running())
		{
			for (const setup_ui::Request& request : view.poll())
			{
				if (request.kind == setup_ui::RequestKind::Cancel)
					return Outcome::Dismissed;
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
			view.frame();
			if (session.status() == setup_ui::Status::Accepted)
			{
				// The accepted rows are seen before the game's window takes over.
				view.frame();
				return Outcome::Chosen;
			}
			std::this_thread::sleep_for(FrameTime);
		}
		return Outcome::Dismissed;
	}
} // namespace AVPE::SetupScreen
