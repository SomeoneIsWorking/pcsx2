// Where moving objects are drawn between two turns of the game's rules. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "common/Pcsx2Defs.h"

#include <array>
#include <functional>
#include <unordered_map>
#include <unordered_set>

namespace AVPE
{
	// An object that the rules moved is drawn on its way from where it stood a turn ago.
	// Its own place is back before the rules go on.
	class DrawnPlaces final
	{
	public:
		struct Guest
		{
			std::function<bool(u32 address, void* destination, u32 size)> read;
			std::function<bool(u32 address, const void* source, u32 size)> write;
			std::function<u32(u32 handle)> object;

			static Guest Live();
		};

		// Position, then rotation.
		using Place = std::array<float, 6>;

		static inline constexpr u32 HandleOffset = 0x18;
		static inline constexpr u32 PlaceOffset = 0x40;

		// Where an object gets another place, itself in a0.
		static inline constexpr std::array MovePcs{
			Symbol::SetPos__9GPhysicalFRC7CVector,
			Symbol::SetRot__9GPhysicalFRC7CVector,
			Symbol::SetPosRot__9GPhysicalFRC7CVectorRC7CVector,
		};
		// Where an object with a place is made, itself in a0.
		static inline constexpr u32 MadePc = Symbol::__ct__7GPosRotFv;
		// Where the objects are saved and where a save is loaded over them.
		static inline constexpr u32 SavePc = Symbol::SaveAll__7GObjectFR15CLoadSaveBuffer;
		static inline constexpr u32 LoadPc = Symbol::LoadGame__8CProfileFi;
		static inline constexpr u32 DrawPc = Symbol::CRenderer_Process_begin_frame;

		static constexpr bool ShouldInstrumentEePc(const u32 pc)
		{
			return pc == DrawPc || pc == MadePc || pc == SavePc || pc == LoadPc || pc == MovePcs[0] || pc == MovePcs[1] || pc == MovePcs[2];
		}

		// Farther than anything walks or flies in a turn: put somewhere else.
		static inline constexpr float Leap = 5.0f;

		// EE thread, all of it. The rules' turn begins: every object is where they left it.
		void BeginTurn(const Guest& guest);
		// A new object is about to get its first place, which is no way from anywhere.
		void Made(u32 object);
		// The rules are about to give the object another place.
		void Move(const Guest& guest, u32 object);
		// Draws what they moved this far on its way, from 0 to 1.
		void Draw(const Guest& guest, float part);
		// The rules' places are back, and nothing is on its way: before a save or a load too.
		void Forget(const Guest& guest);

		static DrawnPlaces& Process();

	private:
		struct Way
		{
			u32 handle = 0;
			Place from{};
			Place to{};
			Place drawn{};
			bool is_drawn = false;
		};

		bool PutBack(const Guest& guest, u32 object, Way* way);

		// Made in this turn and in the one before.
		std::unordered_set<u32> m_new;
		std::unordered_set<u32> m_newer;
		// By object.
		std::unordered_map<u32, Way> m_ways;
	};
} // namespace AVPE
