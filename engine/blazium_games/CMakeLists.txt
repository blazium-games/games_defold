cmake_minimum_required(VERSION 4.0)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../scripts/cmake")
include(defold)

project(defold_blazium_games LANGUAGES ${DEFOLD_LANGUAGE_LIST})

set(BLAZIUM_ROOT "${CMAKE_CURRENT_LIST_DIR}")
set(BLAZIUM_SRC "${BLAZIUM_ROOT}/src")

if(TARGET_PLATFORM MATCHES "^(wasm-web|wasm_pthread-web)$")
  set(BLAZIUM_ENTRY "${BLAZIUM_SRC}/script_blazium_games_js.cpp")
else()
  set(BLAZIUM_ENTRY "${BLAZIUM_SRC}/script_blazium_games.cpp")
endif()

defold_add_library(blazium_games STATIC
  "${BLAZIUM_ENTRY}"
  "${BLAZIUM_SRC}/blazium_bind.cpp"
  "${BLAZIUM_SRC}/core/blazium_api.cpp")
target_include_directories(blazium_games PUBLIC "${BLAZIUM_SRC}")
defold_target_link_libraries(blazium_games "${TARGET_PLATFORM}" SCOPE PUBLIC extension script lua dlib)
if(TARGET_PLATFORM MATCHES "linux" AND NOT TARGET_PLATFORM MATCHES "android")
  target_link_libraries(blazium_games PUBLIC dl)
endif()

defold_add_library(blazium_games_null STATIC "${BLAZIUM_SRC}/blazium_games_null.cpp")
target_include_directories(blazium_games_null PUBLIC "${BLAZIUM_SRC}")
defold_target_link_libraries(blazium_games_null "${TARGET_PLATFORM}" SCOPE PUBLIC extension)

defold_install_targets(TARGETS blazium_games blazium_games_null
  ARCHIVE DESTINATION lib/${TARGET_PLATFORM}
  LIBRARY DESTINATION lib/${TARGET_PLATFORM}
  RUNTIME DESTINATION bin/${TARGET_PLATFORM})

defold_install_js_library("${BLAZIUM_ROOT}/js/library_blazium_games.js")

if(BUILD_TESTS)
  add_subdirectory(src/test)
endif()
