// The setup screen's last picture, kept in the game's window until the game shows something. Fork-local.

#include "AVPE/StartScene.h"

#include "GS/Renderers/Common/GSDevice.h"
#include "MTGS.h"

#include "imgui.h"

#include <lucent/log.h>

#include <algorithm>
#include <utility>

namespace AVPE
{
	StartScene::Part StartScene::Filling(const u32 picture_width, const u32 picture_height, const float width, const float height)
	{
		const float across = width / static_cast<float>(picture_width);
		const float down = height / static_cast<float>(picture_height);
		const float scale = std::max(across, down);
		const float left = (1.0f - across / scale) * 0.5f;
		const float top = (1.0f - down / scale) * 0.5f;
		return {left, top, 1.0f - left, 1.0f - top};
	}

	void StartScene::Show(std::shared_ptr<const Picture> picture)
	{
		m_picture = std::move(picture);
		m_ended.reset();
		m_presented.store(false, std::memory_order_relaxed);
		m_shown.store(m_picture != nullptr && !m_picture->IsEmpty(), std::memory_order_release);
	}

	void StartScene::End()
	{
		if (!m_shown.exchange(false, std::memory_order_acquire))
			return;
		MTGS::RunOnGSThread([this] { m_ended = Clock::now(); });
	}

	bool StartScene::Render(const float width, const float height)
	{
		m_presented.store(true, std::memory_order_relaxed);
		if (m_picture == nullptr || m_picture->IsEmpty())
			return false;
		const float gone = m_ended ? std::chrono::duration<float>(Clock::now() - *m_ended) / std::chrono::duration<float>(Fade) : 0.0f;
		if (gone >= 1.0f)
		{
			Release();
			m_picture.reset();
			return false;
		}
		if (m_texture == nullptr)
		{
			const int across = static_cast<int>(m_picture->width);
			const int down = static_cast<int>(m_picture->height);
			m_texture = g_gs_device->CreateTexture(across, down, 1, GSTexture::Format::Color);
			if (m_texture == nullptr || !m_texture->Update(GSVector4i(0, 0, across, down), m_picture->pixels.data(), across * static_cast<int>(sizeof(u32))))
			{
				lucent::error("avpe-start", "the start's picture cannot be shown");
				Release();
				m_picture.reset();
				return false;
			}
		}
		const Part part = Filling(m_picture->width, m_picture->height, width, height);
		ImGui::GetBackgroundDrawList()->AddImage(reinterpret_cast<ImTextureID>(m_texture->GetNativeHandle()), {0.0f, 0.0f}, {width, height},
			{part.left, part.top}, {part.right, part.bottom}, IM_COL32(255, 255, 255, static_cast<int>(255.0f * (1.0f - gone))));
		return true;
	}

	void StartScene::Release()
	{
		if (m_texture != nullptr)
			g_gs_device->Recycle(std::exchange(m_texture, nullptr));
	}

	StartScene& StartScene::Process()
	{
		static StartScene s_process_start_scene;
		return s_process_start_scene;
	}
} // namespace AVPE
