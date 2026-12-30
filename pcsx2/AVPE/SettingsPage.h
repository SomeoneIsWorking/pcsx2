// The PC's settings, on the game's own options screens. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/NativeProfileName.h"
#include "AVPE/PlayerSettings.h"
#include "AVPE/PresentedDisplay.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace AVPE
{
	// The game has two options menus, the main menu's and the pause's. Each gets one more item, made by the game from the
	// data of its Audio item. What the item opens is the same options menu once more, over the first: the game opens it, takes
	// the input for it and goes back from it as from any other, and this draws the settings in place of its items.
	// The pause's has no Controls as the main menu's has, so with keyboard and mouse it gets a second one that way.
	class SettingsPage final
	{
	public:
		using Guest = NativeProfileName::Guest;

		// GetCRC of the names of the Audio items, in the pause's options and in the main menu's, and of this one's.
		static inline constexpr u32 AudioName = 0x9E89D501;
		static inline constexpr u32 FrontAudioName = 0x54481038;
		static inline constexpr u32 OwnName = MissionHudModel::NameCrc("PcSettings");
		static inline constexpr const char* Label = "PC Settings";
		static inline constexpr u32 ControlsName = MissionHudModel::NameCrc("PcControls");
		static inline constexpr const char* ControlsLabel = "Controls";

		static inline constexpr u32 NameOffset = 0x1C;
		static inline constexpr u32 LocalPosOffset = 0x40;
		static inline constexpr u32 FlagsOffset = 0x10C;
		static inline constexpr u32 ShownFlag = 0x4;
		// What LoadMenu loads.
		static inline constexpr u32 ActionDataOffset = 0x114;
		static inline constexpr u32 PosOffset = 0x1C0;
		// The menu that opened this one.
		static inline constexpr u32 ParentOffset = 0x244;
		// The handle of a menu's item with the focus, which it had when it was activated.
		static inline constexpr u32 FocusedOffset = 0x26C;
		// Of a CEmbeddedFillData, and of the fields it leads to: {name, size and kind, value}, up to a name of 0.
		static inline constexpr u32 DataClassOffset = 0x4;
		static inline constexpr u32 DataNameOffset = 0x8;
		static inline constexpr u32 DataFieldsOffset = 0xC;
		static inline constexpr u32 ChildField = 0xFFFFFFFF;
		// The GMenuItem virtuals.
		static inline constexpr u32 SetPosVirtual = 0x60;
		static inline constexpr u32 DisplayVirtual = 0xB4;
		static inline constexpr u32 SetTextVirtual = 0xF0;
		// Between two items of a menu.
		static inline constexpr float ItemHeight = 40.0f;
		static inline constexpr u32 MaxItems = 32;
		static inline constexpr u32 MaxFields = 256;
		// Frames after which what the game was asked for and did not do is asked for again.
		static inline constexpr u32 Patience = 30;

		// GMenu::Input: the menu, and Up 0, Down 1, Left 2, Right 3 or Activate 4.
		static inline constexpr u32 InputPc = Symbol::Input__5GMenuF12InputActions;
		// Focuses what has the focus, and no more.
		static inline constexpr u32 NoAction = 0xFFFFFFFF;

		explicit SettingsPage(PlayerSettings& settings = PlayerSettings::Process(), std::function<void()> report = AskForReport)
			: m_settings(settings)
			, m_report(std::move(report))
		{
		}

		// What a click or Enter acts on: a setting, or without one the last row, or the button that gives all settings their defaults.
		static inline constexpr size_t ReportRow = PlayerSettings::Count;
		static inline constexpr size_t DefaultsButton = ReportRow + 1;
		static inline constexpr const char* ReportLabel = "Report a problem";
		struct Target
		{
			std::optional<PlayerSetting> setting;
			DisplayRect area;
		};
		static std::vector<Target> Targets(const DisplayRect& display);

		// EE thread, once a frame; menu is the one that takes the input, 0 when there is none.
		void Step(const Guest& guest, u32 menu, bool keyboard);
		// EE thread. Whose mission it is when the menu of the last Step stands for the Controls page.
		std::optional<HudFaction> ControlsOf() const { return m_controls ? std::optional(m_faction.load(std::memory_order_relaxed)) : std::nullopt; }
		// EE thread, at InputPc. The action the menu is to take instead. A stick asks in every frame it is held; the
		// menu's own delay between two is set only by an action it takes.
		using Clock = std::chrono::steady_clock;
		static inline constexpr std::chrono::milliseconds RepeatDelay{180};
		static inline constexpr u32 StickReturn = Symbol::InputAnalog__5GMenuFP10CInputData + 0xE4;
		u32 Input(u32 menu, u32 action, bool stick, Clock::time_point now = Clock::now());
		// EE thread. Whether this CRender node belongs to an item the page stands for.
		bool Replaces(const u32 node) const { return m_hidden.contains(node); }
		bool IsShown() const { return m_shown.load(std::memory_order_relaxed); }

		// Host input thread; the point is a share of the picture. False leaves the input to the menu.
		void Point(NormalizedPoint point, const DisplayRect& display);
		bool Press(NormalizedPoint point, const DisplayRect& display);
		// Left and Right, which the options menus do not listen to; the other keys reach the page through its menu.
		bool Key(u32 key);
		// Has the game make the item.
		void Tick();

		// GS thread, into the current ImGui frame.
		void Render(const DisplayRect& display) const;

		// What Tick asks the game for next, for tests.
		const std::vector<EECallShuttle::Request>& Wanted() const { return m_calls; }
		std::vector<EECallShuttle::Request> TakeWanted();

		static SettingsPage& Process();

	private:
		static void AskForReport();
		// Whether the menu has it already.
		bool AddItem(const Guest& guest, u32 menu, const std::vector<u32>& items, u32 audio, u32 own_name, std::string_view label);
		void Show(bool shown);
		void TurnChosen(bool forward);
		// The same two of a controller, from its report.
		void ReadPad(const NativeInputCallbacks::Access& read);

		PlayerSettings& m_settings;
		std::function<void()> m_report;
		std::unordered_set<u32> m_hidden;
		// The menu that shows the settings, and the one whose item was asked for.
		u32 m_page = 0;
		u32 m_asked = 0;
		u32 m_asked_name = 0;
		u32 m_waited = 0;
		bool m_controls = false;
		// Of the pad's report as it was last, active low.
		u32 m_buttons = 0;
		Clock::time_point m_moved{};
		std::atomic<bool> m_shown{false};
		std::atomic<HudFaction> m_faction{HudFaction::Marines};

		mutable std::mutex m_mutex;
		// Of Targets().
		size_t m_choice = 0;
		std::vector<EECallShuttle::Request> m_calls;
	};
} // namespace AVPE
