// PC-native replacement for AVP:E's PS2 button-prompt glyphs. Fork-local.

#include "AVPE/NativePromptOverlay.h"

#include "AVPE/InputLayout.h"
#include "AVPE/NativeKeyLabels.h"
#include "AVPE/PadButtons.h"

#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <algorithm>
#include <utility>

namespace AVPE
{
	namespace
	{
		NativePromptOverlay s_process_overlay;

		inline constexpr ImU32 KeyCapFill = IM_COL32(28, 30, 34, 255);
		inline constexpr ImU32 KeyCapBorder = IM_COL32(200, 204, 210, 255);
		inline constexpr ImU32 KeyCapText = IM_COL32(240, 242, 245, 255);
		inline constexpr float KeyCapRounding = 0.2f;
		inline constexpr float KeyCapBorderWidth = 0.08f;
		inline constexpr float LabelHeight = 0.55f;
		inline constexpr float BesideLabelHeight = 0.78f;
		inline constexpr float LabelPadding = 0.3f;

		// Of the original glyph, for a cap that stands beside its label.
		inline constexpr float BesideHeight = 0.68f;
		inline constexpr float BesideWidth = 0.84f;

		PadButton ButtonOf(const PromptButton button)
		{
			switch (button)
			{
				case PromptButton::Triangle:
					return PadButton::Triangle;
				case PromptButton::Cross:
					return PadButton::Cross;
				case PromptButton::Circle:
					return PadButton::Circle;
				case PromptButton::Square:
					return PadButton::Square;
				case PromptButton::R1:
					return PadButton::R1;
			}
			return PadButton::Cross;
		}
	} // namespace

	std::optional<u32> PromptFrame::ItemForLetter(const char letter) const
	{
		for (const PromptRect& prompt : prompts)
		{
			if (prompt.key.kind == PromptKey::Kind::Command && prompt.key.letter == letter)
			{
				return prompt.item;
			}
		}
		return std::nullopt;
	}

	std::optional<u32> PromptFrame::ItemForAction(const NativeMenuInput::Action action) const
	{
		using Action = NativeMenuInput::Action;
		if (action != Action::Activate && action != Action::Cancel)
			return std::nullopt;
		const PromptKey::Kind kind = action == Action::Activate ? PromptKey::Kind::Confirm : PromptKey::Kind::Back;
		const auto prompt = std::ranges::find(prompts, kind, [](const PromptRect& drawn) { return drawn.key.kind; });
		return prompt == prompts.end() ? std::nullopt : std::optional(prompt->item);
	}

	std::optional<PromptRect> PromptFrame::PromptAt(const float normalized_x, const float normalized_y) const
	{
		constexpr float Margin = NativePromptOverlay::CoverMargin;
		const float x = normalized_x * framebuffer_width;
		const float y = normalized_y * framebuffer_height;
		for (const PromptRect& prompt : prompts)
		{
			if (x >= prompt.left - Margin && x < prompt.right + Margin && y >= prompt.top - Margin &&
				y < prompt.bottom + Margin)
			{
				return prompt;
			}
		}
		return std::nullopt;
	}

	void NativePromptOverlay::Publish(PromptFrame frame)
	{
		m_frame = std::move(frame);
	}

	DisplayRect NativePromptOverlay::MapToDisplay(
		const PromptRect& prompt, const PromptFrame& frame, const DisplayRect& display)
	{
		const float scale_x = (display.right - display.left) / frame.framebuffer_width;
		const float scale_y = (display.bottom - display.top) / frame.framebuffer_height;
		return {
			display.left + (prompt.left - CoverMargin) * scale_x,
			display.top + (prompt.top - CoverMargin) * scale_y,
			display.left + (prompt.right + CoverMargin) * scale_x,
			display.top + (prompt.bottom + CoverMargin) * scale_y,
		};
	}

	std::string NativePromptOverlay::LabelFor(const PromptRect& prompt)
	{
		switch (prompt.key.kind)
		{
			case PromptKey::Kind::Confirm:
				return NativeKeyLabels::Process().Get(NativeMenuInput::Action::Activate);
			case PromptKey::Kind::Back:
				return NativeKeyLabels::Process().Get(NativeMenuInput::Action::Cancel);
			case PromptKey::Kind::Command:
				return std::string(1, prompt.key.letter);
		}
		return {};
	}

	void NativePromptOverlay::Render(const DisplayRect& display) const
	{
		if (m_frame.prompts.empty() || m_frame.framebuffer_width <= 0.0f || m_frame.framebuffer_height <= 0.0f)
		{
			return;
		}
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		ImFont* const font = ImGuiManager::GetStandardFont();
		const bool controller = InputLayout::Process().IsController();
		const PadFamily family = PadButtons::Family();
		for (const PromptRect& prompt : m_frame.prompts)
		{
			const int first = draw->VtxBuffer.Size;
			DisplayRect cover = MapToDisplay(prompt, m_frame, display);
			if (controller)
			{
				// The original's own size.
				const float margin_x = CoverMargin * (display.right - display.left) / m_frame.framebuffer_width;
				const float margin_y = CoverMargin * (display.bottom - display.top) / m_frame.framebuffer_height;
				cover = {cover.left + margin_x, cover.top + margin_y, cover.right - margin_x, cover.bottom - margin_y};
				PadButtons::Draw(draw, cover, ButtonOf(prompt.button), family);
				prompt.veil.Lay(draw, first);
				continue;
			}
			if (prompt.beside_label)
			{
				const float narrower = (cover.right - cover.left) * (1.0f - BesideWidth) * 0.5f;
				const float lower = (cover.bottom - cover.top) * (1.0f - BesideHeight) * 0.5f;
				cover = {cover.left + narrower, cover.top + lower, cover.right - narrower, cover.bottom - lower};
			}
			const float height = cover.bottom - cover.top;
			const std::string label = LabelFor(prompt);
			const float text_size = height * (prompt.beside_label ? BesideLabelHeight : LabelHeight);
			const float room = cover.right - cover.left - height * LabelPadding;
			float text_width = font->CalcTextSizeA(text_size, FLT_MAX, 0.0f, label.c_str()).x;
			if (prompt.beside_label && room > 0.0f)
				text_width = std::min(text_width, room);
			const float centre_x = (cover.left + cover.right) * 0.5f;
			const float least = prompt.beside_label && prompt.key.kind == PromptKey::Kind::Command ? height : cover.right - cover.left;
			const float width = std::max(least, text_width + height * LabelPadding);
			if (prompt.key.kind == PromptKey::Kind::Confirm)
			{
				m_confirm_cap_width.store(
					width * m_frame.framebuffer_width / (display.right - display.left), std::memory_order_relaxed);
			}
			DrawKeyCap(draw, {centre_x - width * 0.5f, cover.top, centre_x + width * 0.5f, cover.bottom}, label, text_size);
			prompt.veil.Lay(draw, first);
		}
	}

	void NativePromptOverlay::DrawKeyCap(ImDrawList* const draw, const DisplayRect& cap, const std::string_view label, float text_size, const float alpha)
	{
		const auto faded = [alpha](const ImU32 colour) {
			ImVec4 parts = ImGui::ColorConvertU32ToFloat4(colour);
			parts.w *= alpha;
			return ImGui::ColorConvertFloat4ToU32(parts);
		};
		ImFont* const font = ImGuiManager::GetStandardFont();
		const char* const end = label.data() + label.size();
		const float height = cap.bottom - cap.top;
		const float room = cap.right - cap.left - height * LabelPadding;
		ImVec2 text = font->CalcTextSizeA(text_size, FLT_MAX, 0.0f, label.data(), end);
		// A little more than the room is rounding.
		if (text.x > room + 0.5f && room > 0.0f)
		{
			text_size *= room / text.x;
			text = font->CalcTextSizeA(text_size, FLT_MAX, 0.0f, label.data(), end);
		}
		draw->AddRectFilled({cap.left, cap.top}, {cap.right, cap.bottom}, faded(KeyCapFill), height * KeyCapRounding);
		draw->AddRect({cap.left, cap.top}, {cap.right, cap.bottom}, faded(KeyCapBorder), height * KeyCapRounding, height * KeyCapBorderWidth);
		draw->AddText(font, text_size, {(cap.left + cap.right - text.x) * 0.5f, cap.top + (height - text.y) * 0.5f}, faded(KeyCapText), label.data(), end);
	}

	NativePromptOverlay& NativePromptOverlay::Process()
	{
		return s_process_overlay;
	}
} // namespace AVPE
