// The player reports a problem without leaving the game (plan 0048). Fork-local.

#include "AVPE/ProblemReport.h"

#include "AVPE/ClipRecorder.h"
#include "AVPE/GameCommands.h"
#include "AVPE/PlayerSettings.h"
#include "AVPE/PortVersion.h"
#include "AVPE/ReportForm.h"
#include "GS/GS.h"
#include "GS/Renderers/Common/GSDevice.h"
#include "Host.h"
#include "Input/InputManager.h"
#include "MTGS.h"
#include "SIO/Pad/Pad.h"
#include "SIO/Pad/PadBase.h"
#include "VMManager.h"

#include "common/Console.h"
#include "common/FileSystem.h"
#include "common/HostSys.h"
#include "common/Image.h"
#include "common/Path.h"
#include "common/StringUtil.h"

#include "imgui.h"

#include <fmt/format.h>
#include <lucent/bug_report.h>
#include <lucent/log.h>
#include <lucent/text.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <utility>

namespace AVPE
{
	namespace
	{
		using Outcome = bug_report::Form::Outcome;
		using Role = lucent::bug_report::AttachmentRole;

		constexpr size_t FirstOfLog = 64 * 1024;
		constexpr size_t LastOfLog = 1024 * 1024;
		// Quick to pack, and a tenth larger than the smallest.
		constexpr u8 PngQuality = 10;
		// A step after a long wait does not run the recording on by all of it.
		constexpr double LongestStep = 0.25;
		constexpr float StickIsOut = 0.5f;
		// How dark the game is behind the form.
		constexpr ImU32 Backdrop = IM_COL32(0, 0, 0, 170);

		std::filesystem::path PathOf(const std::string& utf8)
		{
			return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
		}

		// As the window has it now, before the form is over it.
		FinishedPicture::Picture TakePicture(const u32 width, const u32 height)
		{
			FinishedPicture::Picture picture{};
			MTGS::RunOnGSThread([&picture] {
				FinishedPicture::Process().Ask([&picture](FinishedPicture::Picture shown) { picture = std::move(shown); });
			});
			MTGS::PresentCurrentFrame();
			// Also where the graphics do not give it: nobody takes the next one for it.
			MTGS::RunOnGSThread([] { FinishedPicture::Process().Forget(); });
			MTGS::WaitGS(false);
			// OpenGL and Direct3D have only the core's own way, without what the port draws over the game.
			if (picture.pixels.empty())
				MTGS::SaveMemorySnapshot(width, height, true, false, &picture.width, &picture.height, &picture.pixels);
			for (u32& pixel : picture.pixels)
				pixel |= 0xFF000000;
			return picture;
		}

		std::string Graphics()
		{
			std::string name;
			MTGS::RunOnGSThread([&name] { name = g_gs_device->GetName(); });
			MTGS::WaitGS(false);
			return name;
		}

		// Every way a program writes a path.
		void ReplacePath(std::string* log, const std::string& path, const std::string_view with)
		{
			for (const auto& [from, to] : {std::pair{'\\', '\\'}, std::pair{'\\', '/'}, std::pair{'/', '\\'}})
			{
				std::string written = path;
				std::ranges::replace(written, from, to);
				if (written != with)
					StringUtil::ReplaceAll(log, written, with);
			}
		}

		std::string SettingsNow()
		{
			std::string all;
			for (size_t index = 0; index < PlayerSettings::Count; index++)
			{
				const auto setting = static_cast<PlayerSetting>(index);
				all += fmt::format("{}{}: {}", index == 0 ? "" : "; ", PlayerSettings::Title(setting), PlayerSettings::Process().Shown(setting));
			}
			return all;
		}
	} // namespace

	ProblemReport::ProblemReport() = default;
	ProblemReport::~ProblemReport() = default;

	std::string ProblemReport::PartsOf(std::string log, const std::string& disc)
	{
		// The core also names the file that a link leads to, and the folder alone.
		for (const std::string& path : {disc, Path::RealPath(disc)})
		{
			const size_t end = path.find_last_of("/\\");
			if (end == std::string::npos)
				continue;
			ReplacePath(&log, path, std::string_view(path).substr(end + 1));
			// A whole drive tells nothing, and its name is in every path.
			if (end != 0 && path[end - 1] != ':')
				ReplacePath(&log, path.substr(0, end), "<folder of the disc>");
		}
		if (log.size() <= FirstOfLog + LastOfLog)
			return log;
		// Whole lines, unless one is longer than all of that.
		const size_t line_end = log.rfind('\n', FirstOfLog - 1);
		const size_t first = line_end == std::string::npos ? FirstOfLog : line_end + 1;
		const size_t line = log.find('\n', log.size() - LastOfLog);
		const size_t last = line == std::string::npos ? log.size() - LastOfLog : line + 1;
		return fmt::format("{}\n[{} KB of the log are left out here]\n\n{}", std::string_view(log).substr(0, first), (last - first) / 1024,
			std::string_view(log).substr(last));
	}

	void ProblemReport::Open()
	{
		if (VMManager::GetState() != VMState::Running || !MTGS::IsOpen())
			return;
		ClipRecorder::Process().Hold();
		VMManager::SetPaused(true);
		// What is held down now is let go while the form has the controller.
		for (u32 index = 0; index < Pad::NUM_CONTROLLER_PORTS; index++)
		{
			PadBase* const pad = Pad::GetPad(static_cast<u8>(index));
			for (const InputBindingInfo& binding : pad->GetInfo().bindings)
			{
				if (binding.bind_type != InputBindingInfo::Type::Motor)
					pad->Set(binding.bind_index, 0.0f);
			}
		}
		m_before = TakePicture(m_width.load(std::memory_order_relaxed), m_height.load(std::memory_order_relaxed));
		m_recording = ClipRecorder::Process().Kept();
		m_by_pad = false;
		m_stick.reset();
		m_open.store(true, std::memory_order_release);

		const std::filesystem::path root = PathOf(Path::Combine(EmuFolders::DataRoot, Folder));
		lucent::bug_report::Draft::prune_abandoned(root);
		std::string error;
		std::optional<lucent::bug_report::Draft> draft =
			lucent::bug_report::Draft::open(root, "AVP: Extinction", std::chrono::system_clock::now(), error);
		if (draft.has_value())
		{
			m_draft = std::make_unique<lucent::bug_report::Draft>(std::move(*draft));
			Fill();
			m_form_width = m_width.load(std::memory_order_relaxed);
			m_form_height = m_height.load(std::memory_order_relaxed);
			m_form = ReportForm::Open({.draft = m_draft.get(), .recording = m_recording.frames.empty() ? nullptr : &m_recording, .shown = &m_before, .open_folder = [](const std::filesystem::path& folder) { Host::OpenURL(Path::CreateFileURL(lucent::text::utf8(folder))); }},
				m_form_width, m_form_height);
		}
		if (m_form == nullptr)
		{
			Console.ErrorFmt("AVPE: No report can be written: {}", error.empty() ? "its form cannot be shown" : error);
			Close();
			return;
		}
		m_last_step = Clock::now();
	}

	// All but the words and the recording, which the player decides about.
	void ProblemReport::Fill()
	{
		std::string error;
		if (!m_before.pixels.empty())
		{
			constexpr const char* File = "screen.png";
			const std::optional<std::filesystem::path> path = m_draft->path_for(File, error);
			const RGBA8Image image(m_before.width, m_before.height, m_before.pixels);
			if (!path.has_value() || !image.SaveToFile(lucent::text::utf8(*path).c_str(), PngQuality) ||
				!m_draft->attach(File, Role::Screenshot, "The game as it was", error))
			{
				Console.WarningFmt("AVPE: A report goes without its picture: {}", error);
			}
		}
		// This program still writes it, and Windows gives such a file only to one who leaves the writing to others.
		const FileSystem::ManagedCFilePtr file =
			FileSystem::OpenManagedSharedCFile(Log::GetFileLogPath().c_str(), "rb", FileSystem::FileShareMode::DenyNone);
		const std::optional<std::string> log = file != nullptr ? FileSystem::ReadFileToString(file.get()) : std::nullopt;
		if (!log.has_value() || !m_draft->attach_text("log.txt", Role::Context, "the log", PartsOf(*log, VMManager::GetDiscPath()), error))
			Console.WarningFmt("AVPE: A report goes without the log: {}", error);

		const GameCommands::State game = GameCommands::See();
		const std::string_view screen = GameCommands::NameOf(game.screen);
		m_draft->add_fact("version", PortVersion());
		m_draft->add_fact("system", GetOSVersionString());
		m_draft->add_fact("graphics card", Graphics());
		m_draft->add_fact("renderer", Pcsx2Config::GSOptions::GetRendererName(GSGetCurrentRenderer()));
		m_draft->add_fact("window", fmt::format("{}x{}", m_width.load(std::memory_order_relaxed), m_height.load(std::memory_order_relaxed)));
		m_draft->add_fact("settings", SettingsNow());
		m_draft->add_fact("level", game.level.empty() ? fmt::format("none, {}", screen) : fmt::format("{}, {}, {:.0f} seconds", game.level, screen, game.time));
	}

	void ProblemReport::Step()
	{
		if (!IsOpen())
		{
			if (m_asked.exchange(false, std::memory_order_relaxed))
				Open();
			return;
		}
		m_asked.store(false, std::memory_order_relaxed);
		InputManager::PollSources();
		switch (m_form->Document().outcome())
		{
			case Outcome::SaveRequested:
				Save();
				break;
			case Outcome::Cancelled:
			case Outcome::Closed:
				Close();
				return;
			case Outcome::Editing:
			case Outcome::ShowingSaved:
				break;
		}
		const u32 width = m_width.load(std::memory_order_relaxed);
		const u32 height = m_height.load(std::memory_order_relaxed);
		if (width != m_form_width || height != m_form_height)
		{
			m_form_width = width;
			m_form_height = height;
			m_form->Resize(width, height);
		}
		const Clock::time_point now = Clock::now();
		const double passed = std::chrono::duration<double>(now - std::exchange(m_last_step, now)).count();
		if (m_form->Advance(std::min(passed, LongestStep)))
			Show(m_form->Drawn());
	}

	void ProblemReport::Show(std::shared_ptr<const FinishedPicture::Picture> picture)
	{
		MTGS::RunOnGSThread([this, picture = std::move(picture)]() mutable {
			m_shown = std::move(picture);
			Upload();
		});
		MTGS::PresentCurrentFrame();
		// One picture at a time: none is made before the last one is there.
		MTGS::WaitGS(false);
	}

	void ProblemReport::Save()
	{
		bug_report::Form& form = m_form->Document();
		m_form->Touch();
		lucent::bug_report::PlayerText text = form.text();
		if (text.summary.empty())
		{
			if (!m_by_pad)
			{
				form.rejectSave("Say in a few words what happened.");
				return;
			}
			// A controller has no letters.
			text.summary = "Reported with a controller, without words";
		}
		std::string error;
		const std::optional<std::filesystem::path> folder =
			form.attachRecording(*m_draft, ClipRecorder::Rate, error) ? m_draft->commit(text, error) : std::nullopt;
		if (!folder.has_value())
		{
			Console.ErrorFmt("AVPE: A report was not saved: {}", error);
			form.rejectSave("The report could not be saved: " + error);
			return;
		}
		m_saved = lucent::text::utf8(*folder);
		m_form->ShowSaved(*folder);
	}

	void ProblemReport::Close()
	{
		Abandon();
		VMManager::SetPaused(false);
		ClipRecorder::Process().GoOn();
	}

	void ProblemReport::Abandon()
	{
		if (!IsOpen())
			return;
		m_form.reset();
		m_draft.reset();
		m_recording = {};
		m_before = {};
		if (MTGS::IsOpen())
		{
			MTGS::RunOnGSThread([this] {
				Release();
				m_shown = nullptr;
			});
		}
		m_open.store(false, std::memory_order_release);
	}

	void ProblemReport::PressPad(const GenericInputBinding button)
	{
		m_by_pad = true;
		m_form->Pad(button);
	}

	void ProblemReport::MoveStick(const float value, const GenericInputBinding negative, const GenericInputBinding positive)
	{
		if (std::abs(value) <= StickIsOut)
		{
			if (m_stick == negative || m_stick == positive)
				m_stick.reset();
		}
		else if (!m_stick.has_value())
		{
			m_stick = value < 0.0f ? negative : positive;
			PressPad(*m_stick);
		}
	}

	std::optional<std::string> ProblemReport::Do(const std::string_view what)
	{
		if (what == "open")
		{
			if (IsOpen())
				return "the form is open";
			Ask();
			return {};
		}
		const bool is_editing = See().stage == "editing";
		if (what != "leave-out" && what != "save" && what != "cancel" && what != "close")
			return "open, write, leave-out, save, cancel or close";
		if (is_editing == (what == "close") || !IsOpen())
			return fmt::format("the form is: {}", See().stage);
		bug_report::Form& form = m_form->Document();
		if (what == "leave-out")
			form.includeRecording(false);
		else if (what == "save")
			form.requestSave();
		else if (what == "cancel")
			form.requestCancel();
		else
			form.requestClose();
		m_form->Touch();
		return {};
	}

	ProblemReport::State ProblemReport::See() const
	{
		State state{.folder = m_saved};
		if (m_form == nullptr)
			return state;
		bug_report::Form& form = m_form->Document();
		const Outcome outcome = form.outcome();
		const bool is_saved = outcome == Outcome::ShowingSaved || outcome == Outcome::Closed;
		state.stage = is_saved ? "saved" : "editing";
		if (is_saved)
			return state;
		const lucent::bug_report::PlayerText text = form.text();
		state.words = text.description.empty() ? text.summary : text.summary + "\n" + text.description;
		state.seconds = form.recordingIncluded() ? m_recording.seconds : 0.0;
		return state;
	}

	void ProblemReport::Render(const float width, const float height)
	{
		m_width.store(static_cast<u32>(width), std::memory_order_relaxed);
		m_height.store(static_cast<u32>(height), std::memory_order_relaxed);
		if (m_shown == nullptr)
			return;
		// The device was made anew.
		if (m_texture == nullptr)
			Upload();
		if (m_texture == nullptr)
			return;
		ImDrawList* const draw = ImGui::GetForegroundDrawList();
		draw->AddRectFilled({0.0f, 0.0f}, {width, height}, Backdrop);
		draw->AddImage(reinterpret_cast<ImTextureID>(m_texture->GetNativeHandle()), {0.0f, 0.0f},
			{static_cast<float>(m_shown->width), static_cast<float>(m_shown->height)});
	}

	void ProblemReport::Upload()
	{
		const int across = static_cast<int>(m_shown->width);
		const int down = static_cast<int>(m_shown->height);
		if (m_texture != nullptr && (m_texture->GetWidth() != across || m_texture->GetHeight() != down))
			Release();
		if (m_texture == nullptr)
			m_texture = g_gs_device->CreateTexture(across, down, 1, GSTexture::Format::Color);
		if (m_texture != nullptr)
			m_texture->Update(GSVector4i(0, 0, across, down), m_shown->pixels.data(), across * static_cast<int>(sizeof(u32)));
	}

	void ProblemReport::Release()
	{
		if (m_texture != nullptr)
			g_gs_device->Recycle(std::exchange(m_texture, nullptr));
	}

	ProblemReport& ProblemReport::Process()
	{
		static ProblemReport process;
		return process;
	}
} // namespace AVPE
