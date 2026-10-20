# Third-party code is vendored in third_party/ (no downloads, builds offline):
#   freetype  - glyph rasterization (subset: TrueType / OpenType / CFF, see ftmodule.h)
#   earcut    - polygon triangulation (header-only, included by src/render/Tessellator.cpp)
#   nanosvg   - SVG parser (header-only, included by src/render/Svg.cpp)
#   harfbuzz  - text shaping (single-file amalgamation, compiled by src/ideX_harfbuzz.cpp)
# The same FreeType subset is compiled by the drop-in file src/ideX_freetype.c, so CMake and
# drop-in builds use exactly the same sources.

add_library(ideX_freetype STATIC ${PROJECT_SOURCE_DIR}/src/ideX_freetype.c)
target_include_directories(ideX_freetype PUBLIC ${PROJECT_SOURCE_DIR}/third_party/freetype/include)
if(MSVC)
    target_compile_options(ideX_freetype PRIVATE /W0)
endif()

# HarfBuzz text shaping: the vendored single-file amalgamation, compiled through the same drop-in file.
add_library(ideX_harfbuzz STATIC ${PROJECT_SOURCE_DIR}/src/ideX_harfbuzz.cpp)
set_target_properties(ideX_harfbuzz PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
if(MSVC)
    target_compile_options(ideX_harfbuzz PRIVATE /W0 /utf-8 /bigobj)
endif()
