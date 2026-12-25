/* miniaudio reads .ogg files through stb_vorbis, if that is declared before it. */
#define STB_VORBIS_HEADER_ONLY
#include "../stb/stb_vorbis.c"
#undef STB_VORBIS_HEADER_ONLY

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

/* Last, because it defines macros with short names. */
#include "../stb/stb_vorbis.c"
