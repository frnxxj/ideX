set(generator "${CMAKE_CURRENT_SOURCE_DIR}/../convert.mjs")
add_custom_command(OUTPUT Menu.h Variants.h
    COMMAND "${IDEX_NODE}" "${generator}" "${CMAKE_CURRENT_SOURCE_DIR}/menu.json" Menu.h
            --map "${CMAKE_CURRENT_SOURCE_DIR}/library.json"
    COMMAND "${IDEX_NODE}" "${generator}" "${CMAKE_CURRENT_SOURCE_DIR}/variants.json" Variants.h
    DEPENDS "${generator}" menu.json library.json variants.json VERBATIM)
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
    add_test(NAME ideX_figma_unicode COMMAND ideX_figma --screenshot проверка.png)
    add_test(NAME ideX_figma_replay COMMAND ideX_figma --screenshot repeat.png)
    add_test(NAME ideX_figma_compare COMMAND ideX_figma --compare проверка.png repeat.png)
    set_tests_properties(ideX_figma_unicode ideX_figma_replay PROPERTIES LABELS gpu FIXTURES_SETUP screenshots)
    set_tests_properties(ideX_figma_compare PROPERTIES LABELS gpu FIXTURES_REQUIRED screenshots)
endif()
