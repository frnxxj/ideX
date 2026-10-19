# Third-party code

Vendored so ideX builds offline and can be dropped into any project without a package manager.

| Library | Version | License | Used for |
|---|---|---|---|
| [FreeType](https://freetype.org) | 2.13.3 | FreeType License (FTL.TXT) or GPLv2 | glyph rasterization |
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
