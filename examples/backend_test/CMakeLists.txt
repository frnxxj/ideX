# Backend test scene: drives dx11::Backend with a hand-built RenderFrame (no DrawList / Renderer needed).
add_executable(backend_test main.cpp)
target_link_libraries(backend_test PRIVATE ideX windowscodecs)
if(MSVC)
    target_compile_options(backend_test PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(backend_test PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
