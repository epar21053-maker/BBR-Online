cmake_minimum_required(VERSION 3.16)
project(bbr_remote_input_bridge LANGUAGES CXX)

option(BBR_BUILD_TESTS "Build host-side bridge tests" ON)

add_library(bbr_remote_input STATIC
  src/remote_input_bridge.cpp
)
target_include_directories(bbr_remote_input PUBLIC include)
target_compile_features(bbr_remote_input PUBLIC cxx_std_17)
target_compile_options(bbr_remote_input PRIVATE -Wall -Wextra -Wpedantic)

if(BBR_BUILD_TESTS)
  enable_testing()
  add_executable(bbr_remote_input_test tests/remote_input_bridge_test.cpp)
  target_link_libraries(bbr_remote_input_test PRIVATE bbr_remote_input)
  target_compile_features(bbr_remote_input_test PRIVATE cxx_std_17)
  target_compile_options(bbr_remote_input_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME bbr_remote_input_test COMMAND bbr_remote_input_test)
endif()
