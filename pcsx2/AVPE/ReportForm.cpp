// The form in which the player reports a problem: bug-report's document, drawn into a picture. Fork-local.

#include "AVPE/ReportForm.h"

#include "AVPE/KeyBindings.h"
#include "Config.h"
#include "Host.h"

#include "common/FileSystem.h"

#include <RmlUi/Core.h>
#include <lucent/log.h>
#include <setup_ui/picture_renderer.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <optional>
#include <string>

namespace AVPE
{
	namespace
	{
		constexpr const char* Family = "avpe";
		constexpr const char* ContextName = "report";
		// The document is made for a window of this size, in its own units.
		constexpr float LayoutWidth = 1280.0f;
		constexpr float LayoutHeight = 800.0f;
		constexpr float SmallestScale = 0.75f;

		// Two pictures of the window's shape, each 36% of its height, stand beside each other in 76% of its width.
		// The colours and letters of the setup screen, over the form's own style. Nothing here is round or half seen: the picture has no finer
		// edges than the window's pixels, and is laid over the game as it is.
		constexpr const char* Style = R"(
body { display: flex; justify-content: center; align-items: center; background-color: transparent; color: #c3d0d8; font-size: 16dp; line-height: 1.3; }
#panel { position: relative; left: auto; right: auto; top: auto; bottom: auto; width: 76%; max-height: 92%;
	background-color: #0a1218; border: 1dp #3f5868; border-radius: 0; }
#panel.saved { width: 700dp; }
#pictures { justify-content: flex-start; }
.picture { margin-right: 16dp; }
h1 { color: #ffffff; font-weight: bold; font-size: 24dp; }
.frame, .film { border-color: #3f5868; }
.caption, label, #contents, #hint { color: #8fa5b1; }
label { font-size: 16dp; }
textarea { background-color: #05080d; border-color: #3f5868; border-radius: 0; color: #eaf2f6; }
textarea:focus { border-color: #f0b244; }
#folder { background-color: #05080d; border-radius: 0; color: #eaf2f6; }
#error { color: #ff9a80; }
button { border: 1dp #3f5868; border-radius: 0; background-color: #14222d; color: #d5e2ea; font-weight: bold; tab-index: auto; }
button:hover { background-color: #1f3442; }
button:focus { border-color: #f0b244; background-color: #1f3442; }
button#save, button#close { background-color: #f2a52c; border-color: #f2a52c; color: #1a0f02; }
button#save:hover, button#close:hover { background-color: #ffbe55; }
button#save:focus, button#close:focus { background-color: #ffbe55; border-color: #ffffff; }
scrollbarvertical slidertrack { background-color: #05080d; }
scrollbarvertical sliderbar { background-color: #3f5868; border-radius: 0; }
)";

		// What a controller can go to, in the order of the page.
		constexpr std::array Stops{"feedback", "include", "clear", "cancel", "save", "open-folder", "close"};

		double Now()
		{
			return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		class System final : public Rml::SystemInterface
		{
		public:
			double GetElapsedTime() override { return Now() - m_begun; }
			void SetClipboardText(const Rml::String& text) override { Host::CopyTextToClipboard(text); }
			void GetClipboardText(Rml::String& text) override { text = Host::GetTextFromClipboard(); }
			bool LogMessage(const Rml::Log::Type type, const Rml::String& message) override
			{
				if (type <= Rml::Log::LT_WARNING)
					lucent::warn("avpe-report", "{}", message);
				return true;
			}

		private:
			const double m_begun = Now();
		};

		Rml::Input::KeyIdentifier KeyOf(const u32 key)
		{
			using namespace Rml::Input;
			// Qt's own for what KeyBindings does not name.
			constexpr u32 Delete = 0x01000007, Home = 0x01000010, End = 0x01000011, PageUp = 0x01000016, PageDown = 0x01000017;
			if (key >= 'A' && key <= 'Z')
				return static_cast<KeyIdentifier>(KI_A + (key - 'A'));
			switch (key)
			{
				case KeyBindings::Escape:
					return KI_ESCAPE;
				case KeyBindings::Tab:
				case KeyBindings::Tab + 1: // with Shift
					return KI_TAB;
				case KeyBindings::Backspace:
					return KI_BACK;
				case KeyBindings::Return:
				case KeyBindings::Enter:
					return KI_RETURN;
				case KeyBindings::Left:
					return KI_LEFT;
				case KeyBindings::Up:
					return KI_UP;
				case KeyBindings::Right:
					return KI_RIGHT;
				case KeyBindings::Down:
					return KI_DOWN;
				case KeyBindings::Space:
					return KI_SPACE;
				case Delete:
					return KI_DELETE;
				case Home:
					return KI_HOME;
				case End:
					return KI_END;
				case PageUp:
					return KI_PRIOR;
				case PageDown:
					return KI_NEXT;
				default:
					return KI_UNKNOWN;
			}
		}

		// The mean of every `by` pixels each way: the form shows the screenshot at a third of the window's height, and takes one pixel of it for each of its own.
		void Shrink(const FinishedPicture::Picture& from, const u32 by, int& width, int& height, std::vector<std::uint8_t>& pixels)
		{
			const u32 across = from.width / by;
			const u32 down = from.height / by;
			width = static_cast<int>(across);
			height = static_cast<int>(down);
			pixels.resize(size_t{across} * down * 4);
			for (u32 y = 0; y < down; y++)
			{
				for (u32 x = 0; x < across; x++)
				{
					std::array<u32, 4> sum{};
					for (u32 part = 0; part < by * by; part++)
					{
						const u32 pixel = from.pixels[size_t{y * by + part / by} * from.width + x * by + part % by];
						for (u32 channel = 0; channel < 4; channel++)
							sum[channel] += (pixel >> (channel * 8)) & 0xFF;
					}
					for (u32 channel = 0; channel < 4; channel++)
						pixels[(size_t{y} * across + x) * 4 + channel] = static_cast<std::uint8_t>(sum[channel] / (by * by));
				}
			}
		}
	} // namespace

	struct ReportForm::Library
	{
		explicit Library(const FinishedPicture::Picture* const shown)
			: renderer([shown](const std::string&, int& width, int& height, std::vector<std::uint8_t>& pixels) {
				// The form has no other picture.
				if (shown == nullptr || shown->pixels.empty())
					return false;
				Shrink(*shown, shown->height >= 1080 ? 2 : 1, width, height, pixels);
				return true;
			})
		{
			Rml::SetSystemInterface(&system);
			Rml::SetRenderInterface(&renderer);
			is_there = Rml::Initialise();
		}
		~Library()
		{
			if (is_there)
				Rml::Shutdown();
		}

		bool Font(const char* const file, const Rml::Style::FontWeight weight)
		{
			std::optional<std::vector<u8>> data =
				FileSystem::ReadBinaryFile(EmuFolders::GetOverridableResourcePath(std::string("fonts" FS_OSPATH_SEPARATOR_STR) + file).c_str());
			if (!data.has_value())
				return false;
			// The library reads it as long as it runs.
			const std::vector<u8>& kept = fonts.emplace_back(std::move(*data));
			return Rml::LoadFontFace({kept.data(), kept.size()}, Family, Rml::Style::FontStyle::Normal, weight);
		}

		// They outlast the library, which their places in this say.
		System system;
		setup_ui::PictureRenderer renderer;
		std::vector<std::vector<u8>> fonts;
		bool is_there = false;
		Rml::Context* context = nullptr;
	};

	ReportForm::ReportForm() = default;

	ReportForm::~ReportForm()
	{
		m_form.reset();
	}

	std::unique_ptr<ReportForm> ReportForm::Open(const Content& content, const u32 width, const u32 height)
	{
		std::unique_ptr<ReportForm> form(new ReportForm());
		return form->Load(content, width, height) ? std::move(form) : nullptr;
	}

	bool ReportForm::Load(const Content& content, const u32 width, const u32 height)
	{
		m_library = std::make_unique<Library>(content.shown);
		if (!m_library->is_there || !m_library->Font("Roboto-Regular.ttf", Rml::Style::FontWeight::Normal) ||
			!m_library->Font("ChakraPetch-SemiBold.ttf", Rml::Style::FontWeight::Bold))
		{
			return false;
		}
		m_library->context = Rml::CreateContext(ContextName, {static_cast<int>(width), static_cast<int>(height)});
		if (m_library->context == nullptr)
			return false;
		Resize(width, height);
		m_recording = content.recording;
		m_form = std::make_unique<bug_report::Form>(*m_library->context, *content.draft,
			bug_report::FormOptions{.fontFamily = Family,
				.heading = "Report a problem",
				.recording = content.recording,
				.savedNote = "Nothing was sent. The folder stays on this computer.",
				.closeLabel = "Back to the game",
				.openFolder = content.open_folder});
		if (!m_form->loaded())
			return false;
		Rml::ElementDocument* const document = m_library->context->GetDocument(0);
		const Rml::SharedPtr<Rml::StyleSheetContainer> style = Rml::Factory::InstanceStyleSheetString(Style);
		if (document != nullptr && document->GetStyleSheetContainer() != nullptr && style != nullptr)
			document->SetStyleSheetContainer(document->GetStyleSheetContainer()->CombineStyleSheetContainer(*style));
		return true;
	}

	bug_report::Form& ReportForm::Document()
	{
		return *m_form;
	}

	void ReportForm::ShowSaved(const std::filesystem::path& folder)
	{
		m_form->showSaved(folder);
		if (Rml::Element* const panel = m_library->context->GetDocument(0)->GetElementById("panel"))
			panel->SetClass("saved", true);
		m_recording = nullptr;
		m_dirty = true;
	}

	void ReportForm::Resize(const u32 width, const u32 height)
	{
		m_library->context->SetDimensions({static_cast<int>(width), static_cast<int>(height)});
		m_library->context->SetDensityIndependentPixelRatio(
			std::max(std::min(static_cast<float>(width) / LayoutWidth, static_cast<float>(height) / LayoutHeight), SmallestScale));
		m_dirty = true;
	}

	bool ReportForm::Advance(const double seconds)
	{
		m_form->advance(seconds);
		m_until_update -= seconds;
		if (m_recording != nullptr && m_recording->frame_at(m_form->recordingAt()) != m_frame)
		{
			m_frame = m_recording->frame_at(m_form->recordingAt());
			m_dirty = true;
		}
		if (!m_dirty && m_until_update > 0.0)
			return false;
		m_dirty = false;
		Rml::Context& context = *m_library->context;
		context.Update();
		m_until_update = context.GetNextUpdateDelay();
		const setup_ui::PictureRenderer::Picture picture = m_library->renderer.draw(context);
		auto drawn = std::make_shared<FinishedPicture::Picture>();
		drawn->width = static_cast<u32>(picture.width);
		drawn->height = static_cast<u32>(picture.height);
		drawn->pixels.resize(size_t{drawn->width} * drawn->height);
		std::memcpy(drawn->pixels.data(), picture.pixels, drawn->pixels.size() * sizeof(u32));
		m_drawn = std::move(drawn);
		return true;
	}

	void ReportForm::Key(const u32 key, const bool shift, const bool control, const std::string_view text)
	{
		const Rml::Input::KeyIdentifier identifier = KeyOf(key);
		m_library->context->ProcessKeyDown(identifier, (shift ? Rml::Input::KM_SHIFT : 0) | (control ? Rml::Input::KM_CTRL : 0));
		m_dirty = true;
		if (identifier == Rml::Input::KI_RETURN && !control)
			m_library->context->ProcessTextInput('\n');
		else if (!text.empty() && static_cast<u8>(text.front()) >= 0x20 && text.front() != 0x7F)
			Type(text);
	}

	void ReportForm::Type(const std::string_view text)
	{
		m_library->context->ProcessTextInput(Rml::String(text));
		m_dirty = true;
	}

	void ReportForm::Point(const float x, const float y)
	{
		m_library->context->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), 0);
		m_dirty = true;
	}

	void ReportForm::Leave()
	{
		m_library->context->ProcessMouseLeave();
		m_dirty = true;
	}

	void ReportForm::Button(const bool down)
	{
		down ? m_library->context->ProcessMouseButtonDown(0, 0) : m_library->context->ProcessMouseButtonUp(0, 0);
		m_dirty = true;
	}

	void ReportForm::Wheel(const float steps)
	{
		m_library->context->ProcessMouseWheel(Rml::Vector2f(0.0f, -steps), 0);
		m_dirty = true;
	}

	void ReportForm::MoveFocus(const bool forward)
	{
		Rml::ElementDocument* const document = m_library->context->GetDocument(0);
		std::vector<Rml::Element*> there;
		for (const char* const id : Stops)
		{
			if (Rml::Element* const element = document->GetElementById(id); element != nullptr && element->IsVisible())
				there.push_back(element);
		}
		if (there.empty())
			return;
		const auto now = std::ranges::find(there, m_library->context->GetFocusElement());
		const size_t count = there.size();
		const size_t at = now == there.end() ? (forward ? count - 1 : 0) : static_cast<size_t>(now - there.begin());
		Rml::Element* const next = there[(at + (forward ? 1 : count - 1)) % count];
		next->Focus(true);
		next->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
	}

	void ReportForm::Pad(const GenericInputBinding button)
	{
		m_dirty = true;
		switch (button)
		{
			case GenericInputBinding::DPadDown:
			case GenericInputBinding::DPadRight:
			case GenericInputBinding::LeftStickDown:
			case GenericInputBinding::LeftStickRight:
				MoveFocus(true);
				break;
			case GenericInputBinding::DPadUp:
			case GenericInputBinding::DPadLeft:
			case GenericInputBinding::LeftStickUp:
			case GenericInputBinding::LeftStickLeft:
				MoveFocus(false);
				break;
			case GenericInputBinding::Cross:
				// What is written stays as it is.
				if (Rml::Element* const chosen = m_library->context->GetFocusElement(); chosen != nullptr && chosen->GetTagName() == "button")
					chosen->Click();
				break;
			case GenericInputBinding::Circle:
				m_form->outcome() == bug_report::Form::Outcome::ShowingSaved ? m_form->requestClose() : m_form->requestCancel();
				break;
			default:
				break;
		}
	}
} // namespace AVPE
