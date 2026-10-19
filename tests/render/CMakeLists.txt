# Render core unit tests (no GPU): colors, paths, tessellation, fonts, DrawList encoding, Renderer.
file(GLOB IDEX_RENDER_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/*.h)
add_executable(ideX_render_tests ${IDEX_RENDER_TEST_SOURCES})
# Internal headers (src/render) are tested directly; FontSystem.h needs FreeType's include path.
target_include_directories(ideX_render_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ideX_render_tests PRIVATE ideX ideX_freetype)
if(MSVC)
    target_compile_options(ideX_render_tests PRIVATE /W4 /permissive- /utf-8 /wd4100 /wd4201)
endif()
add_test(NAME ideX_render_tests COMMAND ideX_render_tests)
