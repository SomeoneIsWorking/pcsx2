// Per-frame placement of AVP:E's drawn PS2 button glyphs. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptGlyphs.h"
#include "AVPE/NativePromptOverlay.h"

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace AVPE
{
	// Collects the screen rect of every glyph mesh the guest draws in a frame and
	// publishes them, placed where VU1 rasterises them, once the frame's draws end.
	// EE thread only, apart from Capture.
	class NativePromptPlacement final
	{
	public:
		// CMeshWorkspace::GetMatrix's return from GetScreenBoundingBox: $s3 is the
		// workspace, workspace+4 the CRender node, workspace+8 the drawn resource,
		// [sp+0x60] minX, minY, maxX, maxY.
		static inline constexpr u32 GetMatrixRectReturnPc = Symbol::CMeshWorkspace_GetMatrix_bounds_ret;
		static inline constexpr u32 RectStackOffset = 0x60;
		static inline constexpr u32 WorkspaceRenderOffset = 0x04;
		static inline constexpr u32 WorkspaceResourceOffset = 0x08;
		// A glyph's CRender node is embedded in its GMenuItem.
		static inline constexpr u32 ItemRenderOffset = 0x70;
		static inline constexpr u32 ItemHotKeyOffset = 0x118;
		static inline constexpr u32 ItemTextOffset = 0x148;
		static inline constexpr size_t MaxLabelLength = 48;
		// EndFrame's VIF1 kick, after it has written every ViewportData slot.
		static inline constexpr u32 FrameKickPc = Symbol::CRendAPI_EndFrame_vif1_kick;

		static inline constexpr u32 CurrentWindowAddress = Symbol::WorkSpace + Symbol::VertexWorkSpace_pCurrentWindow;
		static inline constexpr u32 WindowDataBase = Symbol::WorkSpace + Symbol::VertexWorkSpace_Windows;
		static inline constexpr u32 WindowDataStride = 0x210;
		// World to framebuffer pixels, a row vector's matrix.
		static inline constexpr u32 WindowProjectionOffset = 0x140;
		static inline constexpr u32 WindowCentreXOffset = 0x1D0;
		static inline constexpr u32 WindowCentreYOffset = 0x1D8;
		static inline constexpr u32 WindowCount = 9;
		// ViewportData slot w, uploaded to VU1 as qwords 12+6w..; qword 5 is the GS
		// draw origin _$comp_verts adds after the perspective divide.
		static inline constexpr u32 ViewportDataBase = Symbol::ViewportData;
		static inline constexpr u32 ViewportDataStride = 0x60;
		static inline constexpr u32 SlotDrawOriginOffset = 0x50;
		// Slot 2 carries the packed scissor table, so window 2 has no draw origin.
		static inline constexpr u32 ScissorWindow = 2;
		// CRendAPI::GetResolution's RECT {0, 0, width, height}.
		static inline constexpr u32 ResolutionWidthAddress = Symbol::theResolution_847 + Symbol::Resolution_right;
		static inline constexpr u32 ResolutionHeightAddress = Symbol::theResolution_847 + Symbol::Resolution_bottom;
		// sceGsSetDefDrawEnv centres the framebuffer at 2048 in GS primitive space.
		static inline constexpr float GsPrimitiveCentre = 2048.0f;
		static inline constexpr size_t MaxPrompts = 16;

		using GuestReader = bool (*)(u32 address, void* destination, u32 size);
		using Publisher = std::function<void(PromptFrame)>;

		struct DrawOffset
		{
			float x = 0.0f;
			float y = 0.0f;
		};

		// How far VU1 places a vertex from where TransformPoint does: the slot's draw
		// origin less the window centre and the GS framebuffer origin.
		static DrawOffset ComputeDrawOffset(float origin_x, float origin_y, float centre_x, float centre_y,
			float framebuffer_width, float framebuffer_height);

		// The same from the live state of one window; none when it has no draw origin.
		static std::optional<DrawOffset> ReadDrawOffset(
			u32 window, float framebuffer_width, float framebuffer_height, GuestReader read);

		static std::string ReadLabel(u32 text, GuestReader read);
		// Moves a cap sideways off the label of its own item when that stands beside it.
		static void KeepOffLabel(const NativeDrawnItems::Rect& label, PromptRect* prompt);

		explicit NativePromptPlacement(Publisher publisher);

		void ObserveGetMatrixRect(u32 workspace, u32 sp, GuestReader read);
		void ObserveFrameKick(GuestReader read);
		// Whether a submesh belongs to a glyph, in whose place NativePromptOverlay draws.
		bool Replaces(u32 submesh) const { return m_glyphs.HasPart(submesh); }
		void Reset();
		PromptFrame Capture() const;

		static NativePromptPlacement& Process();
		static bool ShouldInstrumentEePc(u32 pc);

	private:
		struct Pending
		{
			PromptButton button;
			u32 item;
			u32 hotkey;
			u32 action;
			std::string label;
			u32 window;
			s32 xmin;
			s32 ymin;
			s32 xmax;
			s32 ymax;
		};

		Publisher m_publisher;
		NativePromptGlyphs m_glyphs;
		std::vector<Pending> m_pending;
		mutable std::mutex m_last_mutex;
		PromptFrame m_last;
	};
} // namespace AVPE
