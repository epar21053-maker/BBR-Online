cmake_minimum_required(VERSION 3.16)
project(bbr_remote_input_bridge LANGUAGES CXX)

option(BBR_BUILD_TESTS "Build host-side bridge tests" ON)
option(BBR_WITH_DOBBY "Fetch and link the pinned Dobby inline-hook backend" OFF)

add_library(bbr_remote_input SHARED
  src/remote_input_bridge.cpp
  src/loaded_module_probe.cpp
)
target_include_directories(bbr_remote_input PUBLIC include)
target_compile_features(bbr_remote_input PUBLIC cxx_std_17)
target_compile_options(bbr_remote_input PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(bbr_remote_input PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  OUTPUT_NAME "fmob"
)

if(BBR_WITH_DOBBY)
  if(ANDROID AND NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "The inspected BBR1 target is arm64-v8a only")
  endif()

  include(FetchContent)
  set(DOBBY_DEBUG OFF CACHE BOOL "" FORCE)
  set(NearBranch ON CACHE BOOL "" FORCE)
  set(FullFloatingPointRegisterPack OFF CACHE BOOL "" FORCE)
  set(Plugin.SymbolResolver OFF CACHE BOOL "" FORCE)
  set(Plugin.ImportTableReplace OFF CACHE BOOL "" FORCE)
  set(DOBBY_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
  set(DOBBY_BUILD_TEST OFF CACHE BOOL "" FORCE)

  FetchContent_Declare(
    dobby_source
    GIT_REPOSITORY https://github.com/jmpews/Dobby.git
    GIT_TAG 0932d69c320e786672361ab53825ba8f4245e9d3
  )
  FetchContent_MakeAvailable(dobby_source)

  set_target_properties(dobby_static PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_sources(bbr_remote_input PRIVATE src/dobby_hook_backend.cpp)
  target_link_libraries(bbr_remote_input PUBLIC dobby_static ${CMAKE_DL_LIBS})
  if(ANDROID)
    target_link_libraries(bbr_remote_input PUBLIC log)
  endif()
  target_compile_definitions(bbr_remote_input PUBLIC BBR_WITH_DOBBY=1)
endif()

if(ANDROID AND BBR_WITH_DOBBY)
  target_sources(bbr_remote_input PRIVATE src/jni_bootstrap.cpp)
  target_link_libraries(bbr_remote_input PUBLIC log)
endif()

if(BBR_BUILD_TESTS)
  enable_testing()
  add_executable(bbr_remote_input_test tests/remote_input_bridge_test.cpp)
  target_link_libraries(bbr_remote_input_test PRIVATE bbr_remote_input)
  target_compile_features(bbr_remote_input_test PRIVATE cxx_std_17)
  target_compile_options(bbr_remote_input_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME bbr_remote_input_test COMMAND bbr_remote_input_test)
endif()
