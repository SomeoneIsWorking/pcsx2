// The packing of the game's saves. Fork-local.

#include "AVPE/SavePacking.h"

#include <algorithm>
#include <array>

namespace AVPE::SavePacking
{
	namespace
	{
		// The mode the game saves with: how many words back a repeat may begin. The bits it leaves free hold the length.
		constexpr u16 Mode = 0x07FF;
		constexpr u32 LengthBits = 5;
		constexpr u32 LongestRun = (1 << LengthBits) - 1;
		constexpr u16 FirstBit = 0x8000;
		// What a token must save to be worth its word.
		constexpr u32 ShortestRun = 2;

		class Tokens
		{
		public:
			explicit Tokens(std::vector<u16>& stream)
				: m_stream(stream)
			{
			}

			void Add(const u16 word, const bool repeat)
			{
				if (m_bit == 0)
				{
					m_control = m_stream.size();
					m_stream.push_back(0);
					m_bit = FirstBit;
				}
				if (repeat)
					m_stream[m_control] |= m_bit;
				m_stream.push_back(word);
				m_bit >>= 1;
			}

		private:
			std::vector<u16>& m_stream;
			size_t m_control = 0;
			u16 m_bit = 0;
		};

		// The places so far by the two words there, the latest first.
		class Places
		{
		public:
			explicit Places(const std::span<const u16> words)
				: m_words(words)
				, m_before(words.size(), None)
			{
				m_latest.fill(None);
			}

			void Add(const u32 at)
			{
				if (at + 1 >= m_words.size())
					return;
				u32& latest = m_latest[RowOf(at)];
				m_before[at] = latest;
				latest = at;
			}
			u32 Latest(const u32 like) const { return like + 1 < m_words.size() ? m_latest[RowOf(like)] : None; }
			u32 Before(const u32 at) const { return m_before[at]; }

			static constexpr u32 None = ~0u;

		private:
			static constexpr u32 RowBits = 13;
			u32 RowOf(const u32 at) const { return ((m_words[at] | (static_cast<u32>(m_words[at + 1]) << 16)) * 0x9E3779B1u) >> (32 - RowBits); }

			std::span<const u16> m_words;
			std::vector<u32> m_before;
			std::array<u32, 1 << RowBits> m_latest{};
		};
	} // namespace

	std::vector<u16> Pack(const std::span<const u16> words)
	{
		std::vector<u16> stream{Mode};
		stream.reserve(words.size() / 2);
		Tokens tokens(stream);
		Places places(words);
		const u32 end = static_cast<u32>(words.size());
		for (u32 next = 0; next < end;)
		{
			u32 length = 0;
			u32 from = 0;
			for (u32 at = places.Latest(next); at != Places::None && next - at <= Mode && length < LongestRun; at = places.Before(at))
			{
				// The game copies a run as a whole, so it ends where the next words begin.
				const u32 most = std::min({LongestRun, next - at, end - next});
				if (most <= length || words[at + length] != words[next + length])
					continue;
				u32 same = 0;
				while (same < most && words[at + same] == words[next + same])
					same++;
				if (same > length)
				{
					length = same;
					from = at;
				}
			}
			const bool repeat = length >= ShortestRun;
			if (repeat)
				tokens.Add(static_cast<u16>(((next - from) << LengthBits) | length), true);
			else
				tokens.Add(words[next], false);
			for (const u32 after = next + (repeat ? length : 1); next < after; next++)
				places.Add(next);
		}
		// A repeat of nothing ends it.
		tokens.Add(0, true);
		return stream;
	}
} // namespace AVPE::SavePacking
