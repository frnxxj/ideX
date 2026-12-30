# Model a host that defaults to C++17. Linking ideX must raise this target to C++20.
add_executable(ideX_consumer consumer.cpp)
set_target_properties(ideX_consumer PROPERTIES CXX_STANDARD 17)
target_link_libraries(ideX_consumer PRIVATE ideX)
add_test(NAME ideX_consumer COMMAND ideX_consumer)
