// Pictures of unit models for the PC mission HUD, taken from the game's own 3D display. Fork-local.

#include "AVPE/MissionPortraits.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeWideView.h"
#include "GS/Renderers/Common/GSDevice.h"
#include "vtlb.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <utility>

namespace AVPE
{
	namespace
	{
		using Placement = NativePromptPlacement;

		// The room behind the bar, in lines of the picture; as wide as it is high.
		constexpr float RoomTop = 346.0f;
		constexpr float RoomLines = 96.0f;
		constexpr float RoomWidth = RoomLines / NativeWideView::FrameHeight * NativeWideView::FrameWidth * 3.0f / 4.0f;
		// A layer's place is a share of these lines, and everything is drawn this much above it.
		constexpr float LayerLines = 480.0f;
		constexpr float LayerDrop = 8.0f;
		// The display's own units, of which its camera takes only the shape and this mark is ours.
		constexpr float ViewBoxLeft = 101.0f;
		constexpr float ViewBoxSize = 100.0f;
		constexpr float CameraDistance = 5.0f;
		// Half the camera's angle is 0.18969.
		constexpr float SeenPerDistance = 2.0f * 0.19200f;
		constexpr float Facing = 0.35f;
		constexpr float SeenOfHeight = 0.5f;
		// How far the camera follows a moving head in a frame.
		constexpr float Following = 0.2f;
		// Until the model has gone through the renderer.
		constexpr u32 FramesToPose = 5;
		constexpr u32 FramesToAnswer = 90;
		constexpr u32 TicksToRun = 30;
		// Light from everywhere, for models that are made for the dark.
		constexpr float Glow = 0.2f;
		// A submesh's material, by its number in the upper half of the first word.
		constexpr u32 SubMeshMaterial = 0x04;
		constexpr u32 MaterialTable = 0x04;
		constexpr u32 MaterialSize = 0x5C;
		constexpr u32 MaterialEmissive = 0x18;
		constexpr int LargestPicture = 180;
		constexpr u32 Opaque = 0xFF000000;

		template <typename T>
		bool Read(const MissionPortraits::Guest& guest, const u32 address, T* const value)
		{
			return guest.read(address, value, sizeof(T));
		}

		template <typename T>
		void Write(const MissionPortraits::Guest& guest, const u32 address, const T& value)
		{
			T old{};
			if (guest.read(address, &old, sizeof(T)) && std::memcmp(&old, &value, sizeof(T)) != 0)
				guest.write(address, &value, sizeof(T));
		}

		u32 LayerAddress(const MissionPortraits::Guest& guest)
		{
			u32 api = 0;
			u32 layers = 0;
			if (!Read(guest, Symbol::pRendAPI, &api) || api == 0 || !Read(guest, api + MissionPortraits::LayersOffset, &layers) || layers == 0)
				return 0;
			return layers + MissionPortraits::Layer * MissionPortraits::LayerStride;
		}

		bool IsOurs(const MissionPortraits::Guest& guest, const u32 display)
		{
			u32 vtable = 0;
			float left = 0.0f;
			return display != 0 && Read(guest, display, &vtable) && vtable == Symbol::__vt__18GOrdering3dDisplay &&
			       Read(guest, display + MissionPortraits::ViewBoxLeftOffset, &left) && left == ViewBoxLeft;
		}

		// Between two frames, when no guest code is halfway through its lists or its heap.
		void WhileWaitingForTheScreen(EECallShuttle::Request* const request)
		{
			request->caller_begin = Symbol::VSync;
			request->caller_end = Symbol::VSync2 + Symbol::VSync2_size;
		}
	} // namespace

	MissionPortraits::Guest MissionPortraits::Guest::Live()
	{
		return {
			.read = GuestObjects::ReadBytes,
			.write = [](const u32 address, const void* const source, const u32 size) { return vtlb_memSafeWriteBytes(address, source, size); },
		};
	}

	MissionPortraits::Vector MissionPortraits::StandingPlace(const Vector& head, const float seen)
	{
		// The head is above the middle.
		constexpr float HeadShare = 0.2f;
		return {-head[0], seen / SeenPerDistance - CameraDistance - head[1], seen * HeadShare - head[2]};
	}

	MissionPortraits::Vector MissionPortraits::StandingPlace(const Vector& box_min, const Vector& box_max)
	{
		constexpr float Margin = 1.05f;
		const float across = std::max(box_max[0] - box_min[0], box_max[1] - box_min[1]);
		const float seen = std::max(across, box_max[2] - box_min[2]) * Margin;
		return {-(box_min[0] + box_max[0]) * 0.5f, seen / SeenPerDistance + across * 0.25f - CameraDistance, -(box_min[2] + box_max[2]) * 0.5f};
	}

	std::optional<MissionPortraits::Reach> MissionPortraits::ReadReach(const Guest& guest, const u32 instance)
	{
		constexpr u32 MostBones = 128;
		constexpr u32 MostPoints = 32;
		struct Point
		{
			Vector place;
			u32 name;
		};
		u32 head = 0;
		Read(guest, HeadPointName, &head);
		std::optional<Reach> reach;
		std::vector<u32> pending{instance + InstanceBonesOffset};
		for (u32 seen = 0; !pending.empty() && seen < MostBones; seen++)
		{
			const u32 bone = pending.back();
			pending.pop_back();
			u32 count = 0;
			u32 points = 0;
			u32 children = 0;
			std::array<float, 16> matrix{};
			if (!Read(guest, bone + BoneCountOffset, &count) || !Read(guest, bone + BonePointsOffset, &points) ||
				!Read(guest, bone + BoneChildrenOffset, &children) || !Read(guest, bone + BoneMatrixOffset, &matrix))
			{
				continue;
			}
			for (u32 index = 0; index < count && index < MostPoints; index++)
			{
				Point point{};
				if (Read(guest, points + index * sizeof(Point), &point))
				{
					Vector place{};
					for (u32 axis = 0; axis < place.size(); axis++)
					{
						place[axis] = point.place[0] * matrix[axis] + point.place[1] * matrix[4 + axis] +
						              point.place[2] * matrix[8 + axis] + matrix[12 + axis];
					}
					if (!reach.has_value())
						reach = Reach{.min = place, .max = place};
					for (u32 axis = 0; axis < place.size(); axis++)
					{
						reach->min[axis] = std::min(reach->min[axis], place[axis]);
						reach->max[axis] = std::max(reach->max[axis], place[axis]);
					}
					if (head != 0 && point.name == head && !reach->head.has_value())
						reach->head = place;
				}
				u32 child = 0;
				if (Read(guest, children + index * sizeof(u32), &child) && child != 0)
					pending.push_back(child);
			}
		}
		return reach;
	}

	EECallShuttle::Request MissionPortraits::CreateCall()
	{
		const auto name = [](const char* const text) { return MissionHudModel::NameCrc(text); };
		const auto number = [](const float value) { return std::bit_cast<u32>(value); };
		constexpr u32 WordSize = 4;
		const std::array<std::array<u32, 3>, 7> fields{{
			{name("Viewport"), WordSize, Layer},
			{name("ViewBox.left"), WordSize, number(ViewBoxLeft)},
			{name("ViewBox.right"), WordSize, number(ViewBoxLeft + ViewBoxSize)},
			{name("ViewBox.top"), WordSize, number(ViewBoxLeft)},
			{name("ViewBox.bottom"), WordSize, number(ViewBoxLeft + ViewBoxSize)},
			{name("Eye.Y"), WordSize, number(-CameraDistance)},
			{},
		}};
		const u32 type = name("GOrdering3dDisplay");
		EECallShuttle::Request request{.function = Symbol::Create__7GObjectFUi8HGOBJECTP16EditableFillData,
			.arguments = {static_cast<u64>(static_cast<s64>(static_cast<s32>(type)))}, .buffer_argument = 2};
		request.buffer.resize(sizeof(fields));
		std::memcpy(request.buffer.data(), fields.data(), sizeof(fields));
		WhileWaitingForTheScreen(&request);
		return request;
	}

	std::vector<EECallShuttle::Request> MissionPortraits::ShowCalls(const u32 display, const u32 parent, const u32 model)
	{
		constexpr u32 StandStill = 1;
		std::vector<EECallShuttle::Request> calls;
		if (parent != 0)
		{
			calls.push_back({.function = Symbol::SetParent__7GObjectFP7GObject, .arguments = {display, parent}});
			// The display's own projection cuts off what is nearer than 2.
			constexpr float Near = 0.5f;
			constexpr float Far = 40.0f;
			const std::array<float, 16> projection{2.0f / SeenPerDistance, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f / SeenPerDistance, 0.0f, 0.0f,
				0.0f, 0.0f, (Far + Near) / (Far - Near), 1.0f, 0.0f, 0.0f, -2.0f * Far * Near / (Far - Near), 0.0f};
			EECallShuttle::Request load{.function = Symbol::LoadProjection__FiR7CMatrix, .arguments = {Layer}, .buffer_argument = 1};
			load.buffer.resize(sizeof(projection));
			std::memcpy(load.buffer.data(), projection.data(), sizeof(projection));
			calls.push_back(std::move(load));
		}
		calls.push_back({.function = Symbol::Show__18GOrdering3dDisplayFP13CRendResourcei, .arguments = {display, model, StandStill}});
		for (EECallShuttle::Request& call : calls)
		{
			WhileWaitingForTheScreen(&call);
			call.can_execute = [display, model] { return IsOurs(Guest::Live(), display) && Process().m_subject.model == model; };
		}
		return calls;
	}

	void MissionPortraits::Forget()
	{
		for (const auto& [model, picture] : m_pictures)
			m_unused.push_back(picture);
		m_pictures.clear();
		if (m_film != nullptr)
			m_unused.push_back(std::exchange(m_film, nullptr));
		m_filmed_unit = 0;
		m_shot.reset();
		m_asked.reset();
	}

	void MissionPortraits::Rest(const Guest& guest)
	{
		m_subject = {};
		m_shot.reset();
		m_asked.reset();
		m_filmed_unit = 0;
		m_posed = false;
		PutOut(guest);
	}

	void MissionPortraits::PutOut(const Guest& guest) const
	{
		// The game's own ordering menu keeps its layer.
		if (m_display == 0)
			return;
		const u32 layer = LayerAddress(guest);
		u32 flags = 0;
		if (layer != 0 && Read(guest, layer + LayerFlagsOffset, &flags) && (flags & LayerEnabled) != 0)
			Write(guest, layer + LayerFlagsOffset, flags & ~LayerEnabled);
	}

	void MissionPortraits::BeginFrame(const Guest& guest)
	{
		// The world's layer is cleared to it as well.
		Write(guest, ClearColour, Colour{});
	}

	void MissionPortraits::Step(const Guest& guest, const bool shown, const std::span<const Subject> subjects, const Subject& filmed, const Colour& background)
	{
		std::lock_guard lock(m_mutex);
		u32 display = 0;
		Read(guest, DisplayInstance, &display);
		const bool ours = IsOurs(guest, display);
		if (display != m_display)
		{
			// Another mission, or the game's own ordering menu has taken the camera.
			Forget();
			m_display = ours ? display : 0;
			m_subject = {};
		}
		const auto is_drawable = [&guest](const Subject& subject) {
			u32 vtable = 0;
			return Read(guest, subject.model, &vtable) && (vtable == Symbol::__vt__19CRendStaticSkeleton ||
															  (subject.unit == 0 && vtable == Symbol::__vt__12CRendPS2Mesh));
		};
		const auto still = std::ranges::find_if(subjects,
			[&](const Subject& subject) { return !m_pictures.contains(subject.model) && is_drawable(subject); });
		const bool films = still == subjects.end();
		if (!shown || (films && !is_drawable(filmed)))
		{
			Rest(guest);
			return;
		}
		const Subject& subject = films ? filmed : *still;
		if (m_subject != subject)
		{
			m_subject = subject;
			m_frames = 0;
			m_posed = false;
			m_reach.reset();
			m_shot.reset();
			m_asked.reset();
		}
		u32 model = 0;
		u32 flags = 0;
		const bool posed = ours && Read(guest, display + ModelOffset, &model) && (subject.unit != 0 || model == subject.model) &&
		                   Read(guest, display + ItemFlagsOffset, &flags) && (flags & ItemShown) != 0;
		if (!posed)
		{
			// The game makes the display with its layer on, a dark square over the world.
			PutOut(guest);
			if (m_frames++ % FramesToAnswer == 0)
				m_asked = Asked{.create = !ours, .display = display, .model = subject.model};
			return;
		}
		if (!std::exchange(m_posed, true))
			m_frames = 0;
		m_frames++;
		Pose(guest, display, films, background);
	}

	void MissionPortraits::Pose(const Guest& guest, const u32 display, const bool filmed, const Colour& background)
	{
		Vector box_max{};
		Vector box_min{};
		const u32 layer = LayerAddress(guest);
		u32 flags = 0;
		if (layer == 0 || !Read(guest, layer + LayerFlagsOffset, &flags) || !Read(guest, m_subject.model + ModelMaxOffset, &box_max) ||
			!Read(guest, m_subject.model + ModelMinOffset, &box_min))
		{
			return;
		}
		// The ordering menu's egg comes with an empty box, turned inside out.
		if (box_max[2] < box_min[2])
		{
			box_min = {-0.7f, -0.6f, 0.0f};
			box_max = {0.5f, 0.5f, 1.0f};
		}
		constexpr float Left = (NativeWideView::FrameWidth - RoomWidth) * 0.5f / NativeWideView::FrameWidth;
		constexpr float Top = (RoomTop + LayerDrop) / LayerLines;
		constexpr float Bottom = (RoomTop + LayerDrop + RoomLines) / LayerLines;
		Write(guest, layer + LayerPlaceOffset, std::array{Left, 1.0f - Left, Top, Bottom});
		Write(guest, layer + LayerFlagsOffset, flags | LayerEnabled | LayerClearsColour | LayerClearsDepth);
		Write(guest, ClearColour, background);
		// The box leaves out the head, and what else hangs on the bones, as the top of a Predators' gun.
		for (u32 axis = 0; m_reach.has_value() && !m_reach->head.has_value() && axis < box_min.size(); axis++)
		{
			box_min[axis] = std::min(box_min[axis], m_reach->min[axis]);
			box_max[axis] = std::max(box_max[axis], m_reach->max[axis]);
		}
		const Vector place = m_reach.has_value() && m_reach->head.has_value() ? StandingPlace(*m_reach->head, (box_max[2] - box_min[2]) * SeenOfHeight) : StandingPlace(box_min, box_max);
		const Vector angles{0.0f, 0.0f, Facing};
		u32 node_flags = 0;
		if (Read(guest, display + NodeOffset + NodeFlagsOffset, &node_flags))
			Write(guest, display + NodeOffset + NodeFlagsOffset, node_flags | NodeAlwaysDrawn);
		Write(guest, display + PlaceOffset, place);
		Write(guest, display + AnglesOffset, angles);
		if (m_frames < FramesToPose)
			return;
		NativeWideView::Viewport view{};
		const std::optional<Placement::DrawOffset> offset =
			Placement::ReadDrawOffset(Layer, NativeWideView::FrameWidth, NativeWideView::FrameHeight, guest.read);
		if (!offset.has_value() || !Read(guest, Placement::WindowDataBase + Layer * Placement::WindowDataStride + Placement::WindowCentreXOffset, &view))
			return;
		const float narrowing = NativeWideView::Process().Narrowing();
		m_shot = Shot{.subject = m_subject,
			.filmed = filmed,
			.place = {NativeWideView::ToFrame(view.centre_x - view.half_width, narrowing) / NativeWideView::FrameWidth,
				(view.centre_y - view.half_height + offset->y) / NativeWideView::FrameHeight,
				NativeWideView::ToFrame(view.centre_x + view.half_width, narrowing) / NativeWideView::FrameWidth,
				(view.centre_y + view.half_height + offset->y) / NativeWideView::FrameHeight}};
	}

	std::optional<MissionPortraits::Drawn> MissionPortraits::BeginRender(const Guest& guest, const u32 node)
	{
		std::lock_guard lock(m_mutex);
		if (m_display == 0 || node != m_display + NodeOffset || !m_posed)
			return std::nullopt;
		m_drawing = true;
		Drawn drawn{.node = node};
		if (m_subject.unit != 0)
			drawn.node = m_subject.unit + NodeOffset;
		u32 light = 0;
		u32 vtable = 0;
		// A mesh without bones is drawn as it stands.
		if (!Read(guest, drawn.node + NodeInstanceOffset, &drawn.instance) || drawn.instance == 0 ||
			!Read(guest, drawn.instance, &vtable) || vtable != Symbol::__vt__20CRendDynamicSkeleton ||
			!Read(guest, drawn.node + NodePlaceOffset, &m_drawn_place) || !Read(guest, drawn.node + NodeFlagsOffset, &m_drawn_flags) ||
			!Read(guest, drawn.node + NodeLightOffset, &m_drawn_light) || !Read(guest, node + NodeLightOffset, &light))
		{
			return std::nullopt;
		}
		static_assert(NodeAnglesOffset == NodePlaceOffset + sizeof(u32));
		Write(guest, drawn.node + NodePlaceOffset, std::array{m_display + PlaceOffset, m_display + AnglesOffset});
		Write(guest, drawn.node + NodeFlagsOffset, m_drawn_flags | NodeAlwaysDrawn);
		Write(guest, drawn.node + NodeLightOffset, light);
		m_drawn = drawn;
		return drawn;
	}

	void MissionPortraits::Light(const Guest& guest, const u32 submesh)
	{
		u32 owner = 0;
		u32 number = 0;
		u32 table = 0;
		Colour colour{};
		if (!m_drawing || !Read(guest, submesh + SubMeshMaterial, &owner) || !Read(guest, owner, &number) || !Read(guest, owner + MaterialTable, &table))
			return;
		const u32 emissive = table + (number >> 16) * MaterialSize + MaterialEmissive;
		if (!Read(guest, emissive, &colour) || !m_glowing.emplace(emissive, colour).second)
			return;
		for (float& part : colour)
			part = std::min(part + Glow, 1.0f);
		Write(guest, emissive, colour);
	}

	void MissionPortraits::EndRender(const Guest& guest)
	{
		m_drawing = false;
		for (const auto& [emissive, colour] : m_glowing)
			Write(guest, emissive, colour);
		m_glowing.clear();
		if (!m_drawn.has_value())
			return;
		const Drawn drawn = *std::exchange(m_drawn, std::nullopt);
		std::lock_guard lock(m_mutex);
		Vector place{};
		std::optional<Reach> reach = ReadReach(guest, drawn.instance);
		if (reach.has_value() && Read(guest, m_display + PlaceOffset, &place))
		{
			for (u32 axis = 0; axis < place.size(); axis++)
			{
				reach->min[axis] -= place[axis];
				reach->max[axis] -= place[axis];
				if (!reach->head.has_value())
					continue;
				(*reach->head)[axis] -= place[axis];
				if (m_reach.has_value() && m_reach->head.has_value() && m_frames >= FramesToPose)
					(*reach->head)[axis] = std::lerp((*m_reach->head)[axis], (*reach->head)[axis], Following);
			}
			m_reach = reach;
		}
		Write(guest, drawn.node + NodePlaceOffset, m_drawn_place);
		Write(guest, drawn.node + NodeFlagsOffset, m_drawn_flags);
		Write(guest, drawn.node + NodeLightOffset, m_drawn_light);
		// Whoever asks next where the unit's weapon is has it worked out anew.
		Write(guest, drawn.instance + InstanceFrameOffset, u32{0});
	}

	void MissionPortraits::Tick()
	{
		std::optional<Asked> asked;
		{
			std::lock_guard lock(m_mutex);
			asked = std::exchange(m_asked, std::nullopt);
		}
		if (!asked.has_value() && m_ticket == 0)
			return;
		if (!asked.has_value() && ++m_ticks < TicksToRun)
			return;
		EECallShuttle::RunTransaction([this, &asked](EECallShuttle::Transaction& transaction) {
			// The game's orders wait behind this, so it may not stay.
			EECallShuttle::CancelQueuedCall(std::exchange(m_ticket, 0));
			if (!asked.has_value())
				return;
			u32 parent = 0;
			u32 hud = 0;
			if (!GuestObjects::ReadWord(MissionHudModel::HudInstance, &hud) || !GuestObjects::IsPlausibleObject(hud))
				return;
			if (!asked->create)
				GuestObjects::ReadWord(asked->display + ParentOffset, &parent);
			const EECallShuttle::DeferredTicket ticket = transaction.QueueDeferredInOrder(
				asked->create ? std::vector{CreateCall()} : ShowCalls(asked->display, parent == hud ? 0 : hud, asked->model));
			if (ticket.Accepted())
				m_ticket = ticket.id;
			else
				lucent::info("avpe-portraits", "no portrait yet: {}", ticket.error);
		});
		m_ticks = 0;
	}

	void MissionPortraits::Capture(GSTexture& frame, const DisplayRect& picture)
	{
		std::lock_guard lock(m_mutex);
		for (GSTexture* const old : std::exchange(m_unused, {}))
			g_gs_device->Recycle(old);
		if (!m_shot.has_value())
			return;
		const Shot shot = *std::exchange(m_shot, std::nullopt);
		const auto across = [&](const float x) { return std::lerp(picture.left, picture.right, x); };
		const auto down = [&](const float y) { return std::lerp(picture.top, picture.bottom, y); };
		// A pixel of the frame inside its edges.
		const float x_edge = 1.0f / static_cast<float>(frame.GetWidth());
		const float y_edge = 1.0f / static_cast<float>(frame.GetHeight());
		const DisplayRect source{across(shot.place.left) + x_edge, down(shot.place.top) + y_edge, across(shot.place.right) - x_edge,
			down(shot.place.bottom) - y_edge};
		if (shot.filmed)
		{
			m_film = Copy(frame, source, m_film);
			m_filmed_unit = m_film == nullptr ? 0 : shot.subject.unit;
		}
		else if (GSTexture* const still = Copy(frame, source, nullptr))
			m_pictures.emplace(shot.subject.model, still);
	}

	GSTexture* MissionPortraits::Copy(GSTexture& frame, const DisplayRect& source, GSTexture* target)
	{
		const int lines = static_cast<int>((source.bottom - source.top) * static_cast<float>(frame.GetHeight()));
		const int size = lines > LargestPicture ? lines / 2 : lines;
		if (target != nullptr && target->GetWidth() != size)
			g_gs_device->Recycle(std::exchange(target, nullptr));
		if (size <= 0)
			return nullptr;
		if (target == nullptr)
			target = g_gs_device->CreateRenderTarget(size, size, GSTexture::Format::Color);
		if (target == nullptr)
			return nullptr;
		g_gs_device->ClearRenderTarget(target, Opaque);
		g_gs_device->StretchRect(&frame, GSVector4(source.left, source.top, source.right, source.bottom), target, GSVector4(0, 0, size, size),
			ShaderConvertSelector(ShaderConvert::COPY).SetMask(true, true, true, false), Filter::Biln);
		// Once read from, it is ready for the pass that draws the HUD.
		if (GSTexture* const last = g_gs_device->CreateRenderTarget(1, 1, GSTexture::Format::Color))
		{
			g_gs_device->StretchRect(target, GSVector4(0.0f, 0.0f, 1.0f, 1.0f), last, GSVector4(0, 0, 1, 1), ShaderConvert::COPY, Filter::Nearest);
			g_gs_device->Recycle(last);
		}
		return target;
	}

	GSTexture* MissionPortraits::Find(const Subject& subject) const
	{
		std::lock_guard lock(m_mutex);
		if (subject.unit != 0 && subject.unit == m_filmed_unit)
			return m_film;
		const auto picture = m_pictures.find(subject.model);
		return picture == m_pictures.end() ? nullptr : picture->second;
	}

	void MissionPortraits::ReleasePictures()
	{
		std::lock_guard lock(m_mutex);
		Forget();
		for (GSTexture* const old : std::exchange(m_unused, {}))
			g_gs_device->Recycle(old);
	}

	void MissionPortraits::Reset()
	{
		std::lock_guard lock(m_mutex);
		Forget();
		m_display = 0;
		m_subject = {};
		m_posed = false;
		m_drawn.reset();
		m_drawing = false;
		m_glowing.clear();
	}

	MissionPortraits& MissionPortraits::Process()
	{
		static MissionPortraits s_process_portraits;
		return s_process_portraits;
	}
} // namespace AVPE
