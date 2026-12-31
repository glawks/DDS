# SPDX-License-Identifier: GPL-3.0-or-later
#   python3 tools/fetch_sdk.py
#   cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
#   python3 .sdk/openrac-mod-sdk-*/tools/package_mod.py build/package/dynamic_difficulty -o dist
cmake_minimum_required(VERSION 3.20)
project(dynamic_difficulty LANGUAGES C CXX)

# The SDK sdk.lock pins (tools/fetch_sdk.py), or -DOPENRAC_SDK=<an unpacked SDK>.
if(NOT OpenRACMod_DIR)
  if(DEFINED OPENRAC_SDK)
    set(OpenRACMod_DIR "${OPENRAC_SDK}/cmake")
  else()
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/sdk.lock" lock)
    string(JSON sdk_version GET "${lock}" version)
    set(OpenRACMod_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.sdk/openrac-mod-sdk-${sdk_version}/cmake")
    if(NOT EXISTS "${OpenRACMod_DIR}/OpenRACModConfig.cmake")
      message(FATAL_ERROR "No OpenRAC mod SDK ${sdk_version}: run python3 tools/fetch_sdk.py first")
    endif()
  endif()
endif()
find_package(OpenRACMod 1.27 REQUIRED)
include(CTest)

openrac_add_mod(dynamic_difficulty MANIFEST openrac-mod.json SOURCES src/mod.cpp src/director.cpp src/pacer.cpp)
if(NOT MSVC)
  target_compile_options(dynamic_difficulty PRIVATE -Wall -Wextra)
endif()

if(BUILD_TESTING)
  add_executable(director_test tests/director_test.cpp src/director.cpp src/pacer.cpp)
  target_include_directories(director_test PRIVATE src)
  target_compile_features(director_test PRIVATE cxx_std_17)
  add_test(NAME director COMMAND director_test)

  # The library as OpenRAC loads it, against a pretend host and game memory.
  add_executable(load_test tests/load_test.cpp)
  target_include_directories(load_test PRIVATE src)
  target_link_libraries(load_test PRIVATE OpenRAC::mod ${CMAKE_DL_LIBS})
  target_compile_features(load_test PRIVATE cxx_std_17)
  add_dependencies(load_test dynamic_difficulty)
  add_test(NAME load COMMAND load_test $<TARGET_FILE:dynamic_difficulty>)
endif()
