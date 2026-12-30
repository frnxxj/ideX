# Built from the drop-in sources only (no ideX library target, no extra defines), to prove that adding
# these files to any project is enough.
if(NOT IDEX_PLATFORM_WIN32 OR NOT IDEX_BACKEND_DX11)
    return()
endif()

set(IDEX_ROOT ${PROJECT_SOURCE_DIR})
add_executable(dropin_dx11
    main.cpp
    ${IDEX_ROOT}/src/ideX.cpp
    ${IDEX_ROOT}/src/ideX_freetype.c
    ${IDEX_ROOT}/src/ideX_harfbuzz.cpp
    ${IDEX_ROOT}/src/ideX_win32.cpp
    ${IDEX_ROOT}/src/ideX_dx11.cpp
)
target_include_directories(dropin_dx11 PRIVATE ${IDEX_ROOT}/include ${IDEX_ROOT}/third_party/freetype/include)
target_compile_features(dropin_dx11 PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(dropin_dx11 PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive- /EHsc>)
endif()
# Not linked to ideX, but its build regenerates the committed shader .inl files this target includes.
if(TARGET ideX)
    add_dependencies(dropin_dx11 ideX)
endif()

# Smoke test: 120 frames on WARP through the ImGui-style backends, with a simulated device loss halfway.
if(IDEX_BUILD_TESTS)
    add_test(NAME dropin_dx11_smoke COMMAND dropin_dx11 --frames 120 --warp --simulate-device-loss 60)
    set_tests_properties(dropin_dx11_smoke PROPERTIES LABELS gpu TIMEOUT 120)
endif()
