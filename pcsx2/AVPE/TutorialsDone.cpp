// Which tutorials a player has finished, kept in the profile and marked in the menu. Fork-local.

#include "AVPE/TutorialsDone.h"

#include "AVPE/MissionHudModel.h"
#include "AVPE/QuickSave.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <optional>
#include <string>

namespace AVPE::TutorialsDone
{
	namespace
	{
		constexpr u32 ItemArgumentOffset = 0x114;
		constexpr u32 LongestName = 32;

		// "T03/background.tbd", in any case and with either stroke: from 0.
		std::optional<u32> NumberOf(const std::string& level)
		{
			if (level.size() < 4 || std::toupper(static_cast<u8>(level[0])) != 'T' || level[1] != '0' || level[2] < '1' || level[2] >= static_cast<char>('1' + Count) ||
				(level[3] != '/' && level[3] != '\\'))
			{
				return std::nullopt;
			}
			return static_cast<u32>(level[2] - '1');
		}

		std::optional<u32> CompletedWord(const NativeInputCallbacks::Access& read)
		{
			// It has no table of functions, so it is not an object to is_object.
			u32 profile = 0;
			return read.word(ProfileInstance, &profile) && read.is_address(profile) ? std::optional(profile + CompletedOffset) : std::nullopt;
		}
	} // namespace

	void NoteEnd(const NativeProfileName::Guest& guest)
	{
		u32 won = 0;
		u32 done = 0;
		if (!guest.read.word(QuickSave::MissionWonAddress, &won) || (won & 0xFF) == 0)
			return;
		const std::optional<u32> number = NumberOf(MissionHudModel::ReadText(guest.read, LevelName, LongestName));
		const std::optional<u32> word = CompletedWord(guest.read);
		if (number.has_value() && word.has_value() && guest.read.word(*word, &done) && (done >> (FirstBit + *number) & 1) == 0)
			guest.write(*word, done | 1u << (FirstBit + *number));
	}

	std::vector<Mark> Find(const NativeInputCallbacks::Access& read, const std::span<const NativeDrawnItems::Part> drawn, const float width, const float height)
	{
		std::vector<Mark> marks;
		u32 done = 0;
		const std::optional<u32> word = CompletedWord(read);
		if (!word.has_value() || !read.word(*word, &done) || (done >> FirstBit) == 0 || width <= 0.0f || height <= 0.0f)
			return marks;
		u32 shown = 0;
		for (const NativeDrawnItems::Part& part : drawn)
		{
			u32 name = 0;
			const u32 item = part.node - NativeDrawnItems::PictureNodeOffset;
			if (!read.word(item + ItemArgumentOffset, &name) || !read.is_address(name & ~3u))
				continue;
			const std::optional<u32> number = NumberOf(MissionHudModel::ReadText(read, name, LongestName));
			if (!number.has_value())
				continue;
			shown |= 1u << *number;
			if ((done >> (FirstBit + *number) & 1) != 0)
				marks.push_back({{part.rect.left / width, part.rect.top / height, part.rect.right / width, part.rect.bottom / height}, part.window});
		}
		// The screen after a mission has the one that was played and the next, at Replay and Next Level.
		if (std::popcount(shown) < 3)
			marks.clear();
		return marks;
	}

	void Draw(const std::span<const Mark> marks, const DisplayRect& display)
	{
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		for (const Mark& mark : marks)
		{
			const int first = draw->VtxBuffer.Size;
			const float top = std::lerp(display.top, display.bottom, mark.item.top);
			const float tall = std::lerp(display.top, display.bottom, mark.item.bottom) - top;
			const float right = std::lerp(display.left, display.right, mark.item.right);
			// At the right end of the button, a third of its height.
			const float size = tall / 3.0f;
			const auto at = [&](const float x, const float y) { return ImVec2(right - tall + x * size, top + tall * 0.5f + y * size); };
			const std::array<ImVec2, 3> tick{at(-0.6f, 0.0f), at(-0.15f, 0.45f), at(0.7f, -0.5f)};
			draw->AddPolyline(tick.data(), static_cast<int>(tick.size()), IM_COL32(0, 0, 0, 160), size * 0.42f);
			draw->AddPolyline(tick.data(), static_cast<int>(tick.size()), IM_COL32(150, 235, 130, 255), size * 0.24f);
			mark.veil.Lay(draw, first);
		}
	}
} // namespace AVPE::TutorialsDone
