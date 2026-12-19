cmake_minimum_required(VERSION 3.22.1)
project(axiom_native VERSION 1.31.0 LANGUAGES C CXX)
option(AXIOM_WITH_LTO "Enable link-time optimization" OFF)
if(AXIOM_WITH_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT IPO_SUPPORTED OUTPUT IPO_ERROR LANGUAGES C CXX)
    if(NOT IPO_SUPPORTED)
        message(FATAL_ERROR "LTO is not supported by this toolchain: ${IPO_ERROR}")
    endif()
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
endif()
option(AXIOM_WITH_PDB "Build and install Windows MSVC program debug databases" OFF)
if(AXIOM_WITH_PDB)
    if(NOT WIN32 OR NOT MSVC)
        message(FATAL_ERROR "AXIOM_WITH_PDB requires Windows with MSVC")
    endif()
    # Debug and RelWithDebInfo already carry compiler debug information.
    add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<NOT:$<CONFIG:Debug,RelWithDebInfo>>>:/Z7>")
    add_link_options(/DEBUG:FULL "$<$<CONFIG:Release>:/OPT:REF>"
                     "$<$<CONFIG:Release>:/OPT:ICF>" "$<$<CONFIG:Release>:/INCREMENTAL:NO>")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)
include(cmake/AsmJit.cmake)
include(cmake/Testing.cmake)
# Native support is part of the SDK, independent of the retired entity library.
add_library(AxiomStd SHARED src/cpp/runtime/native_stdlib.cpp src/cpp/runtime/native_regex.cpp src/cpp/runtime/native_json.cpp src/cpp/runtime/native_system.cpp src/cpp/runtime/native_system_abi.cpp src/cpp/runtime/portable_stdlib.c)
target_include_directories(AxiomStd PRIVATE include PUBLIC Clib/include)
target_compile_definitions(AxiomStd PRIVATE AXIOM_STDLIB_BUILD)
target_link_libraries(AxiomStd PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(WIN32)
    target_link_libraries(AxiomStd PRIVATE user32 shell32)
endif()
if(MSVC)
    target_compile_options(AxiomStd PRIVATE /W4 /utf-8 "$<$<COMPILE_LANGUAGE:CXX>:/permissive->")
    set_property(TARGET AxiomStd PROPERTY C_STANDARD 11)
else()
    target_compile_options(AxiomStd PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(AxiomStd PRIVATE m)
endif()
add_custom_command(TARGET AxiomStd POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:AxiomStd>/include"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Clib/include/AxiomStd.hpp" "$<TARGET_FILE_DIR:AxiomStd>/include/AxiomStd.hpp"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Clib/include/object.hpp" "$<TARGET_FILE_DIR:AxiomStd>/include/object.hpp"
    VERBATIM)
install(TARGETS AxiomStd RUNTIME DESTINATION bin LIBRARY DESTINATION bin ARCHIVE DESTINATION lib)
install(FILES $<TARGET_LINKER_FILE:AxiomStd> DESTINATION bin)
install(FILES Clib/include/AxiomStd.hpp Clib/include/object.hpp DESTINATION include)
install(FILES Clib/include/AxiomStd.hpp DESTINATION bin/include)
set(AXIOM_AOT_ASSEMBLY_SYNTAX "" CACHE STRING "AOT assembly syntax: MASM or GAS")
if(NOT AXIOM_AOT_ASSEMBLY_SYNTAX)
    if(MSVC)
        set(AXIOM_AOT_ASSEMBLY_SYNTAX "MASM")
    else()
        set(AXIOM_AOT_ASSEMBLY_SYNTAX "GAS")
    endif()
endif()
string(TOUPPER "${AXIOM_AOT_ASSEMBLY_SYNTAX}" AXIOM_AOT_ASSEMBLY_SYNTAX)
set_property(CACHE AXIOM_AOT_ASSEMBLY_SYNTAX PROPERTY STRINGS MASM GAS)

add_library(axiom_bytecode STATIC src/cpp/bytecode/bytecode.cpp src/cpp/bytecode/bytecode_optimize.cpp src/cpp/language/type.cpp
    src/cpp/language/function.cpp
    src/cpp/language/type_helpers.cpp
    src/cpp/language/builtins.cpp
    src/cpp/language/lexer.cpp
    src/cpp/language/parser.cpp
    src/cpp/language/generic.cpp
    src/cpp/language/class.cpp
    src/cpp/language/type_checker.cpp
    src/cpp/language/optimizer.cpp
    src/cpp/language/compiler.cpp
    src/cpp/language/compile.cpp
    src/cpp/language/library.cpp
    src/cpp/vm/vm.cpp
    src/cpp/vm/vm_native.cpp
    src/cpp/vm/vm_execute.cpp
    src/cpp/vm/vm_library.cpp
    src/cpp/debug/diagnostic.cpp src/cpp/aot/aot.cpp src/cpp/aot/aot_native.cpp src/cpp/aot/aot_link.cpp src/cpp/language/lto.cpp)
set_target_properties(axiom_bytecode PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(axiom_bytecode PUBLIC include)
target_link_libraries(axiom_bytecode PRIVATE Threads::Threads)
target_link_libraries(axiom_bytecode PRIVATE axiom_asmjit)
target_sources(axiom_bytecode PRIVATE src/cpp/debug/debug.cpp src/cpp/jit/jit.cpp src/cpp/jit/jit_profile.cpp src/cpp/language/library_paths.cpp src/cpp/bytecode/assembler.cpp src/cpp/bytecode/bytecode_text.cpp)
target_sources(axiom_bytecode PRIVATE src/cpp/runtime/runtime_primitives.cpp)
target_sources(axiom_bytecode PRIVATE src/cpp/aot/aot_cpp.cpp)
option(AXIOM_RUNTIME_REWRITE "Link AOT-compiled Axiom runtime primitives in Release" OFF)
option(AXIOM_RUNTIME_EXPERIMENTAL_KERNELS "Use slower fine-grained Axiom kernels for experiments" OFF)
if(AXIOM_RUNTIME_EXPERIMENTAL_KERNELS)
    if(NOT AXIOM_RUNTIME_REWRITE)
        message(FATAL_ERROR "Experimental kernels require AXIOM_RUNTIME_REWRITE")
    endif()
    target_compile_definitions(axiom_bytecode PUBLIC "$<$<CONFIG:Release>:AXIOM_RUNTIME_EXPERIMENTAL_KERNELS=1>")
endif()
set(AXIOM_RUNTIME_REWRITE_OBJECT "" CACHE FILEPATH "Axiom runtime object produced by bootstrap tools")
if(AXIOM_RUNTIME_REWRITE)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|x64)$")
        message(FATAL_ERROR "Axiom runtime rewriting currently requires an x86-64 target")
    endif()
    if(NOT EXISTS "${AXIOM_RUNTIME_REWRITE_OBJECT}")
        message(FATAL_ERROR "Release runtime object is missing; use build.ps1 --release or build.sh --release")
    endif()
    set_source_files_properties("${AXIOM_RUNTIME_REWRITE_OBJECT}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(axiom_bytecode PRIVATE "$<$<CONFIG:Release>:${AXIOM_RUNTIME_REWRITE_OBJECT}>")
    target_compile_definitions(axiom_bytecode PUBLIC "$<$<CONFIG:Release>:AXIOM_RUNTIME_REWRITE=1>")
endif()
add_executable(runtime_rewrite_tests src/cpp/tests/runtime_rewrite_tests.cpp)
target_link_libraries(runtime_rewrite_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME runtime_rewrite_backend COMMAND runtime_rewrite_tests)
add_executable(runtime_text_tests src/cpp/tests/runtime_text_tests.cpp)
target_link_libraries(runtime_text_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME runtime_text_backend COMMAND runtime_text_tests)
add_executable(runtime_kernel_bench src/cpp/tests/runtime_kernel_bench.cpp)
target_link_libraries(runtime_kernel_bench PRIVATE axiom_bytecode)
axiom_add_test(NAME runtime_kernel_equivalence COMMAND runtime_kernel_bench --check)
add_executable(pass_tests src/cpp/tests/pass_tests.cpp)
target_link_libraries(pass_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME pass_statement COMMAND pass_tests)
add_executable(type_alias_tests src/cpp/tests/type_alias_tests.cpp)
add_executable(lto_tests src/cpp/tests/lto_tests.cpp)
target_link_libraries(lto_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME language_link_time_optimization COMMAND lto_tests)
target_link_libraries(type_alias_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME equivalent_type_aliases COMMAND type_alias_tests)
add_executable(slice_model_tests src/cpp/tests/slice_model_tests.cpp)
target_link_libraries(slice_model_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME inclusive_slices_and_models COMMAND slice_model_tests)
add_executable(axbin-as tool/axbin_as.cpp)
target_link_libraries(axbin-as PRIVATE axiom_bytecode)
install(TARGETS axbin-as RUNTIME DESTINATION bin)
add_executable(assembler_tests src/cpp/tests/assembler_tests.cpp)
target_link_libraries(assembler_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME bytecode_assembler_and_inline_asm COMMAND assembler_tests)
add_executable(bytecode_text_tests src/cpp/tests/bytecode_text_tests.cpp)
target_link_libraries(bytecode_text_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME bytecode_text_round_trip COMMAND bytecode_text_tests)
add_executable(protection_stack_tests src/cpp/tests/protection_stack_tests.cpp)
target_link_libraries(protection_stack_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME protection_stack COMMAND protection_stack_tests)
axiom_add_test(NAME cpp_aot_native_execution COMMAND "${CMAKE_COMMAND}"
    "-DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}" "-DCOMPILER=$<TARGET_FILE:axiomc>"
    "-DAOT=$<TARGET_FILE:axiom-aot>" "-DNATIVE_LIBRARY=$<TARGET_LINKER_FILE:AxiomStd>"
    "-DNATIVE_RUNTIME=$<TARGET_FILE:AxiomStd>" "-DGENERATOR=${CMAKE_GENERATOR}"
    "-DCXX=${CMAKE_CXX_COMPILER}" "-DMSVC_BUILD=${MSVC}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/cpp_aot_test.cmake")
add_executable(axiom-debug tool/axiom_debug.cpp)
target_link_libraries(axiom-debug PRIVATE axiom_bytecode)
install(TARGETS axiom-debug RUNTIME DESTINATION bin)
if(AXIOM_AOT_ASSEMBLY_SYNTAX STREQUAL "MASM")
    target_compile_definitions(axiom_bytecode PUBLIC AXIOM_AOT_ASSEMBLY_MASM=1)
elseif(AXIOM_AOT_ASSEMBLY_SYNTAX STREQUAL "GAS")
    target_compile_definitions(axiom_bytecode PUBLIC AXIOM_AOT_ASSEMBLY_GAS=1)
else()
    message(FATAL_ERROR "AXIOM_AOT_ASSEMBLY_SYNTAX must be MASM or GAS")
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(axiom_bytecode PUBLIC dl)
endif()

add_library(axiom_core SHARED src/cpp/runtime/runtime.cpp include/axiom/runtime.h)
add_library(axiom_native_stdlib ALIAS AxiomStd)
target_compile_definitions(axiom_bytecode PRIVATE
    AXIOM_NATIVE_STDLIB_PATH="$<TARGET_FILE:axiom_native_stdlib>"
    AXIOM_NATIVE_STDLIB_LINK="$<TARGET_LINKER_FILE:axiom_native_stdlib>")
add_dependencies(axiom_bytecode axiom_native_stdlib)
set_target_properties(axiom_core PROPERTIES OUTPUT_NAME AxiomCore)
target_compile_definitions(axiom_core PRIVATE AXIOM_CORE_BUILD)
target_include_directories(axiom_core PUBLIC include)
target_link_libraries(axiom_core PRIVATE axiom_bytecode)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/dump_program.h"
    COMMAND $<TARGET_FILE:axiomc> "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/dump_program.ax"
        -o "${CMAKE_CURRENT_BINARY_DIR}/dump_program.axbin"
    COMMAND $<TARGET_FILE:axbin-dump> --list "${CMAKE_CURRENT_BINARY_DIR}/dump_program.axbin"
        -o "${CMAKE_CURRENT_BINARY_DIR}/dump_program.h"
    DEPENDS axiomc axbin-dump "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/dump_program.ax"
    VERBATIM)
add_executable(run_list_c_test src/cpp/tests/run_list_c_test.c "${CMAKE_CURRENT_BINARY_DIR}/dump_program.h")
target_include_directories(run_list_c_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" include)
target_link_libraries(run_list_c_test PRIVATE axiom_core)
axiom_add_test(NAME core_run_list_and_c_dump COMMAND run_list_c_test)
axiom_add_test(NAME dump_list_cli COMMAND "${CMAKE_COMMAND}" "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
    "-DDUMP=$<TARGET_FILE:axbin-dump>" -P "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/dump_list_test.cmake")
if(MSVC)
    target_compile_options(run_list_c_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(run_list_c_test PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(MSVC)
    target_compile_options(axiom_bytecode PRIVATE /W4 /utf-8 /permissive- /MP)
else()
    target_compile_options(axiom_bytecode PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(axbin-dump tool/axbin_dump.cpp)
target_link_libraries(axbin-dump PRIVATE axiom_bytecode)
add_executable(axiomc apps/axiomc.cpp)
target_link_libraries(axiomc PRIVATE axiom_bytecode)
add_executable(axiom apps/axiom.cpp)
target_link_libraries(axiom PRIVATE axiom_bytecode)
add_executable(axiom-aot apps/axiom_aot.cpp)
target_link_libraries(axiom-aot PRIVATE axiom_bytecode)
add_executable(axiom-as tool/fake_assembler.cpp)
add_executable(axiom-ld tool/fake_linker.cpp)
target_include_directories(axiom-as PRIVATE include)
target_include_directories(axiom-ld PRIVATE include)
set_target_properties(axiom-as axiom-ld PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>/tools")
add_library(sample SHARED Clib/sample.cpp)
include(cmake/WindowsResources.cmake)
target_include_directories(sample PRIVATE Clib/include)
add_custom_target(axiom_system_library ALL
    COMMAND "${CMAKE_COMMAND}" "-DCOMPILER=$<TARGET_FILE:axiomc>"
        "-DRUNTIME=$<TARGET_FILE:axiom>"
        "-DSOURCE_DIRECTORY=${CMAKE_CURRENT_SOURCE_DIR}/std"
        "-DLIBRARY_DIRECTORY=$<TARGET_FILE_DIR:AxiomStd>"
        "-DOUTPUT_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/std/$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/../tools/compile-stdlib.cmake"
    DEPENDS axiomc axiom AxiomStd
    VERBATIM)
install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/std/$<CONFIG>/" DESTINATION bin/std
    FILES_MATCHING PATTERN "*.axbin" PATTERN "*.symbol" PATTERN "*.axdb"
    PATTERN ".stdlib-stage-*" EXCLUDE)
add_custom_target(axiom_pathlib_library DEPENDS axiom_system_library)
axiom_add_test(NAME python_style_standard_library COMMAND "${CMAKE_COMMAND}"
    "-DCOMPILER=$<TARGET_FILE:axiomc>" "-DRUNTIME=$<TARGET_FILE:axiom>"
    "-DSTD_DIR=${CMAKE_CURRENT_BINARY_DIR}/std/$<CONFIG>"
    "-DSOURCE_STD=${CMAKE_CURRENT_SOURCE_DIR}/std"
    "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/portable_stdlib.ax"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/portable-stdlib-test/$<CONFIG>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/portable_stdlib_test.cmake")
axiom_add_test(NAME axbuild_stdlib_workspace COMMAND "${CMAKE_COMMAND}"
    "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}/.." "-DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}"
    "-DCOMPILER=$<TARGET_FILE:axiomc>" "-DRUNTIME=$<TARGET_FILE:axiom>"
    "-DLIBRARY_DIRECTORY=$<TARGET_FILE_DIR:AxiomStd>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/stdlib_scripts_test.cmake")
add_executable(native_system_tests src/cpp/tests/native_system_tests.cpp)
target_link_libraries(native_system_tests PRIVATE AxiomStd Threads::Threads)
axiom_add_test(NAME sdk_native_system_abi COMMAND native_system_tests)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/std/system.ax")
add_executable(system_language_tests src/cpp/tests/system_language_tests.cpp)
target_link_libraries(system_language_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME system_language_wrapper COMMAND system_language_tests
    "$<TARGET_FILE:AxiomStd>" "${CMAKE_CURRENT_BINARY_DIR}/std/$<CONFIG>/system.axbin")
endif()

if(UNIX)
    find_program(AXIOM_BASH bash REQUIRED)
    axiom_add_test(NAME bash_build_scripts COMMAND "${AXIOM_BASH}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/bash_build_test.sh" "${CMAKE_CURRENT_SOURCE_DIR}/..")
endif()
add_executable(annotation_jit_tests src/cpp/tests/annotation_jit_tests.cpp)
add_executable(declaration_move_tests src/cpp/tests/declaration_move_tests.cpp)
target_link_libraries(declaration_move_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME declaration_moves_and_import_ownership COMMAND declaration_move_tests)
target_link_libraries(annotation_jit_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME annotations_debug_and_jit COMMAND annotation_jit_tests)
add_executable(adaptive_jit_tests src/cpp/tests/adaptive_jit_tests.cpp)
target_link_libraries(adaptive_jit_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME adaptive_loop_and_branch_jit COMMAND adaptive_jit_tests)
add_executable(register_allocation_tests src/cpp/tests/register_allocation_tests.cpp)
target_link_libraries(register_allocation_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME native_register_allocation COMMAND register_allocation_tests)
axiom_set_tests_properties(adaptive_loop_and_branch_jit PROPERTIES SKIP_RETURN_CODE 77)
add_executable(jit_warm_bench src/cpp/tests/jit_warm_bench.cpp)
target_link_libraries(jit_warm_bench PRIVATE axiom_bytecode ${CMAKE_DL_LIBS})
add_executable(asmjit_source_tests src/cpp/tests/asmjit_source_tests.cpp)
target_link_libraries(asmjit_source_tests PRIVATE axiom_asmjit)
axiom_add_test(NAME asmjit_source_execution COMMAND asmjit_source_tests)
axiom_set_tests_properties(asmjit_source_execution PROPERTIES SKIP_RETURN_CODE 77)
add_executable(compile_time_tests src/cpp/tests/compile_time_tests.cpp)
target_link_libraries(compile_time_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME inline_and_const_functions COMMAND compile_time_tests)
add_executable(bytecode_tests src/cpp/tests/bytecode_tests.cpp)
target_link_libraries(bytecode_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME bytecode_round_trip COMMAND bytecode_tests)
add_executable(bytecode_optimizer_tests src/cpp/tests/bytecode_optimizer_tests.cpp)
target_link_libraries(bytecode_optimizer_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME bytecode_post_generation_optimizer COMMAND bytecode_optimizer_tests)
add_executable(language_tests src/cpp/tests/language_tests.cpp)
target_link_libraries(language_tests PRIVATE axiom_bytecode)
if(MSVC)
    target_compile_options(language_tests PRIVATE /utf-8)
endif()
add_executable(diagnostic_tests src/cpp/tests/diagnostic_tests.cpp)
target_link_libraries(diagnostic_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME compiler_diagnostics COMMAND diagnostic_tests)
add_executable(catch_tests src/cpp/tests/catch_tests.cpp)
target_link_libraries(catch_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME typed_catch_dispatch COMMAND catch_tests)
add_executable(update_tests src/cpp/tests/update_tests.cpp)
target_link_libraries(update_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME update_operators COMMAND update_tests)
add_executable(symbol_tests src/cpp/tests/symbol_tests.cpp)
target_link_libraries(symbol_tests PRIVATE axiom_bytecode)
if(MSVC)
    target_compile_options(symbol_tests PRIVATE /utf-8)
endif()
axiom_add_test(NAME english_symbol_metadata COMMAND symbol_tests)
add_executable(performance_tests src/cpp/tests/performance_tests.cpp)
target_link_libraries(performance_tests PRIVATE axiom_bytecode)
add_executable(stress_tests src/cpp/tests/stress_tests.cpp)
target_link_libraries(stress_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME stress_and_abnormal_runtime COMMAND stress_tests)
add_executable(full_feature_tests src/cpp/tests/full_feature_tests.cpp)
target_link_libraries(full_feature_tests PRIVATE axiom_bytecode)
target_compile_definitions(full_feature_tests PRIVATE AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
axiom_add_test(NAME full_language_surface COMMAND full_feature_tests)
add_executable(std_entity_tests src/cpp/tests/std_entity_tests.cpp)
target_link_libraries(std_entity_tests PRIVATE axiom_bytecode)
target_compile_definitions(std_entity_tests PRIVATE AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_executable(aot_tests src/cpp/tests/aot_tests.cpp)
target_link_libraries(aot_tests PRIVATE axiom_bytecode)
target_compile_definitions(aot_tests PRIVATE
    AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    AXIOM_TEST_ASSEMBLER="$<TARGET_FILE:axiom-as>"
    AXIOM_TEST_LINKER="$<TARGET_FILE:axiom-ld>")
add_dependencies(aot_tests axiom-as axiom-ld)
axiom_add_test(NAME aot_assembly_generation COMMAND aot_tests)
add_executable(aot_native_tests src/cpp/tests/aot_native_tests.cpp)
target_link_libraries(aot_native_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME aot_native_lowering COMMAND aot_native_tests)
add_executable(aot_object_tests src/cpp/tests/aot_object_tests.cpp)
target_link_libraries(aot_object_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME aot_object_lowering COMMAND aot_object_tests)
add_executable(aot_group_tests src/cpp/tests/aot_group_tests.cpp)
target_link_libraries(aot_group_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME aot_group_lowering COMMAND aot_group_tests)
add_executable(aot_stdlib_tests src/cpp/tests/aot_stdlib_tests.cpp)
target_link_libraries(aot_stdlib_tests PRIVATE axiom_bytecode)
target_compile_definitions(aot_stdlib_tests PRIVATE AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
axiom_add_test(NAME aot_stdlib_lowering COMMAND aot_stdlib_tests)
add_executable(practical_stdlib_tests src/cpp/tests/practical_stdlib_tests.cpp)
target_link_libraries(practical_stdlib_tests PRIVATE axiom_bytecode)
target_compile_definitions(practical_stdlib_tests PRIVATE AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
axiom_add_test(NAME practical_standard_library COMMAND practical_stdlib_tests)
add_executable(process_probe src/cpp/tests/process_probe.cpp)
if(TARGET axiom_process)
add_executable(process_extension_tests src/cpp/tests/process_extension_tests.cpp)
target_link_libraries(process_extension_tests PRIVATE axiom_bytecode axiom_process)
target_compile_definitions(process_extension_tests PRIVATE
    AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    AXIOM_PROCESS_TEST_LIBRARY="$<TARGET_FILE:axiom_process>"
    AXIOM_PROCESS_TEST_PROBE="$<TARGET_FILE:process_probe>")
add_dependencies(process_extension_tests process_probe)
axiom_add_test(NAME process_cpp_extension COMMAND process_extension_tests)
else()
    message(STATUS "Process extension tests not registered: axiom_process target is absent")
endif()
add_executable(os_command_tests src/cpp/tests/os_command_tests.cpp)
target_link_libraries(os_command_tests PRIVATE axiom_bytecode)
target_compile_definitions(os_command_tests PRIVATE
    AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    AXIOM_OS_COMMAND_PROBE="$<TARGET_FILE:process_probe>")
add_dependencies(os_command_tests process_probe)
if(MSVC)
    target_compile_options(os_command_tests PRIVATE /utf-8)
endif()
axiom_add_test(NAME os_command_builtin COMMAND os_command_tests)
add_executable(os_radom_tests src/cpp/tests/os_radom_tests.cpp)
target_link_libraries(os_radom_tests PRIVATE axiom_bytecode Threads::Threads)
target_compile_definitions(os_radom_tests PRIVATE AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
axiom_add_test(NAME os_radom_builtin COMMAND os_radom_tests)
add_executable(os_sleep_tests src/cpp/tests/os_sleep_tests.cpp)
target_link_libraries(os_sleep_tests PRIVATE axiom_bytecode)
target_compile_definitions(os_sleep_tests PRIVATE AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
axiom_add_test(NAME os_sleep_builtin COMMAND os_sleep_tests)
axiom_set_tests_properties(os_sleep_builtin PROPERTIES TIMEOUT 60)
add_executable(crc32_tests src/cpp/tests/crc32_tests.cpp)
target_link_libraries(crc32_tests PRIVATE axiom_bytecode)
target_compile_definitions(crc32_tests PRIVATE AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
axiom_add_test(NAME crc32_and_string_bytes COMMAND crc32_tests)
add_executable(binary_bytes_tests src/cpp/tests/binary_bytes_tests.cpp)
target_link_libraries(binary_bytes_tests PRIVATE axiom_bytecode)
target_compile_definitions(binary_bytes_tests PRIVATE AXIOM_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
axiom_add_test(NAME binary_byte_conversions COMMAND binary_bytes_tests)
add_executable(logical_operator_tests src/cpp/tests/logical_operator_tests.cpp)
target_link_libraries(logical_operator_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME logical_operator_overloads COMMAND logical_operator_tests)
add_executable(fhandle_tests src/cpp/tests/fhandle_tests.cpp)
target_link_libraries(fhandle_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME function_handles COMMAND fhandle_tests)
add_executable(std_namespace_tests src/cpp/tests/std_namespace_tests.cpp)
target_link_libraries(std_namespace_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME standard_namespace_interfaces COMMAND std_namespace_tests)
add_executable(cast_assignment_tests src/cpp/tests/cast_assignment_tests.cpp)
target_link_libraries(cast_assignment_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME casts_assignment_and_list_append COMMAND cast_assignment_tests)
add_executable(ioput_byte_tests src/cpp/tests/ioput_byte_tests.cpp)
target_link_libraries(ioput_byte_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME ioput_byte_conversions COMMAND ioput_byte_tests)
add_executable(string_integer_tests src/cpp/tests/string_integer_tests.cpp)
target_link_libraries(string_integer_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME string_integer_constructor COMMAND string_integer_tests)
add_executable(bitwise_tests src/cpp/tests/bitwise_tests.cpp)
target_link_libraries(bitwise_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME bitwise_operators COMMAND bitwise_tests)
add_executable(bitnot_tests src/cpp/tests/bitnot_tests.cpp)
target_link_libraries(bitnot_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME bitwise_not COMMAND bitnot_tests)
add_executable(shift_tests src/cpp/tests/shift_tests.cpp)
add_executable(dynamic_import_tests src/cpp/tests/dynamic_import_tests.cpp)
add_executable(axi_interface_tests src/cpp/tests/axi_interface_tests.cpp)
add_executable(nullable_tests src/cpp/tests/nullable_tests.cpp)
add_executable(interpolation_tests src/cpp/tests/interpolation_tests.cpp)
target_link_libraries(interpolation_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME string_interpolation COMMAND interpolation_tests)
target_link_libraries(nullable_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME nullable_types COMMAND nullable_tests)
target_link_libraries(axi_interface_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME axi_declaration_files COMMAND axi_interface_tests)
add_library(dynamic_import_probe SHARED src/cpp/tests/dynamic_import_probe.cpp)
target_link_libraries(dynamic_import_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME dynamic_imports COMMAND dynamic_import_tests $<TARGET_FILE:dynamic_import_probe>)
target_link_libraries(shift_tests PRIVATE axiom_bytecode)
axiom_add_test(NAME shift_operators COMMAND shift_tests)
if(MSVC)
    target_compile_options(aot_stdlib_tests PRIVATE /utf-8)
endif()
if(WIN32 AND AXIOM_AOT_ASSEMBLY_SYNTAX STREQUAL "MASM")
    # Prefer the tools shipped with cl.exe. Git for Windows also installs a
    # 'link.exe' (GNU coreutils), which the Microsoft linker flags would break.
    get_filename_component(AXIOM_MSVC_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(AXIOM_NATIVE_ASSEMBLER NAMES ml64.exe HINTS "${AXIOM_MSVC_BIN_DIR}")
    find_program(AXIOM_NATIVE_LINKER NAMES link.exe HINTS "${AXIOM_MSVC_BIN_DIR}")
    find_library(AXIOM_NATIVE_KERNEL32 NAMES kernel32 PATHS
        ENV LIB
        "C:/Program Files (x86)/Windows Kits/10/Lib/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/um/x64")
    if(AXIOM_NATIVE_ASSEMBLER AND AXIOM_NATIVE_LINKER)
        if(AXIOM_NATIVE_KERNEL32)
            get_filename_component(AXIOM_NATIVE_LIB_DIR "${AXIOM_NATIVE_KERNEL32}" DIRECTORY)
            axiom_add_test(NAME aot_native_execution COMMAND aot_native_tests
                "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}" --executables)
            axiom_set_tests_properties(aot_native_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        else()
            axiom_add_test(NAME aot_native_execution COMMAND aot_native_tests
                "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
        endif()
    endif()
elseif(UNIX AND AXIOM_AOT_ASSEMBLY_SYNTAX STREQUAL "GAS")
    find_program(AXIOM_NATIVE_ASSEMBLER NAMES as)
    find_program(AXIOM_NATIVE_LINKER NAMES ld)
    if(AXIOM_NATIVE_ASSEMBLER AND AXIOM_NATIVE_LINKER)
        axiom_add_test(NAME aot_native_execution COMMAND aot_native_tests
            "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}" --executables)
    endif()
endif()
if(AXIOM_NATIVE_ASSEMBLER AND AXIOM_NATIVE_LINKER AND
        ((WIN32 AND AXIOM_AOT_ASSEMBLY_SYNTAX STREQUAL "MASM") OR
         (UNIX AND AXIOM_AOT_ASSEMBLY_SYNTAX STREQUAL "GAS")))
    axiom_add_test(NAME python_style_standard_library_native COMMAND "${CMAKE_COMMAND}"
        "-DCOMPILER=$<TARGET_FILE:axiomc>" "-DRUNTIME=$<TARGET_FILE:axiom>"
        "-DAOT=$<TARGET_FILE:axiom-aot>" "-DASSEMBLER=${AXIOM_NATIVE_ASSEMBLER}"
        "-DLINKER=${AXIOM_NATIVE_LINKER}" "-DSTD_DIR=${CMAKE_CURRENT_BINARY_DIR}/std/$<CONFIG>"
        "-DSOURCE_STD=${CMAKE_CURRENT_SOURCE_DIR}/std"
        "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/portable_stdlib_aot.ax"
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/portable-stdlib-native/$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/portable_stdlib_test.cmake")
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(python_style_standard_library_native PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
    if(TARGET system_language_tests)
    axiom_add_test(NAME system_language_aot COMMAND system_language_tests
        "$<TARGET_FILE:AxiomStd>" "${CMAKE_CURRENT_BINARY_DIR}/std/$<CONFIG>/system.axbin"
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(system_language_aot PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
    endif()
    axiom_add_test(NAME aot_object_execution COMMAND aot_object_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_add_test(NAME fhandle_aot_execution COMMAND fhandle_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(fhandle_aot_execution PROPERTIES TIMEOUT 60)
    axiom_add_test(NAME casts_assignment_native COMMAND cast_assignment_tests "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(casts_assignment_native PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
    axiom_add_test(NAME ioput_byte_aot_execution COMMAND ioput_byte_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(ioput_byte_aot_execution PROPERTIES TIMEOUT 60)
    axiom_add_test(NAME string_integer_aot_execution COMMAND string_integer_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(string_integer_aot_execution PROPERTIES TIMEOUT 60)
    axiom_add_test(NAME bitwise_aot_execution COMMAND bitwise_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(bitwise_aot_execution PROPERTIES TIMEOUT 60)
    axiom_add_test(NAME bitnot_aot_execution COMMAND bitnot_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(bitnot_aot_execution PROPERTIES TIMEOUT 60)
    axiom_add_test(NAME shift_aot_execution COMMAND shift_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(shift_aot_execution PROPERTIES TIMEOUT 60)
    axiom_add_test(NAME nullable_aot_execution COMMAND nullable_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(nullable_aot_execution PROPERTIES TIMEOUT 120)
    axiom_add_test(NAME interpolation_aot_execution COMMAND interpolation_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(interpolation_aot_execution PROPERTIES TIMEOUT 120)
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(nullable_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        axiom_set_tests_properties(interpolation_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        axiom_set_tests_properties(fhandle_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        axiom_set_tests_properties(ioput_byte_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        axiom_set_tests_properties(string_integer_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        axiom_set_tests_properties(bitwise_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        axiom_set_tests_properties(bitnot_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        axiom_set_tests_properties(shift_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
    axiom_add_test(NAME compile_time_aot_execution COMMAND compile_time_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_set_tests_properties(compile_time_aot_execution PROPERTIES TIMEOUT 60)
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(compile_time_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
    axiom_add_test(NAME aot_group_execution COMMAND aot_group_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    axiom_add_test(NAME aot_stdlib_execution COMMAND aot_stdlib_tests
        "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
    if(NOT WIN32 OR AXIOM_NATIVE_LIB_DIR)
        axiom_add_test(NAME practical_stdlib_aot_execution COMMAND practical_stdlib_tests
            "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
        axiom_add_test(NAME os_command_aot_execution COMMAND os_command_tests
            "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
        axiom_add_test(NAME os_radom_aot_execution COMMAND os_radom_tests
            "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
        axiom_set_tests_properties(os_radom_aot_execution PROPERTIES TIMEOUT 60)
        axiom_add_test(NAME os_sleep_aot_execution COMMAND os_sleep_tests
            "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
        axiom_set_tests_properties(os_sleep_aot_execution PROPERTIES TIMEOUT 60)
        axiom_add_test(NAME crc32_aot_execution COMMAND crc32_tests
            "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
        axiom_set_tests_properties(crc32_aot_execution PROPERTIES TIMEOUT 60)
        axiom_add_test(NAME binary_bytes_aot_execution COMMAND binary_bytes_tests
            "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
        axiom_set_tests_properties(binary_bytes_aot_execution PROPERTIES TIMEOUT 60)
        axiom_add_test(NAME logical_operator_aot_execution COMMAND logical_operator_tests
            "${AXIOM_NATIVE_ASSEMBLER}" "${AXIOM_NATIVE_LINKER}")
        axiom_set_tests_properties(logical_operator_aot_execution PROPERTIES TIMEOUT 60)
        if(WIN32)
            axiom_set_tests_properties(practical_stdlib_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
            axiom_set_tests_properties(os_command_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
            axiom_set_tests_properties(os_radom_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
            axiom_set_tests_properties(os_sleep_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
            axiom_set_tests_properties(crc32_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
            axiom_set_tests_properties(binary_bytes_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
            axiom_set_tests_properties(logical_operator_aot_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        endif()
    endif()
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(aot_stdlib_execution PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
endif()
if(WIN32)
    find_program(AXIOM_POWERSHELL NAMES pwsh powershell)
    if(AXIOM_POWERSHELL)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build.bat")
        axiom_add_test(NAME parallel_build_script COMMAND "${AXIOM_POWERSHELL}"
            -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/parallel_build_test.ps1"
            -SourceDirectory "${CMAKE_CURRENT_SOURCE_DIR}")
        else()
            message(STATUS "Legacy BAT test not registered: PowerShell build entry is used instead")
        endif()
        axiom_add_test(NAME inline_const_documentation COMMAND "${AXIOM_POWERSHELL}"
            -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/inline_const_documentation_test.ps1"
            -Compiler "$<TARGET_FILE:axiomc>" -Vm "$<TARGET_FILE:axiom>"
            -SourceDirectory "${CMAKE_CURRENT_SOURCE_DIR}/..")
        set(AXIOM_STD_BUILD_AOT_ARGS)
        if(AXIOM_AOT_ASSEMBLY_SYNTAX STREQUAL "MASM" AND AXIOM_NATIVE_ASSEMBLER AND
                AXIOM_NATIVE_LINKER AND AXIOM_NATIVE_LIB_DIR)
            list(APPEND AXIOM_STD_BUILD_AOT_ARGS -AotCompiler "$<TARGET_FILE:axiom-aot>"
                -Assembler "${AXIOM_NATIVE_ASSEMBLER}" -Linker "${AXIOM_NATIVE_LINKER}")
        endif()
        if(TARGET axiom_process AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/std/build.ps1")
        axiom_add_test(NAME standard_library_build_script COMMAND "${AXIOM_POWERSHELL}"
            -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/std_build_test.ps1"
            -Compiler "$<TARGET_FILE:axiomc>" -Vm "$<TARGET_FILE:axiom>"
            -NativeLibrary "$<TARGET_FILE:axiom_process>" -FailingCompiler "$<TARGET_FILE:process_probe>"
            -SourceDirectory "${CMAKE_CURRENT_SOURCE_DIR}" ${AXIOM_STD_BUILD_AOT_ARGS})
        if(AXIOM_STD_BUILD_AOT_ARGS)
            axiom_set_tests_properties(standard_library_build_script PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
        endif()
        else()
            message(STATUS "Standard library packaging test not registered: optional extension or build script is absent")
        endif()
    endif()
endif()
add_executable(runtime_library_tests src/cpp/tests/runtime_library_tests.cpp)
target_link_libraries(runtime_library_tests PRIVATE axiom_core)
target_compile_definitions(runtime_library_tests PRIVATE
    AXIOM_TEST_ASSEMBLER="$<TARGET_FILE:axiom-as>"
    AXIOM_TEST_LINKER="$<TARGET_FILE:axiom-ld>")
add_dependencies(runtime_library_tests axiom-as axiom-ld)
axiom_add_test(NAME dynamic_core_library COMMAND runtime_library_tests)
if(MSVC)
    target_compile_options(axiom_bytecode PRIVATE /bigobj)
endif()
install(TARGETS axiom_bytecode axiom_core axbin-dump axiomc axiom axiom-aot sample ARCHIVE DESTINATION lib RUNTIME DESTINATION bin LIBRARY DESTINATION bin)
install(TARGETS axiom_asmjit ARCHIVE DESTINATION lib)
install(TARGETS axiom-as axiom-ld RUNTIME DESTINATION bin/tools)
if(AXIOM_WITH_PDB)
    foreach(tool axiomc axiom axiom-aot axiom-debug axbin-as axbin-dump axiom_core AxiomStd sample)
        install(FILES "$<TARGET_PDB_FILE:${tool}>" DESTINATION bin)
    endforeach()
    foreach(tool axiom-as axiom-ld)
        install(FILES "$<TARGET_PDB_FILE:${tool}>" DESTINATION bin/tools)
    endforeach()
    axiom_add_test(NAME installed_pdb_files COMMAND "${CMAKE_COMMAND}"
        "-DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}" "-DCONFIG=$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/pdb_install_test.cmake")
endif()
install(FILES Clib/include/object.hpp Clib/include/sample.hpp DESTINATION bin/include)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE" DESTINATION bin)
install(DIRECTORY include/ DESTINATION include)
install(DIRECTORY header/ DESTINATION include/axiom)
install(DIRECTORY std/ DESTINATION bin/std FILES_MATCHING
    PATTERN "*.ax" PATTERN "*.axi" PATTERN ".vscode" EXCLUDE PATTERN "build" EXCLUDE)
install(SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CleanupLegacyStdlib.cmake")

find_program(AXIOM_PWSH NAMES pwsh)
if(AXIOM_PWSH)
    axiom_add_test(NAME language_lto_cli COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/lto_cli_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -Runtime "$<TARGET_FILE:axiom>"
        -Dump "$<TARGET_FILE:axbin-dump>" -Aot "$<TARGET_FILE:axiom-aot>"
        -Debugger "$<TARGET_FILE:axiom-debug>" -Assembler "${AXIOM_NATIVE_ASSEMBLER}"
        -Linker "${AXIOM_NATIVE_LINKER}" -StdDirectory "$<TARGET_FILE_DIR:AxiomStd>")
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(language_lto_cli PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
    axiom_add_test(NAME sdk_tool_source_layout COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/source_layout_test.ps1")
    axiom_add_test(NAME build_feature_options COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/build_feature_options_test.ps1")
    axiom_add_test(NAME cli_silent_and_version COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/cli_output_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -Runtime "$<TARGET_FILE:axiom>"
        -Aot "$<TARGET_FILE:axiom-aot>" -Dump "$<TARGET_FILE:axbin-dump>"
        -Debugger "$<TARGET_FILE:axiom-debug>" -Assembler "$<TARGET_FILE:axbin-as>"
        -NativeAssembler "$<TARGET_FILE:axiom-as>" -Linker "$<TARGET_FILE:axiom-ld>"
        -SystemAssembler "${AXIOM_NATIVE_ASSEMBLER}" -SystemLinker "${AXIOM_NATIVE_LINKER}")
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(cli_silent_and_version PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
    axiom_add_test(NAME compiler_standard_library_path COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/compiler_std_path_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -SourceDirectory "${CMAKE_CURRENT_SOURCE_DIR}")
    axiom_add_test(NAME type_alias_imports COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/type_alias_import_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -Runtime "$<TARGET_FILE:axiom>")
    axiom_add_test(NAME stripped_symbols_and_debugger COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/nosymbol_debug_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -Runtime "$<TARGET_FILE:axiom>"
        -Dump "$<TARGET_FILE:axbin-dump>" -Debugger "$<TARGET_FILE:axiom-debug>"
        -Aot "$<TARGET_FILE:axiom-aot>")
    axiom_add_test(NAME runtime_build_modes COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/runtime_build_test.ps1"
        -Root "${CMAKE_CURRENT_SOURCE_DIR}/..")
    axiom_add_test(NAME bytecode_assembler_library COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/assembler_library_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -Assembler "$<TARGET_FILE:axbin-as>"
        -Runtime "$<TARGET_FILE:axiom>")
    axiom_add_test(NAME aot_output_stages COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/aot_stages_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -Aot "$<TARGET_FILE:axiom-aot>"
        -Assembler "$<TARGET_FILE:axiom-as>" -Linker "$<TARGET_FILE:axiom-ld>"
        -NativeAssembler "${AXIOM_NATIVE_ASSEMBLER}")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/std/ini.ax")
        axiom_add_test(NAME ini_standard_library COMMAND "${AXIOM_PWSH}" -NoProfile -File
            "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/ini_library_test.ps1"
            -Compiler "$<TARGET_FILE:axiomc>" -Runtime "$<TARGET_FILE:axiom>"
            -LibrarySource "${CMAKE_CURRENT_SOURCE_DIR}/std/ini.ax")
        axiom_set_tests_properties(ini_standard_library PROPERTIES TIMEOUT 120)
    endif()
    axiom_add_test(NAME bytecode_assembler_cli COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/assembler_cli_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -Assembler "$<TARGET_FILE:axbin-as>"
        -Runtime "$<TARGET_FILE:axiom>" -Aot "$<TARGET_FILE:axiom-aot>"
        -NativeAssembler "${AXIOM_NATIVE_ASSEMBLER}" -NativeLinker "${AXIOM_NATIVE_LINKER}")
    if(WIN32 AND AXIOM_NATIVE_LIB_DIR)
        axiom_set_tests_properties(bytecode_assembler_cli PROPERTIES ENVIRONMENT "LIB=${AXIOM_NATIVE_LIB_DIR}")
    endif()
    axiom_add_test(NAME cpp_format_policy COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/cpp_format_test.ps1"
        -Root "${CMAKE_CURRENT_SOURCE_DIR}/..")
    axiom_add_test(NAME annotation_debugger_cli COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/annotation_cli_test.ps1"
        -Compiler "$<TARGET_FILE:axiomc>" -Runtime "$<TARGET_FILE:axiom>" -Debugger "$<TARGET_FILE:axiom-debug>")
    axiom_add_test(NAME pwsh_build_scripts COMMAND "${AXIOM_PWSH}" -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tool/tests/pwsh_build_test.ps1"
        -Root "${CMAKE_CURRENT_SOURCE_DIR}/..")
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/std/text.ax" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/std/numbers.ax" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/std/collections.ax")
    foreach(optional_test practical_standard_library practical_stdlib_aot_execution)
        if(TEST ${optional_test})
            axiom_set_tests_properties(${optional_test} PROPERTIES DISABLED TRUE)
        endif()
    endforeach()
    message(STATUS "Practical entity-library tests disabled: text/numbers/collections sources are absent")
endif()

# Compile Axiom wrappers only after every native SDK/tool/test target is ready.
# Tests consume the wrappers at execution time, not while compiling their C++.
function(axiom_stdlib_after_native_targets directory)
    get_property(native_targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(native_target IN LISTS native_targets)
        get_target_property(native_type "${native_target}" TYPE)
        get_target_property(excluded "${native_target}" EXCLUDE_FROM_ALL)
        if(NOT excluded AND native_type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY)$")
            add_dependencies(axiom_system_library "${native_target}")
            add_dependencies(axiom_pathlib_library "${native_target}")
        endif()
    endforeach()
    get_property(native_subdirectories DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
    foreach(native_subdirectory IN LISTS native_subdirectories)
        axiom_stdlib_after_native_targets("${native_subdirectory}")
    endforeach()
endfunction()
if(NOT BUILD_TESTING)
    axiom_exclude_test_targets("${CMAKE_CURRENT_SOURCE_DIR}")
endif()
axiom_stdlib_after_native_targets("${CMAKE_CURRENT_SOURCE_DIR}")

# Explicit bootstrap target: never depends on the final, Axiom-backed SDK.
option(AXIOM_BUILD_RUNTIME_OBJECT "Build runtime object with this C++ bootstrap SDK" OFF)
if(AXIOM_BUILD_RUNTIME_OBJECT)
    if(AXIOM_RUNTIME_REWRITE)
        message(FATAL_ERROR "Bootstrap must use the C++ runtime")
    endif()
    if(NOT AXIOM_NATIVE_ASSEMBLER)
        message(FATAL_ERROR "A real native assembler is required for the Release runtime")
    endif()
    if(WIN32)
        set(runtime_extension obj)
    else()
        set(runtime_extension o)
    endif()
    set(runtime_directory "${CMAKE_CURRENT_BINARY_DIR}/runtime")
    set(runtime_object "${runtime_directory}/primitives.${runtime_extension}")
    add_custom_command(OUTPUT "${runtime_object}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${runtime_directory}"
        COMMAND $<TARGET_FILE:axiomc> "${CMAKE_CURRENT_SOURCE_DIR}/src/axiom/crc32.ax"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/axiom/numeric.ax"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/axiom/text.ax"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/axiom/classify.ax"
            --library -o "${runtime_directory}/primitives.axbin"
        COMMAND $<TARGET_FILE:axiom-aot> "${runtime_directory}/primitives.axbin"
            --library --object -o "${runtime_object}" --system-tools
            --assembler "${AXIOM_NATIVE_ASSEMBLER}"
        DEPENDS axiomc axiom-aot "${CMAKE_CURRENT_SOURCE_DIR}/src/axiom/crc32.ax"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/axiom/numeric.ax"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/axiom/text.ax"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/axiom/classify.ax"
        BYPRODUCTS "${runtime_directory}/primitives.ax" "${runtime_directory}/primitives.axbin"
            "${runtime_directory}/primitives.symbol"
        VERBATIM)
    add_custom_target(axiom_runtime_object DEPENDS "${runtime_object}")
endif()
