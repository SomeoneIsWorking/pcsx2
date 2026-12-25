// The window that asks a player for the game's disc.
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2/AVPE/GameIdentity.h"
#include "pcsx2/AVPE/GameDisc.h"
#include "pcsx2/Config.h"

#include "common/FileSystem.h"

#include <lucent/log.h>
#include <setup_ui/setup_ui.h>

#include <QtCore/QDir>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>

#include <fmt/format.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <thread>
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

		setup_ui::Config Describe()
		{
			setup_ui::Config config;
			config.title = "Aliens Versus Predator: Extinction";
			config.message = "Choose your copy of the game disc, or drop it here.";
			config.placement = setup_ui::Placement::Adopt;
			config.accepted_message = "Starting the game.";
			config.footer = "Use a copy of your own disc. It stays on this computer.";
			config.files.push_back({DiscKey, "the game disc", fmt::format("Game disc, USA edition ({})", GameIdentity::Serial)});
			config.hint = fmt::format("Disc image: .chd, .iso, .bin, .cso or .zso\n"
									  "CRC32 of the disc as one .bin: {:08X}; of {} on it: {:08X}",
				GameIdentity::ImageCrc32, GameIdentity::ProgramName, GameIdentity::ProgramCrc32);
			config.browse_label = "Choose file";
			config.again_label = "Choose again";
			config.identify = [](const std::filesystem::path& path, std::string& reason) -> std::string {
				reason = GameDisc::WhyNotTheDisc(Utf8Of(path));
				return reason.empty() ? DiscKey : "";
			};
			return config;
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

	Outcome Ask(QApplication& application, const std::string& refusal, std::string* const disc)
	{
		setup_ui::Session session(Describe(), {}, [disc](const std::vector<setup_ui::StagedFile>& chosen) {
			*disc = Utf8Of(chosen.front().path);
			return std::string();
		});
		if (!refusal.empty())
			session.refuse(refusal);
		setup_ui::ViewOptions options;
		options.window_title = "AVP: Extinction";
		options.font_path = EmuFolders::GetOverridableResourcePath("fonts" FS_OSPATH_SEPARATOR_STR "Roboto-Regular.ttf");
		setup_ui::View view(session, options);
		if (!view.open())
		{
			lucent::error("avpe-setup", "the setup window could not open: {}", view.last_error());
			return Outcome::Unavailable;
		}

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
