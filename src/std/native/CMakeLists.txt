cmake_minimum_required(VERSION 3.22.1)
project(axiom_process_extension LANGUAGES CXX)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build configuration" FORCE)
endif()

add_library(axiom_process SHARED process.cpp)
set_target_properties(axiom_process PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
if(APPLE)
    set_target_properties(axiom_process PROPERTIES SUFFIX ".so")
endif()
target_compile_features(axiom_process PRIVATE cxx_std_20)
target_include_directories(axiom_process PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Clib/include")
if(MSVC)
    set_property(TARGET axiom_process PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_options(axiom_process PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(axiom_process PRIVATE -Wall -Wextra -Wpedantic)
endif()

install(TARGETS axiom_process RUNTIME DESTINATION bin/std LIBRARY DESTINATION bin/std)
install(FILES include/axiom_process.hpp ../../Clib/include/object.hpp DESTINATION bin/std/include)
