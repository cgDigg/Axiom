/*
 * Module: Exposes the public C runtime API, converts exceptions to status
 * codes and bounds error-message writes.
 */

#include "axiom/runtime.h"

#include "axiom/aot.hpp"
#include "axiom/bytecode.hpp"
#include "axiom/language.hpp"
#include "axiom/jit.hpp"
#include "axiom/debug.hpp"

#include <algorithm>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {
void clear_error(char *output, size_t capacity) {
    if (output && capacity)
        output[0] = '\0';
}

/*
 * Bound the error copy to caller-owned storage and preserve its terminating
 * NUL.
 */
void write_error(char *output, size_t capacity, const char *message) {
    if (!output || !capacity)
        return;
    const auto length = std::min(capacity - 1, std::strlen(message));
    std::memcpy(output, message, length);
    output[length] = '\0';
}

/*
 * Translate C++ exceptions into the C API error buffer and status result.
 */
template <class Operation>
int guarded(Operation &&operation, char *error_message, size_t error_capacity) {
    clear_error(error_message, error_capacity);
    try {
        operation();
        return 0;
    } catch (const std::exception &error) {
        write_error(error_message, error_capacity, error.what());
        return 1;
    } catch (...) {
        write_error(error_message, error_capacity, "unknown AxiomCore failure");
        return 1;
    }
}

void require_path(const char *value, const char *name) {
    if (!value || !*value)
        throw axiom::SourceError(std::string(name) + " path is empty");
}
} // namespace

extern "C" const char *axiom_core_version(void) {
    return VERSION;
}

extern "C" const char *axiom_core_aot_assembly_syntax(void) {
    return axiom::configured_assembly_syntax() == axiom::AssemblySyntax::masm ? "masm" : "gas";
}

extern "C" const char *axiom_core_aot_assembly_extension(void) {
    return axiom::configured_assembly_syntax() == axiom::AssemblySyntax::masm ? ".asm" : ".s";
}

extern "C" int axiom_core_compile(const char *source_path, const char *output_path,
                                  char *error_message, size_t error_capacity) {
    return guarded(
        [&] {
            require_path(source_path, "source");
            require_path(output_path, "output");
            auto program = axiom::compile_file(source_path);
            axiom::bytecode::write_file(program, output_path);
            axiom::write_debug_file(program, output_path);
        },
        error_message, error_capacity);
}

extern "C" int axiom_core_run(const char *binary_path, int argc, const char *const *argv,
                              int64_t *exit_value, char *error_message, size_t error_capacity) {
    return guarded(
        [&] {
            require_path(binary_path, "binary");
            if (argc < 0)
                throw axiom::SourceError("argc cannot be negative");
            if (argc && !argv)
                throw axiom::SourceError("argv is null");
            std::vector<std::string> arguments;
            arguments.reserve(static_cast<std::size_t>(argc));
            for (int index = 0; index < argc; ++index) {
                if (!argv[index])
                    throw axiom::SourceError("argv contains a null argument");
                arguments.emplace_back(argv[index]);
            }
            const auto path = std::filesystem::absolute(binary_path);
            auto result = axiom::ExecutionEngine(axiom::bytecode::read_file(path),
                                                 path.parent_path(), std::move(arguments))
                              .call("main");
            std::int64_t code{};
            if (auto *value = std::get_if<std::int64_t>(&result))
                code = *value;
            else if (!std::holds_alternative<std::monostate>(result))
                throw axiom::SourceError("main must return int, byte, or void");
            if (exit_value)
                *exit_value = code;
        },
        error_message, error_capacity);
}

extern "C" int axiom_core_run_list(const int *data, size_t count, const char *library_directory,
                                   int argc, const char *const *argv, int64_t *exit_value,
                                   char *error_message, size_t error_capacity) {
    return guarded(
        [&] {
            if (!data || count == 0)
                throw axiom::SourceError("bytecode list is empty");
            // Bound foreign input before allocating; AXBIN decoding performs all structure checks.
            if (count > 64u * 1024u * 1024u)
                throw axiom::SourceError("bytecode list exceeds 64 MiB");
            if (argc < 0 || (argc != 0 && !argv))
                throw axiom::SourceError("invalid argument list");
            std::vector<std::string> arguments;
            for (int index = 0; index < argc; ++index) {
                if (!argv[index])
                    throw axiom::SourceError("argv contains a null argument");
                arguments.emplace_back(argv[index]);
            }
            std::vector<std::uint8_t> bytes;
            bytes.reserve(count);
            for (size_t index = 0; index < count; ++index) {
                if (data[index] < 0 || data[index] > 255)
                    throw axiom::SourceError("bytecode list element must be in 0..255");
                bytes.push_back(static_cast<std::uint8_t>(data[index]));
            }
            const auto directory = library_directory ? std::filesystem::absolute(library_directory)
                                                     : std::filesystem::current_path();
            const auto result = axiom::ExecutionEngine(axiom::bytecode::decode(bytes), directory,
                                                       std::move(arguments))
                                    .call("main");
            std::int64_t code{};
            if (const auto *value = std::get_if<std::int64_t>(&result))
                code = *value;
            else if (!std::holds_alternative<std::monostate>(result))
                throw axiom::SourceError("main must return int, byte, or void");
            if (exit_value)
                *exit_value = code;
        },
        error_message, error_capacity);
}

extern "C" int axiom_core_generate_aot(const char *binary_path, const char *assembly_output_path,
                                       const char *object_output_path,
                                       const char *linked_output_path, const char *assembler_path,
                                       const char *linker_path, int use_system_tools,
                                       int library_mode, char *error_message,
                                       size_t error_capacity) {
    return guarded(
        [&] {
            require_path(binary_path, "binary");
            require_path(assembly_output_path, "assembly output");
            require_path(object_output_path, "object output");
            require_path(linked_output_path, "linked output");
            require_path(assembler_path, "assembler");
            require_path(linker_path, "linker");
            const axiom::AotToolchain toolchain{assembler_path, linker_path,
                                                use_system_tools
                                                    ? axiom::AotToolchainFlavor::system
                                                    : axiom::AotToolchainFlavor::placeholder};
            axiom::build_aot(binary_path, assembly_output_path, object_output_path,
                             linked_output_path, toolchain, library_mode != 0);
        },
        error_message, error_capacity);
}
