// Makes the game draw a fighter's finer picture where it draws one of his own. Fork-local.

#include "CVS2/PictureSwap.h"

#include "Counters.h"
#include "Memory.h"
#include "R5900.h"
#include "SaveState.h"

#include "slus_202_46_symbols.hpp"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>

namespace CVS2
{
	using cvs2::finer::FinerSet;
	using cvs2::finer::SpriteSet;

	namespace
	{
		// In flTransSS: the set's addresses are known and nothing of the picture was read yet; and its last part is drawn.
		constexpr u32 PictureIsKnown = Symbols::slus_202_46::flTransSS + 0xd4;
		constexpr u32 PictureIsDrawn = Symbols::slus_202_46::flTransSS + 0xd60;
		constexpr u32 SetIsTaken = Symbols::slus_202_46::flCreateSSHandle;
		constexpr u32 SetIsTakenCode = 0x27bdfe80; // addiu sp, sp, -0x180
		constexpr u32 LoaderSteps = Symbols::slus_202_46::LoadTask;
		constexpr u32 LoaderStepsCode = 0x27bdffd0; // addiu sp, sp, -0x30
		constexpr u32 PictureIsKnownCode = 0xafa2010c; // sw v0, 0x10c(sp)
		constexpr u32 PictureIsDrawnCode = 0x24020001; // li v0, 1

		// The loader (LoadTask): its queue's place, its step, and the step at which a file is read.
		constexpr u32 LoaderPlace = Symbols::slus_202_46::load_w;
		constexpr u32 LoaderStep = Symbols::slus_202_46::load_w + 4;
		constexpr u32 LoaderPlaces = 32;
		constexpr u32 LoaderPlaceBytes = 16;
		constexpr u32 FileIsRead = 4;
		// The sets among the disc's files (docs/formats.md of the port).
		constexpr u32 FirstSetFile = 349;
		constexpr u32 FilesOfFighter = 3;
		constexpr u32 Fighters = 48;

		// Its variables at that point.
		constexpr u32 PiecesOnStack = 0x170;

		// A sprite set (docs/formats.md of the port).
		constexpr u32 PiecesAt = 0x20;
		constexpr u32 PicturesAtWord = 0xc;
		constexpr u32 PalettesAtWord = 0x14;

		struct Part
		{
			s16 left_step;
			s16 up_step;
			u16 flags;
			s16 piece;
		};
		static_assert(sizeof(Part) == 8);

		// No set has as many pieces, so these numbers are free in the game's tile cache, which goes by the piece's number.
		constexpr u32 FirstFreePiece = 0x4000;
		constexpr u32 MostPictures = 0x1000;
		constexpr u32 MostPalettes = 4;
		// Without a picture of a fighter before he counts as gone.
		constexpr u32 FramesAway = 10;
		// Inside the packed pieces of every set, behind the offsets of the free numbers.
		constexpr u32 TilesAt = 0x20000;

		constexpr u32 TileBytes = PictureSwap::TileSide * PictureSwap::TileSide / 2;
		// lz_ext3: a flag byte before each eight bytes; none is a copy.
		constexpr u32 PackedTile = 4 + TileBytes + TileBytes / 8;

		std::array<u8, PackedTile> MakeTile(const PictureSwap::Tag& tag)
		{
			std::array<u8, TileBytes> plain{};
			std::memcpy(plain.data(), &tag, sizeof(tag));
			std::array<u8, PackedTile> tile{};
			std::fill_n(tile.begin(), 4, static_cast<u8>(PictureSwap::TileSide / 8));
			for (u32 group = 0; group < TileBytes / 8; group++)
				std::copy_n(plain.begin() + group * 8, 8, tile.begin() + 4 + group * 9 + 1);
			return tile;
		}

		PictureSwap s_process_picture_swap;
	} // namespace

	bool PictureSwap::IsStep(const u32 pc)
	{
		return (pc == SetIsTaken && memRead32(pc) == SetIsTakenCode) || (pc == LoaderSteps && memRead32(pc) == LoaderStepsCode) || (pc == PictureIsKnown && memRead32(pc) == PictureIsKnownCode) || (pc == PictureIsDrawn && memRead32(pc) == PictureIsDrawnCode);
	}

	void PictureSwap::Step(const u32 pc)
	{
		if (pc == SetIsTaken)
			Process().Take(cpuRegs.GPR.n.a0.UL[0]);
		else if (pc == LoaderSteps)
			Process().WatchLoader();
		else if (pc == PictureIsKnown)
			Process().Begin();
		else
			Process().End();
	}

	bool PictureSwap::Write(const u32 address, const void* const bytes, const u32 size)
	{
		Patch patch{address, std::vector<u8>(size)};
		if (!vtlb_memSafeReadBytes(address, patch.before.data(), size) || !vtlb_memSafeWriteBytes(address, bytes, size))
			return false;
		m_patches.push_back(std::move(patch));
		return true;
	}

	void PictureSwap::Start(const std::string& folder)
	{
		m_workshop = std::make_unique<cvs2::finer::Workshop>(std::filesystem::path(folder), cvs2::finer::Workshop::SpareThreads());
	}

	std::shared_ptr<const cvs2::finer::FinerSet> PictureSwap::Find(const SpriteSet::Identity set) const
	{
		return m_workshop ? m_workshop->Find(set) : nullptr;
	}

	std::shared_ptr<const FinerSet> PictureSwap::Choose(const SpriteSet::Identity set)
	{
		if (!m_workshop)
			return nullptr;
		const u32 frame = g_FrameCount;
		auto drawn = std::find_if(m_drawn.begin(), m_drawn.end(), [&set](const Drawn& other) { return other.set == set; });
		if (drawn == m_drawn.end() || frame - drawn->frame > FramesAway)
		{
			if (drawn != m_drawn.end())
				m_drawn.erase(drawn);
			drawn = m_drawn.insert(m_drawn.end(), {set, frame, Find(set) != nullptr});
			lucent::info("cvs2", "a fighter comes in, with {} pictures", drawn->finer ? "finer" : "the game's own");
		}
		drawn->frame = frame;
		return drawn->finer ? Find(set) : nullptr;
	}

	void PictureSwap::WatchLoader()
	{
		if (!m_workshop || memRead8(LoaderStep) != FileIsRead)
			return;
		const u32 place = Symbols::slus_202_46::LoadQArea + memRead16(LoaderPlace) % LoaderPlaces * LoaderPlaceBytes;
		const u32 file = memRead32(place) - FirstSetFile;
		if (file < Fighters * FilesOfFighter && file % FilesOfFighter == 0)
			Take(memRead32(place + 4));
	}

	void PictureSwap::Take(const u32 address)
	{
		if (!m_workshop)
			return;
		std::array<u8, PiecesAt> start;
		if (!vtlb_memSafeReadBytes(address, start.data(), sizeof(start)))
			return;
		std::vector<u8> set(SpriteSet::SizeOf(start).value_or(0));
		if (!set.empty() && vtlb_memSafeReadBytes(address, set.data(), static_cast<u32>(set.size())))
			m_workshop->Ask(set);
	}

	void PictureSwap::Begin()
	{
		m_patches.clear();
		if (!IsOn())
			return;
		const u32 pictures = cpuRegs.GPR.n.s1.UL[0];
		const u32 number = cpuRegs.GPR.n.s3.UL[0];
		const u32 matrix = cpuRegs.GPR.n.s8.UL[0];
		const u32 pieces = memRead32(cpuRegs.GPR.n.sp.UL[0] + PiecesOnStack);
		const u32 set = pieces - PiecesAt;
		const SpriteSet::Identity which{memRead32(set + PicturesAtWord), memRead32(set + PalettesAtWord)};
		const std::shared_ptr<const FinerSet> finer = number < MostPictures && memRead32(set + 4) == PiecesAt ? Choose(which) : nullptr;
		const std::optional<u32> place = finer ? finer->Find(number) : std::nullopt;
		const std::optional<FinerSet::Picture> picture = place ? finer->At(*place) : std::nullopt;
		const u32 parts_at = pictures + memRead32(pictures + number * 4);
		const int tiles = picture ? std::popcount(picture->palettes) : 0;
		if (tiles == 0 || tiles > static_cast<int>(MostPalettes) || static_cast<s16>(memRead16(parts_at)) < tiles)
		{
			m_kept.fetch_add(1, std::memory_order_relaxed);
			return;
		}

		std::array<u8, 2 + MostPalettes * sizeof(Part)> parts{};
		const s16 count = static_cast<s16>(tiles);
		std::memcpy(parts.data(), &count, sizeof(count));
		bool written = true;
		u32 tile = 0;
		for (u32 palettes = picture->palettes; palettes != 0; palettes &= palettes - 1, tile++)
		{
			const u32 palette = static_cast<u32>(std::countr_zero(palettes));
			const u32 piece = FirstFreePiece + number * MostPalettes + tile;
			const Part part{0, 0, static_cast<u16>(palette << 4), static_cast<s16>(piece)};
			std::memcpy(parts.data() + sizeof(count) + tile * sizeof(Part), &part, sizeof(part));
			const std::array<u8, PackedTile> packed = MakeTile({TagName, which, *place, palette});
			const u32 packed_at = TilesAt + tile * PackedTile;
			written = written && Write(pieces + packed_at, packed.data(), PackedTile) && Write(pieces + piece * 4, &packed_at, sizeof(packed_at));
		}
		written = written && Write(parts_at, parts.data(), static_cast<u32>(sizeof(count) + tile * sizeof(Part)));

		// Row vectors: the tile's corners become the picture's, then go where the game wants them.
		std::array<std::array<float, 4>, 4> rows{};
		written = written && vtlb_memSafeReadBytes(matrix, rows.data(), sizeof(rows));
		for (u32 column = 0; column < 2; column++)
		{
			rows[3][column] += picture->left * rows[0][column] + picture->top * rows[1][column];
			rows[0][column] *= static_cast<float>(picture->width) / TileSide;
			rows[1][column] *= static_cast<float>(picture->height) / TileSide;
		}
		written = written && Write(matrix, rows.data(), sizeof(rows));
		if (!written)
		{
			lucent::error("cvs2", "picture {} could not be swapped", number);
			End();
			return;
		}
		m_swapped.fetch_add(1, std::memory_order_relaxed);
	}

	void PictureSwap::End()
	{
		for (auto patch = m_patches.rbegin(); patch != m_patches.rend(); ++patch)
			vtlb_memSafeWriteBytes(patch->address, patch->before.data(), static_cast<u32>(patch->before.size()));
		m_patches.clear();
	}

	void PictureSwap::Freeze(SaveStateBase& state)
	{
		u32 count = static_cast<u32>(m_patches.size());
		state.Freeze(count);
		m_patches.resize(count);
		for (Patch& patch : m_patches)
		{
			u32 size = static_cast<u32>(patch.before.size());
			state.Freeze(patch.address);
			state.Freeze(size);
			patch.before.resize(size);
			state.FreezeMem(patch.before.data(), static_cast<int>(size));
		}
	}

	PictureSwap& PictureSwap::Process()
	{
		return s_process_picture_swap;
	}
} // namespace CVS2
