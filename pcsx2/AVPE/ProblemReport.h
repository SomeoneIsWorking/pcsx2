// The player reports a problem without leaving the game (plan 0048). Fork-local.

#pragma once

#include "AVPE/FinishedPicture.h"

#include "common/Pcsx2Defs.h"

#include <lucent/clip.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

class GSTexture;
enum class GenericInputBinding : u8;

namespace lucent::bug_report
{
	class Draft;
}

namespace AVPE
{
	class ReportForm;

	// The game stands still, the form is over it and has all keys, and Save writes a folder beside the player's saves. Nothing is sent: this program
	// makes no connection. Where nothing else is said it is the game's thread that comes here.
	class ProblemReport final
	{
	public:
		static constexpr const char* Folder = "bug-reports";

		ProblemReport();
		~ProblemReport();

		// Any thread. The next step opens the form.
		void Ask() { m_asked.store(true, std::memory_order_relaxed); }
		// Any thread. Whether the form has the keys, the mouse and the controller.
		bool IsOpen() const { return m_open.load(std::memory_order_acquire); }
		// Once a frame, and many times a second while the form is open.
		void Step();
		// The game ends. What was not saved is gone.
		void Abandon();

		// While it is open.
		ReportForm& Form() { return *m_form; }
		void PressPad(GenericInputBinding button);
		// A stick, from -1 to 1, is pressed once for each way out of its middle.
		void MoveStick(float value, GenericInputBinding negative, GenericInputBinding positive);

		// For a command: "open", "leave-out", "save", "cancel" or "close". Why it cannot be done, if it cannot.
		std::optional<std::string> Do(std::string_view what);
		struct State
		{
			std::string_view stage = "closed"; // or "editing" or "saved"
			std::string words;
			// Of the recording that goes along.
			double seconds = 0.0;
			// Of the last report that was saved.
			std::string folder;
		};
		State See() const;

		// GS thread, into the current ImGui frame, over all else; and before the device goes.
		void Render(float width, float height);
		void Release();

		// The log as it goes along: its beginning and its end, where the disc has its file's name only and its folder none. Its other names are lucent's to take out.
		static std::string PartsOf(std::string log, const std::string& disc);

		static ProblemReport& Process();

	private:
		using Clock = std::chrono::steady_clock;

		void Open();
		void Fill();
		void Save();
		void Close();
		void Show(std::shared_ptr<const FinishedPicture::Picture> picture);
		// GS thread.
		void Upload();

		std::atomic_bool m_asked{false};
		std::atomic_bool m_open{false};
		FinishedPicture::Picture m_before;
		lucent::clip::Clip m_recording;
		std::unique_ptr<lucent::bug_report::Draft> m_draft;
		std::unique_ptr<ReportForm> m_form;
		std::string m_saved;
		Clock::time_point m_last_step{};
		bool m_by_pad = false;
		std::optional<GenericInputBinding> m_stick;
		// Of the window, as the GS thread saw it last.
		std::atomic<u32> m_width{0};
		std::atomic<u32> m_height{0};
		u32 m_form_width = 0;
		u32 m_form_height = 0;

		// GS thread.
		std::shared_ptr<const FinishedPicture::Picture> m_shown;
		GSTexture* m_texture = nullptr;
	};
} // namespace AVPE
