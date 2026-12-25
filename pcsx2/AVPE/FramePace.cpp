// How many frames a second the game runs. Fork-local.

#include "AVPE/FramePace.h"

#include <algorithm>
#include <array>
#include <utility>

namespace AVPE
{
	namespace
	{
		constexpr float TurnSeconds = 1.0f / 30.0f;
		// Two fields come out a little under or over.
		constexpr float Slack = 1.0f / 240.0f;

		constexpr std::array SmoothProcesses = [] {
			using namespace Symbol;
			std::array processes{
				Process__10CGameTimerFv,
				Process__9CRendererFv,
				Process__12GInputDeviceFv,
				Process__10GAvPCameraFv,
				Process__11GMenuCameraFv,
				Process__11GAvPPointerFv,
				Process__11GMarkSelectFv,
				Process__7GEffectFv,
				Process__10GSpecialFXFv,
				Process__12GEffectBatchFv,
				Process__15GParticleSystemFv,
				Process__15GStaticParticleFv,
				Process__14GParticleDecalFv,
				Process__20GMarkerParticleDecalFv,
				Process__24GMoveMarkerParticleDecalFv,
				Process__14GParticleLightFv,
				Process__15GSplatterSystemFv,
				Process__13GEmitterFieldFv,
				Process__12GObjectFieldFv,
				Process__12GDebrisFieldFv,
				Process__11GDecalFieldFv,
				Process__10GDynaDecalFv,
				Process__12GTrailSystemFv,
				Process__14GTrailInstanceFv,
				Process__11GTrailGlyphFv,
				Process__5GWindFv,
				Process__13GWindAffectorFv,
				Process__11GRainSystemFv,
				Process__12GEnviroSwarmFv,
				Process__4GFogFv,
				Process__14GKeyedMaterialFv,
				Process__11GKeyedFlareFv,
				Process__11GKeyedFaderFv,
				Process__11GSceneFaderFv,
				Process__10GColorizerFv,
				Process__10GFadeLightFv,
				Process__12GStrobeLightFv,
				Process__11GSoftAttachFv,
				Process__20GVisualizationObjectFv,
				Process__13MiniMapMarkerFv,
				Process__11GMotionBlipFv,
				Process__23GBackgroundLayerManagerFv,
				Process__18GOrdering3dDisplayFv,
				Process__21GScrollingTextManagerFv,
				Process__21GScrollingTextDisplayFv,
			};
			std::ranges::sort(processes);
			return processes;
		}();

		FramePace s_process_frame_pace;
	} // namespace

	bool FramePace::IsSmooth(const u32 process)
	{
		return std::ranges::binary_search(SmoothProcesses, process);
	}

	float FramePace::TimeToReach(const float game) const
	{
		// As the game writes them: a little before the field that the frame is shown at.
		constexpr std::array<float, 5> TimeForFields{0.0f, 0.0f, 0.032f, 0.049f, 0.065f};
		const int fields = std::max(m_host.Fields(), FewestFields());
		return fields == 1 ? 0.0f : std::max(game, TimeForFields[fields]);
	}

	void FramePace::Host::EndTurn(const float game_seconds, const int fewest_fields, const Card& card)
	{
		// A stall, such as a save, makes one turn late, a slow PC most of them.
		constexpr int TurnsTogether = 30;
		constexpr double Late = 1.1;
		constexpr int MostFields = 4;
		// Above the first the graphics card is what is slow; a look comes back below the second, or it would go at once.
		constexpr float BusyCard = 0.8f;
		constexpr float IdleCard = 0.6f;

		m_fields = std::max(m_fields, fewest_fields);
		const double seconds = std::exchange(m_turn_seconds, 0.0);
		m_since_change += seconds;
		m_turns++;
		m_late = seconds > game_seconds * Late;
		m_late_turns += m_late ? 1 : 0;
		m_looks_left_out = std::min(m_looks_left_out, card.looks);
		if (m_turns < TurnsTogether)
			return;
		const bool late = m_late_turns > TurnsTogether / 2;
		m_turns = m_late_turns = 0;
		if (late && card.load > BusyCard && m_looks_left_out < card.looks)
		{
			m_looks_left_out++;
			m_since_change = 0.0;
		}
		else if (late && m_fields < MostFields)
		{
			m_fields++;
			m_since_change = 0.0;
		}
		else if (!late && m_fields > fewest_fields && m_since_change >= m_rest)
		{
			m_fields--;
			m_since_change = 0.0;
			m_rest = std::min(m_rest * 4.0, LongestRest);
		}
		else if (!late && m_looks_left_out > 0 && card.load < IdleCard && m_since_change >= m_rest)
		{
			m_looks_left_out--;
			m_since_change = 0.0;
			m_rest = std::min(m_rest * 4.0, LongestRest);
		}
		else if (m_fields == fewest_fields && m_looks_left_out == 0 && m_since_change > LongestRest)
		{
			m_rest = ShortestRest;
		}
	}

	void FramePace::BeginFrame(const Clock& passed, const double host_seconds, const Card& card)
	{
		m_frame = passed;
		m_host.AddFrame(m_ignores_host.load(std::memory_order_relaxed) ? 0.0 : host_seconds);
		if (m_turn)
			m_since_turn = {};
		m_since_turn.play += passed.play;
		m_since_turn.pause += passed.pause;
		// The pause's clock goes on through play too.
		m_turn = !IsSixty() || m_since_turn.pause >= TurnSeconds - Slack;
		if (m_turn)
			m_host.EndTurn(m_since_turn.pause, FewestFields(), card);
	}

	float FramePace::PartOfTurn() const
	{
		return m_turn ? 0.0f : std::min(m_since_turn.pause / TurnSeconds, 1.0f);
	}

	FramePace& FramePace::Process()
	{
		return s_process_frame_pace;
	}
} // namespace AVPE
