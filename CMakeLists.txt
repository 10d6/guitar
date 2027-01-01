cmake_minimum_required(VERSION 3.22)
project(guitar LANGUAGES C CXX)   # C (and OBJC/OBJCXX on macOS) for the plugin build
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

# Without a build type nothing is optimised, and a physical model is several times slower.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_subdirectory(synthkit)
include(CTest)

synthkit_add_synth(guitar SOURCES src/Synth.cpp)

# Tests of the model on its own (native only)
if(NOT SYNTHKIT_WASM AND NOT SYNTHKIT_PLUGIN)
  add_executable(guitar_tables_test tests/tables_test.cpp)
  target_compile_features(guitar_tables_test PRIVATE cxx_std_20)
  add_test(NAME guitar_tables COMMAND guitar_tables_test "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
