// AVP:E native camera and minimap input. Fork-local; not for upstream PCSX2.

#pragma once

#include "AVPE/EECallShuttle.h"

#include <atomic>

namespace AVPE::NativeCameraInput
{
	enum class Action : u8
	{
		Move,
		Rotate,
		Zoom,
		// Centre the view on the world point under the pointer on the minimap.
		Jump,
	};

	enum class Status : u8
	{
		Success,
		InvalidInput,
		CameraUnavailable,
		OffMinimap,
		GuestMemoryError,
		ShuttleFailure,
	};

	struct State
	{
		u32 pointer = 0;
		u32 pointer_input_type = 0;
		u32 camera = 0;
		float camera_direction_x = 0.0f;
		float camera_direction_y = 0.0f;
		float camera_direction_z = 0.0f;
		float camera_move_x = 0.0f;
		float camera_move_y = 0.0f;
		bool camera_mode = false;
		u32 minimap = 0;
		float minimap_cursor_x = 0.0f;
		float minimap_cursor_y = 0.0f;
		float minimap_cursor_z = 0.0f;
		float minimap_camera_x = 0.0f;
		float minimap_camera_y = 0.0f;
		bool minimap_mode = false;
		bool minimap_pointer_mode = false;
	};

	struct Result
	{
		Status status = Status::ShuttleFailure;
		EECallShuttle::Status shuttle_status = EECallShuttle::Status::Interrupted;
		Action action = Action::Move;
		float input_x = 0.0f;
		float input_y = 0.0f;
		State before;
		State after;
		u32 staging_address = 0;
		u64 elapsed_cycles = 0;
		bool stack_restored = false;
		const char* error = "";

		bool Succeeded() const { return status == Status::Success; }
	};

	Result Apply(Action action, float x, float y = 0.0f);

	// The camera forgets its speed after each frame and slows down in one without a move. The program's moves do not come
	// once a frame, for each waits for the game, so the last one goes on until it is let go.
	class HeldMove
	{
	public:
		// In frames, should nobody let go.
		static constexpr u32 LongestWait = 12;

		struct Guest
		{
			bool (*read)(u32 address, u32* value);
			bool (*write)(u32 address, u32 value);
		};

		// The speed that the camera was just given.
		void Keep(u32 camera, float x, float y);
		// Any thread: the key is up or the pointer has left the edge.
		void LetGo() { m_let_go.store(true, std::memory_order_release); }
		// Once a frame.
		void Step(const Guest& guest);

	private:
		std::atomic<bool> m_let_go{false};
		u32 m_camera = 0;
		float m_x = 0.0f;
		float m_y = 0.0f;
		u32 m_frames = 0;
	};
	// EE thread, once a frame.
	void KeepMoving();
	// Any thread: ends what the last Move began.
	void LetGo();
} // namespace AVPE::NativeCameraInput
