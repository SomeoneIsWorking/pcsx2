// The window that asks a player for the game's disc and the console's BIOS.
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2/AVPE/GameIdentity.h"
#include "pcsx2/AVPE/PlayerFiles.h"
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
		constexpr const char* BiosKey = "bios";
		constexpr auto FrameTime = std::chrono::milliseconds(16);

		std::filesystem::path NativePath(const QString& name)
		{
#ifdef _WIN32
			return std::filesystem::path(name.toStdWString());
#else
			return std::filesystem::path(name.toStdString());
#endif
		}

		std::string Utf8Of(const std::filesystem::path& path)
		{
			const std::u8string name = path.u8string();
			return std::string(name.begin(), name.end());
		}

		setup_ui::Config DescribeFor(const Wanted& wanted)
		{
			setup_ui::Config config;
			config.title = "Aliens Versus Predator: Extinction";
			config.message = wanted.message;
			config.placement = setup_ui::Placement::Adopt;
			config.accepted_message = "Starting the game.";
			config.footer = "Use copies of your own disc and console. They stay on this computer.";
			if (wanted.disc)
			{
				config.files.push_back({DiscKey, "the game disc", fmt::format("Game disc, USA edition ({})", GameIdentity::Serial)});
				config.hint = fmt::format("Disc image: .chd, .iso, .bin, .cso or .zso\n"
										  "CRC32 of the disc as one .bin: {:08X}; of {} on it: {:08X}",
					GameIdentity::ImageCrc32, GameIdentity::ProgramName, GameIdentity::ProgramCrc32);
			}
			if (wanted.bios)
			{
				config.files.push_back({BiosKey, "a PS2 BIOS", "PS2 BIOS, from any region's console"});
				config.hint += config.hint.empty() ? "" : "\n";
				config.hint += "BIOS: usually a .bin file of 4 MB";
			}
			config.browse_label = config.files.size() > 1 ? "Choose files" : "Choose file";
			config.again_label = "Choose again";
			config.identify = [wanted](const std::filesystem::path& path, std::string& reason) -> std::string {
				const PlayerFiles::Judgement judged = PlayerFiles::Judge(Utf8Of(path));
				reason = judged.reason;
				if (judged.kind == PlayerFiles::Kind::Disc && wanted.disc)
					return DiscKey;
				if (judged.kind == PlayerFiles::Kind::Bios && wanted.bios)
					return BiosKey;
				if (reason.empty())
					reason = judged.kind == PlayerFiles::Kind::Disc ? "The game disc is already chosen." : "A BIOS is already chosen.";
				return {};
			};
			return config;
		}

		// The desktop's own file picker, beside the screen rather than instead of it.
		std::unique_ptr<QFileDialog> OpenPicker(const Wanted& wanted, setup_ui::Session& session)
		{
			auto picker = std::make_unique<QFileDialog>(nullptr, wanted.disc && wanted.bios ? QStringLiteral("Choose the game disc and the BIOS") : wanted.disc ? QStringLiteral("Choose the game disc") :
																																								  QStringLiteral("Choose the BIOS"));
			picker->setDirectory(QDir::homePath());
			picker->setFileMode(QFileDialog::ExistingFiles);
			picker->setNameFilters({QStringLiteral("Disc images and BIOS (*.chd *.iso *.bin *.cso *.zso *.gz *.img *.mdf *.rom *.CHD *.ISO *.BIN *.ROM)"),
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

	Outcome Ask(QApplication& application, const Wanted& wanted, Files* const files)
	{
		setup_ui::Session session(DescribeFor(wanted), {}, [files](const std::vector<setup_ui::StagedFile>& chosen) {
			for (const setup_ui::StagedFile& file : chosen)
				(file.spec.key == DiscKey ? files->disc : files->bios) = Utf8Of(file.path);
			return std::string();
		});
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
		while (view.running())
		{
			for (const setup_ui::Request& request : view.poll())
			{
				if (request.kind == setup_ui::RequestKind::Cancel)
					return Outcome::Dismissed;
				if (request.kind == setup_ui::RequestKind::Browse && !(picker && picker->isVisible()))
					picker = OpenPicker(wanted, session);
			}
			application.processEvents();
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
