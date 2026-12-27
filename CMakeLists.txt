cmake_minimum_required(VERSION 3.16)
project(blazium_games_defold LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(blazium_games_core STATIC
  blazium_games/src/core/blazium_api.cpp
  blazium_games/src/core/blazium_jpeg.cpp)
target_include_directories(blazium_games_core PUBLIC
  blazium_games/src)

target_link_libraries(blazium_games_core PUBLIC ${CMAKE_DL_LIBS})

add_executable(blazium_portable_tests tests/test_portable.cpp)
target_link_libraries(blazium_portable_tests PRIVATE blazium_games_core)

add_executable(blazium_core_tests tests/test_core.cpp)
target_link_libraries(blazium_core_tests PRIVATE blazium_games_core)

add_executable(blazium_lua_bind_tests
  tests/test_lua_bind.cpp
  blazium_games/src/blazium_bind.cpp)
target_include_directories(blazium_lua_bind_tests PRIVATE
  tests/mock_dmsdk
  blazium_games/src)
target_link_libraries(blazium_lua_bind_tests PRIVATE blazium_games_core)

enable_testing()
add_test(NAME portable COMMAND blazium_portable_tests)
add_test(NAME core COMMAND blazium_core_tests)
add_test(NAME lua_bind COMMAND blazium_lua_bind_tests)

add_test(NAME html5_origins
  COMMAND ${CMAKE_COMMAND}
    -DJS=${CMAKE_SOURCE_DIR}/blazium_games/lib/web/library_blazium_games.js
    -P ${CMAKE_SOURCE_DIR}/tests/check_html5.cmake)
