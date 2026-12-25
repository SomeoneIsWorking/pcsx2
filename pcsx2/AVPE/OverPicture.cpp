// What the port draws over the game's picture, kept with the picture it belongs to. Fork-local.

#include "AVPE/OverPicture.h"

#include "AVPE/MissionPortraits.h"
#include "MTGS.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace AVPE
{
	namespace
	{
		template <typename T>
		bool Read(const OverPicture::Guest& guest, const u32 address, T* const value)
		{
			return guest.read(address, value, sizeof(T));
		}

		OverPicture::Veil VeilOf(const std::array<float, 4>& colour)
		{
			// Neither is more than a full one; a number that is none is none.
			const auto part = [](const float value) { return value > 0.0f ? std::min(value, 1.0f) : 0.0f; };
			return {{part(colour[0]), part(colour[1]), part(colour[2])}, part(colour[3])};
		}
	} // namespace

	OverPicture::Veil OverPicture::Veil::Under(const Veil& other) const
	{
		const float strength_of_both = other.strength + strength * (1.0f - other.strength);
		if (strength_of_both <= 0.0f)
			return {};
		Veil both{.strength = strength_of_both};
		for (size_t part = 0; part < colour.size(); part++)
			both.colour[part] = std::lerp(colour[part], other.colour[part], other.strength / strength_of_both);
		return both;
	}

	ImU32 OverPicture::Veil::Over(const ImU32 packed) const
	{
		ImVec4 parts = ImGui::ColorConvertU32ToFloat4(packed);
		parts.x = std::lerp(parts.x, colour[0], strength);
		parts.y = std::lerp(parts.y, colour[1], strength);
		parts.z = std::lerp(parts.z, colour[2], strength);
		return ImGui::ColorConvertFloat4ToU32(parts);
	}

	bool OverPicture::Frame::IsEmpty() const
	{
		return prompts.prompts.empty() && panels.empty() && text.letters.empty() && text.caps.empty() && !bar && veil.strength == 0.0f;
	}

	OverPicture::OverPicture(Publisher publisher)
		: m_publisher(std::move(publisher))
	{
	}

	OverPicture::Veil OverPicture::ReadVeil(const Guest& guest, const bool whole)
	{
		u32 api = 0;
		u32 layers = 0;
		u32 count = 0;
		std::array<float, 4> fade{};
		if (!Read(guest, Symbol::pRendAPI, &api) || api == 0 || !Read(guest, api + FadeOffset, &fade))
			return {};
		Veil veil;
		// A frame of a single thing has none of the layers' effects.
		if (whole && Read(guest, api + LayerCountOffset, &count) && count > TopLayer && Read(guest, api + MissionPortraits::LayersOffset, &layers))
		{
			const u32 layer = layers + TopLayer * MissionPortraits::LayerStride;
			u32 flags = 0;
			std::array<float, 4> effect{};
			if (Read(guest, layer + MissionPortraits::LayerFlagsOffset, &flags) && (flags & MissionPortraits::LayerEnabled) != 0 && Read(guest, layer + LayerPostEffectOffset, &effect))
				veil = VeilOf(effect);
		}
		return veil.Under(VeilOf(fade));
	}

	void OverPicture::EndFrame(const Guest& guest)
	{
		u32 renderer = 0;
		u32 whole = 1;
		if (Read(guest, Symbol::pThe__9CRenderer, &renderer) && renderer != 0)
			Read(guest, renderer + WholeFrameOffset, &whole);
		m_made.veil = ReadVeil(guest, whole != 0);
		if (whole == 0 && m_before != nullptr)
		{
			// Drawn over what is there, so what this frame has none of stays.
			if (m_made.prompts.prompts.empty())
				m_made.prompts = m_before->prompts;
			if (m_made.panels.empty())
				m_made.panels = m_before->panels;
			if (m_made.text.letters.empty() && m_made.text.caps.empty())
				m_made.text = m_before->text;
			m_made.bar |= m_before->bar;
		}
		m_before = std::exchange(m_last, std::make_shared<const Frame>(std::exchange(m_made, {})));
		const bool blank = m_before == nullptr || m_before->IsEmpty();
		if (!blank || !m_blank)
			m_publisher(blank ? std::make_shared<const Frame>() : m_before);
		m_blank = blank;
	}

	void OverPicture::Clear()
	{
		m_made = {};
		m_last = nullptr;
		m_before = nullptr;
		if (!std::exchange(m_blank, true))
			m_publisher(std::make_shared<const Frame>());
	}

	void OverPicture::Show(const Frame& frame)
	{
		NativePromptOverlay::Process().Publish(frame.prompts);
		MenuPanels::Process().Show(frame.panels);
		SharpText::Process().Show(frame.text);
		m_veil = frame.veil;
		m_bar = frame.bar;
	}

	void OverPicture::Cover(ImDrawList* const draw, const int first_vertex) const
	{
		if (m_veil.strength <= 0.0f)
			return;
		for (int vertex = first_vertex; vertex < draw->VtxBuffer.Size; vertex++)
			draw->VtxBuffer[vertex].col = m_veil.Over(draw->VtxBuffer[vertex].col);
	}

	OverPicture& OverPicture::Process()
	{
		static OverPicture s_process_over_picture([](Shown frame) {
			MTGS::RunOnGSThread([frame = std::move(frame)] { Process().Show(*frame); });
		});
		return s_process_over_picture;
	}
} // namespace AVPE
