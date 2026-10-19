cmake_minimum_required(VERSION 3.24)
project(ideX VERSION 0.1.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(IDEX_BUILD_EXAMPLES "Build ideX examples" ON)

if(WIN32)
    option(IDEX_BACKEND_DX11 "Build the Direct3D 11 render backend" ON)
    option(IDEX_PLATFORM_WIN32 "Build the Win32 platform layer" ON)
else()
    set(IDEX_BACKEND_DX11 OFF)
    set(IDEX_PLATFORM_WIN32 OFF)
endif()

include(cmake/Dependencies.cmake)

# ---------------------------------------------------------------------------
# Core library: platform/backend independent
# ---------------------------------------------------------------------------
file(GLOB_RECURSE IDEX_CORE_SOURCES CONFIGURE_DEPENDS
    src/core/*.cpp
    src/render/*.cpp
    src/anim/*.cpp
    src/ui/*.cpp
)
file(GLOB_RECURSE IDEX_HEADERS CONFIGURE_DEPENDS include/ideX/*.h)

add_library(ideX STATIC ${IDEX_CORE_SOURCES} ${IDEX_HEADERS})
target_include_directories(ideX PUBLIC include PRIVATE src)
target_link_libraries(ideX PRIVATE freetype earcut nanosvg)

if(MSVC)
    target_compile_options(ideX PRIVATE /W4 /permissive- /utf-8 /wd4100 /wd4201)
    target_compile_definitions(ideX PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

# ---------------------------------------------------------------------------
# Win32 platform
# ---------------------------------------------------------------------------
if(IDEX_PLATFORM_WIN32)
    file(GLOB IDEX_WIN32_SOURCES CONFIGURE_DEPENDS src/platform/win32/*.cpp)
    target_sources(ideX PRIVATE ${IDEX_WIN32_SOURCES})
    target_compile_definitions(ideX PUBLIC IDEX_PLATFORM_WIN32=1)
    target_link_libraries(ideX PUBLIC user32 gdi32 imm32 dwmapi shcore)
endif()

# ---------------------------------------------------------------------------
# Direct3D 11 backend
# ---------------------------------------------------------------------------
if(IDEX_BACKEND_DX11)
    file(GLOB IDEX_DX11_SOURCES CONFIGURE_DEPENDS src/backends/dx11/*.cpp)
    file(GLOB IDEX_DX11_SHADERS CONFIGURE_DEPENDS src/backends/dx11/shaders/*.hlsl)
    target_sources(ideX PRIVATE ${IDEX_DX11_SOURCES})

    # Embed HLSL sources into the binary; they are compiled at startup with D3DCompile.
    if(IDEX_DX11_SHADERS)
        set(IDEX_SHADER_INL ${CMAKE_CURRENT_BINARY_DIR}/generated/dx11_shaders.inl)
        add_custom_command(
            OUTPUT ${IDEX_SHADER_INL}
            COMMAND ${CMAKE_COMMAND} -DOUT=${IDEX_SHADER_INL} "-DIN=${IDEX_DX11_SHADERS}"
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFiles.cmake
            DEPENDS ${IDEX_DX11_SHADERS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFiles.cmake
            COMMENT "Embedding ideX DX11 shaders")
        target_sources(ideX PRIVATE ${IDEX_DX11_SHADERS} ${IDEX_SHADER_INL})
        set_source_files_properties(${IDEX_DX11_SHADERS} PROPERTIES HEADER_FILE_ONLY TRUE)
        target_include_directories(ideX PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
    endif()
    target_compile_definitions(ideX PUBLIC IDEX_BACKEND_DX11=1)
    target_link_libraries(ideX PUBLIC d3d11 dxgi d3dcompiler dxguid)
endif()

# ---------------------------------------------------------------------------
# Application helper (standalone window + device), needs a platform and a backend
# ---------------------------------------------------------------------------
# Also requires the UI Context (track C), so it compiles only once both tracks are merged.
if(IDEX_PLATFORM_WIN32 AND IDEX_BACKEND_DX11
   AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/Application_Win32_DX11.cpp
   AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/include/ideX/ui/Context.h)
    target_sources(ideX PRIVATE src/app/Application_Win32_DX11.cpp)
endif()

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${IDEX_CORE_SOURCES} ${IDEX_HEADERS})

# Examples and tests are added as each track lands them.
if(IDEX_BUILD_EXAMPLES)
    foreach(example demo backend_test)
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/examples/${example}/CMakeLists.txt)
            add_subdirectory(examples/${example})
        endif()
    endforeach()
endif()

option(IDEX_BUILD_TESTS "Build ideX unit tests" ON)
if(IDEX_BUILD_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
    enable_testing()
    add_subdirectory(tests)
endif()
