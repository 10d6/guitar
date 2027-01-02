cmake_minimum_required(VERSION 3.22)
project(guitar LANGUAGES C CXX)   # C (and OBJC/OBJCXX on macOS) for the plugin build
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

# Without a build type nothing is optimised, and a physical model is several times slower.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# The browser: WebAssembly SIMD (Chrome, Edge, Firefox; Safari from 16.4), for src/model/Simd.h.
set(SYNTHKIT_WASM_SIMD ON)
add_subdirectory(synthkit)
include(CTest)

synthkit_add_synth(guitar SOURCES src/Synth.cpp src/model/Hands.cpp src/model/Guitar.cpp src/model/Radiation.cpp)

# Tests of the model on its own (native only)
if(NOT SYNTHKIT_WASM AND NOT SYNTHKIT_PLUGIN)
  add_executable(guitar_tables_test tests/tables_test.cpp)
  target_compile_features(guitar_tables_test PRIVATE cxx_std_20)
  add_test(NAME guitar_tables COMMAND guitar_tables_test "${CMAKE_CURRENT_SOURCE_DIR}")
  add_executable(guitar_model_test tests/model_test.cpp src/model/Guitar.cpp src/model/Radiation.cpp)
  target_compile_features(guitar_model_test PRIVATE cxx_std_20)
  add_test(NAME guitar_model COMMAND guitar_model_test "${CMAKE_CURRENT_SOURCE_DIR}")
  add_executable(guitar_hands_test tests/hands_test.cpp src/model/Hands.cpp src/model/Guitar.cpp src/model/Radiation.cpp)
  target_compile_features(guitar_hands_test PRIVATE cxx_std_20)
  add_test(NAME guitar_hands COMMAND guitar_hands_test)
  add_executable(guitar_strum_test tests/strum_test.cpp)
  target_compile_features(guitar_strum_test PRIVATE cxx_std_20)
  add_test(NAME guitar_strum COMMAND guitar_strum_test)
  add_executable(guitar_mics_test tests/mics_test.cpp)
  target_compile_features(guitar_mics_test PRIVATE cxx_std_20)
  add_test(NAME guitar_mics COMMAND guitar_mics_test)
  add_executable(guitar_even tools/even.cpp src/model/Hands.cpp src/model/Guitar.cpp src/model/Radiation.cpp)   # writes src/model/Even.h
  target_compile_features(guitar_even PRIVATE cxx_std_20)
  add_executable(guitar_play tools/play.cpp src/model/Guitar.cpp src/model/Radiation.cpp)   # the model on its own
  target_compile_features(guitar_play PRIVATE cxx_std_20)
endif()
