# Shared, single-line source manifest. Also read by the NMake configurator.
CORE_SOURCES = src/cpp/bytecode.cpp src/cpp/bytecode_optimize.cpp src/cpp/language.cpp src/cpp/aot.cpp src/cpp/aot_native.cpp src/cpp/aot_link.cpp src/cpp/lto.cpp src/cpp/debug.cpp src/cpp/jit.cpp src/cpp/jit_profile.cpp src/cpp/library_paths.cpp src/cpp/assembler.cpp src/cpp/bytecode_text.cpp src/cpp/runtime_primitives.cpp src/cpp/aot_cpp.cpp
STDLIB_SOURCES = src/cpp/native_system.cpp src/cpp/native_system_abi.cpp src/cpp/native_stdlib.cpp
TOOLS = axiom axiomc axiom-aot axiom-debug axbin-dump axbin-as
FAKE_TOOLS = axiom-as axiom-ld
TESTS = declaration_move_tests std_namespace_tests cast_assignment_tests lto_tests interpolation_tests nullable_tests axi_interface_tests dynamic_import_tests runtime_rewrite_tests runtime_text_tests runtime_kernel_bench pass_tests type_alias_tests assembler_tests bytecode_text_tests protection_stack_tests annotation_jit_tests adaptive_jit_tests register_allocation_tests asmjit_source_tests compile_time_tests bytecode_tests bytecode_optimizer_tests diagnostic_tests catch_tests update_tests symbol_tests stress_tests full_feature_tests aot_tests aot_native_tests aot_object_tests aot_group_tests aot_stdlib_tests os_command_tests os_radom_tests os_sleep_tests crc32_tests binary_bytes_tests logical_operator_tests fhandle_tests ioput_byte_tests string_integer_tests bitwise_tests bitnot_tests shift_tests
CORE_TESTS = runtime_library_tests
STD_TESTS = native_system_tests pathlib_tests
EXTRA_TARGETS = process_probe language_tests performance_tests std_entity_tests practical_stdlib_tests
AOT_TESTS = cast_assignment_tests interpolation_tests nullable_tests aot_object_tests fhandle_tests ioput_byte_tests string_integer_tests bitwise_tests bitnot_tests shift_tests compile_time_tests aot_group_tests aot_stdlib_tests os_command_tests os_radom_tests os_sleep_tests crc32_tests binary_bytes_tests logical_operator_tests
axiom_SOURCE = apps/axiom.cpp
axiomc_SOURCE = apps/axiomc.cpp
axiom-aot_SOURCE = apps/axiom_aot.cpp
axiom-debug_SOURCE = tool/axiom_debug.cpp
axbin-dump_SOURCE = tool/axbin_dump.cpp
axbin-as_SOURCE = tool/axbin_as.cpp
axiom-as_SOURCE = tool/fake_assembler.cpp
axiom-ld_SOURCE = tool/fake_linker.cpp
