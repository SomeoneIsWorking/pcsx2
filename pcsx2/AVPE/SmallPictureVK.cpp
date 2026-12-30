// The window's picture made small for ClipRecorder, by the graphics card with Vulkan. Fork-local.

#include "AVPE/SmallPictureVK.h"

#include "AVPE/ClipRecorder.h"
#include "GS/Renderers/Vulkan/GSDeviceVK.h"

#include <algorithm>

namespace AVPE
{
	SmallPictureVK::SmallPictureVK() = default;
	SmallPictureVK::~SmallPictureVK() = default;

	void SmallPictureVK::Destroy()
	{
		m_twice.reset();
		m_small.reset();
		m_copy.reset();
		m_shown_at.reset();
	}

	void SmallPictureVK::Take(GSTextureVK& shown)
	{
		GSDeviceVK* const device = GSDeviceVK::GetInstance();
		ClipRecorder& clip = ClipRecorder::Process();
		if (m_shown_at.has_value() && device->GetCompletedFenceCounter() >= m_made_with)
		{
			const GSVector4i whole(0, 0, m_small->GetWidth(), m_small->GetHeight());
			m_copy->Flush();
			if (m_copy->Map(whole))
				clip.GivePicture(m_copy->GetMapPointer(), m_copy->GetMapPitch(), whole.z, whole.w, *m_shown_at);
			m_shown_at.reset();
		}

		const double now = ClipRecorder::Now();
		if (m_shown_at.has_value() || !clip.IsPictureDue(now))
			return;
		constexpr int Height = ClipRecorder::Height;
		// Even, as players of such files want it.
		const int width = std::max(shown.GetWidth() * Height / std::max(shown.GetHeight(), 1) / 2 * 2, 2);
		if (m_small == nullptr || m_small->GetWidth() != width)
		{
			constexpr auto Format = GSTexture::Format::Color;
			m_twice = GSTextureVK::Create(GSTexture::Usage::Texture, Format, width * 2, Height * 2, 1);
			m_small = GSTextureVK::Create(GSTexture::Usage::Texture, Format, width, Height, 1);
			m_copy = GSDownloadTextureVK::Create(width, Height, Format);
			if (m_twice == nullptr || m_small == nullptr || m_copy == nullptr)
			{
				Destroy();
				return;
			}
		}
		const GSVector4i twice(0, 0, width * 2, Height * 2);
		const GSVector4i small(0, 0, width, Height);
		device->BlitRect(&shown, GSVector4i(0, 0, shown.GetWidth(), shown.GetHeight()), 0, m_twice.get(), twice, 0, Biln);
		device->BlitRect(m_twice.get(), twice, 0, m_small.get(), small, 0, Biln);
		m_copy->CopyFromTexture(small, m_small.get(), small, 0, true);
		m_shown_at = now;
		m_made_with = device->GetCurrentFenceCounter();
	}
} // namespace AVPE
