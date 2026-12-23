// Fills a wide window with AVP:E's picture. Fork-local; not for upstream PCSX2.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativePromptPlacement.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <atomic>
#include <functional>

namespace AVPE
{
	// The guest's 4:3 frame is stretched over the whole window. So that nothing looks stretched, the
	// camera sees more of the world at both sides, and everything flat (menus, letters, the minimap)
	// is drawn narrower, around the middle: "flat" pixels are where the guest believes it draws,
	// "frame" pixels where it does.
	class NativeWideView final
	{
	public:
		static inline constexpr float GuestShape = 4.0f / 3.0f;
		static inline constexpr float FrameWidth = 640.0f;
		static inline constexpr float FrameHeight = 448.0f;
		// What comes this near to both sides covers the whole picture.
		static inline constexpr float BackdropMargin = 8.0f;

		// EndFrame, before it sends the window slots to VU1.
		static inline constexpr u32 FramePc = Symbol::CRendAPI_EndFrame_vif1_kick;
		// ProcessSprites, one packet of letters or billboards complete: $s2 the packet, $s4 its end.
		static inline constexpr u32 SpritePacketPc = Symbol::ProcessSprites__FUiP11SpriteBatchP13SpriteElementR7CVectorP8MaterialUiUi + 0x5A4;
		// SFXEndPrim, after SFXBuildState.
		static inline constexpr u32 ShapePc = Symbol::SFXEndPrim__Fv + 0x3C;

		struct Guest
		{
			std::function<bool(u32, void*, u32)> read;
			std::function<bool(u32, const void*, u32)> write;

			static Guest Live();
		};

		// As the guest keeps it, in pixels.
		struct Viewport
		{
			float centre_x;
			float half_width;
			float centre_y;
			float half_height;

			bool FullWidth() const { return half_width * 2.0f >= FrameWidth - BackdropMargin; }
		};

		// GS thread: the shape the picture gets in a window of this one, and what the guest draws for from now on.
		float Present(float window_shape);
		// Any thread. Films are drawn for 4:3 and stay so.
		void SetFilm(bool playing) { m_film.store(playing, std::memory_order_relaxed); }

		// EE thread.
		void EndFrame(const Guest& guest);
		// The node drawn next.
		void BeginNode(u32 node, const Guest& guest);
		void NarrowSprites(u32 packet, u32 end, const Guest& guest) const;
		void NarrowShape(u32 stack, const Guest& guest) const;

		// 1 in a 4:3 window, less in a wider one.
		float Narrowing() const { return m_narrowing.load(std::memory_order_relaxed); }
		static float ToFrame(const float flat_x, const float narrowing) { return Middle + (flat_x - Middle) * narrowing; }
		static float ToFlat(const float frame_x, const float narrowing) { return Middle + (frame_x - Middle) / narrowing; }

		static bool ShouldInstrumentEePc(const u32 pc) { return pc == FramePc || pc == SpritePacketPc || pc == ShapePc; }
		static NativeWideView& Process();

	private:
		static inline constexpr float Middle = FrameWidth * 0.5f;

		bool IsPanel(const Viewport& viewport, const Guest& guest);

		std::atomic<float> m_shape{GuestShape};
		std::atomic<bool> m_film{false};
		// The guest's cursor is a flat sprite at a place in the world's picture.
		bool m_cursor = false;
		// Window 6 as it was when it last filled the picture.
		std::array<u8, NativePromptPlacement::WindowDataStride> m_ahead{};
		bool m_ahead_known = false;
		// Changes between two frames only.
		std::atomic<float> m_narrowing{1.0f};
	};
} // namespace AVPE
