cmake_minimum_required(VERSION 3.16)
project(bookstore LANGUAGES CXX)

# OJ 跑 `cmake .` 不带 build type，默认无优化会 TLE——兜底 Release
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(BOOKSTORE_ENABLE_TESTS "Build unit tests" OFF)
option(BOOKSTORE_ENABLE_SANITIZERS "Enable ASan and UBSan" OFF)
option(BOOKSTORE_ENABLE_WEB "Build HTTP server for Web GUI frontend" OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(bookstore_core STATIC src/projection/AccountProjection.cpp src/projection/FinanceProjection.cpp
  src/projection/BookBodyProjection.cpp
  src/projection/IsbnIndexProjection.cpp
  src/projection/KeywordIndexProjection.cpp
  src/state/Session.cpp
  src/executor/Executor.cpp)
target_compile_features(bookstore_core PUBLIC cxx_std_20)
target_include_directories(bookstore_core PUBLIC include)
target_compile_options(bookstore_core PUBLIC -Wall -Wextra)

add_library(bookstore_cli STATIC src/cli/parser.cpp
  src/cli/renderer.cpp
  src/cli/dispatcher.cpp)
target_link_libraries(bookstore_cli PUBLIC bookstore_core)

if(BOOKSTORE_ENABLE_SANITIZERS)
  target_compile_options(bookstore_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer -g)
  target_link_options(bookstore_core PUBLIC -fsanitize=address,undefined)
endif()

if(BOOKSTORE_ENABLE_TESTS)
  enable_testing()
  add_executable(bookstore_tests tests/main.cpp tests/test_storage.cpp tests/test_utility.cpp tests/test_log.cpp tests/test_projection.cpp tests/test_executor.cpp)
  target_include_directories(bookstore_tests PRIVATE vendor)
  target_link_libraries(bookstore_tests PRIVATE bookstore_core)
  add_test(NAME unit_tests COMMAND bookstore_tests)

  add_executable(bookstore_cli_tests tests/main.cpp tests/test_parser.cpp tests/test_cli.cpp)
  target_include_directories(bookstore_cli_tests PRIVATE vendor)
  target_link_libraries(bookstore_cli_tests PRIVATE bookstore_cli)
  add_test(NAME cli_unit_tests COMMAND bookstore_cli_tests)
endif()

add_executable(code src/main.cpp)
target_compile_definitions(code PRIVATE ONLINE_JUDGE)
target_link_libraries(code PRIVATE bookstore_cli)

if(BOOKSTORE_ENABLE_WEB)
  add_subdirectory(server)
endif()
