// AVP:E native camera and minimap input. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeCameraInput.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionIntro.h"
#include "AVPE/MissionRecords.h"
#include "AVPE/NativeInputData.h"
#include "AVPE/NativeMinimap.h"
#include "AVPE/NativePointerMotion.h"
#include "vtlb.h"

#include <array>
#include <cstring>
#include <optional>

#include <bit>
#include <cmath>

namespace AVPE::NativeCameraInput
{
	static constexpr u32 CAMERA_SINGLETON = Symbol::pThe__10GAvPCamera;
	static constexpr u32 MINIMAP_SINGLETON = Symbol::pThe__8GMiniMap;
	static constexpr u32 POINTER_SINGLETON = Symbol::pThe__11GAvPPointer;
	static constexpr u32 CAMERA_MOVE = Symbol::Input_GPMove__10GAvPCameraFP10CInputData;
	static constexpr u32 CAMERA_ROTATE = Symbol::Input_GPRotate__10GAvPCameraFP10CInputData;
	static constexpr u32 CAMERA_ZOOM = Symbol::Input_GPZoom__10GAvPCameraFP10CInputData;
	// GAvPCamera::Move(CVector), as GMiniMap::GoToBattleEvent uses it.
	static constexpr u32 CAMERA_JUMP = Symbol::Move__10GAvPCameraF7CVector;
	static constexpr u32 CAMERA_TARGET_Z_OFFSET = 0x114;

	static constexpr u32 CAMERA_DIRECTION_X_OFFSET = 0x13C;
	static constexpr u32 CAMERA_DIRECTION_Y_OFFSET = 0x140;
	static constexpr u32 CAMERA_DIRECTION_Z_OFFSET = 0x144;
	static constexpr u32 CAMERA_MOVE_X_OFFSET = 0x158;
	static constexpr u32 CAMERA_MOVE_Y_OFFSET = 0x15C;
	static constexpr u32 CAMERA_MODE_OFFSET = 0x238;
	static constexpr u32 POINTER_INPUT_TYPE_OFFSET = 0x224;
	static constexpr u32 MINIMAP_MODE_OFFSET = 0x24D;
	static constexpr u32 MINIMAP_POINTER_MODE_OFFSET = 0x24E;
	static constexpr u32 MINIMAP_CURSOR_X_OFFSET = 0xBC0;
	static constexpr u32 MINIMAP_CURSOR_Y_OFFSET = 0xBC4;
	static constexpr u32 MINIMAP_CURSOR_Z_OFFSET = 0xBC8;
	static constexpr u32 MINIMAP_CAMERA_X_OFFSET = 0x250;
	static constexpr u32 MINIMAP_CAMERA_Y_OFFSET = 0x254;

	// EE thread only, where the program's calls are made too.
	static HeldMove s_held_move;

	static bool ReadFloat(const u32 address, float* value)
	{
		u32 bits = 0;
		if (!GuestObjects::ReadWord(address, &bits))
			return false;
		*value = std::bit_cast<float>(bits);
		return std::isfinite(*value);
	}

	static bool ReadByte(const u32 address, bool* value)
	{
		u32 word = 0;
		if (!GuestObjects::ReadWord(address & ~3u, &word))
			return false;
		*value = ((word >> ((address & 3u) * 8u)) & 0xffu) != 0;
		return true;
	}

	static bool ReadState(const u32 camera, const u32 minimap, State* state)
	{
		*state = {};
		if (!GuestObjects::ReadWord(POINTER_SINGLETON, &state->pointer))
			return false;
		if (state->pointer != 0 && GuestObjects::IsPlausibleObject(state->pointer) &&
			!GuestObjects::ReadWord(state->pointer + POINTER_INPUT_TYPE_OFFSET,
				&state->pointer_input_type))
		{
			return false;
		}
		state->camera = camera;
		if (!ReadFloat(camera + CAMERA_DIRECTION_X_OFFSET, &state->camera_direction_x) ||
			!ReadFloat(camera + CAMERA_DIRECTION_Y_OFFSET, &state->camera_direction_y) ||
			!ReadFloat(camera + CAMERA_DIRECTION_Z_OFFSET, &state->camera_direction_z) ||
			!ReadFloat(camera + CAMERA_MOVE_X_OFFSET, &state->camera_move_x) ||
			!ReadFloat(camera + CAMERA_MOVE_Y_OFFSET, &state->camera_move_y) ||
			!ReadByte(camera + CAMERA_MODE_OFFSET, &state->camera_mode))
		{
			return false;
		}

		state->minimap = minimap;
		if (minimap == 0)
			return true;
		return ReadFloat(minimap + MINIMAP_CURSOR_X_OFFSET, &state->minimap_cursor_x) &&
		       ReadFloat(minimap + MINIMAP_CURSOR_Y_OFFSET, &state->minimap_cursor_y) &&
		       ReadFloat(minimap + MINIMAP_CURSOR_Z_OFFSET, &state->minimap_cursor_z) &&
		       ReadFloat(minimap + MINIMAP_CAMERA_X_OFFSET, &state->minimap_camera_x) &&
		       ReadFloat(minimap + MINIMAP_CAMERA_Y_OFFSET, &state->minimap_camera_y) &&
		       ReadByte(minimap + MINIMAP_MODE_OFFSET, &state->minimap_mode) &&
		       ReadByte(minimap + MINIMAP_POINTER_MODE_OFFSET, &state->minimap_pointer_mode);
	}

	static Result Fail(const Action action, const Status status, const char* error)
	{
		return {.status = status, .action = action, .error = error};
	}

	static u32 FunctionFor(const Action action)
	{
		switch (action)
		{
			case Action::Move:
				return CAMERA_MOVE;
			case Action::Rotate:
				return CAMERA_ROTATE;
			case Action::Zoom:
				return CAMERA_ZOOM;
			case Action::Jump:
				return CAMERA_JUMP;
		}
		return 0;
	}

	static Result ApplyOnCPUThread(
		EECallShuttle::Transaction& transaction, const Action action, const float x, const float y)
	{
		u32 camera = 0;
		if (!GuestObjects::ReadWord(CAMERA_SINGLETON, &camera) ||
			!GuestObjects::IsPlausibleObject(camera))
		{
			return Fail(action, Status::CameraUnavailable,
				"live AVP:E camera singleton is null or implausible");
		}
		if (MissionIntro::Runs())
			return Fail(action, Status::CameraUnavailable, "the mission's intro runs");

		u32 minimap = 0;
		if (!GuestObjects::ReadWord(MINIMAP_SINGLETON, &minimap))
			return Fail(action, Status::GuestMemoryError, "AVP:E minimap singleton is unreadable");
		if (minimap != 0 && !GuestObjects::IsPlausibleObject(minimap))
			return Fail(action, Status::GuestMemoryError, "AVP:E minimap singleton is implausible");

		Result result = {.status = Status::ShuttleFailure, .action = action, .input_x = x, .input_y = y};
		if (!ReadState(camera, minimap, &result.before))
			return Fail(action, Status::GuestMemoryError, "camera or minimap state is unreadable");

		EECallShuttle::Request request{.function = FunctionFor(action)};
		request.arguments[0] = camera;
		std::array<u8, 12> world_point{};
		std::span<const u8> stack_buffer;
		const std::array<u8, 8> input_data = NativeInputData::EncodeFloatPair(x, y);
		if (action == Action::Jump)
		{
			const std::optional<NativeMinimap::WorldPoint> target = NativeMinimap::WorldUnderPointer(result.before.pointer);
			float z = 0.0f;
			if (!target.has_value())
			{
				return Fail(action, Status::OffMinimap, "the pointer is not on the minimap");
			}
			if (!ReadFloat(camera + CAMERA_TARGET_Z_OFFSET, &z))
			{
				return Fail(action, Status::GuestMemoryError, "camera target is unreadable");
			}
			const std::array<float, 3> point{target->x, target->y, z};
			std::memcpy(world_point.data(), point.data(), world_point.size());
			stack_buffer = world_point;
		}
		else
		{
			stack_buffer = input_data;
		}
		const EECallShuttle::Result call = transaction.CallWithStackBuffer(request, 1, stack_buffer);
		result.shuttle_status = call.status;
		result.staging_address = call.staging_address;
		result.elapsed_cycles = call.elapsed_cycles;
		result.stack_restored = call.stack_restored;
		if (!call.Succeeded())
		{
			result.status = call.status == EECallShuttle::Status::GuestMemoryError ?
			                    Status::GuestMemoryError :
			                    Status::ShuttleFailure;
			result.error = call.error;
			return result;
		}
		if (!ReadState(camera, minimap, &result.after))
		{
			result.status = Status::GuestMemoryError;
			result.error = "camera or minimap state became unreadable after input";
			return result;
		}
		if (action == Action::Jump)
		{
			MissionRecords::Place place{};
			std::memcpy(place.data(), world_point.data(), sizeof(place));
			MissionRecords::CameraJumped(MissionRecords::Guest::Live(), place);
		}
		if (action == Action::Move)
			s_held_move.Keep(camera, result.after.camera_move_x, result.after.camera_move_y);
		result.status = Status::Success;
		return result;
	}

	void HeldMove::Keep(const u32 camera, const float x, const float y)
	{
		m_camera = camera;
		m_x = x;
		m_y = y;
		m_let_go.store(false, std::memory_order_release);
		m_frames = x == 0.0f && y == 0.0f ? 0 : LongestWait;
	}

	void HeldMove::Step(const Guest& guest)
	{
		if (m_let_go.exchange(false, std::memory_order_acq_rel))
			m_frames = 0;
		if (m_frames == 0)
			return;
		m_frames--;
		u32 camera = 0;
		u32 x = 0;
		u32 y = 0;
		if (!guest.read(CAMERA_SINGLETON, &camera) || camera != m_camera || !guest.read(camera + CAMERA_MOVE_X_OFFSET, &x) ||
			!guest.read(camera + CAMERA_MOVE_Y_OFFSET, &y))
		{
			m_frames = 0;
			return;
		}
		if (x != 0 || y != 0)
			return;
		guest.write(camera + CAMERA_MOVE_X_OFFSET, std::bit_cast<u32>(m_x));
		guest.write(camera + CAMERA_MOVE_Y_OFFSET, std::bit_cast<u32>(m_y));
	}

	void KeepMoving()
	{
		s_held_move.Step({
			.read = [](const u32 address, u32* const value) { return GuestObjects::ReadWord(address, value); },
			.write = [](const u32 address, const u32 value) { return vtlb_memSafeWriteBytes(address, &value, sizeof(value)); },
		});
	}

	void LetGo()
	{
		s_held_move.LetGo();
	}

	Result Apply(const Action action, const float x, const float y)
	{
		if (!std::isfinite(x) || !std::isfinite(y))
			return Fail(action, Status::InvalidInput, "camera input must be finite");
		Result result;
		EECallShuttle::RunTransaction([&result, action, x, y](EECallShuttle::Transaction& transaction) {
			result = ApplyOnCPUThread(transaction, action, x, y);
		});
		return result;
	}
} // namespace AVPE::NativeCameraInput
