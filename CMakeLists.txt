cmake_minimum_required(VERSION 3.16)
project(bookstore LANGUAGES CXX)

# OJ 跑 `cmake .` 不带 build type，默认无优化会 TLE——兜底 Release
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(BOOKSTORE_ENABLE_TESTS "Enable unit tests" OFF)
option(BOOKSTORE_ENABLE_SANITIZERS "Enable ASan and UBSan" OFF)
option(BOOKSTORE_ENABLE_WEB "Enable lightweight HTTP server and web frontend" OFF)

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
  include(FetchContent)

  set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
  set(JSON_BuildTests OFF CACHE INTERNAL "")
  set(JSON_Install OFF CACHE INTERNAL "")

  FetchContent_Declare(
    httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.18.3.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(httplib nlohmann_json)

  add_executable(bookstore_server server/main.cpp)
  target_include_directories(bookstore_server PRIVATE server)
  target_link_libraries(bookstore_server PRIVATE bookstore_cli httplib::httplib nlohmann_json::nlohmann_json)
  target_compile_features(bookstore_server PRIVATE cxx_std_20)
endif()
