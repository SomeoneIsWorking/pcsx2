// The port's own drawings: SVG files of the program's resources as textures for ImGui. Fork-local.

#include "AVPE/SvgArt.h"

#include "Config.h"
#include "GS/Renderers/Common/GSDevice.h"

#include "common/FileSystem.h"
#include "common/Path.h"

#include <lucent/log.h>
#include <plutosvg.h>
#include <plutovg.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace AVPE
{
	std::optional<SvgArt::Pixels> SvgArt::Rasterize(const std::string_view svg, const float scale)
	{
		const std::unique_ptr<plutosvg_document_t, decltype(&plutosvg_document_destroy)> document(
			plutosvg_document_load_from_data(svg.data(), static_cast<int>(svg.size()), -1.0f, -1.0f, nullptr, nullptr), &plutosvg_document_destroy);
		if (document == nullptr)
			return std::nullopt;
		const float width = plutosvg_document_get_width(document.get());
		const float height = plutosvg_document_get_height(document.get());
		Pixels pixels{.width = std::max(1, static_cast<int>(std::lround(width * scale))), .height = std::max(1, static_cast<int>(std::lround(height * scale)))};
		pixels.data.resize(static_cast<size_t>(pixels.width) * static_cast<size_t>(pixels.height));
		auto* const bytes = reinterpret_cast<unsigned char*>(pixels.data.data());
		const int pitch = pixels.width * static_cast<int>(sizeof(u32));
		const std::unique_ptr<plutovg_surface_t, decltype(&plutovg_surface_destroy)> surface(
			plutovg_surface_create_for_data(bytes, pixels.width, pixels.height, pitch), &plutovg_surface_destroy);
		if (surface == nullptr)
			return std::nullopt;
		const std::unique_ptr<plutovg_canvas_t, decltype(&plutovg_canvas_destroy)> canvas(plutovg_canvas_create(surface.get()), &plutovg_canvas_destroy);
		if (canvas == nullptr)
			return std::nullopt;
		plutovg_canvas_scale(canvas.get(), static_cast<float>(pixels.width) / width, static_cast<float>(pixels.height) / height);
		if (!plutosvg_document_render(document.get(), nullptr, canvas.get(), nullptr, nullptr, nullptr))
			return std::nullopt;
		plutovg_convert_argb_to_rgba(bytes, bytes, pixels.width, pixels.height, pitch);
		return pixels;
	}

	void SvgArt::Load(const std::string& name, const std::string_view svg, const float scale, Entry* const entry)
	{
		const std::optional<Pixels> pixels = Rasterize(svg, scale);
		if (pixels.has_value())
			entry->texture = g_gs_device->CreateTexture(pixels->width, pixels->height, 1, GSTexture::Format::Color);
		if (entry->texture != nullptr &&
			entry->texture->Update(GSVector4i(0, 0, pixels->width, pixels->height), pixels->data.data(), pixels->width * static_cast<int>(sizeof(u32))))
		{
			entry->picture = {reinterpret_cast<ImTextureID>(entry->texture->GetNativeHandle()), pixels->width, pixels->height};
		}
		else
		{
			lucent::error("avpe-art", "the drawing {} cannot be shown", name);
		}
	}

	const SvgArt::Placed* SvgArt::Make(const std::string& name, const std::function<PanelShape::Drawing()>& draw)
	{
		const int frame = ImGui::GetFrameCount();
		const auto [found, added] = m_made.try_emplace(name);
		Made& made = found->second;
		made.entry.last_frame = frame;
		if (added)
		{
			if (m_made.size() > MaxMade)
			{
				std::erase_if(m_made, [&](const auto& other) {
					if (other.second.entry.last_frame >= frame - 1)
						return false;
					if (other.second.entry.texture != nullptr)
						g_gs_device->Recycle(other.second.entry.texture);
					return true;
				});
			}
			const PanelShape::Drawing drawing = draw();
			Load(name, drawing.svg, 1.0f, &made.entry);
			made.placed = {made.entry.picture, drawing.left, drawing.top};
		}
		return made.placed.picture.texture == ImTextureID_Invalid ? nullptr : &made.placed;
	}

	const SvgArt::Picture* SvgArt::Find(const std::string& name, const float scale)
	{
		const int frame = ImGui::GetFrameCount();
		std::map<float, Entry>& sizes = m_entries[name];
		const auto [found, added] = sizes.try_emplace(scale);
		Entry& entry = found->second;
		entry.last_frame = frame;
		if (added)
		{
			// The window has another size now.
			std::erase_if(sizes, [&](const auto& size) {
				if (size.first == scale || size.second.last_frame >= frame - 1)
					return false;
				if (size.second.texture != nullptr)
					g_gs_device->Recycle(size.second.texture);
				return true;
			});
			const std::optional<std::string> file = FileSystem::ReadFileToString(Path::Combine(EmuFolders::Resources, "avpe/" + name + ".svg").c_str());
			Load(name, file.value_or(std::string()), scale, &entry);
		}
		return entry.picture.texture == ImTextureID_Invalid ? nullptr : &entry.picture;
	}

	void SvgArt::DrawBox(ImDrawList* const draw, const std::string& name, const DisplayRect& place, const float scale, const ImU32 tint)
	{
		const Picture* const picture = Find(name, scale);
		if (picture == nullptr)
			return;
		const float pad = std::round(BoxPad * scale);
		const float corner = std::round(BoxCorner * scale);
		// Where the four lines across one direction lie on the screen and in the picture.
		const auto lines = [&](const float begin, const float end, const int size) {
			const float first = std::round(begin) - pad;
			const float last = std::round(end) + pad;
			const float kept = std::min(corner, std::floor((last - first) * 0.5f));
			const float share = corner / static_cast<float>(size);
			return std::array{std::array{first, 0.0f}, std::array{first + kept, share}, std::array{last - kept, 1.0f - share}, std::array{last, 1.0f}};
		};
		const auto across = lines(place.left, place.right, picture->width);
		const auto down = lines(place.top, place.bottom, picture->height);
		for (size_t row = 0; row + 1 < down.size(); row++)
		{
			for (size_t column = 0; column + 1 < across.size(); column++)
			{
				const ImVec2 from(across[column][0], down[row][0]);
				const ImVec2 to(across[column + 1][0], down[row + 1][0]);
				if (to.x > from.x && to.y > from.y)
					draw->AddImage(picture->texture, from, to, {across[column][1], down[row][1]}, {across[column + 1][1], down[row + 1][1]}, tint);
			}
		}
	}

	void SvgArt::Release()
	{
		for (const auto& [name, sizes] : m_entries)
		{
			for (const auto& [scale, entry] : sizes)
			{
				if (entry.texture != nullptr)
					g_gs_device->Recycle(entry.texture);
			}
		}
		for (const auto& [name, made] : m_made)
		{
			if (made.entry.texture != nullptr)
				g_gs_device->Recycle(made.entry.texture);
		}
		m_entries.clear();
		m_made.clear();
	}

	SvgArt& SvgArt::Process()
	{
		static SvgArt s_process_art;
		return s_process_art;
	}
} // namespace AVPE
