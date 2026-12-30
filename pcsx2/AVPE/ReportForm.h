// The form in which the player reports a problem: bug-report's document, drawn into a picture. Fork-local.

#pragma once

#include "AVPE/FinishedPicture.h"

#include "common/Pcsx2Defs.h"

#include <bug_report/form.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

enum class GenericInputBinding : u8;

namespace AVPE
{
	// One thread's, all of it: the document's library has one state for the whole program, from here to the end of this object.
	class ReportForm final
	{
	public:
		struct Content
		{
			// These stay as long as the form.
			const lucent::bug_report::Draft* draft = nullptr;
			const lucent::clip::Clip* recording = nullptr;
			// What the draft's screenshot shows; it is not read from its file again.
			const FinishedPicture::Picture* shown = nullptr;
			std::function<void(const std::filesystem::path& folder)> open_folder;
		};

		// In pixels of the window. Nothing when the document or its fonts cannot be loaded.
		static std::unique_ptr<ReportForm> Open(const Content& content, u32 width, u32 height);
		~ReportForm();

		bug_report::Form& Document();
		// The page after the save.
		void ShowSaved(const std::filesystem::path& folder);
		void Resize(u32 width, u32 height);
		// After something is asked of the document itself.
		void Touch() { m_dirty = true; }

		// Whether there is a new picture. Nothing is drawn while nothing changes.
		bool Advance(double seconds);
		// Of the size of the window, see-through beside the form's panel and nowhere half so.
		std::shared_ptr<const FinishedPicture::Picture> Drawn() const { return m_drawn; }

		// Qt's key codes, as KeyBindings has them, and what the key types.
		void Key(u32 key, bool shift, bool control, std::string_view text);
		// Of a keyboard that makes a letter of several keys.
		void Type(std::string_view text);
		// In pixels from the window's top left.
		void Point(float x, float y);
		void Leave();
		void Button(bool down);
		void Wheel(float steps);
		void Pad(GenericInputBinding button);

	private:
		struct Library;
		ReportForm();
		bool Load(const Content& content, u32 width, u32 height);
		void MoveFocus(bool forward);

		std::unique_ptr<Library> m_library;
		std::unique_ptr<bug_report::Form> m_form;
		const lucent::clip::Clip* m_recording = nullptr;
		const lucent::clip::Frame* m_frame = nullptr;
		double m_until_update = 0.0;
		bool m_dirty = true;
		std::shared_ptr<const FinishedPicture::Picture> m_drawn;
	};
} // namespace AVPE
