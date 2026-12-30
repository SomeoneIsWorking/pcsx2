// Standalone AVPE frontend. PCSX2 is linked as an emulation-core library.
#include "pcsx2-avpe/ControlChannel.h"
#include "pcsx2-avpe/FirstRun.h"
#include "pcsx2-avpe/Runtime.h"
#include "pcsx2-avpe/Settings.h"
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2/AVPE/NativeConfig.h"
#include "pcsx2/AVPE/PortVersion.h"
#include "pcsx2/Config.h"
#include "pcsx2/GameDatabase.h"
#include "pcsx2/VMManager.h"

#include "common/Console.h"
#include "common/CrashHandler.h"
#include "common/Path.h"

#include <lucent/log.h>

#include <QtGui/QGuiApplication>
#include <QtWidgets/QApplication>
#if defined(_WIN32) || defined(__APPLE__)
#include <QtWidgets/QMessageBox>
#endif

#include <fmt/format.h>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace
{
	struct CommandLine
	{
		VMBootParameters boot;
		std::string data_path;
		std::string log_path;
		std::string import_card;
		std::string game;
		// For tests: started as it is.
		std::string unjudged_game;
		std::string bios;
		// For the port's own checks: the file that says how to give the running game commands.
		std::string control;
		bool test_config = false;
	};

	void PrintUsage(const char* program)
	{
		std::fprintf(stderr,
			"Usage: %s [-datapath PATH] [-logfile PATH] "
			"[-fullscreen|-nofullscreen] [--test-config] [--game=DISC] [--bios=BIOS] [[--] DISC]\n"
			"       (for tests: --unjudged-game=FILE starts any file as the disc;\n"
			"        --control=FILE, with -datapath, takes commands as FILE then says)\n"
			"       %s [-datapath PATH] -import-card CARD.ps2\n",
			program, program);
	}

	// A program on Windows or a Mac has no terminal, so there a window says why the game does not start.
	int Refuse(const std::string& reason)
	{
		lucent::error("avpe", "{}", reason);
#if defined(_WIN32) || defined(__APPLE__)
		QMessageBox::critical(nullptr, QStringLiteral("Aliens Versus Predator: Extinction"), QString::fromStdString(reason));
#endif
		return EXIT_FAILURE;
	}

	std::optional<CommandLine> ParseCommandLine(const int argc, char** argv)
	{
		CommandLine command;
		command.boot.fast_boot = true;
		// RecompLauncher's screen for the sofa.
		if (const char* const mode = AVPE::NativeConfig::HostVariable("RECOMPLAUNCHER_MODE"); mode != nullptr && std::string_view(mode) == "bigpicture")
			command.boot.fullscreen = true;
		bool options = true;
		for (int index = 1; index < argc; ++index)
		{
			const std::string argument(argv[index]);
			if (options && argument == "--")
			{
				options = false;
				continue;
			}
			if (options && argument == "-datapath" && index + 1 < argc)
				command.data_path = argv[++index];
			else if (options && argument == "-logfile" && index + 1 < argc)
				command.log_path = argv[++index];
			else if (options && argument == "-import-card" && index + 1 < argc)
				command.import_card = argv[++index];
			else if (options && argument == "-fullscreen")
				command.boot.fullscreen = true;
			else if (options && argument == "-nofullscreen")
				command.boot.fullscreen = false;
			else if (options && argument.starts_with("--game="))
				command.game = Path::ToNativePath(argument.substr(std::string_view("--game=").size()));
			else if (options && argument.starts_with("--unjudged-game="))
				command.unjudged_game = Path::ToNativePath(argument.substr(std::string_view("--unjudged-game=").size()));
			else if (options && argument.starts_with("--bios="))
				command.bios = argument.substr(std::string_view("--bios=").size());
			else if (options && argument.starts_with("--control="))
				command.control = Path::ToNativePath(argument.substr(std::string_view("--control=").size()));
			else if (options && argument == "--test-config")
				command.test_config = true;
			else if (options && (argument == "-help" || argument == "--help"))
			{
				PrintUsage(argv[0]);
				return std::nullopt;
			}
			else if (options && !argument.empty() && argument.front() == '-')
			{
				lucent::error("avpe", "unknown option: {}", argument);
				return std::nullopt;
			}
			// As a file dropped on the program's icon comes.
			else if (command.game.empty())
				command.game = Path::ToNativePath(argument);
			else
			{
				lucent::error("avpe", "multiple game paths were supplied");
				return std::nullopt;
			}
		}
		if (!command.control.empty() && command.data_path.empty())
		{
			lucent::error("avpe", "--control needs -datapath: the player's own data takes no commands");
			return std::nullopt;
		}
		return command;
	}
} // namespace

int main(int argc, char* argv[])
{
#ifndef _WIN32
	CrashHandler::Install();
#else
	// Letters as this program's file names have them; numbers stay as every file of the game writes them.
	std::setlocale(LC_CTYPE, ".UTF-8");
#endif
	QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
		Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#ifdef __linux__
	// The desktop's own file window; Qt shows its own where the desktop has none. In place of a theme that the desktop names, as
	// the package holds only this one and would show Qt's window for any other.
	setenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal", 1);
#endif
	QApplication application(argc, argv);
	application.setApplicationName(QStringLiteral("AVP: Extinction"));

	std::optional<CommandLine> command = ParseCommandLine(argc, argv);
	if (!command.has_value())
		return EXIT_FAILURE;
	if (!AVPE::Settings::Initialize(command->data_path, command->bios))
		return Refuse("The game cannot start: its own files are not beside it, or its folder for saves and settings cannot be written.");
#ifdef _WIN32
	// Its files go to the player's data, which is known from here on, and never to the folder the program was started from.
	CrashHandler::Install();
	CrashHandler::SetWriteDirectory(EmuFolders::DataRoot);
#endif
	if (!command->log_path.empty())
		VMManager::Internal::SetFileLogPath(command->log_path);
	if (command->test_config)
	{
		AVPE::Settings::Shutdown();
		return EXIT_SUCCESS;
	}
	if (!command->import_card.empty())
	{
		const bool imported = AVPE::Settings::ImportCard(command->import_card);
		AVPE::Settings::Shutdown();
		return imported ? EXIT_SUCCESS : EXIT_FAILURE;
	}
	Console.WriteLnFmt("AVPE {}", AVPE::PortVersion());
	const char* hardware_error = nullptr;
	if (!VMManager::PerformEarlyHardwareChecks(&hardware_error))
	{
		AVPE::Settings::Shutdown();
		return Refuse(fmt::format("This computer's processor cannot run the game: {}", hardware_error ? hardware_error : "unknown reason"));
	}

	std::optional<AVPE::ControlChannel> channel;
	if (!command->control.empty() && !channel.emplace().Open(command->control))
	{
		lucent::error("avpe", "the game cannot take commands: {} could not be written, or no port is free", command->control);
		AVPE::Settings::Shutdown();
		return EXIT_FAILURE;
	}
	AVPE::ControlChannel* const control = channel.has_value() ? &*channel : nullptr;

	// The core asks it for the disc, and it takes a tenth of a second to read.
	const std::future<void> games = std::async(std::launch::async, &GameDatabase::ensureLoaded);
	AVPE::SetupScreen::DrawAhead();
	std::optional<AVPE::FirstRun::Ready> ready = command->unjudged_game.empty() ?
	                                                 AVPE::FirstRun::Prepare(application, command->game, control) :
	                                                 AVPE::FirstRun::Ready{.disc = command->unjudged_game};
	int result = EXIT_SUCCESS;
	while (ready.has_value() && !ready->disc.empty())
	{
		command->boot.filename = ready->disc;
		bool found_no_game;
		{
			AVPE::Runtime runtime(application, control);
			runtime.Start(command->boot, std::move(ready->opening));
			result = application.exec();
			runtime.Stop();
			found_no_game = runtime.FoundNoGame();
		}
		if (!found_no_game)
			break;
		ready = AVPE::FirstRun::Ask(application,
			{.reason = fmt::format("{} may be damaged. Choose another copy of the disc.", Path::GetFileName(ready->disc)),
				.kind = AVPE::DiscRefusal::Kind::NotStarted},
			control);
	}
	AVPE::Settings::Shutdown();
	if (!ready.has_value())
		return EXIT_FAILURE;
	return result == EXIT_SUCCESS ? result : Refuse("The game stopped before it started. A newer graphics driver may help.");
}
