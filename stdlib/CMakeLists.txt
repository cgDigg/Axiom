cmake_minimum_required(VERSION 3.24)
project(axiom_native VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(Win SHARED src/Win.cpp include/object.hpp)
target_include_directories(Win PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)