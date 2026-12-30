// Makes the game draw a fighter's new drawing where it draws one of his pictures. Fork-local.

#pragma once

#include "CVS2/PicturePack.h"

#include <array>
#include <atomic>
#include <optional>
#include <string>
#include <vector>

class SaveStateBase;

namespace CVS2
{
	// For the time of the game's own drawing routine the picture in its memory is another one: a single small tile, stretched over
	// the picture's place, that only says which drawing is meant. The game itself gives it its order, colours, tint, blending, facing
	// and scale; PictureTextures puts the drawing in the tile's place. A picture of several palettes gets a tile for each.
	class PictureSwap final
	{
	public:
		// What a tile says, in the first of its bytes.
		struct Tag
		{
			std::array<char, 8> name;
			u32 entry;
			u32 palette;
		};
		static constexpr std::array<char, 8> TagName{'C', 'V', 'S', '2', 'p', 'i', 'c', 't'};
		static constexpr u32 TileSide = 16;

		// Before the game starts.
		std::optional<std::string> Use(const std::string& path) { return m_pack.Open(path); }
		const PicturePack& Pack() const { return m_pack; }
		// Any thread; what is drawn from then on follows it.
		void TurnOn(bool on) { m_on.store(on, std::memory_order_relaxed); }
		bool IsOn() const { return m_on.load(std::memory_order_relaxed); }
		// Of pictures the game drew: with a new drawing, and without one.
		u32 Swapped() const { return m_swapped.load(std::memory_order_relaxed); }
		u32 Kept() const { return m_kept.load(std::memory_order_relaxed); }

		// Whether the game's instruction at `pc` is one of the two that call Step.
		static bool IsStep(u32 pc);
		// The game's thread, as it is about to run that instruction.
		static void Step(u32 pc);
		// A state may be saved in the midst of the routine.
		void Freeze(SaveStateBase& state);

		static PictureSwap& Process();

	private:
		struct Patch
		{
			u32 address;
			std::vector<u8> before;
		};

		void Begin();
		void End();
		bool Write(u32 address, const void* bytes, u32 size);

		PicturePack m_pack;
		std::vector<Patch> m_patches;
		std::atomic_bool m_on{true};
		std::atomic<u32> m_swapped{0};
		std::atomic<u32> m_kept{0};
	};
} // namespace CVS2
