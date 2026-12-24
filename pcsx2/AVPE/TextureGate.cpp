// The console's way to unpack is put back between two parts of a drawing list. Fork-local.

#include "AVPE/TextureGate.h"

namespace AVPE
{
	void TextureGate::Install(const WriteWord& write)
	{
		write(EmptyWord, UnpackWithoutGaps);
	}
} // namespace AVPE
