# DX11 shaders (included from the root CMakeLists.txt). The DX12 backend runs the same bytecode.
#
# Two committed files are generated from src/backends/dx11/shaders/*.hlsl, so the drop-in build needs
# neither CMake nor the Windows SDK shader compiler:
#   dx11_shaders_bytecode.inl  every entry point compiled by fxc.exe (what the backend uses)
#   dx11_shaders.inl           the HLSL text (runtime D3DCompile with BackendOptions::debugShaders)
# Both are regenerated here when a .hlsl changes. Without fxc.exe the committed bytecode is used, and
# the ideX_shader_bytecode test reports it when it no longer matches the .hlsl files.

set(IDEX_SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/backends/dx11/shaders)
set(IDEX_SHADER_INL ${IDEX_SHADER_DIR}/dx11_shaders.inl)
set(IDEX_SHADER_BYTECODE_INL ${IDEX_SHADER_DIR}/dx11_shaders_bytecode.inl)
set(IDEX_SHADER_FILES ${IDEX_SHADER_DIR}/blur.hlsl ${IDEX_SHADER_DIR}/composite.hlsl ${IDEX_SHADER_DIR}/ui.hlsl)

# "<file> <entry point> <profile>": becomes kShaderCode_<file>_<entry point> in the bytecode .inl.
set(IDEX_SHADER_ENTRY_POINTS
    "ui VSMain vs_5_0"
    "ui PSMain ps_5_0"
    "blur VSFullscreen vs_5_0"
    "blur PSDown ps_5_0"
    "blur PSUp ps_5_0"
    "blur PSCopy ps_5_0"
    "composite VSRect vs_5_0"
    "composite PSHardware ps_5_0"
    "composite PSBlend ps_5_0"
    "composite PSLinearize ps_5_0"
)
set(IDEX_FXC_FLAGS /nologo /Ges /O3 /Qstrip_reflect /Qstrip_debug)
# Hashed into the bytecode .inl together with the .hlsl text: a change of either makes it stale.
string(REPLACE ";" " " IDEX_SHADER_SETTINGS "${IDEX_SHADER_ENTRY_POINTS};${IDEX_FXC_FLAGS}")

# fxc.exe from the newest installed Windows 10/11 SDK, else from PATH. -DIDEX_FXC=<path> overrides,
# -DIDEX_FXC=OFF uses the committed bytecode.
if(NOT DEFINED IDEX_FXC)
    get_filename_component(IDEX_KITS_ROOT
        "[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots;KitsRoot10]" ABSOLUTE)
    file(GLOB IDEX_FXC_CANDIDATES "${IDEX_KITS_ROOT}/bin/10.*/x64/fxc.exe")
    if(IDEX_FXC_CANDIDATES)
        list(SORT IDEX_FXC_CANDIDATES COMPARE NATURAL ORDER DESCENDING)
        list(GET IDEX_FXC_CANDIDATES 0 IDEX_FXC_FOUND)
        set(IDEX_FXC ${IDEX_FXC_FOUND} CACHE FILEPATH "fxc.exe used to precompile the DX11 shaders")
    else()
        find_program(IDEX_FXC fxc DOC "fxc.exe used to precompile the DX11 shaders")
    endif()
endif()

add_custom_command(
    OUTPUT ${IDEX_SHADER_INL}
    COMMAND ${CMAKE_COMMAND} -DOUT=${IDEX_SHADER_INL} "-DIN=${IDEX_SHADER_FILES}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFiles.cmake
    DEPENDS ${IDEX_SHADER_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFiles.cmake
    COMMENT "Embedding the ideX DX11 shader sources")

if(IDEX_FXC)
    message(STATUS "ideX: precompiling DX11 shaders with ${IDEX_FXC}")
    set(IDEX_SHADER_OBJECTS)
    foreach(entry ${IDEX_SHADER_ENTRY_POINTS})
        string(REPLACE " " ";" parts "${entry}")
        list(GET parts 0 file)
        list(GET parts 1 function)
        list(GET parts 2 profile)
        set(object ${CMAKE_CURRENT_BINARY_DIR}/shaders/${file}_${function}.cso)
        add_custom_command(
            OUTPUT ${object}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/shaders
            COMMAND ${IDEX_FXC} ${IDEX_FXC_FLAGS} /T ${profile} /E ${function} /Fo ${object} ${IDEX_SHADER_DIR}/${file}.hlsl
            DEPENDS ${IDEX_SHADER_DIR}/${file}.hlsl
            COMMENT "fxc ${file}.hlsl ${function}"
            VERBATIM)
        list(APPEND IDEX_SHADER_OBJECTS ${object})
    endforeach()
    add_custom_command(
        OUTPUT ${IDEX_SHADER_BYTECODE_INL}
        COMMAND ${CMAKE_COMMAND} -DOUT=${IDEX_SHADER_BYTECODE_INL} "-DIN=${IDEX_SHADER_OBJECTS}" -DBINARY=ON
                -DPREFIX=kShaderCode_ "-DHASH_OF=${IDEX_SHADER_FILES}" "-DHASH_EXTRA=${IDEX_SHADER_SETTINGS}"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFiles.cmake
        DEPENDS ${IDEX_SHADER_OBJECTS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFiles.cmake
        COMMENT "Embedding the ideX DX11 shader bytecode")
else()
    message(STATUS "ideX: fxc.exe not found, using the committed precompiled DX11 shaders")
endif()

target_sources(ideX PRIVATE ${IDEX_SHADER_FILES} ${IDEX_SHADER_INL} ${IDEX_SHADER_BYTECODE_INL})
set_source_files_properties(${IDEX_SHADER_FILES} PROPERTIES HEADER_FILE_ONLY TRUE)
