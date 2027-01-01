cmake_minimum_required(VERSION 3.24)
project(ideX VERSION 0.1.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(IDEX_BUILD_EXAMPLES "Build ideX examples" ${PROJECT_IS_TOP_LEVEL})
option(IDEX_PLATFORM_GLFW "Build the optional GLFW 3.4 platform adapter" OFF)

if(WIN32)
    option(IDEX_BACKEND_DX11 "Build the Direct3D 11 render backend" ON)
    option(IDEX_BACKEND_DX12 "Build the Direct3D 12 render backend" ON)
    option(IDEX_PLATFORM_WIN32 "Build the Win32 platform layer" ON)
else()
    set(IDEX_BACKEND_DX11 OFF)
    set(IDEX_BACKEND_DX12 OFF)
    set(IDEX_PLATFORM_WIN32 OFF)
endif()

include(cmake/Dependencies.cmake)

# Drop-in build: src/ideX*.cpp must #include every src/**/*.cpp (fails the configure step otherwise).
set(IDEX_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
include(cmake/CheckUnityFiles.cmake)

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
target_compile_features(ideX PUBLIC cxx_std_20)
target_include_directories(ideX PUBLIC include PRIVATE src)
target_link_libraries(ideX PRIVATE ideX_freetype ideX_harfbuzz)

if(IDEX_PLATFORM_GLFW)
    if(NOT TARGET glfw)
        find_package(glfw3 3.4 CONFIG REQUIRED)
    endif()
    target_sources(ideX PRIVATE src/platform/glfw/GlfwPlatform.cpp)
    target_compile_definitions(ideX PUBLIC IDEX_PLATFORM_GLFW=1)
    target_link_libraries(ideX PUBLIC glfw)
endif()

if(MSVC)
    target_compile_options(ideX PRIVATE /W4 /permissive- /utf-8 /wd4100 /wd4201)
    target_compile_definitions(ideX PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()
if(WIN32)
    target_link_libraries(ideX PUBLIC windowscodecs ole32)  # image decoding (WIC, src/render/ImageCodec.cpp)
endif()

# ---------------------------------------------------------------------------
# Win32 platform
# ---------------------------------------------------------------------------
if(IDEX_PLATFORM_WIN32)
    file(GLOB IDEX_WIN32_SOURCES CONFIGURE_DEPENDS src/platform/win32/*.cpp src/impl/ideX_impl_win32.cpp)
    target_sources(ideX PRIVATE ${IDEX_WIN32_SOURCES})
    target_compile_definitions(ideX PUBLIC IDEX_PLATFORM_WIN32=1)
    target_link_libraries(ideX PUBLIC user32 gdi32 imm32 dwmapi shcore ole32 shell32 uuid)
endif()

# ---------------------------------------------------------------------------
# Direct3D 11 backend
# ---------------------------------------------------------------------------
if(IDEX_BACKEND_DX11)
    file(GLOB IDEX_DX11_SOURCES CONFIGURE_DEPENDS src/backends/dx11/*.cpp src/impl/ideX_impl_dx11.cpp)
    target_sources(ideX PRIVATE ${IDEX_DX11_SOURCES})
    target_compile_definitions(ideX PUBLIC IDEX_BACKEND_DX11=1)
    target_link_libraries(ideX PUBLIC d3d11 dxgi dxguid)  # d3dcompiler_47.dll is loaded only for debugShaders
endif()

# ---------------------------------------------------------------------------
# Direct3D 12 backend (runs the same precompiled shaders as the DX11 one)
# ---------------------------------------------------------------------------
if(IDEX_BACKEND_DX12)
    file(GLOB IDEX_DX12_SOURCES CONFIGURE_DEPENDS src/backends/dx12/*.cpp src/impl/ideX_impl_dx12.cpp)
    target_sources(ideX PRIVATE ${IDEX_DX12_SOURCES})
    target_compile_definitions(ideX PUBLIC IDEX_BACKEND_DX12=1)
    target_link_libraries(ideX PUBLIC d3d12 dxgi dxguid)
endif()

if(IDEX_BACKEND_DX11 OR IDEX_BACKEND_DX12)
    include(cmake/DX11Shaders.cmake)  # shared HLSL, precompiled into committed bytecode
endif()

# ---------------------------------------------------------------------------
# Application helper (standalone window + device), needs a platform and a backend
# ---------------------------------------------------------------------------
if(IDEX_PLATFORM_WIN32 AND IDEX_BACKEND_DX11)
    target_sources(ideX PRIVATE src/app/Application_Win32_DX11.cpp)
    target_compile_definitions(ideX PUBLIC IDEX_HAS_APPLICATION=1)
else()
    target_compile_definitions(ideX PUBLIC IDEX_HAS_APPLICATION=0)
endif()

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${IDEX_CORE_SOURCES} ${IDEX_HEADERS})

# Examples and tests. Tests that need a window and a D3D11 device (WARP) are labelled "gpu":
# `ctest -LE gpu` runs only the headless ones.
option(IDEX_BUILD_TESTS "Build ideX unit tests" ${PROJECT_IS_TOP_LEVEL})
if(IDEX_BUILD_TESTS)
    enable_testing()
endif()

# Optional development tool. Normal builds and consumers do not need Node.js.
if(IDEX_FIGMA_INPUT)
    add_subdirectory(tools/figma)
endif()

if(IDEX_BUILD_EXAMPLES)
    foreach(example demo backend_test dropin_dx11 dropin_dx12)
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/examples/${example}/CMakeLists.txt)
            add_subdirectory(examples/${example})
        endif()
    endforeach()
endif()

if(IDEX_BUILD_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
    add_subdirectory(tests)
    add_test(NAME ideX_unity_files
             COMMAND ${CMAKE_COMMAND} -DIDEX_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckUnityFiles.cmake)
    if(IDEX_BACKEND_DX11 OR IDEX_BACKEND_DX12)
        # The committed shader bytecode must match the .hlsl files (it is what drop-in builds use).
        add_test(NAME ideX_shader_bytecode
                 COMMAND ${CMAKE_COMMAND} -DCHECK=ON -DOUT=${IDEX_SHADER_BYTECODE_INL} "-DHASH_OF=${IDEX_SHADER_FILES}"
                         "-DHASH_EXTRA=${IDEX_SHADER_SETTINGS}" -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFiles.cmake)
    endif()
endif()
