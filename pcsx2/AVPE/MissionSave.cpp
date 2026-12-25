// What a save holds of a mission, written by the PC from a copy of the game's memory. Fork-local.

#include "AVPE/MissionSave.h"

#include "AVPE/SavePacking.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace AVPE::MissionSave
{
	namespace
	{
		// GObject
		constexpr u32 FirstChild = 0x08;
		constexpr u32 Parent = 0x0C;
		constexpr u32 NextChild = 0x10;
		constexpr u32 Handle = 0x18;
		constexpr u32 HandleUses = 0x1A;
		constexpr u32 Identity = 0x1C;
		constexpr u32 Class = 0x24;
		constexpr u32 SaveExVirtual = 0x3C;
		constexpr u16 HandleMark = 0x8000;
		// Its class
		constexpr u32 ClassFlags = 0x14;
		constexpr u32 ClassFields = 0x1C;
		constexpr u32 NeverSaved = 0x04000000;
		constexpr u32 SavedFromTheTop = 0x08000000;
		constexpr u32 FieldSize = 12;

		constexpr u32 TopObject = 0x7FEA419D;
		constexpr u32 InnerObject = 0xBADF00DE;
		constexpr u32 FirstIdentity = 0x11111111;
		constexpr u32 Handles = 0x10000;
		// Far more than there are, should the memory make no sense.
		constexpr u32 MostObjects = 0x10000;
		constexpr u32 MostEntries = 0x100000;

		enum Kind : u8
		{
			ObjectWithDescription = 6,
			Pointer = 7,
			Pointers = 9,
		};
		// What a pointer is saved as: the key of something the level's files hold, or an object's identity.
		constexpr u8 AsKey = 8;
		constexpr u8 AsObject = 4;
		constexpr u8 AsDescription = 0x10;

		class Memory
		{
		public:
			explicit Memory(const std::span<const u8> bytes)
				: m_bytes(bytes)
			{
			}

			template <typename T>
			T At(const u32 address) const
			{
				T value{};
				const std::span<const u8> bytes = Bytes(address, sizeof(T));
				if (!bytes.empty())
					std::memcpy(&value, bytes.data(), sizeof(T));
				return value;
			}
			u32 Word(const u32 address) const { return At<u32>(address); }
			std::span<const u8> Bytes(const u32 address, const u32 count) const
			{
				return static_cast<u64>(address) + count <= m_bytes.size() ? m_bytes.subspan(address, count) : std::span<const u8>{};
			}
			u32 FlagsOf(const u32 object) const { return Word(Word(object + Class) + ClassFlags); }

			template <typename Visit>
			void EachChild(const u32 object, const Visit& visit) const
			{
				u32 seen = 0;
				for (u32 child = Word(object + FirstChild); child != 0 && seen < MostObjects; child = Word(child + NextChild), seen++)
					visit(child);
			}
			template <typename Visit>
			void EachSavedTop(const Visit& visit) const
			{
				EachChild(Symbol::TheFirstObject, [&](const u32 object) {
					if (Word(object + Class) != 0 && (FlagsOf(object) & SavedFromTheTop) != 0)
						visit(object);
				});
			}
			// The object and all in it that are saved, each before what is in it.
			template <typename Visit>
			void EachSaved(const u32 object, const Visit& visit) const
			{
				if ((FlagsOf(object) & NeverSaved) != 0)
					return;
				visit(object);
				EachChild(object, [&](const u32 child) { EachSaved(child, visit); });
			}

		private:
			std::span<const u8> m_bytes;
		};

		class Writer
		{
		public:
			explicit Writer(const std::span<u8> memory)
				: m_copy(memory)
				, m_memory(memory)
			{
				ReadKeys();
				ReadObjects(Symbol::TheFirstObject);
			}

			std::vector<u8> SaveAll()
			{
				const u32 time = m_memory.Word(Symbol::tGameTime__10CGameTimer);
				Put(time);
				PutHandles();
				Put(time);
				m_memory.EachSavedTop([this](const u32 object) {
					Save(object);
					m_memory.EachSaved(object, [this](const u32 saved) { SaveEx(saved); });
				});
				Put(TopObject);
				for (u32 word = 0; word < 5; word++)
					Put(0);
				return std::move(m_out);
			}

		private:
			void Put(const u32 word) { PutBytes({reinterpret_cast<const u8*>(&word), sizeof(word)}); }
			void PutBytes(const std::span<const u8> bytes) { m_out.insert(m_out.end(), bytes.begin(), bytes.end()); }
			void PutFrom(const u32 address, const u32 count = sizeof(u32))
			{
				const std::span<const u8> bytes = m_memory.Bytes(address, count);
				PutBytes(bytes);
				m_out.resize(m_out.size() + count - bytes.size());
			}

			// What the game's symbol table gives for the address of a thing: the first entry of a row counts for it.
			void ReadKeys()
			{
				struct Found
				{
					u32 row;
					u32 value;
				};
				std::unordered_map<u32, Found> found;
				const u32 table = m_memory.Word(Symbol::pSymbolTable__16CTbdFixupManager);
				const u32 rows = std::min(m_memory.Word(table) + 1, MostEntries);
				for (u32 row = 0; row < rows; row++)
				{
					const u32 at = m_memory.Word(table + 4) + row * 12;
					const u32 entries = m_memory.Word(at);
					const u32 count = std::min(m_memory.Word(at + 4) + 1, MostEntries);
					for (u32 entry = entries; entry < entries + count * 12; entry += 12)
					{
						const Found here{row, m_memory.Word(entry + 4)};
						const auto [known, added] = found.try_emplace(m_memory.Word(entry), here);
						if (!added && known->second.value == 0 && known->second.row != row)
							known->second = here;
					}
				}
				for (const auto& [address, key] : found)
				{
					if (key.value != 0)
						m_keys.emplace(address, key.value);
				}
			}
			void ReadObjects(const u32 parent)
			{
				m_memory.EachChild(parent, [this](const u32 object) {
					if (m_objects.size() < MostObjects && m_objects.insert(object).second)
						ReadObjects(object);
				});
			}

			// HandleSaveCheck, then a bit for each handle that is marked.
			void Mark(const u32 object)
			{
				m_memory.EachSaved(object, [this](const u32 saved) {
					if (m_memory.At<u16>(saved + HandleUses) != 0)
						SetHandle(saved, m_memory.At<u16>(saved + Handle) | HandleMark);
				});
			}
			void SetHandle(const u32 object, const u16 handle) { std::memcpy(m_copy.data() + object + Handle, &handle, sizeof(handle)); }
			void PutHandles()
			{
				m_memory.EachSavedTop([this](const u32 object) { Mark(object); });
				u32 bits = 0;
				for (u32 handle = 0; handle < Handles; handle++)
				{
					const u32 object = m_memory.Word(Symbol::TheHandleArray__7GObject + handle * sizeof(u32));
					const u16 marked = object == 0 ? 0 : m_memory.At<u16>(object + Handle);
					if ((marked & HandleMark) != 0)
					{
						SetHandle(object, marked & ~HandleMark);
						bits |= 1u << (handle % 32);
					}
					if (handle % 32 == 31)
						Put(std::exchange(bits, 0));
				}
			}

			u8 PutPointer(const u32 to)
			{
				if (const auto key = m_keys.find(to); to != 0 && key != m_keys.end())
				{
					Put(key->second);
					return AsKey;
				}
				const bool object = to != 0 && m_objects.contains(to);
				Put(object ? m_memory.Word(to + Identity) : 0);
				return object ? AsObject : AsKey;
			}

			void Save(const u32 object)
			{
				if ((m_memory.FlagsOf(object) & NeverSaved) != 0)
					return;
				Put(m_memory.Word(object + Parent) == Symbol::TheFirstObject ? TopObject : InnerObject);
				Put(m_memory.Word(m_memory.Word(object + Class)));
				Put(m_memory.Word(object + Identity));
				Put(m_memory.Word(object + Handle));
				m_memory.EachChild(object, [this](const u32 child) { Save(child); });
				Put(InnerObject);
				for (u32 word = 0; word < 3; word++)
					Put(0);
				const u32 fields = m_memory.Word(m_memory.Word(object + Class) + ClassFields);
				for (u32 field = fields; field != 0 && m_memory.Word(field) != 0; field += FieldSize)
					SaveField(object, field);
			}

			void SaveField(const u32 object, const u32 field)
			{
				const u16 size = m_memory.At<u16>(field + 4);
				const u8 kind = m_memory.At<u8>(field + 6);
				const u32 value = object + m_memory.Word(field + 8);
				if (kind != ObjectWithDescription && kind != Pointer && kind != Pointers)
				{
					PutFrom(value, std::max<u32>(size, sizeof(u32)));
					return;
				}
				Put(m_memory.Word(field));
				Put(size);
				const size_t saved_as = m_out.size() - 1;
				u8 as = 0;
				if (kind == Pointer)
					as = PutPointer(m_memory.Word(value));
				else if (kind == ObjectWithDescription)
				{
					as = AsDescription;
					const u32 to = m_memory.Word(value);
					Put(to == 0 ? 0 : m_memory.Word(to + 4));
				}
				for (u32 at = 0; kind == Pointers && at < size / sizeof(u32); at++)
					as = PutPointer(m_memory.Word(value + at * sizeof(u32)));
				m_out[saved_as] = as;
			}

			// The part each class writes itself.
			void SaveEx(const u32 object)
			{
				switch (m_memory.Word(m_memory.Word(object) + SaveExVirtual))
				{
					case Symbol::SaveEx__5GUnitFR15CLoadSaveBuffer:
						return SaveUnit(object);
					case Symbol::SaveEx__9GHiveNodeFR15CLoadSaveBuffer:
						SaveUnit(object);
						return PutFrom(object + 0xD54);
					case Symbol::SaveEx__13GAlienCarrierFR15CLoadSaveBuffer:
						SaveUnit(object);
						for (u32 slot = 0; slot < std::min(m_memory.Word(object + 0xD84), MostObjects); slot++)
							PutFrom(object + 0xDBC + slot * 0x10 + 8);
						return;
					case Symbol::SaveEx__13GChestBursterFR15CLoadSaveBuffer:
						PutFrom(object + 0x1C0);
						return SaveUnit(object);
					case Symbol::SaveEx__9GDropShipFR15CLoadSaveBuffer:
						Put(StateOf(object));
						return SaveUnit(object);
					case Symbol::SaveEx__7GHuggerFR15CLoadSaveBuffer:
					{
						SaveUnit(object);
						const u32 attached = m_memory.Word(object + 0x110);
						return Put(attached == 0 ? 0 : m_memory.Word(attached + Handle));
					}
					case Symbol::SaveEx__9GObjectAIFR15CLoadSaveBuffer:
						return SaveMessages(object + 0x58);
					case Symbol::SaveEx__8GDropPodFR15CLoadSaveBuffer:
						Put(AnimationTimeOf(object));
						return PutFrom(object + 0x1C0);
					case Symbol::SaveEx__6GAlarmFR15CLoadSaveBuffer:
						SaveUnit(object);
						return SaveAlarms();
					case Symbol::SaveEx__9GFOWSaverFR15CLoadSaveBuffer:
						return SaveFog();
					case Symbol::SaveEx__14GPlayerManagerFR15CLoadSaveBuffer:
						return SavePlayer(object);
					default:
						return;
				}
			}
			void SaveUnit(const u32 object) { Put(AnimationTimeOf(object)); }

			// CRender::DescribeAnimation of animation 0. For one that is not there the game writes what its stack held.
			u32 AnimationTimeOf(const u32 object) const
			{
				const u32 animator = m_memory.Word(object + 0x70 + 0x24);
				if (animator == 0)
					return 0;
				const u32 vtable = m_memory.Word(animator);
				if (vtable == Symbol::__vt__15CSimpleAnimator)
					return m_memory.Word(animator + 0x10) == 0 ? 0 : m_memory.Word(animator + 0x04);
				if (vtable != Symbol::__vt__18CHierarchyAnimator)
					return 0;
				for (u32 track = animator + 0x2C; track < animator + 0x2C + 4 * 0x40; track += 0x40)
				{
					if (m_memory.Word(track + 0x0C) != 0 && m_memory.Word(track + 0x38) == 0)
						return m_memory.Word(track);
				}
				return 0;
			}
			u32 StateOf(const u32 unit) const
			{
				const u32 brain = m_memory.Word(unit + 0x29C);
				const u32 states = brain == 0 ? 0 : m_memory.Word(brain + 0x78);
				return states == 0 ? 0 : m_memory.Word(states + 0x40);
			}

			// The game takes each message out of the ring and puts it back.
			void SaveMessages(const u32 ring)
			{
				u32 count = m_memory.Word(ring + 0x04);
				const u32 start = m_memory.Word(ring + 0x08);
				const u32 end = m_memory.Word(ring + 0x0C);
				u32 again = m_memory.Word(ring + 0x10);
				u32 last = m_memory.Word(ring + 0x14);
				u32 at = m_memory.Word(ring + 0x18);
				Put(count);
				for (count = std::min(count, MostObjects); count != 0; count--)
				{
					const u32 size = std::min(m_memory.Word(at), MostEntries);
					PutFrom(at + 4);
					PutFrom(at + 4, size);
					at += 4 + size;
					if (at >= end)
					{
						at = std::exchange(again, start);
						last = end;
					}
					else if (at >= last)
					{
						at = start;
						last = end;
					}
				}
			}

			// The first alarm writes what all share. The game forgets to do so again in a second save.
			void SaveAlarms()
			{
				Put(m_alarms_saved ? 1 : 0);
				if (std::exchange(m_alarms_saved, true))
					return;
				PutFrom(Symbol::ActivateAlarmCount__6GAlarm);
				PutFrom(Symbol::LastActivateTime__6GAlarm);
				PutFrom(Symbol::hUnitActivator__6GAlarm);
			}

			// A bit for each place that is not in the fog.
			void SaveFog()
			{
				const u32 fog = m_memory.Word(Symbol::pThe__11GFOWManager);
				const u32 places = std::min((m_memory.Word(fog + 0x40) + 1) * (m_memory.Word(fog + 0x44) + 1), MostEntries);
				const u32 words = places / 32;
				Put(words);
				const u32 from = m_memory.Word(fog + 0x4C);
				for (u32 word = 0; word < words; word++)
				{
					u32 bits = 0;
					for (u32 bit = 0; bit < 32; bit++)
					{
						const float place = m_memory.At<float>(from + (word * 32 + bit) * sizeof(float));
						// The game's processor takes the smallest numbers for 0.
						if (!(place < 0.0f && std::fpclassify(place) != FP_SUBNORMAL))
							bits |= 1u << bit;
					}
					Put(bits);
				}
			}

			void SavePlayer(const u32 player)
			{
				if (m_memory.At<u16>(player + Handle) != 1)
					return;
				PutFrom(Symbol::AvPGameStats, Symbol::AvPGameStats_size);
				PutFrom(player + 0x3A4, 0x10);
				for (u32 list = player; list < player + 4 * 0x10; list += 0x10)
				{
					const u32 count = std::min(m_memory.Word(list + 0x2E8), MostObjects);
					Put(count);
					for (u32 index = 0; index < count; index++)
					{
						PutFrom(ElementOf(list + 0x2E4, index));
						PutFrom(ElementOf(list + 0x324, index));
						PutFrom(ElementOf(list + 0x364, index));
					}
				}
			}
			// ZArray::Get, which has something to give for a place it does not hold.
			u32 ElementOf(const u32 array, const u32 index) const
			{
				return static_cast<s32>(index) < static_cast<s32>(m_memory.Word(array + 4)) ? m_memory.Word(array) + index * sizeof(u32) : array + 0x0C;
			}

			std::span<u8> m_copy;
			Memory m_memory;
			std::unordered_map<u32, u32> m_keys;
			std::unordered_set<u32> m_objects;
			bool m_alarms_saved = false;
			std::vector<u8> m_out;
		};
	} // namespace

	std::vector<Word> MissingIdentities(const std::span<const u8> memory)
	{
		const Memory game(memory);
		const bool counted = game.At<u8>(Symbol::init_1000) != 0;
		u32 next = counted ? game.Word(Symbol::newlabel_999) : FirstIdentity;
		std::vector<Word> given;
		game.EachSavedTop([&](const u32 top) {
			game.EachSaved(top, [&](const u32 object) {
				if (game.Word(object + Identity) == 0)
					given.push_back({object + Identity, next++});
			});
		});
		if (!given.empty())
		{
			given.push_back({Symbol::newlabel_999, next});
			given.push_back({Symbol::init_1000, 1});
		}
		return given;
	}

	std::vector<u8> Write(const std::span<u8> memory)
	{
		return Writer(memory).SaveAll();
	}

	std::vector<u8> SlotOf(const std::span<const u8> record, std::vector<u8> begun, const std::span<u8> memory)
	{
		const std::vector<u8> mission = Write(memory);
		begun.insert(begun.end(), mission.begin(), mission.end());
		std::vector<u16> words((begun.size() + 1) / 2);
		std::memcpy(words.data(), begun.data(), begun.size());
		const std::vector<u16> packed = SavePacking::Pack(words);
		std::vector<u8> slot(record.begin(), record.end());
		const auto bytes = std::as_bytes(std::span(packed));
		slot.resize(record.size() + bytes.size());
		std::memcpy(slot.data() + record.size(), bytes.data(), bytes.size());
		slot.resize(std::max(slot.size(), SlotSize));
		return slot;
	}
} // namespace AVPE::MissionSave
