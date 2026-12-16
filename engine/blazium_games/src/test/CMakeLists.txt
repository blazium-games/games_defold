cmake_minimum_required(VERSION 4.0)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../../../scripts/cmake")
include(defold)

set(BLAZIUM_TEST_EXPORT_FILE "${CMAKE_CURRENT_BINARY_DIR}/blazium_test_exported_symbols.cpp")
defold_create_exported_symbols_file("${BLAZIUM_TEST_EXPORT_FILE}" BlaziumGamesExt)

defold_add_executable(test_blazium_games
  "${CMAKE_CURRENT_LIST_DIR}/test_blazium_games.cpp"
  "${BLAZIUM_TEST_EXPORT_FILE}")
target_include_directories(test_blazium_games PRIVATE "${CMAKE_CURRENT_LIST_DIR}/..")
defold_target_link_libraries(test_blazium_games "${TARGET_PLATFORM}" SCOPE PRIVATE
  testmain blazium_games extension script lua dlib)
defold_register_test_target(test_blazium_games TRUE "${CMAKE_CURRENT_LIST_DIR}/../..")