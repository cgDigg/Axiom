cmake_minimum_required(VERSION 3.20)
project(axiom_tools LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(axiom-symbol symbol_gen.cpp)

add_library(axiom-bytecode-reader STATIC ../src/src/cpp/bytecode.cpp)
target_include_directories(axiom-bytecode-reader PUBLIC ../src/include)
add_executable(axbin-info axbin_info.cpp)
target_link_libraries(axbin-info PRIVATE axiom-bytecode-reader)
add_executable(axbin-disasm axbin_disasm.cpp legacy_lbc.cpp)
target_link_libraries(axbin-disasm PRIVATE axiom-bytecode-reader)

install(TARGETS axiom-symbol axbin-info axbin-disasm RUNTIME DESTINATION bin)

if(MSVC)
    target_compile_options(axiom-symbol PRIVATE /W4 /utf-8 /permissive-)
    target_compile_options(axiom-bytecode-reader PRIVATE /W4 /utf-8 /permissive-)
    target_compile_options(axbin-info PRIVATE /W4 /utf-8 /permissive-)
    target_compile_options(axbin-disasm PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(axiom-symbol PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(axiom-bytecode-reader PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(axbin-info PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(axbin-disasm PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_test(NAME symbol_basic
    COMMAND axiom-symbol convert "a:int, text:str" int)
set_tests_properties(symbol_basic PROPERTIES
    PASS_REGULAR_EXPRESSION "_Fconvertisi")

add_test(NAME symbol_array
    COMMAND axiom-symbol first "values:int[4]" int)
set_tests_properties(symbol_array PROPERTIES
    PASS_REGULAR_EXPRESSION "_Ffirstiai")

add_executable(axbin-info-fixture tests/axbin_info_fixture.cpp)
target_link_libraries(axbin-info-fixture PRIVATE axiom-bytecode-reader)
add_test(NAME info_fixture
    COMMAND axbin-info-fixture "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(info_fixture PROPERTIES FIXTURES_SETUP info_file)
add_test(NAME info_limited_output
    COMMAND axbin-info "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(info_limited_output PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "name=local::add parameters=\\(int,int\\) return=int address=0 variables=2 instructions=2")
add_test(NAME info_qualified_members
    COMMAND axbin-info "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(info_qualified_members PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "name=math::Util::work parameters=\\(int\\) return=int address=3 variables=2 instructions=0")
add_test(NAME disasm_full_output
    COMMAND axbin-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(disasm_full_output PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "symbol=_CBox_____Fgeti")
add_test(NAME disasm_file_output
    COMMAND axbin-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin"
            -o "${CMAKE_CURRENT_BINARY_DIR}/info-test.disasm")
set_tests_properties(disasm_file_output PROPERTIES FIXTURES_REQUIRED info_file)
add_test(NAME disasm_inheritance_symbols
    COMMAND axbin-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(disasm_inheritance_symbols PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "name=\"Child\" kind=\"空间\" mangled=_CChild type=\"Child\" base=\"Base\"")
set(LEGACY_LBC_FIXTURE "${CMAKE_CURRENT_SOURCE_DIR}/../example/control-merged.lbc")
if(EXISTS "${LEGACY_LBC_FIXTURE}")
    add_test(NAME disasm_legacy_langlbc1
        COMMAND axbin-disasm "${LEGACY_LBC_FIXTURE}")
    set_tests_properties(disasm_legacy_langlbc1 PROPERTIES
        PASS_REGULAR_EXPRESSION "langlbc version=1 format=1")
else()
    message(STATUS "Legacy LANGLBC1 fixture not found; compatibility test is skipped")
endif()

add_test(NAME disasm_exception_opcodes
    COMMAND axbin-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(disasm_exception_opcodes PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "try_begin[ ]+format=0 flags=0 a=5 b=0 c=0 ; catch_address=5")
add_test(NAME disasm_c_extension
    COMMAND axbin-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(disasm_c_extension PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "name=\"crash\".*kind=c-extension dependency=1")
add_test(NAME disasm_rejects_source
    COMMAND axbin-disasm "${CMAKE_CURRENT_SOURCE_DIR}/../src/examples/c_extension.ax")
set_tests_properties(disasm_rejects_source PROPERTIES
    WILL_FAIL TRUE)
add_test(NAME disasm_free_local
    COMMAND axbin-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(disasm_free_local PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "free_local[ ]+format=0 flags=0 a=0 b=0 c=0 ; local_slot=0 lifetime=end")
add_test(NAME disasm_groups_code_by_function
    COMMAND axbin-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(disasm_groups_code_by_function PROPERTIES
    FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "function 0 name=\"add\".*kind=local:\n  00000000[ ]+LLCL")
add_test(NAME disasm_branch_targets COMMAND axbin-disasm "${CMAKE_CURRENT_BINARY_DIR}/info-test.axbin")
set_tests_properties(disasm_branch_targets PROPERTIES FIXTURES_REQUIRED info_file
    PASS_REGULAR_EXPRESSION "true_target=12 false_target=12")
