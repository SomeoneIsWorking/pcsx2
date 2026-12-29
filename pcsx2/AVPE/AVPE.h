// AVPE — RE-driven control channel for Aliens Versus Predator: Extinction.
// Fork-local module (not upstream PCSX2). Loopback HTTP server via lucent;
// handlers expose EE memory access and savestate control so external tooling
// can drive the game. See docs/re/input-path.md in the superproject.

#pragma once

namespace AVPE
{
	// What a control test presents to: nothing, or a real window for captures of the
	// presented frame.
	enum class ControlTestSurface : u8
	{
		Surfaceless,
		Window,
	};

	// Selected only by the recognized -avpe-control-test[-window] application modes.
	void SetControlTest(ControlTestSurface surface);
	bool IsControlTest();
	bool ControlTestWantsSurface();
	void NoteControlTestRenderWindow(bool surfaceless);

	// Idempotent. Starts the loopback HTTP control server (port: env
	// AVPE_HTTP_PORT, default 28447). Returns false only on bind failure.
	bool Start();
	void Shutdown();
} // namespace AVPE
