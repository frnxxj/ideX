# Third-party code is vendored in third_party/ (no downloads, builds offline):
#   freetype  - glyph rasterization (subset: TrueType / OpenType / CFF, see ftmodule.h)
#   earcut    - polygon triangulation (header-only, included by src/render/Tessellator.cpp)
#   nanosvg   - SVG parser (header-only, included by src/render/Svg.cpp)
# The same FreeType subset is compiled by the drop-in file src/ideX_freetype.c, so CMake and
# drop-in builds use exactly the same sources.

add_library(ideX_freetype STATIC ${PROJECT_SOURCE_DIR}/src/ideX_freetype.c)
target_include_directories(ideX_freetype PUBLIC ${PROJECT_SOURCE_DIR}/third_party/freetype/include)
if(MSVC)
    target_compile_options(ideX_freetype PRIVATE /W0)
endif()
