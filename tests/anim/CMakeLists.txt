set(IDEX_ANIM_TEST_FLAGS)
if(MSVC)
    set(IDEX_ANIM_TEST_FLAGS /W4 /permissive- /utf-8)
endif()

# Animation engine (no rendering involved).
add_executable(ideX_anim_tests AnimTests.cpp TestRunner.h)
target_link_libraries(ideX_anim_tests PRIVATE ideX)
target_compile_options(ideX_anim_tests PRIVATE ${IDEX_ANIM_TEST_FLAGS})
add_test(NAME ideX_anim_tests COMMAND ideX_anim_tests)

# UI toolkit, headless. Until track A's DrawList / Font implementations are in the tree,
# small stubs stand in for them (they are dropped automatically after the merge).
set(IDEX_UI_TEST_SOURCES UiTests.cpp TestRunner.h)
set(IDEX_UI_TEST_DEFS)
if(NOT EXISTS ${PROJECT_SOURCE_DIR}/src/render/DrawList.cpp)
    list(APPEND IDEX_UI_TEST_SOURCES stubs/DrawListStub.cpp)
    list(APPEND IDEX_UI_TEST_DEFS IDEX_TEST_STUB_DRAWLIST)
endif()
if(NOT EXISTS ${PROJECT_SOURCE_DIR}/src/render/Font.cpp)
    list(APPEND IDEX_UI_TEST_SOURCES stubs/FontStub.cpp)
    list(APPEND IDEX_UI_TEST_DEFS IDEX_TEST_STUB_FONT)
endif()
add_executable(ideX_ui_tests ${IDEX_UI_TEST_SOURCES})
target_link_libraries(ideX_ui_tests PRIVATE ideX)
target_compile_definitions(ideX_ui_tests PRIVATE ${IDEX_UI_TEST_DEFS})
target_compile_options(ideX_ui_tests PRIVATE ${IDEX_ANIM_TEST_FLAGS})
add_test(NAME ideX_ui_tests COMMAND ideX_ui_tests)
