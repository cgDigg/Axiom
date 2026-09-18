cmake_minimum_required(VERSION 3.24)
project(axiom_native VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(AxiomStd SHARED src/entity.cpp include/axiom/entity.hpp)
target_include_directories(AxiomStd PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(AxiomStd PRIVATE AXIOM_STDLIB_BUILD)
add_library(Axiom::Std ALIAS AxiomStd)

if(MSVC)
    target_compile_options(AxiomStd PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(AxiomStd PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(Win SHARED src/Win.cpp include/object.hpp)
target_include_directories(Win PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

include(CTest)
if(BUILD_TESTING)
    add_executable(entity_stdlib_tests tests/entity_tests.cpp)
    target_link_libraries(entity_stdlib_tests PRIVATE Axiom::Std)
    add_test(NAME entity_standard_library COMMAND entity_stdlib_tests)
endif()

install(TARGETS AxiomStd Win RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)
