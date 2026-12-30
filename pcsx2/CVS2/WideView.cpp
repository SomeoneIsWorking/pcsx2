// The fight in a wide picture, on the game's side: which drawings may use the sides, and where the gauges go. Fork-local.

#include "CVS2/WideView.h"

#include "CVS2/StageSides.h"

#include "Memory.h"
#include "R5900.h"
#include "vtlb.h"

#include "slus_202_46_symbols.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <utility>

namespace CVS2
{
	namespace
	{
		namespace Game = Symbols::slus_202_46;

		// Inside flPS2SendRenderState_SCISSOR, its packet is written and not sent yet.
		constexpr u32 ScissorIsWritten = Game::flPS2SendRenderState_SCISSOR + 0x288;
		// Inside camera_set_on_gauge_grid, all is set.
		constexpr u32 GaugeCameraIsSet = Game::camera_set_on_gauge_grid + 0xd0;

		// Inside camera_set_on_cockpit_grid, all is set.
		constexpr u32 FlatCameraIsSet = Game::camera_set_on_cockpit_grid + 0xd8;

		// Inside draw_work_stack, all is drawn.
		constexpr u32 ShotsAreDrawn = Game::draw_work_stack + 0x168;
		// Where screen_lr_ck returns, with the work still in a0.
		constexpr u32 ShotIsChecked = Game::screen_lr_ck + 0x60;

		constexpr u32 SizeOfNames = 0x1b4;

		struct StepAt
		{
			u32 pc;
			u32 code;
		};
		constexpr std::array<StepAt, 16> Steps{{
			{Game::draw_game, 0x27bdfff0},
			{Game::flFlip, 0x27bdfff0},
			{Game::SerifuDraw, 0x27bdffa0},
			{Game::camera_set_on_stage_grid, 0x27bdff20},
			{Game::camera_set_on_player_grid, 0x27bdff40},
			{Game::camera_set_on_gauge_grid, 0x27bdff60},
			{GaugeCameraIsSet, 0x7bbf0000},
			{Game::draw_wipe, 0x27bdfff0},
			{FlatCameraIsSet, 0x7bbf0000},
			{ScissorIsWritten, 0x0002213c},
			{Game::draw_work_model_sub, 0x27bdff40},
			{Game::FontPut, 0x27bdfe90},
			{Game::flps0D00, 0x27bdffb0},
			{Game::draw_work_stack, 0x27bdffa0},
			{ShotsAreDrawn, 0x24040067},
			{ShotIsChecked, 0x03e00008},
		}};

		// The packet: the register's value, then its number, at most for both of the chip's contexts.
		constexpr u32 ScissorAt = 0x20;
		constexpr u32 ScissorNumber = 0x40;

		// cpExecuteClay leaves out triangles whose corners are all farther out than this; six instructions load the bounds.
		struct Bound
		{
			u32 at;
			u32 code;
			u32 wide_code;
		};
		constexpr std::array<Bound, 6> EffectBounds{{
			{Game::cpExecuteClay + 0x428, 0x3c04c348, 0x3c04c3f0},
			{Game::cpExecuteClay + 0x4fc, 0x3c044452, 0x3c04448c},
			{Game::cpExecuteClay + 0x54c, 0x3c02c348, 0x3c02c3f0},
			{Game::cpExecuteClay + 0x568, 0x3c024452, 0x3c02448c},
			{Game::cpExecuteClay + 0x5bc, 0x3c02c348, 0x3c02c3f0},
			{Game::cpExecuteClay + 0x5d8, 0x3c024452, 0x3c02448c},
		}};

		// In scroll_work, from left to right.
		constexpr u32 CameraPlace = 0x06;
		constexpr u32 CameraShake = 0x52;

		// The gauges' models of a fight, and where in a work the drawing's place and model are.
		constexpr u32 GaugeModels = Game::model_work + 0x40;
		constexpr u32 WorkPlace = 0x30;
		constexpr u32 WorkModels = 0x2c;
		constexpr u32 WorkModel = 0x88;

		struct Models
		{
			u16 first;
			u16 last;
		};
		// Which of them stand on one side by their own corners, and which around the timer. The others' work says where they are.
		constexpr std::array<Models, 14> LeftModels{{{0x00, 0x03}, {0x0a, 0x0d}, {0x32, 0x37}, {0x4a, 0x53}, {0x5e, 0x64}, {0x68, 0x68}, {0x6c, 0x71}, {0x78, 0x7d},
			{0x84, 0x8d}, {0x98, 0xa3}, {0xed, 0xed}, {0xfe, 0x102}, {0x104, 0x106}, {0x10c, 0x10e}}};
		constexpr std::array<Models, 14> RightModels{{{0x04, 0x07}, {0x0e, 0x11}, {0x38, 0x3d}, {0x54, 0x5d}, {0x65, 0x67}, {0x69, 0x6b}, {0x72, 0x77}, {0x7e, 0x83},
			{0x8e, 0x94}, {0x96, 0x97}, {0xa4, 0xaf}, {0xee, 0xee}, {0x107, 0x109}, {0x10f, 0x111}}};
		constexpr std::array<Models, 5> MiddleModels{{{0x08, 0x09}, {0x12, 0x14}, {0x28, 0x31}, {0xc4, 0xc4}, {0x10a, 0x10b}}};

		// -1 for a gauge of the left side, 1 for the right, 0 for what stands in the middle.
		int GaugeSide(const u32 work)
		{
			const u32 model = memRead16(work + WorkModel);
			const auto is_in = [model](const auto& models) {
				return std::any_of(models.begin(), models.end(), [model](const Models& some) { return model >= some.first && model <= some.last; });
			};
			if (memRead32(work + WorkModels) != GaugeModels || is_in(MiddleModels))
				return 0;
			if (is_in(LeftModels))
				return -1;
			if (is_in(RightModels))
				return 1;
			const float place = std::bit_cast<float>(memRead32(work + WorkPlace));
			return place < 0.0f ? -1 : place > 0.0f ? 1 :
			                                          0;
		}

		WideView s_process_wide_view;
	} // namespace

	bool WideView::IsStep(const u32 pc)
	{
		return std::any_of(Steps.begin(), Steps.end(), [pc](const StepAt& step) { return step.pc == pc && memRead32(pc) == step.code; });
	}

	void WideView::Step(const u32 pc)
	{
		switch (pc)
		{
			case Game::draw_game:
				BeginFight();
				break;
			case Game::flFlip:
				m_frame = {};
				m_camera = Camera::Other;
				break;
			case Game::camera_set_on_stage_grid:
			case Game::camera_set_on_player_grid:
				m_camera = Camera::Stage;
				break;
			case Game::camera_set_on_gauge_grid:
			case Game::SerifuDraw:
				m_camera = Camera::Other;
				break;
			case GaugeCameraIsSet:
				KeepGaugeCamera();
				break;
			case Game::draw_wipe:
				m_camera = Camera::Wipe;
				break;
			case FlatCameraIsSet:
				EnlargeWipe();
				break;
			case ScissorIsWritten:
				MarkScissor(cpuRegs.GPR.n.v0.UL[0]);
				break;
			case Game::draw_work_model_sub:
				PlaceGauge(cpuRegs.GPR.n.a0.UL[0]);
				break;
			case Game::FontPut:
				// The fighters' names, and no message.
				if (cpuRegs.GPR.n.ra.UL[0] - Game::draw_playe_name < SizeOfNames)
					PlaceName(cpuRegs.GPR.n.a0.UL[0]);
				break;
			case Game::flps0D00:
				WidenRectangle(cpuRegs.GPR.n.a0.UL[0]);
				break;
			case Game::draw_work_stack:
				if (m_frame.IsWide())
					m_shots.Join(Reach());
				else
					m_shots.Forget();
				break;
			case ShotsAreDrawn:
				m_shots.Part();
				break;
			case ShotIsChecked:
				if (cpuRegs.GPR.n.v0.UL[0] == 0)
					m_shots.Leave(cpuRegs.GPR.n.a0.UL[0]);
				break;
			default:
				break;
		}
	}

	float WideView::Reach() const
	{
		return static_cast<float>(WideFrame::Columns / 2 + m_frame.margin + std::abs(m_frame.shift));
	}

	void WideView::BeginFight()
	{
		const auto camera = [](const u32 at) { return static_cast<float>(static_cast<s16>(memRead16(Game::scroll_work + at))); };
		m_frame = StageSides::Fit(WideFrame::MarginOfWindow(), static_cast<s8>(memRead8(Game::stage_type)), camera(CameraPlace) + camera(CameraShake));
		if (!m_frame.IsWide())
			return;
		for (const Bound& bound : EffectBounds)
		{
			if (memRead32(bound.at) != bound.code)
				continue;
			memWrite32(bound.at, bound.wide_code);
			Cpu->Clear(bound.at, 1);
		}
	}

	void WideView::MarkScissor(const u32 packet) const
	{
		if (!m_frame.IsWide())
			return;
		const u64 mark = WideFrame{.margin = m_frame.margin, .shift = m_camera == Camera::Stage ? m_frame.shift : 0}.ToMark();
		for (u32 at = packet + ScissorAt; memRead64(at + 8) - ScissorNumber < 2 && at < packet + ScissorAt + 0x20; at += 0x10)
			memWrite64(at, memRead64(at) | mark);
	}

	void WideView::KeepGaugeCamera()
	{
		if (!m_frame.IsWide())
			return;
		m_camera = Camera::Gauges;
		vtlb_memSafeReadBytes(Game::flPS2VIEWPROJ, m_to_screen.data(), sizeof(m_to_screen));
		vtlb_memSafeReadBytes(Game::flACRVIEWPROJ, m_to_flat_screen.data(), sizeof(m_to_flat_screen));
	}

	void WideView::EnlargeWipe()
	{
		if (std::exchange(m_camera, Camera::Other) != Camera::Wipe || !m_frame.IsWide())
			return;
		// Its first two rows are the way across and down, from the middle of the picture.
		const float by = 2.0f * Reach() / static_cast<float>(WideFrame::Columns);
		for (const u32 address : {Game::flPS2VIEWPROJ, Game::flACRVIEWPROJ})
		{
			Matrix matrix;
			vtlb_memSafeReadBytes(address, matrix.data(), sizeof(matrix));
			for (float& across : matrix[0])
				across *= by;
			for (float& down : matrix[1])
				down *= by;
			vtlb_memSafeWriteBytes(address, matrix.data(), sizeof(matrix));
		}
	}

	void WideView::PlaceGauge(const u32 work) const
	{
		if (m_camera != Camera::Gauges)
			return;
		const float aside = static_cast<float>(GaugeSide(work) * m_frame.margin);
		const auto put = [aside](const u32 address, Matrix matrix) {
			for (std::array<float, 4>& row : matrix)
				row[0] += aside * row[3];
			vtlb_memSafeWriteBytes(address, matrix.data(), sizeof(matrix));
		};
		put(Game::flPS2VIEWPROJ, m_to_screen);
		put(Game::flACRVIEWPROJ, m_to_flat_screen);
	}

	void WideView::PlaceName(const u32 text) const
	{
		if (m_camera != Camera::Gauges)
			return;
		const s16 left = static_cast<s16>(memRead16(text));
		memWrite16(text, static_cast<u16>(left + (left < WideFrame::Columns / 2 ? -m_frame.margin : m_frame.margin)));
	}

	void WideView::WidenRectangle(const u32 corners) const
	{
		constexpr u32 RightAt = 0x10;
		const float left = std::bit_cast<float>(memRead32(corners));
		const float right = std::bit_cast<float>(memRead32(corners + RightAt));
		if (!m_frame.IsWide() || left > 0.0f || right < static_cast<float>(WideFrame::Columns))
			return;
		// Whatever the shift.
		constexpr float Beyond = 2.0f * WideFrame::MostMargin;
		memWrite32(corners, std::bit_cast<u32>(-Beyond));
		memWrite32(corners + RightAt, std::bit_cast<u32>(WideFrame::Columns + Beyond));
	}

	WideView& WideView::Process()
	{
		return s_process_wide_view;
	}
} // namespace CVS2
