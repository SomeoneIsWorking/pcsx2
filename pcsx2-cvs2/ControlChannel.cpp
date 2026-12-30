// The way for the port's own checks and agents to give the running game commands.
#include "pcsx2-cvs2/ControlChannel.h"

#include "CVS2/PictureSwap.h"
#include "CVS2/WideFrame.h"
#include "pcsx2-avpe/HostControllers.h"

#include "pcsx2/GS/GS.h"
#include "pcsx2/Input/InputManager.h"
#include "pcsx2/MTGS.h"
#include "pcsx2/PerformanceMetrics.h"
#include "pcsx2/VMManager.h"
#include "pcsx2/vtlb.h"

#include "common/Error.h"
#include "common/Image.h"

#include <fmt/format.h>

#include <lucent/http.h>
#include <lucent/log.h>
#include <lucent/text.h>

#include <array>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <random>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace CVS2
{
	namespace
	{
		using lucent::http::Request;
		using lucent::http::Response;

		constexpr std::string_view KeyHeader = "x-cvs2-key";
		constexpr std::chrono::seconds LongestAnswer{10};
		constexpr u32 MostMemory = 0x100000;
		constexpr u32 MainMemory = 0x2000000;
		constexpr u32 MostRecordedFrames = 600;

		// What the game's thread makes, and whoever waits for it. It lives as long as either.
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
			std::optional<T> Wait()
			{
				std::unique_lock lock(m_mutex);
				m_given.wait_for(lock, LongestAnswer, [this] { return m_value.has_value(); });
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
				lucent::http::parse_form_urlencoded(request.body, m_fields, error);
			}
			std::string Text(const std::string_view name) const
			{
				for (const lucent::http::FormField& field : m_fields)
				{
					if (field.name == name)
						return field.value;
				}
				return {};
			}
			std::optional<u32> Number(const std::string_view name, const int base = 10) const
			{
				const std::string text = Text(name);
				u32 value = 0;
				const auto [read_to, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
				return error == std::errc() && read_to == text.data() + text.size() ? std::optional(value) : std::nullopt;
			}

		private:
			std::vector<lucent::http::FormField> m_fields;
		};

		Response Done()
		{
			return Response::json(200, "OK", "{}");
		}
		Response Refused(const std::string& why)
		{
			return Response::json(409, "Conflict", "{\"refused\":" + lucent::text::json_quote(why) + "}");
		}

		std::string NameOfController(const u32 number)
		{
			return fmt::format("SDL-{}", number);
		}

		// The buttons PCSX2 finds on any controller, for one there is not: nothing outside this program sees it.
		InputManager::GenericInputBindingMapping ButtonsOfController(const std::string& name)
		{
			constexpr std::pair<GenericInputBinding, std::string_view> buttons[] = {{GenericInputBinding::Cross, "FaceSouth"},
				{GenericInputBinding::Circle, "FaceEast"}, {GenericInputBinding::Square, "FaceWest"}, {GenericInputBinding::Triangle, "FaceNorth"},
				{GenericInputBinding::Select, "Back"}, {GenericInputBinding::Start, "Start"}, {GenericInputBinding::L1, "LeftShoulder"},
				{GenericInputBinding::R1, "RightShoulder"}, {GenericInputBinding::L2, "+LeftTrigger"}, {GenericInputBinding::R2, "+RightTrigger"},
				{GenericInputBinding::DPadUp, "DPadUp"}, {GenericInputBinding::DPadDown, "DPadDown"}, {GenericInputBinding::DPadLeft, "DPadLeft"},
				{GenericInputBinding::DPadRight, "DPadRight"}};
			InputManager::GenericInputBindingMapping mapping;
			for (const auto& [button, control] : buttons)
				mapping.emplace_back(button, fmt::format("{}/{}", name, control));
			return mapping;
		}

		std::string See(const bool rehearsing)
		{
			const PictureSwap& pictures = PictureSwap::Process();
			return fmt::format(R"({{"game":{},"booted":{},"frame":{},"speed":{:.1f},"fps":{:.2f},"cpu":{:.1f},"gs":{:.1f},"vu":{:.1f},"gpu":{:.1f},"swapped":{},"kept":{},"new_pictures":{},"margin":{},"rehearsing":{}}})",
				lucent::text::json_quote(VMManager::GetDiscSerial()), VMManager::Internal::HasBootedELF(), PerformanceMetrics::GetFrameNumber(),
				PerformanceMetrics::GetSpeed(), PerformanceMetrics::GetFPS(), PerformanceMetrics::GetCPUThreadUsage(), PerformanceMetrics::GetGSThreadUsage(),
				PerformanceMetrics::GetVUThreadUsage(), PerformanceMetrics::GetGPUUsage(), pictures.Swapped(), pictures.Kept(), pictures.IsOn(), WideFrame::MarginOfWindow(), rehearsing);
		}

		// The game's thread: the picture the game shows, at the resolution it is drawn in.
		std::optional<std::string> Picture()
		{
			u32 width = 0;
			u32 height = 0;
			std::vector<u32> pixels;
			if (!MTGS::SaveMemorySnapshot(0, 0, true, false, &width, &height, &pixels))
				return std::nullopt;
			for (u32& pixel : pixels)
				pixel |= 0xff000000u;
			const std::optional<std::vector<u8>> png = RGBA8Image(width, height, std::move(pixels)).SaveToBuffer("picture.png");
			return png ? std::optional(std::string(png->begin(), png->end())) : std::nullopt;
		}

		// The game's thread. Empty when it worked.
		std::string KeepState(const std::string& file, const bool load)
		{
			Error error;
			std::string why;
			if (load)
				return VMManager::LoadState(file.c_str(), &error) ? std::string() : error.GetDescription();
			VMManager::SaveState(file.c_str(), false, false, [&why](const std::string& failed) { why = failed; });
			return why;
		}
	} // namespace

	ControlChannel::ControlChannel(Host host)
		: m_host(std::move(host))
	{
	}

	ControlChannel::~ControlChannel()
	{
		if (!m_server)
			return;
		m_server->stop();
		std::error_code error;
		std::filesystem::remove(m_file, error);
	}

	void ControlChannel::Step()
	{
		if (m_rehearsal)
		{
			m_rehearsal->Step(m_pads);
			if (!m_rehearsal->IsRunning())
				m_rehearsal.reset();
		}
		m_rehearsing = m_rehearsal != nullptr;
		m_pads.Step();
	}

	std::string ControlChannel::Rehearse(const std::string& state, const std::string& list, const std::string& record)
	{
		auto rehearsal = std::make_unique<Rehearsal>();
		if (std::string why = rehearsal->Read(list); !why.empty())
			return why;
		if (!rehearsal->Record(record))
			return "no record can be written there";
		if (std::string why = KeepState(state, true); !why.empty())
			return why;
		m_rehearsal = std::move(rehearsal);
		m_rehearsing = true;
		return {};
	}

	bool ControlChannel::Open(const std::string& file)
	{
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
		lucent::info("cvs2-control", "the game takes commands, as {} says", file);
		return true;
	}

	Response ControlChannel::Answer(const Request& request)
	{
		if (request.header(KeyHeader) != std::string_view(m_key))
			return Response::text(403, "Forbidden", "");
		const std::string_view path = request.path();
		if (request.method == "GET" && path == "/state")
			return Response::json(200, "OK", See(m_rehearsing));
		if (request.method == "GET" && path == "/picture")
		{
			const auto picture = std::make_shared<Awaited<std::optional<std::string>>>();
			m_host.in_the_game([picture] { picture->Give(Picture()); });
			std::optional<std::optional<std::string>> png = picture->Wait();
			return png && *png ? Response::binary(200, "OK", "image/png", std::move(**png)) : Refused("no picture came");
		}
		if (request.method != "POST")
			return Response::text(404, "Not Found", "");
		const Fields fields(request);
		if (path == "/quit")
		{
			m_host.quit();
			return Response::json(202, "Accepted", "{}");
		}
		if (path == "/controller")
		{
			const std::optional<u32> number = fields.Number("number");
			if (!number)
				return Refused("number is the controller's");
			m_host.in_the_game([name = NameOfController(*number), connected = fields.Text("connected") != "0"] {
				AVPE::HostControllers& controllers = AVPE::HostControllers::Process();
				connected ? controllers.Bind(name, ButtonsOfController(name)) : controllers.Release(name);
			});
			return Done();
		}
		if (path == "/input")
		{
			// By PCSX2's name for it: Keyboard/Return, SDL-8/FaceSouth.
			const std::optional<InputBindingKey> key = InputManager::ParseInputBindingKey(fields.Text("name"));
			if (!key)
				return Refused("name is no key or button");
			m_host.in_the_game([this, key = *key, frames = fields.Number("frames").value_or(4)] {
				m_pads.Hold([key](const float pressure) { InputManager::InvokeEvents(key, pressure); }, frames);
			});
			return Done();
		}
		if (path == "/press")
		{
			const std::optional<u32> button = PadHold::ButtonNamed(fields.Text("button"));
			const u32 player = fields.Number("player").value_or(0);
			if (!button || player > 1)
				return Refused("button is a name on the controller, player 0 or 1");
			m_host.in_the_game([this, button = *button, player, frames = fields.Number("frames").value_or(4)] { m_pads.Press(player, button, frames); });
			return Done();
		}
		if (path == "/new-pictures")
		{
			PictureSwap::Process().TurnOn(fields.Text("on") != "0");
			return Done();
		}
		if (path == "/wide")
		{
			WideFrame::TurnOn(fields.Text("on") != "0");
			WideFrame::FitSurface(fields.Number("width").value_or(0), fields.Number("height").value_or(0));
			return Done();
		}
		if (path == "/record-graphics")
		{
			// PCSX2 names its files after a picture it takes along with them.
			const std::string file = fields.Text("file");
			const u32 frames = fields.Number("frames").value_or(1);
			if (!file.ends_with(".png") || frames == 0 || frames > MostRecordedFrames)
				return Refused("file ends in .png, frames up to 600");
			m_host.in_the_game([file, frames] { MTGS::RunOnGSThread([file, frames] { GSQueueSnapshot(file, frames); }); });
			return Done();
		}
		if (path == "/save-state" || path == "/load-state")
		{
			const auto why = std::make_shared<Awaited<std::string>>();
			m_host.in_the_game([why, file = fields.Text("file"), load = path == "/load-state"] { why->Give(KeepState(file, load)); });
			const std::optional<std::string> answer = why->Wait();
			return !answer ? Refused("no answer") : answer->empty() ? Done() :
			                                                          Refused(*answer);
		}
		if (path == "/rehearse")
		{
			const auto why = std::make_shared<Awaited<std::string>>();
			m_host.in_the_game([this, why, state = fields.Text("state"), list = fields.Text("list"), record = fields.Text("record")] {
				why->Give(Rehearse(state, list, record));
			});
			const std::optional<std::string> answer = why->Wait();
			return answer && answer->empty() ? Done() : Refused(answer.value_or("no answer"));
		}
		if (path == "/memory")
		{
			const std::optional<u32> address = fields.Number("address", 16);
			const std::optional<u32> size = fields.Number("size");
			if (!address || !size || *size > MostMemory || *address >= MainMemory || MainMemory - *address < *size)
				return Refused("address is in hex, size up to 1048576");
			const auto bytes = std::make_shared<Awaited<std::string>>();
			m_host.in_the_game([bytes, address = *address, size = *size] {
				std::string read(size, '\0');
				vtlb_memSafeReadBytes(address, read.data(), size);
				bytes->Give(std::move(read));
			});
			std::optional<std::string> read = bytes->Wait();
			return read ? Response::binary(200, "OK", "application/octet-stream", std::move(*read)) : Refused("no answer");
		}
		return Response::text(404, "Not Found", "");
	}
} // namespace CVS2
