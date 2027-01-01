set(generator "${CMAKE_CURRENT_SOURCE_DIR}/../convert.mjs")
add_custom_command(OUTPUT Menu.h Variants.h
    COMMAND "${IDEX_NODE}" "${generator}" "${CMAKE_CURRENT_SOURCE_DIR}/menu.json" Menu.h
            --map "${CMAKE_CURRENT_SOURCE_DIR}/library.json"
    COMMAND "${IDEX_NODE}" "${generator}" "${CMAKE_CURRENT_SOURCE_DIR}/variants.json" Variants.h
    DEPENDS "${generator}" ../LayerWidgets.h.in menu.json library.json variants.json VERBATIM)
add_executable(ideX_figma_tests input.cpp variants.cpp Menu.h Variants.h)
target_link_libraries(ideX_figma_tests PRIVATE ideX)
target_include_directories(ideX_figma_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
# Separate translation units and no inlining expose duplicate generated symbols.
if(MSVC)
    target_compile_options(ideX_figma_tests PRIVATE /utf-8 /Ob0)
else()
    target_compile_options(ideX_figma_tests PRIVATE -fno-inline)
endif()
add_test(NAME ideX_figma_input COMMAND ideX_figma_tests)
if(IDEX_PLATFORM_WIN32 AND IDEX_BACKEND_DX11)
    # Keep the independent MCP capture out of the generator's inputs.
    set(nav "${CMAKE_CURRENT_SOURCE_DIR}/navigation")
    set(nav_header "${CMAKE_CURRENT_BINARY_DIR}/Frame.h")
    add_custom_command(OUTPUT "${nav_header}" navigation.report.json
        COMMAND "${IDEX_NODE}" "${generator}" "${nav}/frame.json" "${nav_header}"
                --map "${nav}/map.json" --report navigation.report.json --strict
        DEPENDS "${generator}" ../LayerWidgets.h.in navigation/frame.json navigation/map.json VERBATIM)
    idex_figma_preview(ideX_figma_navigation "${nav_header}")
    add_dependencies(ideX_figma_tests ideX_figma_navigation)
    target_sources(ideX_figma_tests PRIVATE navigation/interaction.cpp)
    target_compile_definitions(ideX_figma_tests PRIVATE IDEX_TEST_NAVIGATION)
    add_test(NAME ideX_figma_nav_layout COMMAND ideX_figma_navigation --strict)
    add_test(NAME ideX_figma_nav_sizes COMMAND ideX_figma_navigation --responsive)
    add_test(NAME ideX_figma_nav_capture COMMAND ideX_figma_navigation --screenshot navigation.png)
    add_test(NAME ideX_figma_nav_pixels COMMAND ideX_figma_navigation --compare "${nav}/reference.png" navigation.png)
    set_tests_properties(ideX_figma_nav_capture PROPERTIES LABELS gpu FIXTURES_SETUP nav_capture)
    set_tests_properties(ideX_figma_nav_pixels PROPERTIES LABELS gpu FIXTURES_REQUIRED nav_capture)

    add_test(NAME ideX_figma_unicode COMMAND ideX_figma --screenshot проверка.png)
    add_test(NAME ideX_figma_replay COMMAND ideX_figma --screenshot repeat.png)
    add_test(NAME ideX_figma_compare COMMAND ideX_figma --compare проверка.png repeat.png)
    set_tests_properties(ideX_figma_unicode ideX_figma_replay PROPERTIES LABELS gpu FIXTURES_SETUP screenshots)
    set_tests_properties(ideX_figma_compare PROPERTIES LABELS gpu FIXTURES_REQUIRED screenshots)
endif()
