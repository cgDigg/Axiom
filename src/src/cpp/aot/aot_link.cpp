/*
 * Module: Resolves bytecode dependencies into one native-linkable program,
 * relocating program-level indices.
 */

#include "aot_link.hpp"
#include "axiom/language.hpp"
#include "axiom/library_paths.hpp"
#include "axiom/dynamic_import.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <unordered_map>

namespace axiom {
namespace {
constexpr std::uint32_t external = 0x40000000u;

std::uint32_t static_slots(const bytecode::Program &program) {
    std::uint32_t count{};
    for (const auto &instruction : program.code) {
        if (instruction.opcode == bytecode::OpCode::load_static ||
            instruction.opcode == bytecode::OpCode::store_static) {
            count = std::max(count, instruction.a + 1);
        }
    }
    return count;
}
} // namespace

bytecode::Program link_aot_dependencies(bytecode::Program root,
                                        const std::filesystem::path &directory) {
    struct Library {
        std::filesystem::path path;
        bytecode::Program program;
    };

    std::vector<Library> libraries;
    std::map<std::filesystem::path, unsigned> visiting;
    std::function<void(const std::filesystem::path &)> load = [&](const auto &file) {
        if (file.extension() != ".axbin") {
            return; // C extensions are distinct from native standard-library builtins.
        }
        const auto path = std::filesystem::weakly_canonical(file);
        if (visiting[path] == 1) {
            throw SourceError("circular AOT binary dependency: " + path.string());
        }
        if (visiting[path] == 2) {
            return;
        }
        visiting[path] = 1;
        if (!std::filesystem::is_regular_file(path)) {
            throw SourceError("missing AOT library dependency: " + path.string());
        }
        auto program = bytecode::read_file(path);
        for (const auto &dependency : program.dependencies) {
            if (detail::is_dynamic_import(dependency))
                continue;
            load(detail::resolve_library_dependency(path.parent_path(), dependency));
        }
        libraries.push_back({path, std::move(program)});
        visiting[path] = 2;
    };
    for (const auto &dependency : root.dependencies) {
        if (detail::is_dynamic_import(dependency))
            continue;
        load(detail::resolve_library_dependency(directory, dependency));
    }
    std::vector<std::string> origins(root.functions.size());
    std::vector<std::string> requested(root.functions.size());
    auto requests = [](const bytecode::Program &program, const bytecode::Function &function) {
        if ((function.flags & external) == 0) {
            return std::string{};
        }
        const auto index = function.flags & 0x1fffffffu;
        if (index >= program.dependencies.size()) {
            throw SourceError("invalid AOT library dependency index: " + function.symbol);
        }
        if (detail::is_dynamic_import(program.dependencies[index]))
            return program.dependencies[index];
        return std::filesystem::path(program.dependencies[index]).filename().string();
    };
    for (std::size_t index = 0; index < root.functions.size(); ++index) {
        requested[index] = requests(root, root.functions[index]);
    }
    for (const auto &library : libraries) {
        const auto &program = library.program;
        root.minor = std::max(root.minor, program.minor);
        const auto strings = static_cast<std::uint32_t>(root.strings.size());
        const auto constants = static_cast<std::uint32_t>(root.constants.size());
        const auto functions = static_cast<std::uint32_t>(root.functions.size());
        const auto code = static_cast<std::uint32_t>(root.code.size());
        const auto statics = static_slots(root);
        root.strings.insert(root.strings.end(), program.strings.begin(), program.strings.end());
        root.constants.insert(root.constants.end(), program.constants.begin(),
                              program.constants.end());
        for (auto function : program.functions) {
            const auto request = requests(program, function);
            requested.push_back(request);
            if (detail::is_dynamic_import(request)) {
                auto dependency =
                    std::find(root.dependencies.begin(), root.dependencies.end(), request);
                if (dependency == root.dependencies.end()) {
                    root.dependencies.push_back(request);
                    dependency = std::prev(root.dependencies.end());
                }
                function.flags =
                    external | static_cast<std::uint32_t>(dependency - root.dependencies.begin());
            }
            origins.push_back(library.path.filename().string());
            if (function.code_count != 0) {
                function.code_offset += code;
            }
            root.functions.push_back(std::move(function));
        }
        for (auto instruction : program.code) {
            using bytecode::OpCode;
            switch (instruction.opcode) {
            case OpCode::call_indirect:
                instruction.a += strings;
                break;
            case OpCode::constant:
                instruction.a += constants;
                break;
            case OpCode::function_ref:
            case OpCode::call:
            case OpCode::LCALL:
                instruction.a += functions;
                break;
            case OpCode::jump:
                instruction.a += code;
                break;
            case OpCode::try_begin:
                instruction.a += code;
                if ((instruction.flags & bytecode::typed_catch_flag) != 0 &&
                    instruction.b != UINT32_MAX) {
                    instruction.b += strings;
                }
                break;
            case OpCode::BR:
                instruction.a += code;
                instruction.b += code;
                break;
            case OpCode::LIFJUMP:
                instruction.b += code;
                instruction.c += code;
                break;
            case OpCode::new_object:
                instruction.a += strings;
                if ((instruction.flags & bytecode::object_ancestry_flag) != 0) {
                    instruction.c += strings;
                }
                break;
            case OpCode::make_container:
                instruction.a += strings;
                break;
            case OpCode::make_array:
                if ((instruction.flags & bytecode::array_element_type_flag) != 0) {
                    instruction.b += strings;
                }
                break;
            case OpCode::load_static:
            case OpCode::store_static:
                instruction.a += statics;
                break;
            default:
                break;
            }
            root.code.push_back(instruction);
        }
    }
    std::unordered_map<std::string, std::vector<std::uint32_t>> definitions;
    for (std::uint32_t index = 0; index < root.functions.size(); ++index) {
        if ((root.functions[index].flags & external) == 0) {
            definitions[root.functions[index].symbol].push_back(index);
        }
    }
    for (auto &instruction : root.code) {
        if (instruction.opcode != bytecode::OpCode::call &&
            instruction.opcode != bytecode::OpCode::LCALL &&
            instruction.opcode != bytecode::OpCode::function_ref) {
            continue;
        }
        const auto &target = root.functions.at(instruction.a);
        if ((target.flags & external) == 0) {
            continue;
        }
        auto candidates = definitions[target.symbol];
        const auto dependency = requested.at(instruction.a);
        if (detail::is_dynamic_import(dependency))
            continue;
        std::erase_if(candidates, [&](auto index) {
            return origins[index] != dependency;
        });
        if (candidates.size() != 1) {
            throw SourceError((candidates.empty() ? "unresolved" : "ambiguous") +
                              std::string(" AOT library symbol: ") + target.symbol);
        }
        instruction.a = candidates.front();
    }
    return root;
}
} // namespace axiom
