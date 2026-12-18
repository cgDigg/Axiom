/*
 * Module: Links bytecode modules, resolves declarations and optionally retains
 * only implementations reachable from public or executable roots.
 */

#include "axiom/lto.hpp"
#include "axiom/debug.hpp"
#include "axiom/dynamic_import.hpp"
#include "axiom/language.hpp"
#include "axiom/library_paths.hpp"
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <unordered_map>

namespace axiom {
namespace {
using namespace bytecode;
constexpr std::uint32_t external = 0x40000000u;
constexpr std::uint32_t c_external = 0x20000000u;
constexpr std::uint32_t dependency_mask = 0x1fffffffu;
using Key = std::pair<std::size_t, std::uint32_t>;

/*
 * Owns the input-to-output index mappings and the reachability worklist for a
 * linked program.
 */
class Linker {
    struct Module {
        Program program;
        std::filesystem::path directory;
        std::set<std::string> exports;
        bool active{};
        std::map<std::uint32_t, std::uint32_t> constants, statics;
    };

  public:
    Linker(Program program, const std::filesystem::path &directory, const LtoOptions &options)
        : options_(options) {
        verify(program);
        if (program.flags & stripped_symbols_flag)
            throw SourceError("LTO requires named function symbols");
        result_.major = program.major;
        result_.minor = program.minor;
        modules_.push_back(std::make_unique<Module>());
        modules_[0]->program = std::move(program);
        modules_[0]->directory = std::filesystem::absolute(directory);
        modules_[0]->exports.insert(options.public_symbols.begin(), options.public_symbols.end());
        for (const auto &path : options.linked_modules)
            explicit_.push_back(load(path, options.allow_anonymous_modules));
    }

    Program run() {
        if (!options_.library_mode)
            result_.entry_function = retain({0, modules_[0]->program.entry_function});
        activate(0);
        if (!options_.prune && !options_.library_mode) {
            std::vector<std::size_t> roots{0};
            roots.insert(roots.end(), explicit_.begin(), explicit_.end());
            for (const auto module : roots)
                for (std::uint32_t index = 0; index < modules_[module]->program.functions.size();
                     ++index)
                    if (!(modules_[module]->program.functions[index].flags &
                          (external | c_external)))
                        retain({module, index});
        }
        for (std::size_t index = 0; index < live_.size(); ++index) {
            const auto [module, function] = live_[index];
            const auto &program = modules_[module]->program;
            const auto &body = program.functions.at(function);
            for (auto pc = body.code_offset; pc < body.code_offset + body.code_count; ++pc) {
                const auto &instruction = program.code.at(pc);
                if (instruction.opcode == OpCode::call || instruction.opcode == OpCode::LCALL ||
                    instruction.opcode == OpCode::function_ref)
                    retain({module, instruction.a});
            }
        }
        for (const auto &key : live_)
            emit(key);
        std::set<std::tuple<std::string, std::string, std::uint32_t>> type_records;
        for (const auto &module : modules_) {
            if (!module->active)
                continue;
            for (const auto &record : module->program.debug_records)
                if ((record.annotations.starts_with("@type ") ||
                     record.annotations.starts_with("@field ") ||
                     record.annotations.starts_with("@method ")) &&
                    type_records.emplace(record.symbol, record.annotations, record.column).second)
                    result_.debug_records.push_back(record);
        }
        if (result_.functions.empty()) {
            result_.functions.push_back(
                {"__axiom_lto_empty", "_F__axiom_lto_emptyv", 7, 0, 0, 0, 0, 1, 0});
            result_.code.push_back({OpCode::RET});
        }
        verify(result_);
        return std::move(result_);
    }

  private:
    /*
     * Search dependency paths relative to the importing module, respecting its
     * original identity.
     */
    std::filesystem::path locate(std::size_t module, const std::string &dependency) const {
        const auto &directory = modules_[module]->directory;
        const auto direct = directory / dependency;
        if (std::filesystem::is_regular_file(direct) ||
            std::filesystem::path(dependency).has_parent_path())
            return direct;
        for (const auto &search : options_.library_paths)
            if (std::filesystem::is_regular_file(search / dependency))
                return search / dependency;
        return detail::resolve_library_dependency(directory, dependency);
    }

    /*
     * Read each unique input only once and retain its program-level metadata
     * for relocation.
     */
    std::size_t load(const std::filesystem::path &file, bool anonymous_ok = false) {
        const auto canonical = std::filesystem::weakly_canonical(file);
        if (auto found = loaded_.find(canonical); found != loaded_.end())
            return found->second;
        if (!std::filesystem::is_regular_file(canonical))
            throw SourceError("missing LTO library dependency: " + canonical.string());
        auto module = std::make_unique<Module>();
        module->program = read_file(canonical);
        if ((module->program.flags & stripped_symbols_flag) && !anonymous_ok)
            throw SourceError("LTO library requires named function symbols: " + canonical.string());
        verify(module->program);
        module->directory = canonical.parent_path();
        auto debug = canonical;
        debug.replace_extension(".axdb");
        if (std::filesystem::is_regular_file(debug)) {
            try {
                auto records = read_debug_file(module->program, debug);
                for (auto &record : records)
                    if (record.source_hash || record.path.empty() || std::filesystem::is_regular_file(record.path))
                        module->program.debug_records.push_back(std::move(record));
            } catch (const std::exception &) {
                // A stale optional debug sidecar must not prevent linking valid code.
            }
        }
        const auto index = modules_.size();
        loaded_.emplace(canonical, index);
        modules_.push_back(std::move(module));
        return index;
    }

    /*
     * Identify deferred imports so they remain external and are excluded from
     * eager dependency linking.
     */
    bool dynamic(std::size_t module, const Function &function) const {
        return (function.flags & (external | c_external)) != 0 &&
               detail::is_dynamic_import(
                   modules_[module]->program.dependencies.at(function.flags & dependency_mask));
    }

    Key resolve(Key key) {
        std::set<Key> visited;
        for (;;) {
            if (!visited.insert(key).second)
                throw SourceError("cyclic LTO external symbol resolution");
            const auto &program = modules_.at(key.first)->program;
            const auto &function = program.functions.at(key.second);
            if (options_.library_mode || !(function.flags & external) ||
                dynamic(key.first, function))
                return key;
            for (const auto id : explicit_) {
                if (id == key.first)
                    continue;
                const auto &functions = modules_[id]->program.functions;
                for (std::uint32_t index = 0; index < functions.size(); ++index) {
                    const auto &target = functions[index];
                    if (target.symbol != function.symbol || (target.flags & external))
                        continue;
                    if (target.parameter_count != function.parameter_count ||
                        target.return_type != function.return_type)
                        throw SourceError("LTO library signature mismatch: " + function.symbol);
                    key = {id, index};
                    goto resolved;
                }
            }
            {
                const auto &dependency = program.dependencies.at(function.flags & dependency_mask);
                if (std::filesystem::path(dependency).extension() != ".axbin")
                    return key;
            }
            {
                const auto &dependency = program.dependencies.at(function.flags & dependency_mask);
            const auto module = load(locate(key.first, dependency));
            const auto &functions = modules_[module]->program.functions;
            std::vector<std::uint32_t> candidates;
            for (std::uint32_t index = 0; index < functions.size(); ++index)
                if (functions[index].symbol == function.symbol)
                    candidates.push_back(index);
            const bool defined = std::any_of(candidates.begin(), candidates.end(), [&](auto index) {
                return (functions[index].flags & external) == 0;
            });
            if (defined)
                std::erase_if(candidates, [&](auto index) {
                    return (functions[index].flags & external) != 0;
                });
            if (candidates.size() != 1)
                throw SourceError("unresolved or ambiguous LTO library symbol: " + function.symbol);
            const auto &target = functions[candidates.front()];
            if (target.parameter_count != function.parameter_count ||
                target.return_type != function.return_type)
                throw SourceError("LTO library signature mismatch: " + function.symbol);
            key = {module, candidates.front()};
            }
        resolved:;
        }
    }

    /*
     * Allocate a stable output function index before traversing its
     * dependencies. Recursive references can therefore reuse the same index.
     */
    std::uint32_t retain(Key key) {
        key = resolve(key);
        if (const auto found = mapping_.find(key); found != mapping_.end())
            return found->second;
        const auto index = static_cast<std::uint32_t>(live_.size());
        mapping_.emplace(key, index);
        live_.push_back(key);
        activate(key.first);
        return index;
    }

    /*
     * Mark a module as contributing to the output and preserve its required
     * initialization state.
     */
    void activate(std::size_t id) {
        auto &module = *modules_[id];
        if (module.active)
            return;
        module.active = true;
        result_.minor = std::max(result_.minor, module.program.minor);
        result_.flags |= module.program.flags & managed_heap_flag;
        for (const auto &dependency : module.program.dependencies)
            if (detail::is_dynamic_import(dependency))
                dependency_index(id, dependency);
        for (std::uint32_t index = 0; index < module.program.functions.size(); ++index) {
            const auto &function = module.program.functions[index];
            if (dynamic(id, function) ||
                (options_.library_mode &&
                 (module.exports.contains(function.symbol) || (function.flags & external))))
                retain({id, index});
        }
        for (const auto &text : module.program.strings)
            if (text.starts_with("__axiom_nullable_"))
                intern(text);
    }

    /*
     * Return a canonical output string-table index, reusing an existing entry
     * when possible.
     */
    std::uint32_t intern(const std::string &text) {
        const auto [found, inserted] =
            strings_.emplace(text, static_cast<std::uint32_t>(result_.strings.size()));
        if (inserted)
            result_.strings.push_back(text);
        return found->second;
    }

    /*
     * Translate a dependency reference from its input context into the output
     * dependency table.
     */
    std::uint32_t dependency_index(std::size_t module, std::string dependency) {
        if (detail::is_dynamic_import(dependency)) {
            if (module != 0) {
                const auto spec = detail::parse_dynamic_import(dependency);
                dependency = detail::dynamic_import_dependency(
                    spec.alias, std::filesystem::absolute(locate(module, spec.path)).string());
            }
        } else if (!options_.library_mode) {
            const std::filesystem::path path(dependency);
            const auto resolved = std::filesystem::weakly_canonical(locate(module, dependency));
            if (!path.has_parent_path()) {
                const auto [origin, inserted] = native_origins_.emplace(dependency, resolved);
                if (!inserted && origin->second != resolved)
                    throw SourceError("LTO native dependency name collision: " + dependency);
            } else if (module != 0 && !path.is_absolute()) {
                dependency = resolved.string();
            }
        }
        auto found =
            std::find(result_.dependencies.begin(), result_.dependencies.end(), dependency);
        if (found == result_.dependencies.end()) {
            result_.dependencies.push_back(std::move(dependency));
            found = std::prev(result_.dependencies.end());
        }
        return static_cast<std::uint32_t>(found - result_.dependencies.begin());
    }

    /*
     * Copy the selected function while relocating each operand that refers to
     * input program tables.
     */
    void emit(Key key) {
        auto &module = *modules_[key.first];
        const auto &program = module.program;
        const auto &original = program.functions.at(key.second);
        auto function = original;
        function.code_offset = static_cast<std::uint32_t>(result_.code.size());
        if (key.first != 0 && function.flags == 0)
            function.symbol = "_LTO" + std::to_string(key.first) + "_" + function.symbol;
        if (function.flags & (external | c_external))
            function.flags = (function.flags & ~dependency_mask) |
                             dependency_index(key.first, program.dependencies.at(function.flags &
                                                                                 dependency_mask));
        const auto string = [&](std::uint32_t index) {
            return intern(program.strings.at(index));
        };
        const auto pc = [&](std::uint32_t index) {
            if (index < original.code_offset || index >= original.code_offset + original.code_count)
                throw SourceError("LTO jump crosses a function boundary: " + original.symbol);
            return function.code_offset + index - original.code_offset;
        };
        for (auto index = original.code_offset; index < original.code_offset + original.code_count;
             ++index) {
            auto instruction = program.code.at(index);
            switch (instruction.opcode) {
            case OpCode::constant: {
                const auto [found, inserted] = module.constants.emplace(
                    instruction.a, static_cast<std::uint32_t>(result_.constants.size()));
                if (inserted)
                    result_.constants.push_back(program.constants.at(instruction.a));
                instruction.a = found->second;
                break;
            }
            case OpCode::call:
            case OpCode::LCALL:
            case OpCode::function_ref:
                instruction.a = mapping_.at(resolve({key.first, instruction.a}));
                break;
            case OpCode::jump:
                instruction.a = pc(instruction.a);
                break;
            case OpCode::BR:
                instruction.a = pc(instruction.a);
                instruction.b = pc(instruction.b);
                break;
            case OpCode::LIFJUMP:
                instruction.b = pc(instruction.b);
                instruction.c = pc(instruction.c);
                break;
            case OpCode::try_begin:
                instruction.a = pc(instruction.a);
                if ((instruction.flags & typed_catch_flag) && instruction.b != UINT32_MAX)
                    instruction.b = string(instruction.b);
                break;
            case OpCode::new_object:
                instruction.a = string(instruction.a);
                if (instruction.flags & object_ancestry_flag)
                    instruction.c = string(instruction.c);
                break;
            case OpCode::make_array:
                if (instruction.flags & array_element_type_flag)
                    instruction.b = string(instruction.b);
                break;
            case OpCode::call_indirect:
            case OpCode::make_container:
                instruction.a = string(instruction.a);
                break;
            case OpCode::load_static:
            case OpCode::store_static: {
                const auto [found, inserted] = module.statics.emplace(instruction.a, static_slots_);
                if (inserted)
                    ++static_slots_;
                instruction.a = found->second;
                break;
            }
            default:
                break;
            }
            result_.code.push_back(instruction);
        }
        for (const auto &record : program.debug_records) {
            if (record.begin < original.code_offset ||
                record.end > original.code_offset + original.code_count ||
                (record.begin == record.end && record.symbol != original.symbol))
                continue;
            auto relocated = record;
            relocated.begin = function.code_offset + record.begin - original.code_offset;
            relocated.end = function.code_offset + record.end - original.code_offset;
            if (relocated.symbol == original.symbol)
                relocated.symbol = function.symbol;
            result_.debug_records.push_back(std::move(relocated));
        }
        for (const auto prefix : {"@axiom.hint|", "@axiom.block|"}) {
            const auto start = std::string(prefix) + original.symbol + '|';
            for (const auto &text : program.strings) {
                if (text.starts_with(start))
                    intern(std::string(prefix) + function.symbol + '|' + text.substr(start.size()));
            }
        }
        result_.functions.push_back(std::move(function));
    }

    LtoOptions options_;
    Program result_;
    std::vector<std::unique_ptr<Module>> modules_;
    std::map<std::filesystem::path, std::size_t> loaded_;
    std::unordered_map<std::string, std::filesystem::path> native_origins_;
    std::vector<std::size_t> explicit_;
    std::vector<Key> live_;
    std::map<Key, std::uint32_t> mapping_;
    std::unordered_map<std::string, std::uint32_t> strings_;
    std::uint32_t static_slots_{};
};
} // namespace

bytecode::Program link_time_optimize(bytecode::Program program,
                                     const std::filesystem::path &directory,
                                     const LtoOptions &options) {
    return Linker(std::move(program), directory, options).run();
}
} // namespace axiom
