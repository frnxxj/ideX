find_program(IDEX_NODE node REQUIRED)
get_filename_component(frame "${IDEX_FIGMA_INPUT}" ABSOLUTE BASE_DIR "${PROJECT_SOURCE_DIR}")
# Changing the configured path must also invalidate the generated header.
configure_file("${frame}" Frame.json COPYONLY)
set(header "${CMAKE_CURRENT_BINARY_DIR}/Frame.h")
add_custom_command(OUTPUT "${header}"
    COMMAND "${IDEX_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/convert.mjs"
            "${CMAKE_CURRENT_BINARY_DIR}/Frame.json" "${header}"
    DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/Frame.json" convert.mjs
    VERBATIM)
add_executable(ideX_figma preview.cpp "${header}")
target_include_directories(ideX_figma PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(ideX_figma PRIVATE ideX)
if(MSVC)
    target_compile_options(ideX_figma PRIVATE /W4 /permissive- /utf-8)
endif()
if(IDEX_PLATFORM_WIN32 AND IDEX_BACKEND_DX11)
    target_sources(ideX_figma PRIVATE ../../examples/demo/Screenshot.cpp)
endif()
if(frame STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/audio.json")
    target_compile_definitions(ideX_figma PRIVATE IDEX_AUDIO_EXAMPLE=1)
endif()
if(IDEX_BUILD_TESTS)
    add_test(NAME ideX_figma_layout COMMAND ideX_figma --check)
    add_test(NAME ideX_figma_converter COMMAND "${IDEX_NODE}" --test "${CMAKE_CURRENT_SOURCE_DIR}/convert.test.mjs")
endif()
