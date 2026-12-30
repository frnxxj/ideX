# Third-party code

These libraries are bundled for offline builds without a package manager. Each retains its own
license. The [ideX Noncommercial License](../LICENSE) applies to ideX's original material.

| Library | Version | License | Used for |
|---|---|---|---|
| [FreeType](https://freetype.org) | 2.13.3 | FreeType License (FTL.TXT) or GPLv2 | glyph rasterization |
| [HarfBuzz](https://github.com/harfbuzz/harfbuzz) | 14.6.0 (tag 14.6.0, commit c7a7457) | Old MIT (harfbuzz/COPYING) | text shaping |
| [earcut.hpp](https://github.com/mapbox/earcut.hpp) | 2.2.4 | ISC (earcut/LICENSE) | polygon triangulation |
| [nanosvg](https://github.com/memononen/nanosvg) | commit 239e102 | zlib (nanosvg/LICENSE.txt) | SVG parsing |

## Local changes

FreeType is a subset: `include/` plus the `src/` modules `base`, `autofit`, `cff`, `psaux`, `pshinter`,
`psnames`, `sfnt`, `smooth` and `truetype` (TrueType / OpenType / CFF fonts, variable fonts, grayscale
rendering, auto-hinting). Build-system files were removed. Two configuration headers were edited:

- `freetype/include/freetype/config/ftmodule.h`: lists only the modules above.
- `freetype/include/freetype/config/ftoption.h`: `FT_CONFIG_OPTION_USE_ZLIB` and `FT_CONFIG_OPTION_USE_LZW`
  are disabled (only needed for compressed PCF / WOFF fonts).

The FreeType sources are compiled by `src/ideX_freetype.c` (both in the drop-in build and in CMake).
nanosvg is an unchanged single header. earcut.hpp has one local change (marked "ideX change"): its node
pool keeps its memory blocks between calls and the hole queue is a member, so the tessellator's reused
Earcut object does not allocate in steady frames.

HarfBuzz is a subset of the 14.6.0 release's `src/` directory: exactly the files its single-file
amalgamation `src/harfbuzz.cc` includes (determined with MSVC `/showIncludes`) plus the public `hb*.h`
headers, and `COPYING`. The files are unchanged. `src/ideX_harfbuzz.cpp` compiles the amalgamation in
both the drop-in and the CMake build; no `HAVE_*` macros are defined, so the optional integrations
(FreeType, CoreText, DirectWrite, GDI, Uniscribe, ICU, glib, graphite2, wasm) compile to nothing and
HarfBuzz reads fonts through its own OpenType loader. To update: copy the same file list from a newer
release (compile `harfbuzz.cc` with `/showIncludes` to refresh it).
