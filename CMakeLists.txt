# =============================================================================
# SYNWAVE - CMakeLists.txt
# Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
# GPL-3.0-or-later - see LICENSE
# =============================================================================
cmake_minimum_required(VERSION 3.22)
project(synwave_firmware VERSION 0.0.2 LANGUAGES CXX)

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

add_executable(test_basics tests/test_basics.cpp)
target_include_directories(test_basics PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
add_test(NAME basics COMMAND test_basics)

add_executable(test_node_cuts tests/test_node_cuts.cpp)
target_include_directories(test_node_cuts PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
add_test(NAME node_cuts COMMAND test_node_cuts)

# The bus of the module controllers: frames, address claim, states and the simulated nodes.
foreach(name can_protocol address_claim can_nodes boot_loader can_update input_node input_api)
  add_executable(test_${name} tests/test_${name}.cpp)
  target_include_directories(test_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
  add_test(NAME ${name} COMMAND test_${name})
endforeach()

add_executable(node_simulator tools/node_simulator.cpp)
target_include_directories(node_simulator PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
foreach(fault none fan_stop duplicate host_lost hw_trip update)
  add_test(NAME node_simulator_${fault} COMMAND node_simulator ${fault} 12000)
endforeach()

# The simulated input module: its requests, its page and its signed update.
add_executable(input_simulator tools/input_simulator.cpp)
target_include_directories(input_simulator PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_compile_definitions(input_simulator PRIVATE SYNWAVE_VERSION="${PROJECT_VERSION}"
                           SYNWAVE_PAGE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/core/input_page")
add_test(NAME input_simulator COMMAND input_simulator)

# The simulated module controller: the same core the chip will carry, run on a PC.
add_executable(module_simulator tools/module_simulator.cpp)
target_include_directories(module_simulator PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_compile_definitions(module_simulator PRIVATE SYNWAVE_VERSION="${PROJECT_VERSION}")
add_test(NAME module_simulator COMMAND module_simulator)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME sign_firmware COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p "test_*.py")
endif()
