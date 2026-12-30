// The port of Capcom vs. SNK 2. PCSX2 is linked as an emulation-core library.
#include "pcsx2-cvs2/Settings.h"

#include "pcsx2-avpe/HostControllers.h"
#include "pcsx2-avpe/Runtime.h"

#include "pcsx2/AVPE/GameDisc.h"
#include "pcsx2/CVS2/PictureSwap.h"
#include "pcsx2/CVS2/WideFrame.h"
#include "pcsx2/Config.h"
#include "pcsx2/VMManager.h"

#include "common/CrashHandler.h"
#include "common/Path.h"

#include <lucent/log.h>

#include <QtWidgets/QApplication>

#include <cstdio>
#include <cstdlib>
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
		std::string bios;
		// Of the fighters: "original" or "finer".
		std::string sprites = "original";
		// Of the fight: "wide" fills the window, "original" is 4:3.
		std::string picture = "wide";
		// For the port's own checks: the file that says how to give the running game commands.
		std::string control;
		bool test_config = false;
	};

	void PrintUsage(const char* program)
	{
		std::fprintf(stderr,
			"Usage: %s [-datapath PATH] [-logfile PATH] [-fullscreen|-nofullscreen] [--test-config] [--bios=BIOS] [--sprites=original|finer] [--picture=wide|original] DISC\n"
			"       (for tests: --control=FILE, with -datapath, takes commands as FILE then says)\n",
			program);
	}

	std::optional<CommandLine> ParseCommandLine(const int argc, char** argv)
	{
		CommandLine command;
		command.boot.fast_boot = true;
		const std::pair<std::string_view, std::string*> values[] = {
			{"--bios=", &command.bios}, {"--sprites=", &command.sprites}, {"--picture=", &command.picture}, {"--control=", &command.control}, {"--game=", &command.boot.filename}};
		for (int index = 1; index < argc; ++index)
		{
			const std::string_view argument(argv[index]);
			bool known = false;
			for (const auto& [name, value] : values)
			{
				if (!argument.starts_with(name))
					continue;
				*value = Path::ToNativePath(argument.substr(name.size()));
				known = true;
			}
			if (known)
				continue;
			if (argument == "-datapath" && index + 1 < argc)
				command.data_path = argv[++index];
			else if (argument == "-logfile" && index + 1 < argc)
				command.log_path = argv[++index];
			else if (argument == "-fullscreen" || argument == "-nofullscreen")
				command.boot.fullscreen = argument == "-fullscreen";
			else if (argument == "--test-config")
				command.test_config = true;
			else if (argument == "--help" || argument.starts_with('-') || !command.boot.filename.empty())
			{
				PrintUsage(argv[0]);
				return std::nullopt;
			}
			else
				command.boot.filename = Path::ToNativePath(argument);
		}
		if ((command.sprites != "original" && command.sprites != "finer") || (command.picture != "original" && command.picture != "wide"))
		{
			PrintUsage(argv[0]);
			return std::nullopt;
		}
		if (!command.control.empty() && command.data_path.empty())
		{
			lucent::error("cvs2", "--control needs -datapath: the player's own data takes no commands");
			return std::nullopt;
		}
		return command;
	}

	// Why the game does not start, or nothing.
	std::optional<std::string> Prepare(const CommandLine& command)
	{
		const char* hardware_error = nullptr;
		if (!VMManager::PerformEarlyHardwareChecks(&hardware_error))
			return hardware_error ? hardware_error : "this processor cannot run the game";
		if (command.boot.filename.empty())
			return "no disc image is named";
		if (AVPE::DiscRefusal refusal = AVPE::GameDisc::WhyNotTheDisc(command.boot.filename))
			return refusal.reason;
		return std::nullopt;
	}
} // namespace

int main(int argc, char* argv[])
{
	CrashHandler::Install();
	QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
	QApplication application(argc, argv);
	application.setApplicationName(QStringLiteral("Capcom vs. SNK 2"));

	std::optional<CommandLine> command = ParseCommandLine(argc, argv);
	if (!command.has_value())
		return EXIT_FAILURE;
	if (!CVS2::Settings::Initialize(command->data_path, command->bios))
		return EXIT_FAILURE;
	if (!command->log_path.empty())
		VMManager::Internal::SetFileLogPath(command->log_path);
	int result = EXIT_SUCCESS;
	if (!command->test_config)
	{
		if (const std::optional<std::string> why = Prepare(*command))
		{
			lucent::error("cvs2", "{}", *why);
			result = EXIT_FAILURE;
		}
		else
		{
			AVPE::HostControllers::Process().SetPlayers(2);
			CVS2::WideFrame::TurnOn(command->picture == "wide");
			if (command->sprites == "finer")
				CVS2::PictureSwap::Process().Start(CVS2::Settings::CacheFolder(command->data_path));
			AVPE::Runtime runtime(application);
			runtime.Start(command->boot);
			if (command->control.empty() || runtime.TakeCommands(command->control))
				result = QApplication::exec();
			else
				result = EXIT_FAILURE;
			runtime.Stop();
			CVS2::PictureSwap::Process().Stop();
			if (runtime.FoundNoGame())
				result = EXIT_FAILURE;
		}
	}
	CVS2::Settings::Shutdown();
	return result;
}
