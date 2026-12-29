// Runs the game's loads at the PC's speed. Fork-local.

#include "AVPE/LoadPace.h"

#include "AVPE/StartScene.h"
#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <cmath>

namespace AVPE
{
	namespace
	{
		LoadPace s_process_load_pace;
	} // namespace

	void LoadPace::Rest(const u32 patience)
	{
		m_quiet = 0;
		m_patience = patience;
		if (m_enabled.load(std::memory_order_relaxed) && !m_started.exchange(true, std::memory_order_relaxed))
			StartScene::Process().End();
	}

	void LoadPace::Beat()
	{
		Rest(QuietFields);
	}

	void LoadPace::Frame()
	{
		if (!m_level)
			Beat();
	}

	void LoadPace::ObserveEeExecution(const u32 pc)
	{
		if (pc == BriefingWaitPc)
		{
			Rest(QuietFieldsAfterBriefing);
			return;
		}
		if (pc == LevelPc || pc == LevelEndPc)
			m_level = pc == LevelPc;
		if (pc != LevelEndPc)
			Hurry();
	}

	std::optional<bool> LoadPace::Field()
	{
		if (!m_enabled.load(std::memory_order_relaxed))
			return std::nullopt;
		if (m_quiet < m_patience)
			m_quiet++;
		const bool fast = m_quiet >= m_patience;
		if (fast == m_fast)
			return std::nullopt;
		m_fast = fast;
		return fast;
	}

	void LoadPace::RenderSign(const float width, const float height)
	{
		if (StartScene::Process().Render(width, height) || !IsStarting())
			return;
		constexpr const char* Sign = "Loading";
		ImFont* const font = ImGuiManager::GetStandardFont();
		const float size = std::round(height / 30.0f);
		const ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, 0.0f, Sign);
		// In the corner, for the game's title picture comes up under it.
		ImGui::GetBackgroundDrawList()->AddText(font, size, {std::round(width - text.x - size), std::round(height - text.y - size)},
			IM_COL32(200, 205, 210, 255), Sign);
	}

	LoadPace& LoadPace::Process()
	{
		return s_process_load_pace;
	}
} // namespace AVPE
