// AVP:E EE execution-hook composition. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeEeExecutionHooks.h"

#include "AVPE/GuestClock.h"
#include "AVPE/GuestObjects.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/ControlsPage.h"
#include "AVPE/PadControlsPage.h"
#include "AVPE/DecorFog.h"
#include "AVPE/DrawListWait.h"
#include "AVPE/DrawnPlaces.h"
#include "AVPE/FramePace.h"
#include "AVPE/InputLayout.h"
#include "AVPE/LoadPace.h"
#include "AVPE/MenuPanels.h"
#include "AVPE/MissionHud.h"
#include "AVPE/MissionPortraits.h"
#include "AVPE/MissionRecords.h"
#include "AVPE/TutorialLine.h"
#include "AVPE/TutorialsDone.h"
#include "AVPE/NativeBiosTrace.h"
#include "AVPE/NativeUnitCommands.h"
#include "AVPE/NativeGameLoadBoundary.h"
#include "AVPE/NativeGameSaveBoundary.h"
#include "AVPE/NativeHostYield.h"
#include "AVPE/NativeInputDispatch.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/NativeMeshBoundsTrace.h"
#include "AVPE/NativeMovieInput.h"
#include "AVPE/NativePromptGap.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeMissionEnd.h"
#include "AVPE/NativeMissionLoadTiming.h"
#include "AVPE/NativeShellShutdownBoundary.h"
#include "AVPE/NativeStatPanel.h"
#include "AVPE/NativeClock.h"
#include "AVPE/NativeDragSelect.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptTrace.h"
#include "AVPE/MissionSave.h"
#include "AVPE/NativeSaveCalls.h"
#include "AVPE/NativeTbdText.h"
#include "AVPE/NativeTitleTransition.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/OverPicture.h"
#include "AVPE/QuickSave.h"
#include "AVPE/SharpText.h"
#include "AVPE/SaveSlots.h"
#include "AVPE/SettingsPage.h"
#include "AVPE/TextKeys.h"
#include "AVPE/TextureGate.h"
#include "AVPE/NativeCameraInput.h"
#include "AVPE/WorldLight.h"
#include "AVPE/WorldTextures.h"
#include "AVPE/NativeCameraOrbit.h"
#include "AVPE/NativeProfileName.h"
#include "PerformanceMetrics.h"
#include "R5900.h"
#include "common/Timer.h"
#include "vtlb.h"

#include <algorithm>
#include <array>

namespace AVPE::NativeEeExecutionHooks
{
	namespace
	{
		void ObserveBiosTrace(const u32 pc)
		{
			u32 stack_remaining = 0;
			const bool stack_remaining_valid =
				GuestObjects::ReadWord(cpuRegs.GPR.n.sp.UL[0] + 0x7C, &stack_remaining);
			NativeBiosTrace::ObserveMissionLoadProgress(
				pc, cpuRegs.GPR.n.a2.UL[0], cpuRegs.GPR.n.v0.UL[0], stack_remaining, stack_remaining_valid);
			NativeBiosTrace::ObserveMissionPostReadProgress(pc, cpuRegs.GPR.n.s2.UL[0]);
			u32 initializer_symbol = 0;
			u32 initializer_metadata = 0;
			const bool initializer_descriptor_valid =
				pc == Symbol::CTbdFile_InitTypes_initializer && GuestObjects::ReadWord(cpuRegs.GPR.n.s1.UL[0], &initializer_symbol) &&
				GuestObjects::ReadWord(cpuRegs.GPR.n.s1.UL[0] + 4, &initializer_metadata);
			NativeBiosTrace::ObserveMissionTypeInitializer(pc, cpuRegs.GPR.n.v0.UL[0], cpuRegs.GPR.n.s0.UL[0],
				cpuRegs.GPR.n.s1.UL[0], cpuRegs.GPR.n.s2.UL[0], cpuRegs.GPR.n.sp.UL[0], initializer_symbol,
				initializer_metadata, initializer_descriptor_valid);
			NativeBiosTrace::ObserveMissionObjectFactory(pc, cpuRegs.GPR.n.v0.UL[0], cpuRegs.GPR.n.a2.UL[0],
				cpuRegs.GPR.n.a1.UL[0], cpuRegs.GPR.n.a3.UL[0], cpuRegs.GPR.n.sp.UL[0]);
			NativeBiosTrace::ObserveMissionLoadError(pc, cpuRegs.GPR.n.a0.UL[0], cpuRegs.GPR.n.ra.UL[0]);
			NativeBiosTrace::ObserveMissionBoundary(pc);
		}

		float GuestFloat(const u32 address)
		{
			float value = 0.0f;
			GuestObjects::ReadBytes(address, &value, sizeof(value));
			return value;
		}

		// A film has more finished pictures than the TV has shown. Its three threads then hand the turn round through the console's
		// own program, which kept a whole processor busy, and only the end of a field gives them something to do.
		constexpr u32 FilmWaitPc = Symbol::decBs0_wait_for_picture;

		// The game asks for the time over and over: nothing changes before the console's next event.
		void PassTimeUntilNextEvent()
		{
			cpuRegs.cycle = std::max(cpuRegs.cycle, cpuRegs.nextEventCycle);
		}

		void SetClock(const FramePace::Clock& clock)
		{
			vtlb_memSafeWriteBytes(Symbol::tFrameTime__10CGameTimer, &clock.play, sizeof(clock.play));
			vtlb_memSafeWriteBytes(Symbol::tPauseFrameTime__10CGameTimer, &clock.pause, sizeof(clock.pause));
		}

		// Whether the game's rules are at work, not what is only seen.
		bool s_rules_at_work = false;
		// The game's clock went on, and no object had its turn since.
		bool s_frame_begins = false;
		// What the text being drawn says of keys.
		NativeTbdText::Words s_keyed_text;

		void KeepFramePace(const u32 pc)
		{
			FramePace& pace = FramePace::Process();
			if (pc == FramePace::WaitPc)
			{
				float& time = fpuRegs.fpr[FramePace::TimeToReachRegister].f;
				time = pace.TimeToReach(time);
				if (fpuRegs.fpr[FramePace::TimePassedRegister].f < time)
					PassTimeUntilNextEvent();
				return;
			}
			if (pc == FramePace::ObjectDonePc)
			{
				if (s_rules_at_work)
					SetClock(pace.ClockFor(true));
				s_rules_at_work = false;
				return;
			}
			const u32 process = cpuRegs.GPR.n.t9.UL[0];
			if (process == Symbol::Process__10CGameTimerFv)
			{
				s_frame_begins = true;
				s_rules_at_work = false;
				return;
			}
			if (s_frame_begins)
			{
				s_frame_begins = false;
				static Common::Timer s_frame_timer;
				WorldLight& light = WorldLight::Process();
				const float card_load = PerformanceMetrics::GetGPUUsage() / 100.0f;
				pace.BeginFrame({GuestFloat(Symbol::tFrameTime__10CGameTimer), GuestFloat(Symbol::tPauseFrameTime__10CGameTimer)},
					s_frame_timer.GetTimeSecondsAndReset(), {.load = card_load, .looks = light.Looks()});
				light.GiveWay(pace.LooksLeftOut());
				if (pace.IsLate() || card_load > WorldTextures::FullCard)
					WorldTextures::Process().Rest(WorldTextures::RestWhenLate);
				if (pace.IsTurn())
					DrawnPlaces::Process().BeginTurn(DrawnPlaces::Guest::Live());
				else
					DrawnPlaces::Process().Draw(DrawnPlaces::Guest::Live(), pace.PartOfTurn());
			}
			if (!pace.IsSixty())
				return;
			const bool smooth = FramePace::IsSmooth(process);
			s_rules_at_work = !smooth && pace.IsTurn();
			if (s_rules_at_work)
				SetClock(pace.ClockFor(false));
			else if (!smooth)
				cpuRegs.GPR.n.t9.UD[0] = FramePace::NoTurn;
		}

		void PlaceObjects(const u32 pc)
		{
			if (!FramePace::Process().IsSixty())
				return;
			DrawnPlaces& places = DrawnPlaces::Process();
			switch (pc)
			{
				case DrawnPlaces::DrawPc:
					if (FramePace::Process().IsTurn())
						places.Draw(DrawnPlaces::Guest::Live(), 0.0f);
					break;
				case DrawnPlaces::MadePc:
					places.Made(cpuRegs.GPR.n.a0.UL[0]);
					break;
				case DrawnPlaces::SavePc:
				case DrawnPlaces::LoadPc:
					places.Forget(DrawnPlaces::Guest::Live());
					break;
				default:
					if (s_rules_at_work)
						places.Move(DrawnPlaces::Guest::Live(), cpuRegs.GPR.n.a0.UL[0]);
					break;
			}
		}

		void KeepMission()
		{
			const std::span<const u8> memory(eeMem->Main, Ps2MemSize::MainRam);
			for (const MissionSave::Word& given : MissionSave::MissingIdentities(memory))
				vtlb_memSafeWriteBytes(given.address, &given.value, sizeof(given.value));
			// CLoadSaveBuffer: its bytes, and the end of what it holds.
			std::array<u32, 2> buffer{};
			vtlb_memSafeReadBytes(cpuRegs.GPR.n.a0.UL[0], buffer.data(), sizeof(buffer));
			std::vector<u8> begun(std::min(buffer[1] - buffer[0], 0x10000u));
			vtlb_memSafeReadBytes(buffer[0], begun.data(), static_cast<u32>(begun.size()));
			NativeSaveCalls::Process().KeepMission(begun, memory);
		}

		void AnswerSaveCall(const u32 pc)
		{
			if (pc == NativeSaveCalls::StartPc)
			{
				NativeSaveCalls::Install(NativeSaveCalls::Guest::Live());
				NativeClock::Install();
				const auto write_word = [](const u32 address, const u32 word) { vtlb_memSafeWriteBytes(address, &word, sizeof(word)); };
				// jr $ra; daddu $v0, $zero, $zero: the PC writes the mission.
				write_word(MissionSave::SavePc, 0x03E00008);
				write_word(MissionSave::SavePc + 4, 0x0000102D);
				NativeSaveCalls::Process().MakeRoom(Ps2MemSize::MainRam);
				TextureGate::Install(write_word);
				if (GuestClock::IsDeviceSpeed())
					DrawListWait::Install(write_word);
				return;
			}
			const auto& registers = cpuRegs.GPR.n;
			const s32 answer = NativeSaveCalls::Process().Answer(pc,
				{registers.a0.UL[0], registers.a1.UL[0], registers.a2.UL[0], registers.a3.UL[0], registers.t0.UL[0], registers.t1.UL[0]},
				NativeSaveCalls::Guest::Live());
			cpuRegs.GPR.n.v0.SD[0] = answer;
		}

		void ObservePicture(const u32 workspace, const u32 sp)
		{
			u32 node = 0;
			u32 window = 0;
			std::array<s32, 4> rect{};
			if (GuestObjects::ReadWord(workspace + NativePromptPlacement::WorkspaceRenderOffset, &node) &&
				GuestObjects::ReadWord(NativePromptPlacement::CurrentWindowAddress, &window) &&
				GuestObjects::ReadBytes(sp + NativePromptPlacement::RectStackOffset, rect.data(), sizeof(rect)))
			{
				NativeDrawnItems::Process().ObservePicture(node, window,
					{static_cast<float>(rect[0]), static_cast<float>(rect[1]), static_cast<float>(rect[2]),
						static_cast<float>(rect[3])});
			}
		}
	} // namespace

	bool ShouldInstrumentEePc(const u32 pc)
	{
		return NativeBiosTrace::ShouldInstrumentEeSyscallReturn(pc) ||
		       NativeBiosTrace::ShouldInstrumentMissionBoundary(pc) ||
		       NativeGameLoadBoundary::ShouldInstrumentEePc(pc) ||
		       NativeGameSaveBoundary::ShouldInstrumentEePc(pc) ||
		       NativeShellShutdownBoundary::ShouldInstrumentEePc(pc) ||
		       NativeTitleTransition::ShouldInstrumentEePc(pc) ||
		       NativeMissionLoadTiming::ShouldInstrumentEePc(pc) || NativeHostYield::ShouldInstrumentEePc(pc) ||
		       NativeInputDispatch::ShouldInstrumentEePc(pc) || NativeMenuInput::ShouldObserveEePc(pc) ||
		       NativeMovieInput::ShouldInstrumentEePc(pc) || NativePromptTrace::ShouldInstrumentEePc(pc) ||
		       NativeMeshBoundsTrace::ShouldInstrumentEePc(pc) || NativePromptPlacement::ShouldInstrumentEePc(pc) ||
		       NativeWideView::ShouldInstrumentEePc(pc) || DecorFog::ShouldInstrumentEePc(pc) || NativeSaveCalls::Process().ShouldInstrumentEePc(pc) ||
		       LoadPace::ShouldInstrumentEePc(pc) || pc == Symbol::CGameTimer_Stall_wait_loop || DrawListWait::IsWaitLoop(pc) || pc == FilmWaitPc || FramePace::ShouldInstrumentEePc(pc) || DrawnPlaces::ShouldInstrumentEePc(pc) ||
		       pc == MissionSave::SavePc || pc == NativeClock::LocalTimePc ||
		       pc == NativeMissionEnd::FirstFocusPc || pc == MissionRecords::BattleAskedPc || pc == TutorialsDone::EndPc || pc == TutorialLine::GoalPc || SaveSlots::ShouldInstrumentEePc(pc) || pc == SettingsPage::InputPc ||
		       pc == NativeTbdText::SetupPublicsExit || pc == NativeTbdText::DrawnTextPc || pc == NativeUnitCommands::InputProcessPc ||
		       pc == MissionHud::RenderNodePc || pc == MissionPortraits::RenderReturnPc || pc == OverPicture::BeginLayerPc ||
		       pc == NativeStatPanel::HoverResultPc || pc == NativeDrawnItems::TextLettersPc || pc == NativeDragSelect::GrowBoxReturnPc;
	}

	void ObserveEeExecution(const u32 pc)
	{
		if (DrawListWait::IsWaitLoop(pc) || pc == FilmWaitPc)
		{
			if (GuestClock::IsDeviceSpeed())
				PassTimeUntilNextEvent();
			return;
		}
		if (FramePace::ShouldInstrumentEePc(pc))
		{
			KeepFramePace(pc);
			return;
		}
		if (DrawnPlaces::ShouldInstrumentEePc(pc))
		{
			PlaceObjects(pc);
			// A save holds the objects where they are, not where they are drawn, so it is made after this.
			if (pc != MissionSave::SavePc)
				return;
		}
		if (LoadPace::ShouldInstrumentEePc(pc))
			LoadPace::Process().ObserveEeExecution(pc);
		if (pc == LoadPace::BriefingWaitPc || pc == Symbol::CGameTimer_Stall_wait_loop)
			PassTimeUntilNextEvent();
		if (pc == LoadPace::StartWaitPc)
			fpuRegs.fpr[0].f = fpuRegs.fpr[20].f;
		if (NativeSaveCalls::Process().ShouldInstrumentEePc(pc))
		{
			AnswerSaveCall(pc);
			return;
		}
		if (pc == MissionSave::SavePc)
		{
			KeepMission();
			return;
		}
		if (pc == NativeClock::LocalTimePc)
		{
			NativeClock::Answer();
			return;
		}
		if (NativeBiosTrace::ShouldInstrumentEeSyscallReturn(pc))
			NativeBiosTrace::ObserveEeSyscallReturn(pc);
		if (NativeBiosTrace::ShouldInstrumentMissionBoundary(pc))
			ObserveBiosTrace(pc);
		if (NativeGameLoadBoundary::ShouldInstrumentEePc(pc))
			NativeGameLoadBoundary::ObserveEeExecution(pc);
		if (NativeGameSaveBoundary::ShouldInstrumentEePc(pc))
			NativeGameSaveBoundary::ObserveEeExecution(pc);
		if (NativeShellShutdownBoundary::ShouldInstrumentEePc(pc))
			NativeShellShutdownBoundary::ObserveEeExecution(pc);
		if (NativeTitleTransition::ShouldInstrumentEePc(pc))
			NativeTitleTransition::ObserveEeExecution(pc);
		if (NativeMissionLoadTiming::ShouldInstrumentEePc(pc))
			NativeMissionLoadTiming::ObserveEeExecution(pc);
		if (NativeHostYield::ShouldInstrumentEePc(pc))
			NativeHostYield::ObserveEeExecution(pc);
		if (NativeInputDispatch::ShouldInstrumentEePc(pc))
			NativeInputDispatch::ObserveEeExecution(pc);
		if (pc == MissionHud::FramePc)
			LoadPace::Process().Frame();
		if (pc == MissionHud::FramePc)
			MissionHud::Process().BeginFrame(cpuRegs.GPR.n.a0.UL[0], MissionHud::Guest::Live());
		if (pc == MissionHud::FramePc)
			MissionPortraits::Process().BeginFrame(MissionPortraits::Guest::Live());
		if (pc == MissionHud::FramePc)
			NativeCameraOrbit::Process().Step(NativeCameraOrbit::Guest::Live());
		if (pc == MissionHud::FramePc)
			NativeCameraInput::KeepMoving();
		if (pc == MissionHud::FramePc)
			QuickSave::Process().ObserveFrame(MissionHud::Guest::Live().read);
		if (pc == MissionHud::FramePc)
			NativeProfileName::Process().Step(NativeProfileName::Guest::Live(), !InputLayout::Process().IsController());
		if (pc == MissionHud::FramePc)
			SettingsPage::Process().Step(NativeProfileName::Guest::Live(), NativeMenuInput::ActiveMenuObject(), !InputLayout::Process().IsController());
		if (pc == MissionHud::FramePc)
			ControlsPage::Process().Step(MissionHud::Guest::Live().read, NativeMenuInput::ActiveMenuObject(), !InputLayout::Process().IsController(), SettingsPage::Process().ControlsOf());
		if (pc == MissionHud::FramePc)
			PadControlsPage::Process().Step(MissionHud::Guest::Live().read, NativeMenuInput::ActiveMenuObject(), InputLayout::Process().IsController());
		if (pc == MissionHud::FramePc)
			NativeTbdText::Process().ObserveFrame();
		if (pc == SettingsPage::InputPc)
			cpuRegs.GPR.n.a1.SD[0] = static_cast<s32>(SettingsPage::Process().Input(cpuRegs.GPR.n.a0.UL[0], cpuRegs.GPR.n.a1.UL[0], cpuRegs.GPR.n.ra.UL[0] == SettingsPage::StickReturn));
		if (pc == SaveSlots::RowPc)
		{
			cpuRegs.GPR.n.s0.UD[0] = SaveSlots::Process().NextRow(cpuRegs.GPR.n.s0.UL[0]);
		}
		else if (SaveSlots::ShouldInstrumentEePc(pc))
		{
			SaveSlots::Process().Count(NativeProfileName::Guest::Live(), cpuRegs.GPR.n.a0.UL[0],
				pc == SaveSlots::ActivatedPc || cpuRegs.GPR.n.a1.UL[0] != 0, QuickSave::SavesOfProfile(MissionHud::Guest::Live().read));
		}
		if (pc == NativeMissionEnd::FirstFocusPc)
			NativeMissionEnd::ChooseFirst(NativeProfileName::Guest::Live(), cpuRegs.GPR.n.s1.UL[0]);
		if (pc == TutorialLine::GoalPc)
			TutorialLine::Process().Keep(NativeProfileName::Guest::Live(), cpuRegs.GPR.n.a0.UL[0]);
		if (pc == TutorialsDone::EndPc)
			TutorialsDone::NoteEnd(NativeProfileName::Guest::Live());
		if (pc == MissionRecords::BattleAskedPc)
			MissionRecords::BattleAsked(MissionRecords::Guest::Live(), cpuRegs.GPR.n.a0.UL[0]);
		if (pc == NativeUnitCommands::InputProcessPc)
			NativeUnitCommands::Process().Step(cpuRegs.GPR.n.a0.UL[0], NativeInputDispatch::LiveCallbackQueue());
		if (NativeMenuInput::ShouldObserveEePc(pc))
			NativeMenuInput::ObserveInputProcess();
		if (NativeMovieInput::ShouldInstrumentEePc(pc))
			NativeMovieInput::ObserveEeExecution(pc);
		if (NativePromptTrace::ShouldInstrumentEePc(pc))
		{
			NativePromptTrace::Process().Observe(cpuRegs.GPR.n.a0.UL[0], cpuRegs.GPR.n.a1.UL[0],
				GuestObjects::ReadBytes);
		}
		if (NativeMeshBoundsTrace::ShouldInstrumentEePc(pc))
		{
			NativeMeshBoundsTrace& mesh_bounds = NativeMeshBoundsTrace::Process();
			if (pc == NativeMeshBoundsTrace::RenderDisplayDispatchPc)
			{
				mesh_bounds.ObserveRenderDispatch(cpuRegs.GPR.n.a0.UL[0], cpuRegs.GPR.n.s0.UL[0],
					cpuRegs.GPR.n.t9.UL[0], GuestObjects::ReadBytes);
			}
			else if (pc == NativeMeshBoundsTrace::ProcessVertsTranslatePc ||
					 pc == NativeMeshBoundsTrace::ProcessVertsSkinnedTranslatePc)
			{
				mesh_bounds.ObserveProcessVertsTranslate(cpuRegs.GPR.n.sp.UL[0],
					GuestObjects::ReadBytes);
			}
			else
			{
				mesh_bounds.ObserveGetMatrixRect(cpuRegs.GPR.n.s3.UL[0], cpuRegs.GPR.n.sp.UL[0],
					GuestObjects::ReadBytes);
			}
		}
		if (pc == MissionHud::RenderNodePc)
		{
			NativeWideView::Process().BeginNode(cpuRegs.GPR.n.s0.UL[0], NativeWideView::Guest::Live());
			DecorFog::Process().BeginNode(cpuRegs.GPR.n.s0.UL[0]);
		}
		if (pc == MissionHud::RenderNodePc && (MissionHud::Process().Replaces(cpuRegs.GPR.n.s0.UL[0], MissionHud::Guest::Live()) || ControlsPage::Process().Replaces(cpuRegs.GPR.n.s0.UL[0]) || PadControlsPage::Process().Replaces(cpuRegs.GPR.n.s0.UL[0]) || SettingsPage::Process().Replaces(cpuRegs.GPR.n.s0.UL[0])))
		{
			cpuRegs.GPR.n.t9.UD[0] = MissionHud::RenderNothing;
		}
		if (pc == MissionHud::RenderNodePc)
		{
			if (const auto drawn = MissionPortraits::Process().BeginRender(MissionPortraits::Guest::Live(), cpuRegs.GPR.n.s0.UL[0]))
			{
				cpuRegs.GPR.n.a0.UD[0] = drawn->instance;
				cpuRegs.GPR.n.s0.UD[0] = drawn->node;
			}
		}
		if (pc == OverPicture::BeginLayerPc)
			OverPicture::Process().BeginLayer(cpuRegs.GPR.n.a1.UL[0], OverPicture::Guest::Live());
		if (pc == MissionPortraits::RenderReturnPc)
		{
			MissionPortraits::Process().EndRender(MissionPortraits::Guest::Live());
			DecorFog::Process().EndNode();
		}
		if (pc == NativeDragSelect::GrowBoxReturnPc)
		{
			NativeDragSelect::Process().ObserveGrowBox(NativeDragSelect::Access::Guest());
		}
		if (pc == NativeStatPanel::HoverResultPc)
		{
			NativeStatPanel::ObserveHoverResult(cpuRegs.GPR.n.sp.UL[0], NativeStatPanel::Access::Guest());
		}
		if (pc == NativeTbdText::SetupPublicsExit)
		{
			NativeTbdText::Process().ObserveSetupPublicsExit();
		}
		if (pc == NativeTbdText::DrawnTextPc)
		{
			if (const std::optional<u32> now = NativeTbdText::Process().InPlaceOf(cpuRegs.GPR.n.t6.UL[0], NativeTbdText::Access::Guest()))
				cpuRegs.GPR.n.t6.UD[0] = *now;
			// Where the next letter goes, and the next line.
			const float shift = NativeTbdText::Process().CentreShift(cpuRegs.GPR.n.t6.UL[0], cpuRegs.GPR.n.v1.UL[0], NativeTbdText::Access::Guest());
			fpuRegs.fpr[2].f += shift;
			fpuRegs.fpr[3].f += shift;
			s_keyed_text = NativeTbdText::Process().KeysIn(cpuRegs.GPR.n.t6.UL[0], NativeTbdText::Access::Guest());
		}
		if (pc == NativeDrawnItems::TextLettersPc)
		{
			const NativeDrawnItems::Text text{
				.font = cpuRegs.GPR.n.v1.UL[0],
				.origin = cpuRegs.GPR.n.a3.UL[0],
				.letters = cpuRegs.GPR.n.sp.UL[0] + NativeDrawnItems::LettersStackOffset,
				.letters_end = cpuRegs.GPR.n.t9.UL[0],
			};
			if (!InputLayout::Process().IsController())
			{
				NativePromptGap::MakeRoom(text, NativePromptPlacement::Process().Capture(),
					NativePromptOverlay::Process().ConfirmCapWidth(), NativePromptGap::Access::Guest());
			}
			NativeDrawnItems::Process().ObserveLabel(cpuRegs.GPR.n.a1.UL[0], text, GuestObjects::ReadBytes);
			const SharpText::Guest guest = SharpText::Guest::Live();
			SharpText::Process().BeginText(text.letters, text.letters_end, text.font, guest,
				TextKeys::Place(s_keyed_text.text, s_keyed_text.keys, text.letters, text.letters_end, text.font, guest));
		}
		if (pc == NativePromptPlacement::GetMatrixRectReturnPc)
		{
			ObservePicture(cpuRegs.GPR.n.s3.UL[0], cpuRegs.GPR.n.sp.UL[0]);
			NativePromptPlacement::Process().ObserveGetMatrixRect(cpuRegs.GPR.n.s3.UL[0], cpuRegs.GPR.n.sp.UL[0],
				GuestObjects::ReadBytes);
		}
		else if (pc == NativePromptPlacement::FrameKickPc)
		{
			// They read the window slots as the guest wrote them, so before the wide view.
			NativeDrawnItems::Process().FinishFrame(GuestObjects::ReadBytes);
			NativePromptPlacement::Process().ObserveFrameKick(GuestObjects::ReadBytes);
			// The frame just made was narrowed by this; the next may not be.
			const float narrowing = NativeWideView::Process().Narrowing();
			NativeWideView::Process().EndFrame(NativeWideView::Guest::Live());
			DecorFog::Process().EndFrame();
			MenuPanels::Process().EndFrame(MenuPanels::Guest::Live());
			SharpText::Process().EndFrame(SharpText::Guest::Live(), narrowing);
			OverPicture::Process().Take(TutorialsDone::Find(MissionHud::Guest::Live().read, NativeDrawnItems::Process().Capture(), NativePromptPlacement::Process().Capture().framebuffer_width,
				NativePromptPlacement::Process().Capture().framebuffer_height));
			OverPicture::Process().EndFrame(MissionHud::Process().IsShown(), OverPicture::Guest::Live());
		}
		else if (pc == NativeWideView::SpritePacketPc)
		{
			NativeWideView::Process().NarrowSprites(
				cpuRegs.GPR.n.s2.UL[0], cpuRegs.GPR.n.s4.UL[0], NativeWideView::Guest::Live());
			SharpText::Process().TakeLetters(
				cpuRegs.GPR.n.s2.UL[0], cpuRegs.GPR.n.s4.UL[0], cpuRegs.GPR.n.s5.UL[0], cpuRegs.GPR.n.s7.UL[0], SharpText::Guest::Live());
		}
		else if (pc == NativeWideView::ShapePc)
		{
			NativeWideView::Process().NarrowShape(cpuRegs.GPR.n.sp.UL[0], NativeWideView::Guest::Live());
		}
		else if (pc == DecorFog::LightPc)
		{
			if (const std::optional<u32> light = DecorFog::Process().LightFor(cpuRegs.GPR.n.sp.UL[0], cpuRegs.GPR.n.s2.UL[0]))
				cpuRegs.GPR.n.s2.UD[0] = *light;
		}
		else if (pc == NativeWideView::MeshPc)
		{
			NativeWideView::Process().NarrowMesh(cpuRegs.GPR.n.s4.UL[0], cpuRegs.GPR.n.sp.UL[0], NativeWideView::Guest::Live());
			MissionPortraits::Process().Light(MissionPortraits::Guest::Live(), cpuRegs.GPR.n.s4.UL[0]);
			if (NativePromptPlacement::Process().Replaces(cpuRegs.GPR.n.s4.UL[0]))
				MenuPanels::Hide(cpuRegs.GPR.n.sp.UL[0], MenuPanels::Guest::Live());
			MenuPanels::Process().Take(cpuRegs.GPR.n.s4.UL[0], fpuRegs.fpr[MenuPanels::PoseRegister].f, cpuRegs.GPR.n.sp.UL[0], MenuPanels::Guest::Live());
		}
		else if (pc == NativeWideView::BriefingPicturePc || pc == NativeWideView::BriefingPictureEndPc)
		{
			NativeWideView::Process().SetBriefingPicture(pc == NativeWideView::BriefingPicturePc);
		}
	}
} // namespace AVPE::NativeEeExecutionHooks
