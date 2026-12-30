// The way for the port's own checks and agents to give the running game commands. Fork-local; not for upstream PCSX2.
#include "pcsx2-avpe/ControlChannel.h"

#include "pcsx2-avpe/HostPointerInput.h"

#include "AVPE/ClipRecorder.h"
#include "AVPE/FinishedPicture.h"
#include "AVPE/GameCommands.h"
#include "AVPE/LoadPace.h"
#include "AVPE/MissionHud.h"
#include "AVPE/ProblemReport.h"
#include "pcsx2/MTGS.h"

#include "common/Image.h"

#include "fmt/format.h"

#include <lucent/clip.h>
#include <lucent/http.h>
#include <lucent/log.h>
#include <lucent/text.h>

#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <random>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace AVPE
{
	namespace
	{
		using lucent::http::Request;
		using lucent::http::Response;
		using namespace std::chrono_literals;

		constexpr std::string_view KeyHeader = "x-avpe-key";
		// A game that has no time for its keys in this long is loading.
		constexpr auto LongestCommand = 2s;
		constexpr auto LongestPicture = 5s;

		// What another thread makes, and whoever waits for it. It lives as long as either.
		template <typename T>
		class Awaited
		{
		public:
			void Give(T value)
			{
				{
					std::lock_guard lock(m_mutex);
					m_value.emplace(std::move(value));
				}
				m_given.notify_all();
			}
			std::optional<T> Wait(const std::chrono::milliseconds most)
			{
				std::unique_lock lock(m_mutex);
				m_given.wait_for(lock, most, [this] { return m_value.has_value(); });
				return std::move(m_value);
			}

		private:
			std::mutex m_mutex;
			std::condition_variable m_given;
			std::optional<T> m_value;
		};

		std::string MakeKey()
		{
			std::random_device source;
			std::array<std::uint8_t, 32> bytes{};
			for (std::uint8_t& byte : bytes)
				byte = static_cast<std::uint8_t>(source());
			return lucent::text::hex(bytes);
		}

		// What a command was given: name=value, as a form sends it.
		class Fields
		{
		public:
			explicit Fields(const Request& request)
			{
				std::string error;
				m_whole = lucent::http::parse_form_urlencoded(request.body, m_fields, error);
			}
			bool IsWhole() const { return m_whole; }
			std::string Text(const std::string_view name) const
			{
				for (const lucent::http::FormField& field : m_fields)
				{
					if (field.name == name)
						return field.value;
				}
				return {};
			}
			std::optional<float> Number(const std::string_view name) const
			{
				const std::string text = Text(name);
				char* end = nullptr;
				const float value = std::strtof(text.c_str(), &end);
				return !text.empty() && *end == 0 && std::isfinite(value) ? std::optional(value) : std::nullopt;
			}
			std::optional<u32> Count(const std::string_view name) const
			{
				const std::string text = Text(name);
				u32 value = 0;
				const auto [read_to, error] = std::from_chars(text.data(), text.data() + text.size(), value);
				return error == std::errc() && read_to == text.data() + text.size() ? std::optional(value) : std::nullopt;
			}

		private:
			std::vector<lucent::http::FormField> m_fields;
			bool m_whole = false;
		};

		// The game's thread.
		GameCommands::Refusal LookAt(const Fields& fields)
		{
			const std::string what = fields.Text("at");
			if (!what.empty())
				return GameCommands::LookAt(what);
			const std::optional<float> x = fields.Number("x");
			const std::optional<float> y = fields.Number("y");
			return x.has_value() && y.has_value() ? GameCommands::LookAt(*x, *y) : GameCommands::Refusal("at=base, at=battle, or x and y");
		}

		GameCommands::Refusal Choose(const Fields& fields)
		{
			const std::optional<u32> choice = fields.Count("choice");
			return choice.has_value() ? GameCommands::Choose(fields.Text("setting"), *choice) : GameCommands::Refusal("choice is a number from 0");
		}

		// Where the mouse would be, from 0 to 1 of the game's picture. Only this program hears of it: the computer's own pointer stays where it is.
		GameCommands::Refusal Point(const Fields& fields, HostPointerInput& pointer)
		{
			const std::optional<float> x = fields.Number("x");
			const std::optional<float> y = fields.Number("y");
			if (!x.has_value() || !y.has_value() || *x < 0.0f || *x > 1.0f || *y < 0.0f || *y > 1.0f)
				return "x and y are 0 to 1";
			if (GameCommands::Refusal refusal = GameCommands::OnlyInMission())
				return refusal;
			return pointer.Move(*x, *y) ? GameCommands::Refusal() : "the game has no pointer now";
		}

		GameCommands::Refusal Button(const Fields& fields, HostPointerInput& pointer)
		{
			using Mode = NativeInput::SelectionMode;
			const std::string name = fields.Text("name");
			const std::string edge = fields.Text("do");
			const std::string selection = fields.Text("selection");
			if ((name != "primary" && name != "secondary") || (edge != "click" && edge != "press" && edge != "release"))
				return "name=primary or secondary, do=click, press or release";
			if (!selection.empty() && selection != "replace" && selection != "toggle" && selection != "type")
				return "selection=replace, toggle or type";
			if (GameCommands::Refusal refusal = GameCommands::OnlyInMission())
				return refusal;
			const auto button = name == "primary" ? HostPointerInput::Button::Primary : HostPointerInput::Button::Secondary;
			const Mode mode = selection == "toggle" ? Mode::Toggle : selection == "type" ? Mode::SameType :
			                                                                               Mode::Replace;
			if (edge != "release")
				pointer.Press(button, mode);
			if (edge != "press")
				pointer.Release(button, mode);
			// Shift is let go with the button.
			if (edge != "press" && mode == Mode::Toggle)
				MissionHud::Process().EndRoute();
			return {};
		}

		struct Command
		{
			std::string_view path;
			GameCommands::Refusal (*run)(const Fields& fields, HostPointerInput& pointer);
		};
		constexpr std::array Commands{
			Command{"/profile", [](const Fields& fields, HostPointerInput&) { return GameCommands::UseProfile(fields.Text("name")); }},
			Command{"/level", [](const Fields& fields, HostPointerInput&) { return GameCommands::OpenLevel(fields.Text("name")); }},
			Command{"/go-on", [](const Fields& fields, HostPointerInput&) { return GameCommands::GoOn(fields.Text("past")); }},
			Command{"/pause", [](const Fields&, HostPointerInput&) { return GameCommands::Pause(); }},
			Command{"/item", [](const Fields& fields, HostPointerInput&) { return GameCommands::OpenItem(fields.Text("name")); }},
			Command{"/back", [](const Fields&, HostPointerInput&) { return GameCommands::Back(); }},
			Command{"/save", [](const Fields&, HostPointerInput&) { return GameCommands::Save(); }},
			Command{"/load", [](const Fields&, HostPointerInput&) { return GameCommands::Load(); }},
			Command{"/select", [](const Fields& fields, HostPointerInput&) { return GameCommands::Select(fields.Text("units")); }},
			Command{"/order", [](const Fields& fields, HostPointerInput&) { return GameCommands::Order(fields.Text("name")); }},
			Command{"/group", [](const Fields& fields, HostPointerInput&) { return GameCommands::Group(fields.Count("number").value_or(0), fields.Text("do")); }},
			Command{"/point", &Point},
			Command{"/button", &Button},
			Command{"/camera", [](const Fields& fields, HostPointerInput&) { return LookAt(fields); }},
			Command{"/setting", [](const Fields& fields, HostPointerInput&) { return Choose(fields); }},
		};

		Response Refused(const std::string& why)
		{
			return Response::json(409, "Conflict", "{\"refused\":" + lucent::text::json_quote(why) + "}");
		}

		// Nothing when the game had no time for it yet.
		Response Answered(const std::optional<GameCommands::Refusal>& refusal)
		{
			if (!refusal.has_value())
				return Response::json(202, "Accepted", "{\"waits\":true}");
			return refusal->has_value() ? Refused(**refusal) : Response::json(200, "OK", "{}");
		}

		Response Report(const Fields& fields, const ControlChannel::Host& host)
		{
			if (LoadPace::Process().IsStarting())
				return Refused("the game shows: starting");
			const auto done = std::make_shared<Awaited<GameCommands::Refusal>>();
			host.in_the_game([done, what = fields.Text("do"), words = fields.Text("words"), type = host.type] {
				ProblemReport& report = ProblemReport::Process();
				if (what != "write")
					return done->Give(report.Do(what));
				if (report.See().stage != "editing")
					return done->Give("the form is not open to write in");
				type(words);
				done->Give({});
			});
			return Answered(done->Wait(LongestCommand));
		}

		GameCommands::State StateWithoutTheGame()
		{
			GameCommands::State state;
			if (!LoadPace::Process().IsStarting())
				state.screen = GameCommands::Screen::Loading;
			return state;
		}

		Response Answered(GameCommands::State state)
		{
			state.recorded = ClipRecorder::Process().Kept().seconds;
			return Response::json(200, "OK", state.Json());
		}

		Response Record(const Fields& fields)
		{
			const std::string on = fields.Text("on");
			if (on == "0")
				ClipRecorder::Process().Stop();
			else if (on != "1")
				return Refused("on=1 or on=0");
			else if (!ClipRecorder::Process().Start())
				return Refused("the window's picture cannot be read");
			return Response::json(200, "OK", "{}");
		}

		// The recording goes on.
		Response WriteClip(const Fields& fields)
		{
			const lucent::clip::Clip clip = ClipRecorder::Process().Kept();
			std::string error;
			if (!lucent::clip::write_avi(clip, ClipRecorder::Rate, std::filesystem::path(fields.Text("file")), error))
				return Refused(error);
			return Response::json(200, "OK", fmt::format(R"({{"seconds":{:.3f},"pictures":{},"width":{},"height":{},"bytes":{}}})", clip.seconds, clip.frames.size(), clip.width, clip.height, clip.bytes()));
		}
		Response AnswerOfSetup(const Request& request, const ControlChannel::Setup& setup)
		{
			const std::string_view path = request.path();
			if (request.method == "GET" && path == "/state")
			{
				GameCommands::State state;
				state.screen = GameCommands::Screen::Setup;
				state.disc_refused = setup.refused();
				return Response::json(200, "OK", state.Json());
			}
			if (request.method == "POST" && path == "/disc")
			{
				std::string file = Fields(request).Text("file");
				if (file.empty())
					return Refused("file=a whole path");
				setup.give(std::move(file));
				return Response::json(202, "Accepted", "{}");
			}
			if (request.method == "POST" && path == "/quit")
			{
				setup.quit();
				return Response::json(202, "Accepted", "{}");
			}
			return Refused("the setup window is open");
		}

		Response AnswerOfNone(const Request& request)
		{
			if (request.method == "GET" && request.path() == "/state")
				return Response::json(200, "OK", GameCommands::State().Json());
			return Refused("the game shows: starting");
		}
	} // namespace

	void ControlChannel::Use(Setup setup)
	{
		std::unique_lock lock(m_using);
		m_side = std::move(setup);
	}

	void ControlChannel::Use(Host host)
	{
		std::unique_lock lock(m_using);
		m_side = std::move(host);
	}

	void ControlChannel::UseNone()
	{
		std::unique_lock lock(m_using);
		m_side = std::monostate();
	}

	ControlChannel::ControlChannel() = default;

	ControlChannel::~ControlChannel()
	{
		if (!m_server)
			return;
		m_server->stop();
		std::error_code error;
		std::filesystem::remove(m_file, error);
	}

	bool ControlChannel::Open(const std::string& file)
	{
		FinishedPicture::Process().Allow();
		m_key = MakeKey();
		m_file = file;
		m_server = std::make_unique<lucent::http::Server>(lucent::http::ServerOptions{}, [this](const Request& request) { return Answer(request); });
		if (!m_server->start())
			return false;
		// Whole from the moment it has its name.
		const std::string made = file + ".new";
		std::error_code error;
		std::filesystem::remove(made, error);
		std::ofstream out(made, std::ios::binary);
		std::filesystem::permissions(made, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, error);
		if (error)
			return false;
		out << "{\"port\":" << m_server->port() << ",\"key\":" << lucent::text::json_quote(m_key) << "}\n";
		out.close();
		if (!out)
			return false;
		std::filesystem::rename(made, file, error);
		if (error)
			return false;
		lucent::info("avpe-control", "the game takes commands, as {} says", file);
		return true;
	}

	Response ControlChannel::Answer(const Request& request) const
	{
		if (request.header(KeyHeader) != std::string_view(m_key))
			return Response::text(403, "Forbidden", "");
		std::shared_lock lock(m_using);
		if (const Setup* const setup = std::get_if<Setup>(&m_side))
			return AnswerOfSetup(request, *setup);
		const Host* const host = std::get_if<Host>(&m_side);
		if (host == nullptr)
			return AnswerOfNone(request);
		const std::string_view path = request.path();
		if (request.method == "POST" && path == "/disc")
			return Refused("the setup window is not open");
		if (request.method == "GET" && path == "/state")
		{
			// Nothing of the game's runs before its start is over, and a command would only wait there.
			if (LoadPace::Process().IsStarting())
				return Answered(StateWithoutTheGame());
			const auto state = std::make_shared<Awaited<GameCommands::State>>();
			host->in_the_game([state] { state->Give(GameCommands::See()); });
			return Answered(state->Wait(LongestCommand).value_or(StateWithoutTheGame()));
		}
		if (request.method == "GET" && path == "/picture")
		{
			// The next one that is shown, with all that is drawn over the game. Vulkan and Metal give it.
			if (LoadPace::Process().IsStarting())
				return Refused("the game shows nothing yet");
			const auto picture = std::make_shared<Awaited<FinishedPicture::Picture>>();
			host->in_the_game([picture] {
				MTGS::RunOnGSThread([picture] {
					FinishedPicture::Process().Ask([picture](FinishedPicture::Picture shown) { picture->Give(std::move(shown)); });
				});
				// The game stands still behind the form and shows nothing by itself.
				if (ProblemReport::Process().IsOpen())
					MTGS::PresentCurrentFrame();
			});
			std::optional<FinishedPicture::Picture> shown = picture->Wait(LongestPicture);
			if (!shown.has_value())
				return Refused("no picture came; only Vulkan and Metal give one");
			const std::optional<std::vector<u8>> png = RGBA8Image(shown->width, shown->height, std::move(shown->pixels)).SaveToBuffer("picture.png");
			return png.has_value() ? Response::binary(200, "OK", "image/png", std::string(png->begin(), png->end())) : Refused("the picture could not be packed");
		}
		if (request.method != "POST")
			return Response::text(404, "Not Found", "");
		if (path == "/quit")
		{
			host->quit();
			return Response::json(202, "Accepted", "{}");
		}
		if (path == "/record")
			return Record(Fields(request));
		if (path == "/clip")
			return WriteClip(Fields(request));
		if (path == "/report")
			return Report(Fields(request), *host);
		for (const Command& command : Commands)
		{
			if (command.path != path)
				continue;
			const Fields fields(request);
			if (!fields.IsWhole())
				return Response::text(400, "Bad Request", "");
			if (LoadPace::Process().IsStarting())
				return Refused("the game shows: starting");
			const auto done = std::make_shared<Awaited<GameCommands::Refusal>>();
			host->in_the_game([done, run = command.run, fields, pointer = host->pointer] {
				done->Give(ProblemReport::Process().IsOpen() ? GameCommands::Refusal("the form of a report is open") : run(fields, pointer()));
			});
			return Answered(done->Wait(LongestCommand));
		}
		return Response::text(404, "Not Found", "");
	}
} // namespace AVPE
