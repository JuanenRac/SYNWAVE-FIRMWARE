# =============================================================================
# SYNWAVE - CMakeLists.txt
# Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
# GPL-3.0-or-later - see LICENSE
# =============================================================================
cmake_minimum_required(VERSION 3.22)
project(synwave_firmware VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/W4 /WX)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Werror)
endif()

enable_testing()
add_executable(test_protection_state tests/test_protection_state.cpp)
target_include_directories(test_protection_state PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
add_test(NAME test_protection_state COMMAND test_protection_state)

add_executable(test_protection_limits tests/test_protection_limits.cpp)
target_include_directories(test_protection_limits PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
add_test(NAME test_protection_limits COMMAND test_protection_limits)
