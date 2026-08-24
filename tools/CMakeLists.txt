cmake_minimum_required(VERSION 3.20)
project(mclang_tools LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(mclang-symbol symbol_gen.cpp)

add_library(mclang-bytecode-reader STATIC ../src/src/bytecode.cpp)
target_include_directories(mclang-bytecode-reader PUBLIC ../src/include)
add_executable(mclbc-info mclbc_info.cpp)
target_link_libraries(mclbc-info PRIVATE mclang-bytecode-reader)
add_executable(mclbc-disasm mclbc_disasm.cpp legacy_lbc.cpp)
target_link_libraries(mclbc-disasm PRIVATE mclang-bytecode-reader)

install(TARGETS mclang-symbol mclbc-info mclbc-disasm RUNTIME DESTINATION bin)

if(MSVC)
    target_compile_options(mclang-symbol PRIVATE /W4 /utf-8 /permissive-)
    target_compile_options(mclang-bytecode-reader PRIVATE /W4 /utf-8 /permissive-)
    target_compile_options(mclbc-info PRIVATE /W4 /utf-8 /permissive-)
    target_compile_options(mclbc-disasm PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(mclang-symbol PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(mclang-bytecode-reader PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(mclbc-info PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(mclbc-disasm PRIVATE -Wall -Wextra -Wpedantic)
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

add_executable(mclbc-info-fixture tests/mclbc_info_fixture.cpp)
target_link_libraries(mclbc-info-fixture PRIVATE mclang-bytecode-reader)
add_test(NAME info_fixture
    COMMAND mclbc-info-fixture "${CMAKE_CURRENT_BINARY_DIR}/info-test.mclbc")
set_tests_properties(info_fixture PROPERTIES FIXTURES_SETUP info_file)
add_test(NAME info_limited_output
    COMMAND mclbc-info "${CMAKE_CURRENT_BINARY_DIR}/info-test.mclbc")
set_tests_properties(info_limited_output PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "name=local::add parameters=\\(int,int\\) return=int address=0 variables=2 instructions=2")
add_test(NAME info_qualified_members
    COMMAND mclbc-info "${CMAKE_CURRENT_BINARY_DIR}/info-test.mclbc")
set_tests_properties(info_qualified_members PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "name=math::Util::work parameters=\\(int\\) return=int address=3 variables=2 instructions=0")
add_test(NAME disasm_full_output
    COMMAND mclbc-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.mclbc")
set_tests_properties(disasm_full_output PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "symbol=_CBox@_Fgeti")
add_test(NAME disasm_file_output
    COMMAND mclbc-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.mclbc"
            -o "${CMAKE_CURRENT_BINARY_DIR}/info-test.disasm")
set_tests_properties(disasm_file_output PROPERTIES FIXTURES_REQUIRED info_file)
add_test(NAME disasm_inheritance_symbols
    COMMAND mclbc-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.mclbc")
set_tests_properties(disasm_inheritance_symbols PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "name=\"Child\" kind=\"空间\" mangled=_CChild type=\"Child\" base=\"Base\"")
set(LEGACY_LBC_FIXTURE "${CMAKE_CURRENT_SOURCE_DIR}/../example/control-merged.lbc")
if(EXISTS "${LEGACY_LBC_FIXTURE}")
    add_test(NAME disasm_legacy_langlbc1
        COMMAND mclbc-disasm "${LEGACY_LBC_FIXTURE}")
    set_tests_properties(disasm_legacy_langlbc1 PROPERTIES
        PASS_REGULAR_EXPRESSION "langlbc version=1 format=1")
else()
    message(STATUS "Legacy LANGLBC1 fixture not found; compatibility test is skipped")
endif()
