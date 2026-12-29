// What the port draws over the game's picture, kept with the picture it belongs to. Fork-local.

#include "AVPE/OverPicture.h"

#include "AVPE/ControlsPage.h"
#include "AVPE/GameCursor.h"
#include "AVPE/MissionHud.h"
#include "AVPE/MissionPortraits.h"
#include "AVPE/PadControlsPage.h"
#include "AVPE/PresentedDisplay.h"
#include "AVPE/SettingsPage.h"
#include "MTGS.h"

#include <algorithm>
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

		// Red, green, blue and strength.
		Veil ReadVeil(const OverPicture::Guest& guest, const u32 address)
		{
			std::array<float, 4> colour{};
			if (!Read(guest, address, &colour))
				return {};
			// Nothing is more than full; a number that is none is none.
			const auto part = [](const float value) { return value > 0.0f ? std::min(value, 1.0f) : 0.0f; };
			return {{part(colour[0]), part(colour[1]), part(colour[2])}, part(colour[3])};
		}

		template <typename Visit>
		void ForAll(OverPicture::Frame& frame, const Visit& visit)
		{
			std::ranges::for_each(frame.prompts.prompts, visit);
			std::ranges::for_each(frame.panels, visit);
			std::ranges::for_each(frame.text.letters, visit);
			std::ranges::for_each(frame.text.caps, visit);
			std::ranges::for_each(frame.marks, visit);
		}
	} // namespace

	bool OverPicture::Frame::IsEmpty() const
	{
		return prompts.prompts.empty() && panels.empty() && text.letters.empty() && text.caps.empty() && marks.empty() && !bar && own.strength == 0.0f;
	}

	OverPicture::OverPicture(Publisher publisher)
		: m_publisher(std::move(publisher))
	{
	}

	void OverPicture::Lay(const Veil& veil)
	{
		m_held = m_held.Under(veil);
		for (Veil& layer : m_layers)
			layer = layer.Under(veil);
	}

	void OverPicture::BeginLayer(const u32 layer, const Guest& guest)
	{
		u32 api = 0;
		u32 count = 0;
		u32 layers = 0;
		if (layer >= m_layers.size() || !Read(guest, Symbol::pRendAPI, &api) || api == 0 || !Read(guest, api + LayerCountOffset, &count) ||
			layer >= count || !Read(guest, api + MissionPortraits::LayersOffset, &layers))
		{
			return;
		}
		const u32 address = layers + layer * MissionPortraits::LayerStride;
		// Left, right, top and bottom.
		std::array<float, 4> place{};
		if (!Read(guest, address + MissionPortraits::LayerPlaceOffset, &place))
			return;
		m_layers[layer] = {};
		// One that has only a part of the picture, as a model in a menu, colours no other.
		if (place[0] > 0.0f || place[1] < 1.0f || place[2] > 0.0f || place[3] < 1.0f)
		{
			m_layers[layer] = ReadVeil(guest, address + LayerPostEffectOffset);
			return;
		}
		Lay(ReadVeil(guest, address + LayerPreEffectOffset));
		m_layers[layer] = {};
		Lay(ReadVeil(guest, address + LayerPostEffectOffset));
	}

	void OverPicture::EndFrame(const bool bar, const Guest& guest)
	{
		u32 api = 0;
		if (Read(guest, Symbol::pRendAPI, &api) && api != 0)
			Lay(ReadVeil(guest, api + FadeOffset));
		ForAll(m_made, [this](auto& drawn) {
			if (drawn.layer < m_layers.size())
				drawn.veil = m_layers[drawn.layer];
		});
		m_made.own = m_layers[TopLayer];
		if (NativeWideView::IsWholeFrame(guest))
		{
			m_made.bar = bar;
		}
		else if (m_before != nullptr && m_held.strength < 1.0f)
		{
			// Drawn over what is there, so what this frame has none of stays.
			Frame held = *m_before;
			ForAll(held, [this](auto& drawn) { drawn.veil = drawn.veil.Under(m_held); });
			if (m_made.prompts.prompts.empty())
				m_made.prompts = std::move(held.prompts);
			if (m_made.panels.empty())
				m_made.panels = std::move(held.panels);
			if (m_made.text.letters.empty() && m_made.text.caps.empty())
				m_made.text = std::move(held.text);
			if (m_made.marks.empty())
				m_made.marks = std::move(held.marks);
			m_made.bar = held.bar;
			m_made.own = held.own.Under(m_held);
		}
		else
		{
			// Covered: what is ours and not the game's gives way to what stands there now.
			m_made.own = m_held;
		}
		m_layers = {};
		m_held = {};
		m_before = std::exchange(m_last, std::make_shared<const Frame>(std::exchange(m_made, {})));
		const bool blank = m_before == nullptr || m_before->IsEmpty();
		if (!blank || !m_blank)
			m_publisher(blank ? std::make_shared<const Frame>() : m_before);
		m_blank = blank;
	}

	void OverPicture::Clear()
	{
		m_made = {};
		m_layers = {};
		m_held = {};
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
		m_marks = frame.marks;
		m_bar = frame.bar;
		m_own = frame.own;
	}

	void OverPicture::Render(const DisplayRect& display) const
	{
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		MenuPanels::Process().Render(display);
		SharpText::Process().Render(display);
		NativePromptOverlay::Process().Render(PresentedDisplay::Flat(display));
		TutorialsDone::Draw(m_marks, PresentedDisplay::Flat(display));
		if (!m_bar || m_own.strength >= 1.0f)
			GameCursor::Process().Show(std::nullopt, {});
		if (m_own.strength < 1.0f)
		{
			const int first = draw->VtxBuffer.Size;
			if (m_bar)
				MissionHud::Process().Render(display);
			ControlsPage::Process().Render(display);
			PadControlsPage::Process().Render(display);
			SettingsPage::Process().Render(display);
			m_own.Lay(draw, first);
		}
	}

	OverPicture& OverPicture::Process()
	{
		static OverPicture s_process_over_picture([](Shown frame) {
			MTGS::RunOnGSThread([frame = std::move(frame)] { Process().Show(*frame); });
		});
		return s_process_over_picture;
	}
} // namespace AVPE
