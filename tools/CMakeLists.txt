cmake_minimum_required(VERSION 3.20)
project(mclang_symbol_tool LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(mclang-symbol symbol_gen.cpp)
install(TARGETS mclang-symbol RUNTIME DESTINATION bin)

if(MSVC)
    target_compile_options(mclang-symbol PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(mclang-symbol PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_test(NAME symbol_basic
    COMMAND mclang-symbol convert "a:int, text:str" int)
set_tests_properties(symbol_basic PROPERTIES
    PASS_REGULAR_EXPRESSION "_Fconvertisi")

add_test(NAME symbol_array
    COMMAND mclang-symbol first "values:int[4]" int)
set_tests_properties(symbol_array PROPERTIES
    PASS_REGULAR_EXPRESSION "_Ffirstiai")
