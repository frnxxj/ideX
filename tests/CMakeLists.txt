# Each track keeps its tests in its own subfolder (tests/render, tests/anim, ...).
# A subfolder is picked up automatically when it has a CMakeLists.txt, so tracks never edit this file.
file(GLOB IDEX_TEST_DIRS LIST_DIRECTORIES true ${CMAKE_CURRENT_SOURCE_DIR}/*)
foreach(dir ${IDEX_TEST_DIRS})
    if(IS_DIRECTORY ${dir} AND EXISTS ${dir}/CMakeLists.txt)
        add_subdirectory(${dir})
    endif()
endforeach()
