// The wide picture on the graphics side: what is drawn past the edges of the game's 640 columns. Fork-local.

#include "CVS2/WidePicture.h"

#include <lucent/log.h>

#include <algorithm>
#include <utility>

namespace CVS2
{
	namespace
	{
		WidePicture s_process_wide_picture;
	} // namespace

	GSVector4i WidePicture::Reach(const u64 scissor, const GSVector4i& cut)
	{
		const WideFrame frame = WideFrame::FromMark(scissor);
		if (!frame.IsWide() || cut.x != 0 || cut.z != WideFrame::Columns)
			return cut;
		return GSVector4i(frame.shift - frame.margin, cut.y, WideFrame::Columns + frame.margin + frame.shift, cut.w);
	}

	WidePicture::Frame& WidePicture::Find(const u32 base)
	{
		for (Frame& frame : m_frames)
		{
			if (frame.base == base)
				return frame;
		}
		// The one that was not drawn last has been shown longer.
		Frame& frame = m_drawn == &m_frames[0] ? m_frames[1] : m_frames[0];
		frame = {.base = base, .texture = frame.texture};
		return frame;
	}

	bool WidePicture::Begin(const u32 base, const u64 scissor)
	{
		const WideFrame wide = WideFrame::FromMark(scissor);
		m_drawn = &Find(base);
		if (std::exchange(m_drawn->shown, false))
			m_drawn->used = false;
		if (!m_drawn->used && wide.IsWide())
		{
			m_drawn->used = m_drawn->fresh = true;
			m_drawn->margin = wide.margin;
		}
		return m_drawn->used;
	}

	bool WidePicture::Provide(Frame& frame, const GSVector2i& size)
	{
		if (frame.texture && frame.texture->GetSize() != size)
			g_gs_device->Recycle(std::exchange(frame.texture, nullptr));
		if (!frame.texture)
			frame.texture = g_gs_device->CreateFeedbackTarget(size, GSTexture::Format::Color);
		if (m_depth && m_depth->GetSize() != size)
			g_gs_device->Recycle(std::exchange(m_depth, nullptr));
		if (!m_depth)
			m_depth = g_gs_device->CreateDepthStencil(size);
		return frame.texture && m_depth;
	}

	void WidePicture::Wipe(const Clear& clear)
	{
		if (clear.colour)
			m_drawn->colour = *clear.colour;
		if (!m_drawn->used || m_drawn->fresh)
			return;
		if (clear.colour)
			g_gs_device->ClearRenderTarget(m_drawn->texture, *clear.colour);
		if (clear.depth)
			g_gs_device->ClearDepth(m_depth, *clear.depth);
	}

	void WidePicture::Redirect(GSHWDrawConfig& drawing, const float scale, const u64 scissor, const GSVector4i& cut, const GSVector4& box)
	{
		const GSVector2i narrow = (drawing.rt ? drawing.rt : drawing.ds)->GetSize();
		const GSVector2i size(static_cast<int>(static_cast<float>(WideFrame::Columns + 2 * m_drawn->margin) * scale), narrow.y);
		if (!Provide(*m_drawn, size))
		{
			lucent::error("cvs2", "no memory for the wide picture");
			return;
		}
		if (std::exchange(m_drawn->fresh, false))
		{
			g_gs_device->ClearRenderTarget(m_drawn->texture, m_drawn->colour);
			g_gs_device->ClearDepth(m_depth, 0.0f);
		}
		drawing.rt = drawing.rt ? m_drawn->texture : nullptr;
		drawing.ds = drawing.ds ? m_depth : nullptr;

		const float right = static_cast<float>(m_drawn->margin - WideFrame::FromMark(scissor).shift);
		const GSVector4 moved(right, 0.0f, right, 0.0f);
		const GSVector4i whole = GSVector4i::loadh(size);
		const GSVector4 scales(scale);
		drawing.scissor = GSVector4i((GSVector4(Reach(scissor, cut)) + moved) * scales).rintersect(whole);
		drawing.drawarea = GSVector4i((box + moved) * scales).rintersect(drawing.scissor);

		// The corners go from the game's 4 bits of fraction to -1..1 over the target: from the narrow one's to the wide one's.
		const float narrower = static_cast<float>(narrow.x) / static_cast<float>(size.x);
		drawing.cb_vs.vertex_scale.x *= narrower;
		drawing.cb_vs.vertex_offset.x = drawing.cb_vs.vertex_offset.x * narrower - (narrower + 2.0f * right * scale / static_cast<float>(size.x) - 1.0f);
	}

	GSTexture* WidePicture::Show(const u32 base)
	{
		m_shown_margin = 0;
		for (Frame& frame : m_frames)
		{
			if (frame.base != base || !frame.texture)
				continue;
			frame.shown = true;
			if (!frame.used || frame.fresh)
				return nullptr;
			m_shown_margin = frame.margin;
			return frame.texture;
		}
		return nullptr;
	}

	void WidePicture::Release()
	{
		for (Frame& frame : m_frames)
		{
			if (frame.texture)
				g_gs_device->Recycle(frame.texture);
			frame = {};
		}
		if (m_depth)
			g_gs_device->Recycle(std::exchange(m_depth, nullptr));
		m_drawn = nullptr;
		m_shown_margin = 0;
	}

	WidePicture& WidePicture::Process()
	{
		return s_process_wide_picture;
	}
} // namespace CVS2
