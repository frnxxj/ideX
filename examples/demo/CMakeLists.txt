# ideX showcase. Needs the DrawList implementation (track A) and the Win32 / DX11
# Application (track B); until both are in the tree the target is simply not created.
if(NOT EXISTS ${PROJECT_SOURCE_DIR}/src/render/DrawList.cpp
   OR NOT EXISTS ${PROJECT_SOURCE_DIR}/src/app/Application_Win32_DX11.cpp
   OR NOT IDEX_PLATFORM_WIN32 OR NOT IDEX_BACKEND_DX11)
    message(STATUS "ideX demo: skipped (needs src/render/DrawList.cpp and src/app/Application_Win32_DX11.cpp)")
    return()
endif()

add_executable(ideX_demo WIN32 main.cpp Showcase.h Showcase.cpp SvgPage.cpp Screenshot.cpp ControlsPage.cpp DragDropPage.cpp)
target_link_libraries(ideX_demo PRIVATE ideX)
if(MSVC)
    target_compile_options(ideX_demo PRIVATE /W4 /permissive- /utf-8)
    # Windows subsystem (no console) with a standard main().
    target_link_options(ideX_demo PRIVATE /ENTRY:mainCRTStartup)
endif()
set_property(DIRECTORY ${PROJECT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ideX_demo)
