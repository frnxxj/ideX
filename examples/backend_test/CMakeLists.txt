# Backend test scene: drives dx11::Backend with a hand-built RenderFrame (no DrawList / Renderer needed).
add_executable(backend_test main.cpp)
target_link_libraries(backend_test PRIVATE ideX windowscodecs)
if(MSVC)
    target_compile_options(backend_test PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(backend_test PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

# Rendering check on the WARP software rasterizer (deterministic, no GPU needed): the frame must match the
# committed reference image within a tolerance, survive a simulated device loss unchanged, and render the
# embedded-mode host targets (typeless, MSAA, typed sRGB) correctly. Outputs go to the build directory.
# After an intended visual change, regenerate the reference with
#   backend_test --warp --scale 1 --screenshot examples/backend_test/golden/backend_test_warp.png
if(IDEX_BUILD_TESTS)
    add_test(NAME backend_test_warp
             COMMAND backend_test --warp --scale 1 --device-loss
                     --screenshot ${CMAKE_CURRENT_BINARY_DIR}/backend_test_warp.png
                     --compare ${CMAKE_CURRENT_SOURCE_DIR}/golden/backend_test_warp.png
                     --diff ${CMAKE_CURRENT_BINARY_DIR}/backend_test_warp_diff.png
                     --embedded-out ${CMAKE_CURRENT_BINARY_DIR})
    set_tests_properties(backend_test_warp PROPERTIES LABELS gpu TIMEOUT 300)
endif()
