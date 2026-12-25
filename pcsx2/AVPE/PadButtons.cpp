// The buttons of the controller in use, drawn as shapes. Fork-local.

#include "AVPE/PadButtons.h"

#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>

namespace AVPE
{
	namespace
	{
		std::atomic<PadFamily> s_family{PadFamily::Xbox360};

		using Labels = std::array<std::string_view, static_cast<size_t>(PadButton::L2) + 1>;
		constexpr Labels XboxLabels{"X", "B", "Y", "A", "RB", "RT", "LB", "LT"};
		constexpr Labels PlayStationLabels{"", "", "", "", "R1", "R2", "L1", "L2"};
		constexpr Labels NintendoLabels{"Y", "A", "X", "B", "R", "ZR", "L", "ZL"};

		constexpr ImVec4 White{0.95f, 0.96f, 0.97f, 1.0f};
		constexpr ImVec4 Ground{0.10f, 0.11f, 0.13f, 1.0f};
		constexpr ImVec4 Rim{0.55f, 0.58f, 0.62f, 1.0f};
		constexpr ImVec4 Unlit{0.40f, 0.42f, 0.45f, 1.0f};

		// Square, Circle, Triangle, Cross.
		using FaceColours = std::array<ImVec4, 4>;
		constexpr FaceColours XboxColours{{{0.36f, 0.64f, 0.98f, 1.0f}, {0.98f, 0.40f, 0.36f, 1.0f}, {0.98f, 0.80f, 0.24f, 1.0f}, {0.50f, 0.85f, 0.36f, 1.0f}}};
		constexpr FaceColours PlayStationColours{{{0.93f, 0.60f, 0.82f, 1.0f}, {0.98f, 0.46f, 0.44f, 1.0f}, {0.36f, 0.85f, 0.70f, 1.0f}, {0.56f, 0.70f, 0.98f, 1.0f}}};
		constexpr FaceColours NintendoColours{White, White, White, White};

		ImU32 Faded(ImVec4 colour, const float alpha)
		{
			colour.w *= alpha;
			return ImGui::ColorConvertFloat4ToU32(colour);
		}

		bool IsPlayStation(const PadFamily family) { return family == PadFamily::PlayStation3 || family == PadFamily::PlayStation; }

		ImVec4 FaceColour(const PadButton button, const PadFamily family)
		{
			const FaceColours& colours = IsPlayStation(family) ? PlayStationColours : family == PadFamily::Nintendo ? NintendoColours :
			                                                                                                          XboxColours;
			return colours[static_cast<size_t>(button)];
		}

		void DrawLabel(ImDrawList* const draw, const std::string_view label, const ImVec2 centre, float size, const float room, const ImU32 colour)
		{
			ImFont* const font = ImGuiManager::GetStandardFont();
			const char* const end = label.data() + label.size();
			ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, label.data(), end);
			if (extent.x > room)
			{
				size *= room / extent.x;
				extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, label.data(), end);
			}
			draw->AddText(font, size, {centre.x - extent.x * 0.5f, centre.y - extent.y * 0.5f}, colour, label.data(), end);
		}

		void DrawCap(ImDrawList* const draw, const ImVec2 corner, const ImVec2 opposite, const std::string_view label, const float size, const ImU32 ground, const ImU32 rim, const ImU32 colour)
		{
			const float half = (opposite.y - corner.y) * 0.5f;
			const float line = std::max(1.0f, half * 0.14f);
			draw->AddRectFilled(corner, opposite, ground, half * 0.5f);
			draw->AddRect(corner, opposite, rim, half * 0.5f, line);
			DrawLabel(draw, label, {(corner.x + opposite.x) * 0.5f, corner.y + half}, half * size, opposite.x - corner.x - line * 5.0f, colour);
		}

		void DrawShape(ImDrawList* const draw, const PadButton button, const ImVec2 centre, const float radius, const float line, const ImU32 colour)
		{
			switch (button)
			{
				case PadButton::Cross:
				{
					const float arm = radius * 0.72f;
					draw->AddLine({centre.x - arm, centre.y - arm}, {centre.x + arm, centre.y + arm}, colour, line);
					draw->AddLine({centre.x - arm, centre.y + arm}, {centre.x + arm, centre.y - arm}, colour, line);
					break;
				}
				case PadButton::Circle:
					draw->AddCircle(centre, radius * 0.88f, colour, 0, line);
					break;
				case PadButton::Square:
				{
					const float half = radius * 0.74f;
					draw->AddRect({centre.x - half, centre.y - half}, {centre.x + half, centre.y + half}, colour, line * 0.3f, line);
					break;
				}
				default:
				{
					const std::array<ImVec2, 3> corners{ImVec2{centre.x, centre.y - radius * 0.98f}, {centre.x + radius * 0.90f, centre.y + radius * 0.58f}, {centre.x - radius * 0.90f, centre.y + radius * 0.58f}};
					draw->AddPolyline(corners.data(), static_cast<int>(corners.size()), colour, line, ImDrawFlags_Closed);
					break;
				}
			}
		}

		void DrawCross(ImDrawList* const draw, const PadButton lit, const ImVec2 centre, const float radius, const ImU32 light, const ImU32 dark)
		{
			const float reach = radius * 0.72f;
			const float half = radius * 0.24f;
			const auto arm = [&](const PadButton way, const float x, const float y) {
				const ImVec2 near_end{centre.x + x * half, centre.y + y * half};
				const ImVec2 far_end{centre.x + x * reach, centre.y + y * reach};
				const float across = x == 0.0f ? half : 0.0f;
				const float down = x == 0.0f ? 0.0f : half;
				draw->AddRectFilled({std::min(near_end.x, far_end.x) - across, std::min(near_end.y, far_end.y) - down},
					{std::max(near_end.x, far_end.x) + across, std::max(near_end.y, far_end.y) + down}, way == lit ? light : dark, half * 0.35f);
			};
			draw->AddRectFilled({centre.x - half, centre.y - half}, {centre.x + half, centre.y + half}, dark);
			arm(PadButton::Up, 0.0f, -1.0f);
			arm(PadButton::Down, 0.0f, 1.0f);
			arm(PadButton::Left, -1.0f, 0.0f);
			arm(PadButton::Right, 1.0f, 0.0f);
		}
	} // namespace

	PadFamily PadButtons::FamilyOf(const SDL_GamepadType type)
	{
		switch (type)
		{
			case SDL_GAMEPAD_TYPE_XBOXONE:
				return PadFamily::Xbox;
			case SDL_GAMEPAD_TYPE_PS3:
				return PadFamily::PlayStation3;
			case SDL_GAMEPAD_TYPE_PS4:
			case SDL_GAMEPAD_TYPE_PS5:
				return PadFamily::PlayStation;
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
				return PadFamily::Nintendo;
			default:
				return PadFamily::Xbox360;
		}
	}

	void PadButtons::See(const SDL_GamepadType type)
	{
		s_family.store(FamilyOf(type), std::memory_order_relaxed);
	}

	PadFamily PadButtons::Family()
	{
		return s_family.load(std::memory_order_relaxed);
	}

	std::string_view PadButtons::StartName(const PadFamily family)
	{
		switch (family)
		{
			case PadFamily::Xbox:
				return "Menu";
			case PadFamily::PlayStation:
				return "Options";
			case PadFamily::Nintendo:
				return "+";
			default:
				return "START";
		}
	}

	std::string_view PadButtons::Label(const PadButton button, const PadFamily family)
	{
		if (button > PadButton::L2)
			return {};
		const Labels& labels = IsPlayStation(family) ? PlayStationLabels : family == PadFamily::Nintendo ? NintendoLabels :
		                                                                                                   XboxLabels;
		return labels[static_cast<size_t>(button)];
	}

	void PadButtons::Draw(ImDrawList* const draw, const DisplayRect& place, const PadButton button, const PadFamily family, const float alpha)
	{
		const auto colour = [alpha](const ImVec4& value) { return Faded(value, alpha); };
		const float width = place.right - place.left;
		const float height = place.bottom - place.top;
		const ImVec2 centre{(place.left + place.right) * 0.5f, (place.top + place.bottom) * 0.5f};
		const std::string_view label = Label(button, family);
		if (button >= PadButton::R1 && button <= PadButton::L2)
		{
			const float half = std::min(height, width * 0.74f) * 0.5f;
			DrawCap(draw, {place.left, centre.y - half}, {place.right, centre.y + half}, label, 1.5f, colour(Ground), colour(Rim), colour(White));
			return;
		}
		const float radius = std::min(width, height) * 0.5f;
		const float line = std::max(1.0f, radius * 0.10f);
		draw->AddCircleFilled(centre, radius, colour(Ground));
		draw->AddCircle(centre, radius - line * 0.5f, colour(Rim), 0, line);
		if (button >= PadButton::Up)
			DrawCross(draw, button, centre, radius, colour(White), colour(Unlit));
		else if (label.empty())
			DrawShape(draw, button, centre, radius * 0.56f, std::max(1.5f, radius * 0.15f), colour(FaceColour(button, family)));
		else
			DrawLabel(draw, label, centre, radius * 1.45f, radius * 1.6f, colour(FaceColour(button, family)));
	}

	void PadButtons::DrawStick(ImDrawList* const draw, const DisplayRect& place, const bool left, const bool pressed)
	{
		const float radius = std::min(place.right - place.left, place.bottom - place.top) * 0.5f;
		const float line = std::max(1.0f, radius * 0.10f);
		const ImVec2 centre{(place.left + place.right) * 0.5f, (place.top + place.bottom) * 0.5f};
		draw->AddCircleFilled(centre, radius, ImGui::ColorConvertFloat4ToU32(Ground));
		draw->AddCircle(centre, radius - line * 0.5f, ImGui::ColorConvertFloat4ToU32(Rim), 0, line);
		const float top = radius * 0.72f;
		if (pressed)
			draw->AddCircleFilled(centre, top, ImGui::ColorConvertFloat4ToU32(White));
		else
			draw->AddCircle(centre, top, ImGui::ColorConvertFloat4ToU32(White), 0, line);
		DrawLabel(draw, left ? "L" : "R", centre, radius * 1.1f, radius, ImGui::ColorConvertFloat4ToU32(pressed ? Ground : White));
	}

	void PadButtons::DrawStart(ImDrawList* const draw, const DisplayRect& place, const PadFamily family, const float alpha)
	{
		DrawCap(draw, {place.left, place.top}, {place.right, place.bottom}, StartName(family), 1.2f, Faded(Ground, alpha),
			Faded(Rim, alpha), Faded(White, alpha));
	}
} // namespace AVPE
