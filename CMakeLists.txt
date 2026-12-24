cmake_minimum_required(VERSION 3.16)
project(blazium_games_defold LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(blazium_games_core STATIC
  engine/blazium_games/src/core/blazium_api.cpp)
target_include_directories(blazium_games_core PUBLIC
  engine/blazium_games/src)

add_executable(blazium_core_tests tests/test_core.cpp)
target_link_libraries(blazium_core_tests PRIVATE blazium_games_core)

add_executable(blazium_lua_bind_tests
  tests/test_lua_bind.cpp
  engine/blazium_games/src/blazium_bind.cpp)
target_include_directories(blazium_lua_bind_tests PRIVATE
  tests/mock_dmsdk
  engine/blazium_games/src)
target_link_libraries(blazium_lua_bind_tests PRIVATE blazium_games_core)

enable_testing()
add_test(NAME core COMMAND blazium_core_tests)
add_test(NAME lua_bind COMMAND blazium_lua_bind_tests)

add_test(NAME html5_origins
  COMMAND ${CMAKE_COMMAND}
    -DJS=${CMAKE_SOURCE_DIR}/engine/blazium_games/js/library_blazium_games.js
    -P ${CMAKE_SOURCE_DIR}/tests/check_html5.cmake)
