// AVPE product-host input routing. Fork-local; not for upstream PCSX2.

#include "pcsx2-avpe/HostInputRouter.h"

#include "pcsx2-avpe/HostMenuBindings.h"

#include "AVPE/ControlsPage.h"
#include "AVPE/KeyBindings.h"
#include "AVPE/MissionHud.h"
#include "AVPE/NativeUnitCommands.h"
#include "AVPE/NativeCameraInput.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/NativeProfileName.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/ProblemReport.h"
#include "AVPE/QuickSave.h"
#include "AVPE/SettingsPage.h"

#include <lucent/log.h>

#include <QtCore/Qt>
#include <QtGui/QKeyEvent>

#include <optional>

namespace AVPE
{
	struct CameraVector
	{
		float x;
		float y;
	};

	static std::optional<CameraVector> CameraMoveForKey(const int key)
	{
		const std::optional<GameKey> action = KeyBindings::Process().ActionOf(static_cast<u32>(key));
		if (!action.has_value())
			return std::nullopt;
		switch (*action)
		{
			case GameKey::ScrollLeft:
				return CameraVector{-1.0f, 0.0f};
			case GameKey::ScrollRight:
				return CameraVector{1.0f, 0.0f};
			case GameKey::ScrollUp:
				return CameraVector{0.0f, -1.0f};
			case GameKey::ScrollDown:
				return CameraVector{0.0f, 1.0f};
			default:
				return std::nullopt;
		}
	}

	// Which of the original's four groups a key in the row of digits stands for. With Shift, or on a French
	// keyboard, such a key is no digit to Qt, so its place decides.
	static std::optional<u32> GroupKey(const QKeyEvent& event)
	{
		constexpr int Groups = 4;
		if (event.key() >= Qt::Key_1 && event.key() < Qt::Key_1 + Groups)
			return static_cast<u32>(event.key() - Qt::Key_1);
#ifdef __APPLE__
		// The virtual keys kVK_ANSI_1 to 4 follow each other.
		const u32 place = event.nativeVirtualKey();
		constexpr u32 First = 0x12;
#else
		const u32 place = event.nativeScanCode();
#ifdef _WIN32
		constexpr u32 First = 2;
#else
		// The kernel's KEY_1 and the eight that X11 adds to every key.
		constexpr u32 First = 2 + 8;
#endif
#endif
		return place >= First && place < First + Groups ? std::optional<u32>(place - First) : std::nullopt;
	}

	// The game's font has no accents.
	static char PlainLetter(const QString& text)
	{
		if (text.isEmpty())
			return 0;
		if (text[0] == QChar(0x131))
			return 'i';
		const QChar letter = text.normalized(QString::NormalizationForm_KD)[0];
		return letter.unicode() >= 0x20 && letter.unicode() < 0x7F ? letter.toLatin1() : 0;
	}

	bool HostInputRouter::TypeName(const QKeyEvent& event)
	{
		if ((event.modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0)
			return false;
		const char letter = event.key() == Qt::Key_Backspace ? NativeProfileName::Backspace : PlainLetter(event.text());
		if (letter == 0 || !NativeProfileName::Process().Type(letter))
			return false;
		m_consumed_keys.insert(event.key());
		return true;
	}

	bool HostInputRouter::HandleKeyPress(const QKeyEvent& event)
	{
		if (TypeName(event))
			return true;
		if (ControlsPage::Process().Key(static_cast<u32>(event.key()), event.isAutoRepeat()) || SettingsPage::Process().Key(static_cast<u32>(event.key())))
		{
			m_consumed_keys.insert(event.key());
			return true;
		}
		if (static_cast<u32>(event.key()) == KeyBindings::Report && !KeyBindings::Process().ActionOf(KeyBindings::Report).has_value())
		{
			if (!event.isAutoRepeat())
				ProblemReport::Process().Ask();
			m_consumed_keys.insert(event.key());
			return true;
		}
		// From the main menu, a pause and a mission's end too, but no letter: those are the menus' own there.
		if (KeyBindings::Process().ActionOf(static_cast<u32>(event.key())) == GameKey::QuickLoad && event.text().trimmed().isEmpty())
		{
			if (!event.isAutoRepeat())
				QuickSave::Process().Load();
			m_consumed_keys.insert(event.key());
			return true;
		}
		const std::optional<NativeMenuInput::Action> action = HostMenuBindings::ActionForKey(event.key());
		if (m_camera_keys.contains(event.key()))
			return true;
		if (!action.has_value())
			return HandleCommandKey(event);
		if (*action == NativeMenuInput::Action::Cancel && MissionHud::Process().Cancel())
		{
			m_consumed_keys.insert(event.key());
			return true;
		}
		if (*action == NativeMenuInput::Action::Activate && !event.isAutoRepeat() && MissionHud::Process().Confirm())
		{
			m_consumed_keys.insert(event.key());
			return true;
		}
		if (event.isAutoRepeat() &&
			(*action == NativeMenuInput::Action::Activate || *action == NativeMenuInput::Action::Cancel))
			return m_consumed_keys.contains(event.key());
		if (!HostMenuBindings::IsPrompted(event.key()) && NativeMenuInput::Inspect().InterruptsPlay())
		{
			m_consumed_keys.insert(event.key());
			return true;
		}

		const NativeMenuInput::Result result = NativeMenuInput::Apply(*action);
		if (result.Succeeded())
		{
			m_consumed_keys.insert(event.key());
			return true;
		}
		if (result.status == NativeMenuInput::Status::MenuUnavailable)
			return HandleMissionKey(event);

		lucent::warn("avpe-host-input", "native menu key {} refused: {}", event.key(), result.error);
		m_consumed_keys.insert(event.key());
		return true;
	}

	bool HostInputRouter::HandleCommandKey(const QKeyEvent& event)
	{
		const int key = event.key();
		if (event.isAutoRepeat())
			return m_consumed_keys.contains(key);
		if (NativeMenuInput::Inspect().status == NativeMenuInput::Status::MenuUnavailable && HandleMissionKey(event))
			return true;
		// Qt::Key_A..Key_Z are the ASCII capitals.
		if (key < Qt::Key_A || key > Qt::Key_Z)
			return false;
		const std::optional<u32> item =
			NativePromptPlacement::Process().Capture().ItemForLetter(static_cast<char>(key));
		if (!item.has_value())
			return false;
		m_consumed_keys.insert(key);
		const NativeMenuInput::Result result = NativeMenuInput::ActivateItem(*item);
		if (result.Succeeded())
			return true;
		lucent::warn("avpe-host-input", "prompted item {:08x} refused key {}: {}", *item, key, result.error);
		return true;
	}

	bool HostInputRouter::HandleMissionKey(const QKeyEvent& event)
	{
		const int key = event.key();
		if (event.isAutoRepeat())
			return m_consumed_keys.contains(key);
		const bool shift = event.modifiers().testFlag(Qt::ShiftModifier);
		const bool control = event.modifiers().testFlag(Qt::ControlModifier);
		const std::optional<u32> group = GroupKey(event);
		// Before the bar and the camera, which have the plain keys.
		if ((group.has_value() && shift && MissionHud::Process().AddToGroup(*group)) ||
			(key == Qt::Key_A && control && MissionHud::Process().SelectOnScreen()) ||
			(!control && KeyBindings::Process().ActionOf(static_cast<u32>(key)) == GameKey::AllUnits && MissionHud::Process().SelectArmy()) ||
			MissionHud::Process().Key(static_cast<u32>(key), shift))
		{
			m_consumed_keys.insert(key);
			return true;
		}
		if (CameraMoveForKey(key).has_value())
		{
			// The tick of this frame begins it.
			m_camera_keys.insert(key);
			return true;
		}
		NativeUnitCommands& commands = NativeUnitCommands::Process();
		const std::optional<GameKey> action = KeyBindings::Process().ActionOf(static_cast<u32>(key));
		if (action == GameKey::QuickSave || action == GameKey::QuickLoad)
		{
			action == GameKey::QuickSave ? QuickSave::Process().Save() : QuickSave::Process().Load();
			m_consumed_keys.insert(key);
			return true;
		}
		bool accepted = false;
		// As in StarCraft: a number recalls its group, Ctrl+number assigns it, with Shift it adds to it.
		if (group.has_value())
			accepted = control ? commands.AssignGroup(*group) : commands.RecallGroup(*group);
		else if (key == Qt::Key_Escape)
			accepted = commands.Pause();
		else if (action == GameKey::LastBattle)
			accepted = commands.JumpToEvent();
		else if (action == GameKey::Base)
			accepted = commands.JumpToBase();
		else if (action == KeyBindings::For(HudCommand::Special))
			accepted = commands.UseSpecial();
		else
			return false;
		if (!accepted)
			lucent::info("avpe-host-input", "too many commands wait; key {} ignored", key);
		m_consumed_keys.insert(key);
		return true;
	}

	bool HostInputRouter::HandleKeyRelease(const QKeyEvent& event)
	{
		if (event.key() == Qt::Key_Shift && !event.isAutoRepeat())
			MissionHud::Process().EndRoute();
		if (event.isAutoRepeat())
			return m_consumed_keys.contains(event.key()) || m_camera_keys.contains(event.key());
		if (m_camera_keys.erase(event.key()) != 0)
			return true;
		return m_consumed_keys.erase(event.key()) != 0;
	}

	void HostInputRouter::LetGo()
	{
		m_consumed_keys.clear();
		m_camera_keys.clear();
		MissionHud::Process().EndRoute();
	}

	void HostInputRouter::Tick()
	{
		float x = 0.0f;
		float y = 0.0f;
		for (const int key : m_camera_keys)
		{
			const std::optional<CameraVector> camera = CameraMoveForKey(key);
			if (camera.has_value())
			{
				x += camera->x;
				y += camera->y;
			}
		}
		if ((x != 0.0f || y != 0.0f) && NativeMenuInput::Inspect().status != NativeMenuInput::Status::MenuUnavailable)
			x = y = 0.0f;
		NativeCameraInput::Scroll(CameraScroll::Source::Keys, x, y);
	}
} // namespace AVPE
