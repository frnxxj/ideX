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

# Text layout benchmark (not part of the unit tests' pass / fail; ctest runs a short smoke pass).
add_executable(ideX_text_bench bench/TextBench.cpp)
target_link_libraries(ideX_text_bench PRIVATE ideX)
if(MSVC)
    target_compile_options(ideX_text_bench PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME ideX_text_bench_smoke COMMAND ideX_text_bench --labels 200 --frames 3)

# Text snapshot without a GPU (shaping, bidi, ligatures, color emoji composited on the CPU into a PNG).
add_executable(ideX_text_shot bench/TextShot.cpp)
target_include_directories(ideX_text_shot PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ideX_text_shot PRIVATE ideX ideX_freetype)
if(MSVC)
    target_compile_options(ideX_text_shot PRIVATE /W4 /permissive- /utf-8 /wd4100 /wd4201)
endif()
add_test(NAME ideX_text_shot COMMAND ideX_text_shot ${CMAKE_CURRENT_BINARY_DIR}/text_shot.png)
set_tests_properties(ideX_text_bench_smoke ideX_text_shot PROPERTIES SKIP_RETURN_CODE 77)
