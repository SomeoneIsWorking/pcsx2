// The game loads and saves without asking or telling the player about memory cards. Fork-local.

#include "CVS2/SilentSaves.h"

#include "CVS2/SaveCard.h"

#include "Memory.h"
#include "R5900.h"
#include "vtlb.h"

#include "slus_202_46_symbols.hpp"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace CVS2
{
	namespace
	{
		namespace Game = Symbols::slus_202_46;

		struct StepAt
		{
			u32 pc;
			u32 code;
		};
		constexpr std::array<StepAt, 14> Steps{{
			{Game::auto_load, 0x8f83a900},
			{Game::auto_load_disp, 0x27bdff50},
			{Game::yes_no_check, 0x27bdffc0},
			{Game::AutoSave, 0x27bdffe0},
			{Game::auto_save08, 0x27bdfff0},
			{Game::auto_mes_disp, 0x27bdff50},
			{Game::auto_save_window, 0x27bdff50},
			{Game::memory_card_move, 0x27bdffd0},
			{Game::mc_card_set01, 0x27bdffc0},
			{Game::mc_card_yn_set, 0x27bdffe0},
			{Game::mc_mes_disp, 0x27bdff80},
			{Game::screen_fade_set, 0x27bdfff0},
			{Game::replay_save_move, 0x27bdffe0},
			{Game::gr_mes_disp, 0x27bdff90},
		}};

		constexpr u32 SizeOfCardMove = 0xac8;

		// In the work Sys points at.
		constexpr u32 LoadState = 0x02;
		constexpr u32 ReplayState = 0x05;
		constexpr u32 SaveState = 0x06;
		constexpr u32 Wait = 0x08;
		constexpr u32 FirstWait = 0x0c;
		constexpr u32 CardState = 0x10;
		constexpr u32 CardWait = 0x12;
		constexpr u32 CardStep = 0x16;
		constexpr u32 Busy = 0x42;
		constexpr u32 Slot = 0x4a;
		constexpr u32 Pulled = 0x4b;

		constexpr u32 AutoSaveIsOn = Game::CS_Option_Work + 0x06;
		constexpr u32 CardSlot = Game::mc_w + 1;
		constexpr u32 CardKind = Game::mc_w + 2;
		constexpr u32 CardResult = Game::mc_w + 3;

		// The kinds of memory_card_move, without the lowest four bits, which are 0 for loading.
		constexpr u32 SystemFile = 0x00;
		constexpr u32 Replays = 0x10;
		constexpr u32 Colors = 0x20;
		constexpr u32 OtherColors = 0x30;
		constexpr u32 Grooves = 0x60;

		// The first message of auto_mes_disp that is no card's: what the player has won.
		constexpr u32 FirstPrize = 0x0e;
		// yes_no_check's questions with another answer than a failure's, "go on without".
		constexpr u32 AskFormat = 0x07;
		constexpr u32 LoadFailed = 0x08;
		constexpr u32 AskCreate = 0x0a;

		// The memory card screen's message that is no failure.
		constexpr u32 NoReplays = 0x14;

		struct Line
		{
			u32 at;
			u32 size;
			std::string_view text;
		};
		// The menu's line about EDIT warns of a card without a system file.
		constexpr std::array<Line, 3> EditLines{{
			{0x003cb2c0, 0x30, "Edit the color and the name of a"},
			{0x003cb2f0, 0x30, "character, or customize a Groove"},
			{0x003cb320, 0x20, "here."},
		}};

		u32 SysAt(const u32 offset)
		{
			return memRead32(Game::Sys) + offset;
		}

		void Return(const u32 value)
		{
			cpuRegs.GPR.n.v0.SD[0] = static_cast<s32>(value);
			cpuRegs.pc = cpuRegs.GPR.n.ra.UL[0];
		}

		// The first two lines of one of the game's own messages.
		std::string Message(const u32 table, const u32 number)
		{
			std::string text;
			const u32 lines = memRead32(table + number * 4);
			for (u32 line = 0; line < 2; ++line)
			{
				if (line != 0)
					text += ' ';
				const u32 at = memRead32(lines + line * 4);
				for (u32 i = 0; i < 80 && memRead8(at + i) != 0; ++i)
					text += static_cast<char>(memRead8(at + i));
			}
			return text;
		}

		SilentSaves s_process_silent_saves;
	} // namespace

	bool SilentSaves::IsStep(const u32 pc)
	{
		return std::any_of(Steps.begin(), Steps.end(), [pc](const StepAt& step) { return step.pc == pc && memRead32(pc) == step.code; });
	}

	SilentSaves& SilentSaves::Process()
	{
		return s_process_silent_saves;
	}

	void SilentSaves::Step(const u32 pc)
	{
		switch (pc)
		{
			case Game::auto_load:
				LoadAtStart();
				break;
			case Game::yes_no_check:
				AnswerAtStart();
				break;
			case Game::AutoSave:
				SaveByItself();
				break;
			case Game::auto_save08:
				EndFailedSave();
				break;
			case Game::auto_mes_disp:
				if (cpuRegs.GPR.n.a0.UC[0] < FirstPrize)
					Return(0);
				break;
			case Game::auto_save_window:
				if (memRead8(SysAt(SaveState)) != 0x0c)
					Return(0);
				break;
			case Game::memory_card_move:
				MoveCardScreen();
				break;
			case Game::screen_fade_set:
				SetFade();
				break;
			case Game::replay_save_move:
				// Saved: it would wait for a button under the message that says so.
				if (memRead8(SysAt(ReplayState)) == 11)
				{
					memWrite8(SysAt(ReplayState), 13);
					memWrite8(Game::gr_jump_f, 1);
				}
				break;
			case Game::gr_mes_disp:
				ShowReplayText();
				break;
			default:
				// The card screens' pictures and texts.
				Return(0);
				break;
		}
	}

	void SilentSaves::LoadAtStart()
	{
		switch (memRead8(SysAt(LoadState)))
		{
			case 0x00:
				// Off in a new system file otherwise. What a loaded one says stays.
				memWrite8(AutoSaveIsOn, 1);
				for (const Line& line : EditLines)
				{
					for (u32 i = 0; i < line.size; ++i)
						memWrite8(line.at + i, i < line.text.size() ? line.text[i] : 0);
				}
				break;
			case 0x14:
				memWrite16(SysAt(FirstWait), 0);
				break;
			case 0x05:
				lucent::info("cvs2-saves", "system file loaded");
				memWrite16(SysAt(Wait), 1);
				break;
			case 0x0b:
				lucent::info("cvs2-saves", "system file made");
				memWrite16(SysAt(Wait), 1);
				break;
			case 0x10:
				memWrite8(SysAt(Slot), 0);
				break;
			default:
				break;
		}
	}

	void SilentSaves::AnswerAtStart()
	{
		const u32 question = cpuRegs.GPR.n.a0.UL[0];
		if (question != AskCreate)
			lucent::error("cvs2-saves", "at the start: {}", Message(Game::auto_msg_tbl, question));
		if (question == LoadFailed)
			SaveCard::KeepUnreadable();
		Return(question == AskFormat ? 2 : 1);
	}

	void SilentSaves::SaveByItself()
	{
		switch (memRead8(SysAt(SaveState)))
		{
			case 0x00:
				memWrite8(SysAt(Slot), 0);
				memWrite8(SysAt(Pulled), 0);
				break;
			case 0x01:
				memWrite16(SysAt(Wait), 0);
				break;
			case 0x0b:
				lucent::info("cvs2-saves", "system file saved");
				memWrite16(SysAt(Wait), 1);
				break;
			default:
				break;
		}
	}

	void SilentSaves::EndFailedSave()
	{
		// The game would switch its saving off here.
		lucent::error("cvs2-saves", "not saved: {}", Message(Game::auto_mes_tbl, memRead8(Game::msg_no)));
		memWrite8(SysAt(Busy), 0);
		Return(0);
	}

	void SilentSaves::MoveCardScreen()
	{
		const u32 kind = memRead8(CardKind) & 0xf0u;
		const bool saves = (memRead8(CardKind) & 0x0fu) != 0;
		const auto begin = [] {
			memWrite16(SysAt(CardState), 5);
			memWrite16(SysAt(CardStep), 0);
			memWrite8(Game::mc_yn_f, 0xff);
			memWrite8(CardSlot, 0);
		};
		switch (memRead16(SysAt(CardState)))
		{
			case 2:
				if (memRead32(Game::mc_vm_f) != 0)
					begin();
				else
				{
					memWrite8(Game::mc_mes_no, 2);
					FailCardScreen();
				}
				break;
			case 3:
			case 4:
				begin();
				break;
			case 5:
			{
				const u16 step = memRead16(SysAt(CardStep));
				if (saves && step == 2 && kind != Replays)
				{
					// Save over what is there: yes.
					const bool reads_first = kind == Colors || kind == OtherColors || kind == Grooves;
					memWrite16(SysAt(CardStep), reads_first ? 0x14 : 0x0a);
					memWrite8(SysAt(Busy), 1);
					memWrite32(Game::vms_routine, 0);
					memWrite8(Game::mc_yn_f, 0xff);
				}
				else if (saves && step == 3)
				{
					memWrite8(Game::mc_mes_no, 0x27);
					FailCardScreen();
				}
				break;
			}
			case 6:
			case 7:
				FailCardScreen();
				break;
			case 8:
				lucent::info("cvs2-saves", "{} {:#x}", saves ? "saved, kind" : "loaded, kind", kind);
				if (kind == SystemFile)
				{
					memWrite8(SysAt(Pulled), 0);
					memWrite8(SysAt(Slot), memRead8(CardSlot));
				}
				memWrite8(CardResult, 1);
				memWrite16(SysAt(CardState), 11);
				break;
			case 9:
			case 10:
				memWrite16(SysAt(CardState), 11);
				break;
			case 12:
				// It darkens the screen when 0x20 frames are left and ends with the last.
				memWrite16(SysAt(CardWait), memRead16(SysAt(CardWait)) > 0x20 ? 0x20 : 1);
				break;
			default:
				break;
		}
	}

	void SilentSaves::FailCardScreen()
	{
		const u32 message = memRead8(Game::mc_mes_no);
		if (message == NoReplays)
			lucent::info("cvs2-saves", "no replay to show");
		else
			lucent::error("cvs2-saves", "not {}: {}", (memRead8(CardKind) & 0x0fu) != 0 ? "saved" : "loaded", Message(Game::menu_mes_tbl_003BA4A0, message));
		memWrite16(SysAt(CardState), 11);
		memWrite8(Game::mc_ng_f, 1);
		memWrite8(CardResult, 0xff);
	}

	void SilentSaves::SetFade()
	{
		const u32 caller = cpuRegs.GPR.n.ra.UL[0];
		if (caller < Game::memory_card_move || caller >= Game::memory_card_move + SizeOfCardMove)
			return;
		// Nothing to see in there: it stays dark, at once.
		if (cpuRegs.GPR.n.a2.UL[0] == 0)
			Return(0);
		else
			cpuRegs.GPR.n.a1.UD[0] = 1;
	}

	void SilentSaves::ShowReplayText()
	{
		const u32 text = memRead8(Game::gr_mes_no);
		const bool is_new = text != m_replay_text;
		m_replay_text = text;
		switch (text)
		{
			// "Do not remove the memory card" while it saves or loads.
			case 0x08:
			case 0x0e:
				Return(0);
				break;
			case 0x0a:
			case 0x0c:
			case 0x15:
			case 0x17:
			case 0x18:
				if (is_new)
					lucent::error("cvs2-saves", "replay: {}", Message(Game::menu_mes_tbl_003BB980, text));
				break;
			default:
				break;
		}
	}
} // namespace CVS2
