# Built from the drop-in sources only (no ideX library target, no extra defines), to prove that adding
# these files to any project is enough.
if(NOT WIN32)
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
