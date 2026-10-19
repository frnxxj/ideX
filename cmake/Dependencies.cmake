include(FetchContent)

set(FETCHCONTENT_QUIET ON)

# FreeType's CMakeLists declares an old minimum version that CMake 4.x rejects.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

# --- FreeType: glyph rasterization -------------------------------------------
set(FT_DISABLE_ZLIB     ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2    ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG      ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI   ON CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL    ON CACHE BOOL "" FORCE)

FetchContent_Declare(freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG        VER-2-13-3
    GIT_SHALLOW    TRUE)

# --- earcut.hpp: polygon triangulation (concave fills, holes) ------------------
FetchContent_Declare(earcut
    GIT_REPOSITORY https://github.com/mapbox/earcut.hpp.git
    GIT_TAG        v2.2.4
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  _no_cmake_)  # header-only: skip its CMakeLists (tests, viz)

# --- nanosvg: SVG parser (shapes as cubic Beziers, paints, strokes) -----------------
FetchContent_Declare(nanosvg
    GIT_REPOSITORY https://github.com/memononen/nanosvg.git
    GIT_TAG        239e102ec2c691f2902e20ace2ed36ee4a35cfe6  # 2026-07-09
    SOURCE_SUBDIR  _no_cmake_)  # header-only: skip its CMakeLists (example, install rules)

FetchContent_MakeAvailable(freetype earcut nanosvg)

unset(CMAKE_POLICY_VERSION_MINIMUM)

add_library(earcut INTERFACE)
target_include_directories(earcut INTERFACE ${earcut_SOURCE_DIR}/include)

add_library(nanosvg INTERFACE)
target_include_directories(nanosvg INTERFACE ${nanosvg_SOURCE_DIR}/src)
