include(FetchContent)

if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
set(HTTPLIB_TEST OFF CACHE BOOL "" FORCE)
set(HTTPLIB_COMPILE OFF CACHE BOOL "" FORCE)

set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")

FetchContent_Declare(
  httplib
  URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.18.3.tar.gz
)

FetchContent_Declare(
  nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)

FetchContent_MakeAvailable(httplib nlohmann_json)

add_executable(bookstore_server main.cpp)
target_compile_features(bookstore_server PRIVATE cxx_std_20)
target_link_libraries(bookstore_server PRIVATE
  bookstore_cli
  httplib::httplib
  nlohmann_json::nlohmann_json
)
target_compile_definitions(bookstore_server PRIVATE
  BOOKSTORE_DEFAULT_WEB_DIR="${CMAKE_SOURCE_DIR}/web"
)
