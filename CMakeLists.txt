cmake_minimum_required(VERSION 3.16)
project(bookstore LANGUAGES CXX)

# OJ 跑 `cmake .` 不带 build type，默认无优化会 TLE——兜底 Release
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(code src/main.cpp)
target_compile_features(code PRIVATE cxx_std_20)
target_include_directories(code PRIVATE include)
target_compile_options(code PRIVATE -Wall -Wextra)
