// ideX drop-in build: HarfBuzz text shaping (third_party/harfbuzz, its single-file amalgamation)
// compiled as one translation unit. Add this file to your project together with src/ideX.cpp; it
// needs no extra include directories or defines.
//
// HarfBuzz reads the font bytes ideX already holds (hb_face_create on the same memory, zero-copy)
// through its own OpenType loader; the optional platform integrations (CoreText, DirectWrite, GDI,
// Uniscribe, FreeType, ICU, glib, graphite2, wasm) are disabled because their HAVE_* macros are unset.
#ifdef _MSC_VER
#pragma warning(push, 0)
// Unreachable-code warnings come from the code generator after the pop below, so they are disabled
// for the whole translation unit (it contains nothing but HarfBuzz).
#pragma warning(disable : 4702)
#endif

#include "../third_party/harfbuzz/src/harfbuzz.cc"

#ifdef _MSC_VER
#pragma warning(pop)
#endif
