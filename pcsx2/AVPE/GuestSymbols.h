// The game's addresses, generated from the decomp's symbol map. Fork-local.

#pragma once

#include <cerrno>
#include <cstdint>

// The guest's own C library has an `errno`, which is a macro here.
#pragma push_macro("errno")
#undef errno
#ifdef _WIN32
// Microsoft's C library makes a macro of a name the game's own C library has.
#include <cctype>
#include <cstdlib>
#undef __mb_cur_max
#endif
#include "slus_201_47_symbols.hpp"
#pragma pop_macro("errno")

namespace AVPE
{
	namespace Symbol = Symbols::slus_201_47;
}
