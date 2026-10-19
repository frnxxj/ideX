/*
 * ideX drop-in build: the FreeType subset used by ideX (TrueType / OpenType / CFF,
 * grayscale rendering, auto-hinter), compiled as a single translation unit.
 * Add this file to your project together with src/ideX.cpp; needs the include
 * directory third_party/freetype/include.
 * The enabled modules are listed in third_party/freetype/include/freetype/config/ftmodule.h.
 */
#ifndef FT2_BUILD_LIBRARY
#define FT2_BUILD_LIBRARY
#endif

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif

/* base */
#include "../third_party/freetype/src/base/ftsystem.c"
#include "../third_party/freetype/src/base/ftinit.c"
#include "../third_party/freetype/src/base/ftdebug.c"
#include "../third_party/freetype/src/base/ftbase.c"
#include "../third_party/freetype/src/base/ftbbox.c"
#include "../third_party/freetype/src/base/ftbitmap.c"
#include "../third_party/freetype/src/base/ftglyph.c"
#include "../third_party/freetype/src/base/ftmm.c"
#include "../third_party/freetype/src/base/ftsynth.c"

/* modules */
#include "../third_party/freetype/src/sfnt/sfnt.c"
#include "../third_party/freetype/src/truetype/truetype.c"
#include "../third_party/freetype/src/cff/cff.c"
#include "../third_party/freetype/src/psaux/psaux.c"
#include "../third_party/freetype/src/pshinter/pshinter.c"
#include "../third_party/freetype/src/psnames/psnames.c"
#include "../third_party/freetype/src/smooth/smooth.c"
#include "../third_party/freetype/src/autofit/autofit.c"

#if defined(_MSC_VER)
#pragma warning(pop)
#endif
