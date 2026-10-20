# Checks that the drop-in unity files (src/ideX*.cpp) #include every library source (src/**/*.cpp),
# so a new .cpp cannot silently go missing from drop-in builds, and that they include no file that
# does not exist. src/core/HeaderCheck.cpp (CMake-only header self-containment check) is exempt.
#
# Runs at configure time (include from the root CMakeLists.txt) and as the ideX_unity_files test:
#   cmake -DIDEX_SOURCE_DIR=<repo> -P cmake/CheckUnityFiles.cmake

if(NOT IDEX_SOURCE_DIR)
    get_filename_component(IDEX_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()
set(_src "${IDEX_SOURCE_DIR}/src")

file(GLOB _unity_files "${_src}/ideX*.cpp")
set(_included)
set(_problems)
foreach(_unity ${_unity_files})
    file(STRINGS "${_unity}" _lines REGEX "^[ \t]*#[ \t]*include[ \t]+\"[^\"]+\\.cpp\"")
    foreach(_line ${_lines})
        string(REGEX REPLACE "^[ \t]*#[ \t]*include[ \t]+\"([^\"]+)\".*$" "\\1" _path "${_line}")
        get_filename_component(_abs "${_path}" ABSOLUTE BASE_DIR "${_src}")
        if(NOT EXISTS "${_abs}")
            get_filename_component(_name "${_unity}" NAME)
            list(APPEND _problems "${_name} includes ${_path}, which does not exist")
        endif()
        list(APPEND _included "${_abs}")
    endforeach()
endforeach()

file(GLOB_RECURSE _sources "${_src}/*.cpp")
foreach(_source ${_sources})
    get_filename_component(_dir "${_source}" DIRECTORY)
    get_filename_component(_name "${_source}" NAME)
    if((_dir STREQUAL _src AND _name MATCHES "^ideX") OR _name STREQUAL "HeaderCheck.cpp")
        continue()
    endif()
    list(FIND _included "${_source}" _index)
    if(_index EQUAL -1)
        file(RELATIVE_PATH _rel "${_src}" "${_source}")
        list(APPEND _problems "src/${_rel} is not #included by any of the drop-in files src/ideX*.cpp")
    endif()
endforeach()

if(_problems)
    list(JOIN _problems "\n  " _text)
    message(FATAL_ERROR "Drop-in unity files are out of sync with src/:\n  ${_text}\n"
                        "Add the file to the matching src/ideX*.cpp (see the list at the top of src/ideX.cpp).")
endif()
