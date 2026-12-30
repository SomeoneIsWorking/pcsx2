// Makes the game draw a fighter's finer picture where it draws one of his own. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include "finer/Workshop.h"

#include <array>
#include <atomic>
#include <memory>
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
			cvs2::finer::SpriteSet::Identity set;
			u32 place;
			u32 palette;
		};
		static constexpr std::array<char, 8> TagName{'C', 'V', 'S', '2', 'p', 'i', 'c', 't'};
		static constexpr u32 TileSide = 16;

		// Before the game starts; without it the game keeps its own pictures. They are kept in `folder`.
		void Start(const std::string& folder);
		// After the game has ended.
		void Stop() { m_workshop.reset(); }
		// Any thread. Null when there are none.
		std::shared_ptr<const cvs2::finer::FinerSet> Find(cvs2::finer::SpriteSet::Identity set) const;
		// Any thread; what is drawn from then on follows it.
		void TurnOn(bool on) { m_on.store(on, std::memory_order_relaxed); }
		bool IsOn() const { return m_on.load(std::memory_order_relaxed); }
		// Of pictures the game drew: with a new drawing, and without one.
		u32 Swapped() const { return m_swapped.load(std::memory_order_relaxed); }
		u32 Kept() const { return m_kept.load(std::memory_order_relaxed); }

		// Whether the game's instruction at `pc` is one of those that call Step.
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

		using SetIdentity = cvs2::finer::SpriteSet::Identity;
		// A set the game draws from.
		struct Drawn
		{
			SetIdentity set;
			u32 frame;
			bool finer;
		};

		// The finer pictures to draw a set's with. They come in only while the game draws none of it, so that no move changes its look.
		std::shared_ptr<const cvs2::finer::FinerSet> Choose(SetIdentity set);
		// Asks for the finer pictures of the set at that address.
		void Take(u32 address);
		// The game's loader makes its next step. A fighter's set is there seconds before he is drawn.
		void WatchLoader();
		void Begin();
		void End();
		bool Write(u32 address, const void* bytes, u32 size);

		std::unique_ptr<cvs2::finer::Workshop> m_workshop;
		std::vector<Drawn> m_drawn;
		std::vector<Patch> m_patches;
		std::atomic_bool m_on{true};
		std::atomic<u32> m_swapped{0};
		std::atomic<u32> m_kept{0};
	};
} // namespace CVS2
