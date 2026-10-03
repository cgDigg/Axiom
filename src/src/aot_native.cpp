#include "aot_native.hpp"
#include "axiom/language.hpp"

#include <algorithm>
#include <bit>
#include <deque>
#include <map>
#include <optional>
#include <sstream>

namespace axiom {
namespace {

using bytecode::OpCode;
enum class Kind { unset, integer, floating, boolean, empty, string, string_list = 7, object = 32 };
using ObjectKinds = std::map<std::string, Kind>;
using MemberKinds = std::map<std::pair<Kind, std::uint32_t>, Kind>;

bool object_kind(Kind kind) {
    return static_cast<unsigned>(kind) >= static_cast<unsigned>(Kind::object);
}

unsigned member_tag(Kind kind) {
    return object_kind(kind) ? 6u : static_cast<unsigned>(kind);
}

struct Signature {
    std::vector<Kind> arguments;
    std::vector<bool> bytes;
    Kind result{Kind::empty};
};

// Match both the VM builtin identity and its complete signature. External DLL
// functions with similar names must never be treated as builtins.
bool supported_builtin(const bytecode::Function& function) {
    if ((function.flags & 0xe0000000u) != 0x80000000u) {
        return false;
    }
    const auto id = function.flags & 0x7fffffffu;
    return (id == 0 && function.symbol == "_Cstring@_Finitsi") ||
        (id == 1 && function.symbol == "_Cstring@_Fsizei") ||
        (id == 4 && function.symbol == "_F==stringstringb") ||
        (id == 5 && function.symbol == "_F!=stringstringb") ||
        (id == 58 && function.symbol == "_CError@_Finitsv");
}

[[noreturn]] void fail(const bytecode::Function& function, std::uint32_t pc,
    const std::string& reason) {
    throw SourceError("native AOT: function " + function.name + " (" + function.symbol +
        "), instruction " + std::to_string(pc) + ": " + reason);
}

Kind code_kind(char code) {
    switch (code) {
    case 'i':
    case 'y': return Kind::integer;
    case 'f': return Kind::floating;
    case 'b': return Kind::boolean;
    case 's': return Kind::string;
    case 'v': return Kind::empty;
    default: return Kind::unset;
    }
}

Signature signature(const bytecode::Function& function, const ObjectKinds& objects) {
    const auto marker = function.symbol.rfind("_F" + function.name);
    if (marker == std::string::npos) {
        fail(function, function.code_offset, "unsupported native signature");
    }
    const auto codes = function.symbol.substr(marker + 2 + function.name.size());
    Signature result;
    const bool receives_self = ((function.flags & 0xe0000000u) == 0 && (function.flags & 1u) != 0) ||
        (supported_builtin(function) && function.symbol.starts_with("_C"));
    if (receives_self) {
        const auto owner_begin = function.symbol.find("_C");
        const auto owner_end = function.symbol.find('@', owner_begin);
        if (owner_begin == std::string::npos || owner_end == std::string::npos || function.parameter_count == 0) {
            fail(function, function.code_offset, "invalid class method owner/self parameter");
        }
        const auto owner = function.symbol.substr(owner_begin + 2, owner_end - owner_begin - 2);
        result.arguments.push_back(objects.at(owner));
        result.bytes.push_back(false);
    }
    const auto count = function.parameter_count - (receives_self ? 1u : 0u) + 1u;
    using Code = std::pair<Kind, bool>;
    std::vector<std::vector<Code>> matches;
    std::vector<Code> current;
    auto parse = [&](auto&& recurse, std::size_t position) -> void {
        if (matches.size() > 1) {
            return;
        }
        if (current.size() == count) {
            if (position == codes.size()) {
                matches.push_back(current);
            }
            return;
        }
        if (position == codes.size()) {
            return;
        }
        const auto kind = code_kind(codes[position]);
        if (kind != Kind::unset && (kind != Kind::empty || current.size() + 1 == count)) {
            current.push_back({kind, codes[position] == 'y'});
            recurse(recurse, position + 1);
            current.pop_back();
        }
        for (const auto& [name, object] : objects) {
            if (codes.compare(position, name.size(), name) == 0) {
                if (name == "string" && codes.compare(position + name.size(), 1, "l") == 0) {
                    current.push_back({Kind::string_list, false});
                    recurse(recurse, position + name.size() + 1);
                    current.pop_back();
                }
                current.push_back({object, false});
                recurse(recurse, position + name.size());
                current.pop_back();
            }
        }
    };
    parse(parse, 0);
    if (matches.size() != 1) {
        fail(function, function.code_offset, "unsupported or ambiguous native type signature");
    }
    for (std::size_t index = 0; index + 1 < matches[0].size(); ++index) {
        result.arguments.push_back(matches[0][index].first);
        result.bytes.push_back(matches[0][index].second);
    }
    result.result = matches[0].back().first;
    const auto result_type = static_cast<TypeKind>(function.return_type);
    const auto expected = result_type == TypeKind::floating ? Kind::floating :
        result_type == TypeKind::boolean ? Kind::boolean :
        result_type == TypeKind::void_type ? Kind::empty :
        result_type == TypeKind::string ? Kind::string :
        result_type == TypeKind::custom && object_kind(result.result) ? result.result :
        result_type == TypeKind::list && result.result == Kind::string_list ? result.result :
        (result_type == TypeKind::integer || result_type == TypeKind::byte) ? Kind::integer : Kind::unset;
    if (expected != result.result) {
        fail(function, function.code_offset, "signature and return type disagree");
    }
    return result;
}

struct State {
    std::vector<Kind> locals;
    std::vector<Kind> stack;
    std::vector<Kind> statics;
    bool operator==(const State&) const = default;
};

OpCode base_operation(OpCode op) {
    switch (op) {
    case OpCode::LADD: return OpCode::ADD;
    case OpCode::LMUL: return OpCode::multiply;
    case OpCode::LDIV: return OpCode::divide;
    case OpCode::LMOD: return OpCode::modulo;
    case OpCode::LNEG: return OpCode::negate;
    case OpCode::LEQ: return OpCode::equal;
    case OpCode::LNE: return OpCode::not_equal;
    case OpCode::LLT: return OpCode::less;
    case OpCode::LLE: return OpCode::less_equal;
    case OpCode::LGT: return OpCode::greater;
    case OpCode::LGE: return OpCode::greater_equal;
    default: return op;
    }
}

bool local_binary(OpCode op) {
    return op == OpCode::LADD || op == OpCode::LSUB || op == OpCode::LMUL ||
        op == OpCode::LDIV || op == OpCode::LMOD || op == OpCode::LEQ ||
        op == OpCode::LNE || op == OpCode::LLT || op == OpCode::LLE ||
        op == OpCode::LGT || op == OpCode::LGE || op == OpCode::LAND || op == OpCode::LOR;
}

Kind operation_kind(OpCode op, Kind left, Kind right) {
    op = base_operation(op);
    if (op == OpCode::equal || op == OpCode::not_equal || op == OpCode::less ||
        op == OpCode::less_equal || op == OpCode::greater || op == OpCode::greater_equal ||
        op == OpCode::LAND || op == OpCode::LOR) {
        return Kind::boolean;
    }
    if (op == OpCode::divide || left == Kind::floating || right == Kind::floating) {
        return Kind::floating;
    }
    return left == Kind::unset || right == Kind::unset ? Kind::unset : Kind::integer;
}

struct Analysis {
    std::vector<std::optional<State>> states;
    std::size_t stack_slots{};
};

Analysis analyze(const bytecode::Program& program, const bytecode::Function& function,
    const std::vector<Signature>& signatures, std::size_t static_count,
    const ObjectKinds& objects, const MemberKinds& members, MemberKinds* inferred = nullptr) {
    Analysis result;
    result.states.resize(function.code_count);
    State initial;
    initial.locals.resize(function.local_count, Kind::unset);
    initial.statics.resize(static_count, Kind::unset);
    const auto function_index = static_cast<std::size_t>(&function - program.functions.data());
    std::copy(signatures[function_index].arguments.begin(), signatures[function_index].arguments.end(),
        initial.locals.begin());
    result.states[0] = initial;
    std::deque<std::uint32_t> pending{function.code_offset};
    const auto end = function.code_offset + function.code_count;
    auto merge = [&](std::uint32_t target, const State& state) {
        if (target < function.code_offset || target >= end) {
            fail(function, target, "control flow escapes function");
        }
        auto& previous = result.states[target - function.code_offset];
        if (!previous) {
            previous = state;
            pending.push_back(target);
            return;
        }
        if (previous->stack != state.stack) {
            fail(function, target, "incompatible operand slots at control-flow merge");
        }
        auto combined = *previous;
        auto merge_slots = [&](auto& slots, const auto& incoming) {
            for (std::size_t index = 0; index < slots.size(); ++index) {
                if (slots[index] != incoming[index]) {
                    if (slots[index] != Kind::unset && incoming[index] != Kind::unset) {
                        fail(function, target, "incompatible native slot types");
                    }
                    slots[index] = Kind::unset;
                }
            }
        };
        merge_slots(combined.locals, state.locals);
        merge_slots(combined.statics, state.statics);
        if (combined != *previous) {
            previous = std::move(combined);
            pending.push_back(target);
        }
    };
    while (!pending.empty()) {
        const auto pc = pending.front();
        pending.pop_front();
        auto state = *result.states[pc - function.code_offset];
        const auto& instruction = program.code[pc];
        auto pop = [&]() {
            if (state.stack.empty()) {
                fail(function, pc, "operand stack underflow");
            }
            const auto value = state.stack.back();
            state.stack.pop_back();
            return value;
        };
        const auto op = instruction.opcode;
        switch (op) {
        case OpCode::nop: break;
        case OpCode::constant: {
            const auto& constant = program.constants[instruction.a];
            if (std::holds_alternative<std::int64_t>(constant)) {
                state.stack.push_back(Kind::integer);
            } else if (std::holds_alternative<double>(constant)) {
                state.stack.push_back(Kind::floating);
            } else if (std::holds_alternative<bool>(constant)) {
                state.stack.push_back(Kind::boolean);
            } else if (const auto* string = std::get_if<std::string>(&constant)) {
                if (string->size() > 512) {
                    fail(function, pc, "str constant exceeds 512 bytes");
                }
                state.stack.push_back(Kind::string);
            } else {
                fail(function, pc, "unsupported constant: " + bytecode::describe_constant(constant));
            }
            break;
        }
        case OpCode::LLCL: state.stack.push_back(state.locals[instruction.a]); break;
        case OpCode::SLCL: state.locals[instruction.a] = pop(); break;
        case OpCode::free_local: state.locals[instruction.a] = Kind::unset; break;
        case OpCode::pop: (void)pop(); break;
        case OpCode::make_array:
            if (instruction.a != 0) {
                fail(function, pc, "unsupported opcode make_array: only empty List<string> construction is supported");
            }
            state.stack.push_back(Kind::string_list);
            break;
        case OpCode::array_size:
            if (const auto list = pop(); list != Kind::string_list && !(inferred && list == Kind::unset)) {
                fail(function, pc, "native size requires List<string>");
            }
            state.stack.push_back(Kind::integer);
            break;
        case OpCode::load_index:
            if (const auto index = pop(), list = pop();
                (index != Kind::integer && !(inferred && index == Kind::unset)) ||
                (list != Kind::string_list && !(inferred && list == Kind::unset))) {
                fail(function, pc, "native indexing requires List<string> and int");
            }
            state.stack.push_back(objects.at("string"));
            break;
        case OpCode::list_new: {
            const auto value = pop();
            const auto list = pop();
            if ((!objects.contains("string") || value != objects.at("string")) &&
                !(inferred && value == Kind::unset)) {
                fail(function, pc, "native append requires string elements");
            }
            if (list != Kind::string_list && !(inferred && list == Kind::unset)) {
                fail(function, pc, "native append requires List<string> and string");
            }
            state.stack.push_back(Kind::integer);
            break;
        }
        case OpCode::throw_value:
            if (!object_kind(pop())) {
                fail(function, pc, "native throw requires an Error object");
            }
            continue;
        case OpCode::new_object:
            if (instruction.b > 65535) {
                fail(function, pc, "object member count exceeds native arena capacity");
            }
            state.stack.push_back(objects.at(program.strings[instruction.a]));
            break;
        case OpCode::store_member: {
            const auto value = pop();
            const auto receiver = pop();
            if (!object_kind(receiver) || value == Kind::empty || (value == Kind::unset && !inferred)) {
                fail(function, pc, "member store requires an object and initialized value");
            }
            if (inferred && value != Kind::unset) {
                const auto key = std::make_pair(receiver, instruction.a);
                if (auto found = inferred->find(key); found != inferred->end() && found->second != value) {
                    fail(function, pc, "inconsistent native member type");
                }
                (*inferred)[key] = value;
            }
            state.stack.push_back(value);
            break;
        }
        case OpCode::load_member: {
            const auto receiver = pop();
            if (!object_kind(receiver)) {
                fail(function, pc, "member load requires an object");
            }
            const auto found = members.find({receiver, instruction.a});
            if (found == members.end() && !inferred) {
                fail(function, pc, "native member type cannot be inferred from reachable member stores");
            }
            state.stack.push_back(found == members.end() ? Kind::unset : found->second);
            break;
        }
        case OpCode::load_static: state.stack.push_back(state.statics[instruction.a]); break;
        case OpCode::store_static: {
            const auto value = pop();
            state.statics[instruction.a] = value;
            state.stack.push_back(value);
            break;
        }
        case OpCode::call:
        case OpCode::LCALL: {
            const auto& target = signatures[instruction.a];
            if (instruction.b != target.arguments.size()) {
                fail(function, pc, "call argument count does not match native signature");
            }
            for (std::size_t index = instruction.b; index-- > 0;) {
                const auto actual = pop();
                if (actual != target.arguments[index] && !(inferred && actual == Kind::unset)) {
                    fail(function, pc, "call argument type does not match native signature");
                }
            }
            if (op == OpCode::call) {
                state.stack.push_back(target.result);
            } else {
                state.locals[instruction.c] = target.result;
            }
            break;
        }
        case OpCode::jump: merge(instruction.a, state); continue;
        case OpCode::BR:
            if (const auto value = pop(); value != Kind::boolean && !(inferred && value == Kind::unset)) {
                fail(function, pc, "branch requires bool");
            }
            merge(instruction.a, state);
            merge(instruction.b, state);
            continue;
        case OpCode::LIFJUMP:
            if (state.locals[instruction.a] != Kind::boolean &&
                !(inferred && state.locals[instruction.a] == Kind::unset)) {
                fail(function, pc, "branch requires initialized bool slot");
            }
            merge(instruction.b, state);
            merge(instruction.c, state);
            continue;
        case OpCode::RET: {
            const auto value = instruction.a == 1 ? pop() : Kind::empty;
            if (value != signatures[function_index].result && !(inferred && value == Kind::unset)) {
                fail(function, pc, "return type does not match native signature");
            }
            continue;
        }
        case OpCode::negate: {
            const auto kind = pop();
            state.stack.push_back(kind);
            break;
        }
        case OpCode::LNEG: state.locals[instruction.c] = state.locals[instruction.a]; break;
        default:
            if (local_binary(op)) {
                state.locals[instruction.c] = operation_kind(op,
                    state.locals[instruction.a], state.locals[instruction.b]);
            } else if (op == OpCode::ADD || op == OpCode::multiply || op == OpCode::divide ||
                op == OpCode::modulo || op == OpCode::floor_divide || op == OpCode::equal || op == OpCode::not_equal ||
                op == OpCode::less || op == OpCode::less_equal || op == OpCode::greater ||
                op == OpCode::greater_equal) {
                const auto right = pop();
                const auto left = pop();
                state.stack.push_back(operation_kind(op, left, right));
            } else {
                fail(function, pc, "unsupported opcode " + bytecode::opcode_name(op) +
                    "; native AOT never falls back to VM execution");
            }
        }
        result.stack_slots = std::max(result.stack_slots, state.stack.size());
        merge(pc + 1, state);
    }
    return result;
}

// Both formats use Intel instruction operands. GAS explicitly enables Intel syntax.
class Emitter {
public:
    std::ostringstream text;
    bool masm{configured_assembly_syntax() == AssemblySyntax::masm};

    void line(const std::string& value) { text << "    " << value << '\n'; }
    void label(const std::string& value) { text << value << ":\n"; }
    std::string memory(std::size_t slot) const {
        return pointer("[rbp-" + std::to_string(8 * (slot + 1)) + "]");
    }
    std::string pointer(const std::string& value) const {
        return (masm ? "QWORD PTR " : "qword ptr ") + value;
    }
    void comment(const std::string& value) {
        text << (masm ? "; " : "# ");
        constexpr char digits[] = "0123456789abcdef";
        for (const unsigned char byte : value) {
            if (byte >= 32 && byte < 127) {
                text << static_cast<char>(byte);
            } else {
                text << "\\x" << digits[byte >> 4] << digits[byte & 15];
            }
        }
        text << '\n';
    }
    void begin(const std::string& name, bool visible = false) {
        if (visible) {
            text << (masm ? "PUBLIC " : ".globl ") << name << '\n';
        }
        if (masm) {
            text << name << " PROC\n";
        } else {
            label(name);
        }
    }
    void end(const std::string& name) {
        if (masm) {
            text << name << " ENDP\n";
        }
    }
};

struct ArgumentLocation {
    std::string reg;
    std::size_t stack_index{};
};

std::vector<ArgumentLocation> argument_locations(const Signature& signature) {
    std::vector<ArgumentLocation> result;
#if defined(_WIN32)
    constexpr const char* registers[] = {"rcx", "rdx", "r8", "r9"};
    for (std::size_t index = 0; index < signature.arguments.size(); ++index) {
        if (index < 4) {
            result.push_back({signature.arguments[index] == Kind::floating ?
                "xmm" + std::to_string(index) : registers[index], 0});
        } else {
            result.push_back({{}, index - 4});
        }
    }
#else
    constexpr const char* registers[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    std::size_t gp{}, fp{}, stack{};
    for (const auto kind : signature.arguments) {
        if (kind == Kind::floating && fp < 8) {
            result.push_back({"xmm" + std::to_string(fp++), 0});
        } else if (kind != Kind::floating && gp < 6) {
            result.push_back({registers[gp++], 0});
        } else {
            result.push_back({{}, stack++});
        }
    }
#endif
    return result;
}

constexpr std::size_t shadow_space() {
#if defined(_WIN32)
    return 32;
#else
    return 0;
#endif
}

std::string fn_label(std::size_t index) { return "axiom_fn_" + std::to_string(index); }
std::string pc_label(std::uint32_t pc) { return "axiom_pc_" + std::to_string(pc); }

void check_integer(Emitter& output) {
    output.line("jo axiom_native_trap");
    output.line("mov r11, 4294967296");
    output.line("cmp rax, r11");
    output.line("jg axiom_native_trap");
    output.line("neg r11");
    output.line("cmp rax, r11");
    output.line("jl axiom_native_trap");
}

void floating_operand(Emitter& output, const std::string& xmm,
    const std::string& reg, Kind kind) {
    output.line((kind == Kind::floating ? "movq " : "cvtsi2sd ") + xmm + ", " + reg);
}

void binary(Emitter& output, OpCode original, Kind left, Kind right) {
    if (left == Kind::unset || right == Kind::unset || left == Kind::empty || right == Kind::empty) {
        throw SourceError("native AOT: use of uninitialized or void operand");
    }
    if (left == Kind::string || right == Kind::string || object_kind(left) || object_kind(right)) {
        throw SourceError("native string/object arithmetic is not yet supported");
    }
    const auto op = base_operation(original);
    const bool comparison = op == OpCode::equal || op == OpCode::not_equal ||
        op == OpCode::less || op == OpCode::less_equal || op == OpCode::greater ||
        op == OpCode::greater_equal;
    if (op == OpCode::LAND || op == OpCode::LOR) {
        if (left != Kind::boolean || right != Kind::boolean) {
            throw SourceError("native AOT: logical operands must be bool");
        }
        output.line(std::string(op == OpCode::LAND ? "and" : "or") + " rax, r10");
        return;
    }
    if (left == Kind::boolean || right == Kind::boolean) {
        if (left != right || (op != OpCode::equal && op != OpCode::not_equal)) {
            throw SourceError("native AOT: unsupported bool operands");
        }
    }
    const bool floating = left == Kind::floating || right == Kind::floating || op == OpCode::divide;
    if (floating) {
        floating_operand(output, "xmm4", "rax", left);
        floating_operand(output, "xmm5", "r10", right);
        if (comparison) {
            output.line("ucomisd xmm4, xmm5");
        } else {
            if (op == OpCode::divide) {
                output.line("xorpd xmm0, xmm0");
                output.line("ucomisd xmm5, xmm0");
                // NaN is not zero. Ordered zero alone traps.
                output.line("sete al");
                output.line("setnp r11b");
                output.line("and al, r11b");
                output.line("test al, al");
                output.line("jnz axiom_native_trap");
            }
            const auto mnemonic = op == OpCode::ADD ? "addsd" : original == OpCode::LSUB ? "subsd" :
                op == OpCode::multiply ? "mulsd" : op == OpCode::divide ? "divsd" : nullptr;
            if (!mnemonic) {
                throw SourceError("native AOT: unsupported floating operation");
            }
            output.line(std::string(mnemonic) + " xmm4, xmm5");
            output.line("movq rax, xmm4");
            return;
        }
    } else if (comparison) {
        output.line("cmp rax, r10");
    } else {
        switch (op) {
        case OpCode::ADD: output.line("add rax, r10"); break;
        case OpCode::LSUB: output.line("sub rax, r10"); break;
        case OpCode::multiply: output.line("imul rax, r10"); break;
        case OpCode::modulo:
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("cqo");
            output.line("idiv r10");
            output.line("mov rax, rdx");
            return;
        case OpCode::floor_divide:
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("cqo");
            output.line("idiv r10");
            // Floor = truncating quotient - 1 when a nonzero remainder and
            // divisor have opposite signs. Avoid labels inside this shared emitter.
            output.line("mov r11, rdx");
            output.line("xor r11, r10");
            output.line("shr r11, 63");
            output.line("test rdx, rdx");
            output.line("setne dl");
            output.line("movzx edx, dl");
            output.line("and r11, rdx");
            output.line("sub rax, r11");
            check_integer(output);
            return;
        default: throw SourceError("native AOT: unsupported integer operation");
        }
        check_integer(output);
        return;
    }
    const auto condition = op == OpCode::equal ? "e" : op == OpCode::not_equal ? "ne" :
        op == OpCode::less ? (floating ? "b" : "l") :
        op == OpCode::less_equal ? (floating ? "be" : "le") :
        op == OpCode::greater ? (floating ? "a" : "g") : (floating ? "ae" : "ge");
    output.line("set" + std::string(condition) + " al");
    if (floating && (op == OpCode::equal || op == OpCode::less || op == OpCode::less_equal)) {
        output.line("setnp r11b");
        output.line("and al, r11b");
    } else if (floating && op == OpCode::not_equal) {
        output.line("setp r11b");
        output.line("or al, r11b");
    }
    output.line("movzx eax, al");
}

void emit_function(Emitter& output, const bytecode::Program& program, std::size_t index,
    const std::vector<Signature>& signatures, const Analysis& analysis, const MemberKinds& members) {
    const auto& function = program.functions[index];
    const auto& type = signatures[index];
    const auto depth_slot = static_cast<std::size_t>(function.local_count) + analysis.stack_slots;
    std::size_t outgoing = shadow_space();
    for (std::uint32_t pc = function.code_offset; pc < function.code_offset + function.code_count; ++pc) {
        const auto& instruction = program.code[pc];
        if (instruction.opcode == OpCode::call || instruction.opcode == OpCode::LCALL) {
            for (const auto& location : argument_locations(signatures[instruction.a])) {
                if (location.reg.empty()) {
                    outgoing = std::max(outgoing, shadow_space() + (location.stack_index + 1) * 8);
                }
            }
        }
    }
    const auto frame_size = ((depth_slot + 1) * 8 + outgoing + 15) & ~std::size_t{15};
    if (frame_size > 4096) {
        fail(function, function.code_offset, "native stack frame exceeds 4096 bytes");
    }
    output.comment("function[" + std::to_string(index) + "] " + function.name + " " + function.symbol);
    output.begin(fn_label(index));
    output.line("push rbp");
    output.line("mov rbp, rsp");
    output.line("sub rsp, " + std::to_string(frame_size));
    output.line("cmp r10, 32");
    output.line("jae axiom_native_trap");
    output.line("mov " + output.memory(depth_slot) + ", r10");
    const auto locations = argument_locations(type);
    // Save all incoming registers before normalization uses any scratch registers.
    for (std::size_t argument = 0; argument < locations.size(); ++argument) {
        const auto& location = locations[argument];
        if (location.reg.empty()) {
            output.line("mov rax, " + output.pointer("[rbp+" +
                std::to_string(16 + shadow_space() + location.stack_index * 8) + "]"));
            output.line("mov " + output.memory(argument) + ", rax");
        } else {
            output.line(std::string(type.arguments[argument] == Kind::floating ? "movq " : "mov ") +
                output.memory(argument) + ", " + location.reg);
        }
    }
    for (std::size_t argument = 0; argument < type.arguments.size(); ++argument) {
        if (type.arguments[argument] == Kind::boolean || type.bytes[argument]) {
            output.line("mov rax, " + output.memory(argument));
            output.line("movzx eax, al");
            if (type.arguments[argument] == Kind::boolean) {
                output.line("test eax, eax");
                output.line("setne al");
                output.line("movzx eax, al");
            }
            output.line("mov " + output.memory(argument) + ", rax");
        } else if (type.arguments[argument] == Kind::integer) {
            output.line("mov rax, " + output.memory(argument));
            output.line("test eax, eax"); // Clear OF before checking caller-provided int.
            check_integer(output);
        } else if (type.arguments[argument] == Kind::string) {
            output.line("mov rax, " + output.memory(argument));
            output.line("test rax, rax");
            output.line("jz axiom_native_trap");
            output.line("cmp " + output.pointer("[rax]") + ", 512");
            output.line("ja axiom_native_trap");
        } else if (object_kind(type.arguments[argument])) {
            output.line("cmp " + output.memory(argument) + ", 0");
            output.line("je axiom_native_trap");
        } else if (type.arguments[argument] == Kind::string_list) {
            output.line("mov rax, " + output.memory(argument));
            output.line("call axiom_native_check_list");
        }
    }
    for (std::uint32_t pc = function.code_offset; pc < function.code_offset + function.code_count; ++pc) {
        const auto& incoming = analysis.states[pc - function.code_offset];
        if (!incoming) {
            continue;
        }
        const auto& state = *incoming;
        const auto& instruction = program.code[pc];
        const auto op = instruction.opcode;
        const auto size = state.stack.size();
        auto temporary = [&](std::size_t slot) {
            return output.memory(function.local_count + slot);
        };
        auto load = [&](const std::string& reg, const std::string& address) {
            output.line("mov " + reg + ", " + address);
        };
        auto store = [&](const std::string& address) { output.line("mov " + address + ", rax"); };
        output.label(pc_label(pc));
        output.comment(std::to_string(pc) + " " + bytecode::opcode_name(op) + " " +
            bytecode::instruction_annotation(program, instruction));
        try {
            switch (op) {
            case OpCode::nop:
            case OpCode::pop:
            case OpCode::free_local: break;
            case OpCode::constant: {
                const auto& constant = program.constants[instruction.a];
                if (auto integer = std::get_if<std::int64_t>(&constant)) {
                    if (*integer < -4294967296ll || *integer > 4294967296ll) {
                        throw SourceError("int constant is outside Axiom range");
                    }
                    output.line("mov rax, " + std::to_string(*integer));
                } else if (auto floating = std::get_if<double>(&constant)) {
                    output.line("mov rax, " + std::to_string(std::bit_cast<std::uint64_t>(*floating)));
                } else if (std::holds_alternative<std::string>(constant)) {
                    output.line("lea rax, [" + std::string(output.masm ? "" : "rip+") +
                        "axiom_str_" + std::to_string(instruction.a) + "]");
                } else {
                    output.line(std::string("mov eax, ") + (std::get<bool>(constant) ? "1" : "0"));
                }
                store(temporary(size));
                break;
            }
            case OpCode::LLCL:
                if (state.locals[instruction.a] == Kind::unset) {
                    throw SourceError("use of uninitialized local variable");
                }
                load("rax", output.memory(instruction.a));
                store(temporary(size));
                break;
            case OpCode::SLCL:
                load("rax", temporary(size - 1));
                store(output.memory(instruction.a));
                break;
            case OpCode::new_object:
                output.line("mov rax, " + std::to_string(8ull + 16ull *
                    (program.strings[instruction.a] == "string" ? 1u : instruction.b)));
                output.line("call axiom_native_allocate");
                output.line("mov " + output.pointer("[rax]") + ", " + std::to_string(
                    program.strings[instruction.a] == "string" ? 1u : instruction.b));
                if (program.strings[instruction.a] == "string") {
                    output.line("lea r11, [" + std::string(output.masm ? "" : "rip+") + "axiom_empty_str]");
                    output.line("mov " + output.pointer("[rax+8]") + ", r11");
                    output.line("mov " + output.pointer("[rax+16]") + ", 5");
                }
                store(temporary(size));
                break;
            case OpCode::make_array:
                output.line("mov eax, 24");
                output.line("call axiom_native_allocate");
                store(temporary(size));
                break;
            case OpCode::array_size:
                load("rax", temporary(size - 1));
                output.line("call axiom_native_check_list");
                load("rax", output.pointer("[rax]"));
                store(temporary(size - 1));
                break;
            case OpCode::load_index:
                load("rax", temporary(size - 2));
                output.line("call axiom_native_check_list");
                load("r10", temporary(size - 1));
                output.line("cmp r10, " + output.pointer("[rax]"));
                output.line("jae axiom_native_trap");
                load("rax", output.pointer("[rax+16]"));
                load("rax", output.pointer("[rax+r10*8]"));
                store(temporary(size - 2));
                break;
            case OpCode::list_new:
                load("rax", temporary(size - 2));
                load("r10", temporary(size - 1));
                output.line("call axiom_native_list_append");
                store(temporary(size - 2));
                break;
            case OpCode::throw_value:
                // There are no native catch handlers yet. An uncaught throw
                // terminates just like the existing native runtime guards.
                output.line("jmp axiom_native_trap");
                break;
            case OpCode::store_member: {
                const auto kind = state.stack.back();
                load("r10", temporary(size - 2));
                output.line("test r10, r10");
                output.line("jz axiom_native_trap");
                output.line("cmp " + output.pointer("[r10]") + ", " + std::to_string(instruction.a));
                output.line("jbe axiom_native_trap");
                load("rax", temporary(size - 1));
                if (kind == Kind::string) {
                    output.line("call axiom_native_copy_str");
                    load("r10", temporary(size - 2));
                }
                const auto offset = 8ull + 16ull * instruction.a;
                store(output.pointer("[r10+" + std::to_string(offset) + "]"));
                output.line("mov " + output.pointer("[r10+" + std::to_string(offset + 8) + "]") +
                    ", " + std::to_string(member_tag(kind)));
                store(temporary(size - 2));
                break;
            }
            case OpCode::load_member: {
                const auto kind = members.at({state.stack.back(), instruction.a});
                load("r10", temporary(size - 1));
                output.line("test r10, r10");
                output.line("jz axiom_native_trap");
                output.line("cmp " + output.pointer("[r10]") + ", " + std::to_string(instruction.a));
                output.line("jbe axiom_native_trap");
                const auto offset = 8ull + 16ull * instruction.a;
                output.line("cmp " + output.pointer("[r10+" + std::to_string(offset + 8) + "]") +
                    ", " + std::to_string(member_tag(kind)));
                output.line("jne axiom_native_trap");
                load("rax", output.pointer("[r10+" + std::to_string(offset) + "]"));
                store(temporary(size - 1));
                break;
            }
            case OpCode::load_static:
                if (state.statics[instruction.a] == Kind::unset) {
                    throw SourceError("static value has no known initialized native type");
                }
                load("rax", output.pointer("[" + std::string(output.masm ? "" : "rip+") +
                    "axiom_static_" + std::to_string(instruction.a) + "]"));
                store(temporary(size));
                break;
            case OpCode::store_static:
                load("rax", temporary(size - 1));
                store(output.pointer("[" + std::string(output.masm ? "" : "rip+") +
                    "axiom_static_" + std::to_string(instruction.a) + "]"));
                break;
            case OpCode::jump: output.line("jmp " + pc_label(instruction.a)); break;
            case OpCode::BR:
            case OpCode::LIFJUMP:
                load("rax", op == OpCode::BR ? temporary(size - 1) : output.memory(instruction.a));
                output.line("test rax, rax");
                output.line("jnz " + pc_label(op == OpCode::BR ? instruction.a : instruction.b));
                output.line("jmp " + pc_label(op == OpCode::BR ? instruction.b : instruction.c));
                break;
            case OpCode::call:
            case OpCode::LCALL: {
                const auto& target = signatures[instruction.a];
                const auto arguments = argument_locations(target);
                for (std::size_t argument = 0; argument < arguments.size(); ++argument) {
                    const auto& location = arguments[argument];
                    const auto source = temporary(size - instruction.b + argument);
                    if (location.reg.empty()) {
                        load("rax", source);
                        store(output.pointer("[rsp+" + std::to_string(shadow_space() +
                            location.stack_index * 8) + "]"));
                    } else {
                        output.line(std::string(target.arguments[argument] == Kind::floating ? "movq " : "mov ") +
                            location.reg + ", " + source);
                    }
                }
                load("r10", output.memory(depth_slot));
                output.line("inc r10");
                output.line("call " + fn_label(instruction.a));
                if (target.result == Kind::floating) {
                    output.line("movq rax, xmm0");
                }
                store(op == OpCode::call ? temporary(size - instruction.b) : output.memory(instruction.c));
                break;
            }
            case OpCode::RET:
                if (instruction.a == 1) {
                    load("rax", temporary(size - 1));
                    if (type.result == Kind::floating) {
                        output.line("movq xmm0, rax");
                    }
                } else {
                    output.line("xor eax, eax");
                }
                output.line("mov rsp, rbp");
                output.line("pop rbp");
                output.line("ret");
                break;
            case OpCode::negate:
            case OpCode::LNEG: {
                const auto kind = op == OpCode::negate ? state.stack.back() : state.locals[instruction.a];
                load("rax", op == OpCode::negate ? temporary(size - 1) : output.memory(instruction.a));
                if (kind == Kind::floating) {
                    output.line("mov r11, -9223372036854775808");
                    output.line("xor rax, r11");
                } else if (kind == Kind::integer) {
                    output.line("neg rax");
                    check_integer(output);
                } else {
                    throw SourceError("negation requires initialized numeric operand");
                }
                store(op == OpCode::negate ? temporary(size - 1) : output.memory(instruction.c));
                break;
            }
            default:
                if (local_binary(op)) {
                    load("rax", output.memory(instruction.a));
                    load("r10", output.memory(instruction.b));
                    binary(output, op, state.locals[instruction.a], state.locals[instruction.b]);
                    store(output.memory(instruction.c));
                } else {
                    load("rax", temporary(size - 2));
                    load("r10", temporary(size - 1));
                    binary(output, op, state.stack[size - 2], state.stack[size - 1]);
                    store(temporary(size - 2));
                }
            }
        } catch (const SourceError& error) {
            fail(function, pc, error.message());
        }
    }
    output.end(fn_label(index));
}

void emit_object_helpers(Emitter& output) {
    const auto relative = std::string(output.masm ? "" : "rip+");
    output.begin("axiom_native_allocate");
    output.line("mov rcx, rax");
    output.line("lock xadd " + output.pointer("[" + relative + "axiom_arena_used]") + ", rax");
    output.line("mov rdx, 1048576");
    output.line("sub rdx, rcx");
    output.line("jc axiom_native_trap");
    output.line("cmp rax, rdx");
    output.line("ja axiom_native_trap");
    output.line("lea r11, [" + relative + "axiom_object_arena]");
    output.line("add rax, r11");
    output.line("ret");
    output.end("axiom_native_allocate");

    output.begin("axiom_native_copy_str");
    output.line("test rax, rax");
    output.line("jz axiom_native_trap");
    output.line("mov rcx, " + output.pointer("[rax]"));
    output.line("cmp rcx, 512");
    output.line("ja axiom_native_trap");
    // Preserve Windows nonvolatile registers and align the helper call on both ABIs.
    output.line("push rsi");
    output.line("push rdi");
    output.line("sub rsp, 40");
    output.line("mov rsi, rax");
    output.line("lea rax, [rcx+15]");
    output.line("and rax, -8");
    output.line("call axiom_native_allocate");
    output.line("mov rdi, rax");
    output.line("mov rcx, " + output.pointer("[rsi]"));
    output.line("add rcx, 8");
    output.line("cld");
    output.line("rep movsb");
    output.line("add rsp, 40");
    output.line("pop rdi");
    output.line("pop rsi");
    output.line("ret");
    output.end("axiom_native_copy_str");
}

void emit_list_helpers(Emitter& output) {
    output.begin("axiom_native_check_list");
    output.line("test rax, rax");
    output.line("jz axiom_native_trap");
    output.line("cmp " + output.pointer("[rax+8]") + ", 65536");
    output.line("ja axiom_native_trap");
    output.line("mov r11, " + output.pointer("[rax]"));
    output.line("cmp r11, " + output.pointer("[rax+8]"));
    output.line("ja axiom_native_trap");
    output.line("cmp " + output.pointer("[rax+8]") + ", 0");
    output.line("je axiom_list_checked");
    output.line("cmp " + output.pointer("[rax+16]") + ", 0");
    output.line("je axiom_native_trap");
    output.label("axiom_list_checked");
    output.line("ret");
    output.end("axiom_native_check_list");

    // rax = list, r10 = string object. Preserve nonvolatile registers on both ABIs.
    output.begin("axiom_native_list_append");
    output.line("call axiom_native_check_list");
    output.line("test r10, r10");
    output.line("jz axiom_native_trap");
    output.line("push rbx");
    output.line("push rsi");
    output.line("push rdi");
    output.line("sub rsp, 32");
    output.line("mov rbx, rax");
    output.line("mov rsi, r10");
    output.line("mov rcx, " + output.pointer("[rbx]"));
    output.line("cmp rcx, " + output.pointer("[rbx+8]"));
    output.line("jb axiom_list_room");
    output.line("mov rdi, " + output.pointer("[rbx+8]"));
    output.line("test rdi, rdi");
    output.line("jnz axiom_list_grow");
    output.line("mov edi, 2");
    output.label("axiom_list_grow");
    output.line("add rdi, rdi");
    output.line("cmp rdi, 65536");
    output.line("ja axiom_native_trap");
    output.line("lea rax, [rdi*8]");
    output.line("call axiom_native_allocate");
    output.line("mov " + output.pointer("[rbx+8]") + ", rdi");
    output.line("mov rdx, " + output.pointer("[rbx+16]"));
    output.line("mov " + output.pointer("[rbx+16]") + ", rax");
    output.line("xor ecx, ecx");
    output.label("axiom_list_copy");
    output.line("cmp rcx, " + output.pointer("[rbx]"));
    output.line("jae axiom_list_room");
    output.line("mov r11, " + output.pointer("[rdx+rcx*8]"));
    output.line("mov " + output.pointer("[rax+rcx*8]") + ", r11");
    output.line("inc rcx");
    output.line("jmp axiom_list_copy");
    output.label("axiom_list_room");
    output.line("mov rax, " + output.pointer("[rbx]"));
    output.line("mov rdx, " + output.pointer("[rbx+16]"));
    output.line("mov " + output.pointer("[rdx+rax*8]") + ", rsi");
    output.line("inc rax");
    output.line("mov " + output.pointer("[rbx]") + ", rax");
    output.line("add rsp, 32");
    output.line("pop rdi");
    output.line("pop rsi");
    output.line("pop rbx");
    output.line("ret");
    output.end("axiom_native_list_append");
}

void emit_builtin(Emitter& output, const bytecode::Function& function,
    std::size_t index, const Signature& signature) {
    const auto locations = argument_locations(signature);
    output.comment("native builtin " + function.symbol);
    output.begin(fn_label(index));
    output.line("push rbp");
    output.line("mov rbp, rsp");
    output.line("sub rsp, 48");
    output.line("cmp r10, 32");
    output.line("jae axiom_native_trap");
    output.line("mov rax, " + locations[0].reg);
    if (locations.size() > 1) {
        output.line("mov r10, " + locations[1].reg);
    }
    output.line("test rax, rax");
    output.line("jz axiom_native_trap");
    if (function.name == "init") {
        output.line("cmp " + output.pointer("[rax]") + ", 1");
        output.line("jb axiom_native_trap");
        output.line("mov " + output.memory(0) + ", rax");
        output.line("mov rax, r10");
        output.line("call axiom_native_copy_str");
        output.line("mov r10, " + output.memory(0));
        output.line("mov " + output.pointer("[r10+8]") + ", rax");
        output.line("mov " + output.pointer("[r10+16]") + ", 5");
        output.line("xor eax, eax");
    } else {
        output.line("cmp " + output.pointer("[rax]") + ", 1");
        output.line("jb axiom_native_trap");
        output.line("cmp " + output.pointer("[rax+16]") + ", 5");
        output.line("jne axiom_native_trap");
        output.line("mov rax, " + output.pointer("[rax+8]"));
        output.line("test rax, rax");
        output.line("jz axiom_native_trap");
        if (function.name == "size") {
            output.line("mov rax, " + output.pointer("[rax]"));
            output.line("test eax, eax");
            check_integer(output);
        } else {
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("cmp " + output.pointer("[r10]") + ", 1");
            output.line("jb axiom_native_trap");
            output.line("cmp " + output.pointer("[r10+16]") + ", 5");
            output.line("jne axiom_native_trap");
            output.line("mov r10, " + output.pointer("[r10+8]"));
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("mov rcx, " + output.pointer("[rax]"));
            output.line("cmp rcx, " + output.pointer("[r10]"));
            const auto prefix = "axiom_string_compare_" + std::to_string(index);
            output.line("jne " + prefix + "_different");
            output.line("xor edx, edx");
            output.label(prefix + "_loop");
            output.line("cmp rdx, rcx");
            output.line("jae " + prefix + "_equal");
            output.line("mov r11b, BYTE PTR [rax+rdx+8]");
            output.line("cmp r11b, BYTE PTR [r10+rdx+8]");
            output.line("jne " + prefix + "_different");
            output.line("inc rdx");
            output.line("jmp " + prefix + "_loop");
            output.label(prefix + "_equal");
            output.line(std::string("mov eax, ") + (function.name == "==" ? "1" : "0"));
            output.line("jmp " + prefix + "_done");
            output.label(prefix + "_different");
            output.line(std::string("mov eax, ") + (function.name == "==" ? "0" : "1"));
            output.label(prefix + "_done");
        }
    }
    output.line("mov rsp, rbp");
    output.line("pop rbp");
    output.line("ret");
    output.end(fn_label(index));
}

} // namespace

AotArtifacts lower_native_aot(const bytecode::Program& program, bool library_mode,
    const std::vector<std::string>& exported_symbols) {
#if !defined(__x86_64__) && !defined(_M_X64)
    throw SourceError("native AOT currently requires an x86-64 compiler target");
#endif
    (void)bytecode::encode(program);
    if (program.functions.empty()) {
        throw SourceError("native AOT requires a function");
    }
    // Only reachable functions are lowered; unused VM-only standard-library functions do not block AOT.
    std::vector<bool> reachable(program.functions.size());
    std::deque<std::size_t> pending;
    auto retain = [&](std::size_t index) {
        if (!reachable[index]) {
            reachable[index] = true;
            pending.push_back(index);
        }
    };
    std::vector<std::size_t> exports;
    for (const auto& symbol : exported_symbols) {
        const auto found = std::find_if(program.functions.begin(), program.functions.end(),
            [&](const auto& function) { return function.symbol == symbol; });
        if (found == program.functions.end()) {
            // Class/enum metadata is not a callable export.
            continue;
        }
        if (std::any_of(symbol.begin(), symbol.end(), [](unsigned char ch) {
                return ch <= 32 || ch == '"' || ch == '=' || ch == ';' || ch == '\\';
            })) {
            throw SourceError("unsupported native export symbol: " + symbol);
        }
        const auto index = static_cast<std::size_t>(found - program.functions.begin());
        exports.push_back(index);
        retain(index);
    }
    if (!library_mode || exports.empty()) {
        retain(program.entry_function);
    }
    while (!pending.empty()) {
        const auto index = pending.front();
        pending.pop_front();
        const auto& function = program.functions[index];
        if (supported_builtin(function)) {
            continue;
        }
        if ((function.flags & 0xe0000000u) != 0 || function.code_count == 0) {
            fail(function, function.code_offset,
                "native/external library function is not yet supported by native AOT");
        }
        if (function.parameter_count > function.local_count || function.local_count > 512) {
            fail(function, function.code_offset, "invalid or excessive native local slot count");
        }
        for (std::uint32_t pc = function.code_offset; pc < function.code_offset + function.code_count; ++pc) {
            const auto& instruction = program.code[pc];
            const auto op = instruction.opcode;
            auto check_local = [&](std::uint32_t slot) {
                if (slot >= function.local_count) {
                    fail(function, pc, "local slot is outside function frame");
                }
            };
            if (op == OpCode::LLCL || op == OpCode::SLCL || op == OpCode::free_local ||
                op == OpCode::LIFJUMP || op == OpCode::LNEG || local_binary(op)) {
                check_local(instruction.a);
            }
            if (local_binary(op)) {
                check_local(instruction.b);
            }
            if (local_binary(op) || op == OpCode::LNEG || op == OpCode::LCALL) {
                check_local(instruction.c);
            }
            if ((op == OpCode::load_static || op == OpCode::store_static) && instruction.a >= 65536) {
                fail(function, pc, "native static slot limit exceeded");
            }
            if ((op == OpCode::load_member || op == OpCode::store_member) && instruction.a >= 65536) {
                fail(function, pc, "native member slot limit exceeded");
            }
            if (instruction.opcode == OpCode::call || instruction.opcode == OpCode::LCALL) {
                retain(instruction.a);
            }
        }
    }
    ObjectKinds objects;
    auto add_object = [&](const std::string& name) {
        if (!objects.contains(name)) {
            objects.emplace(name, static_cast<Kind>(static_cast<unsigned>(Kind::object) + objects.size()));
        }
    };
    add_object("string");
    for (const auto& function : program.functions) {
        if (const auto begin = function.symbol.find("_C"); begin != std::string::npos) {
            if (const auto end = function.symbol.find('@', begin); end != std::string::npos) {
                add_object(function.symbol.substr(begin + 2, end - begin - 2));
            }
        }
    }
    for (const auto& instruction : program.code) {
        if (instruction.opcode == OpCode::new_object) {
            add_object(program.strings[instruction.a]);
        }
    }
    std::vector<Signature> signatures(program.functions.size());
    std::size_t static_count{};
    bool object_runtime{};
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        if (reachable[index]) {
            signatures[index] = signature(program.functions[index], objects);
            const auto& function = program.functions[index];
            object_runtime = object_runtime || supported_builtin(function);
            for (std::uint32_t pc = function.code_offset; pc < function.code_offset + function.code_count; ++pc) {
                const auto& instruction = program.code[pc];
                if (instruction.opcode == OpCode::new_object || instruction.opcode == OpCode::store_member ||
                    instruction.opcode == OpCode::make_array) {
                    object_runtime = true;
                }
                if (instruction.opcode == OpCode::load_static || instruction.opcode == OpCode::store_static) {
                    static_count = std::max(static_count, static_cast<std::size_t>(instruction.a) + 1);
                }
            }
        }
    }
    MemberKinds members;
    for (std::size_t iteration = 0; iteration <= program.code.size(); ++iteration) {
        auto inferred = members;
        for (std::size_t index = 0; index < program.functions.size(); ++index) {
            if (reachable[index] && !supported_builtin(program.functions[index])) {
                (void)analyze(program, program.functions[index], signatures, static_count,
                    objects, members, &inferred);
            }
        }
        if (inferred == members) {
            break;
        }
        members = std::move(inferred);
    }
    Emitter output;
    output.comment(std::string("axiom-aot-syntax: ") + (output.masm ? "masm" : "gas"));
    output.comment("native x86-64 lowering; no AXBIN payload or VM interpreter");
    if (output.masm) {
        output.text << "OPTION CASEMAP:NONE\n";
        if (!library_mode) {
            output.text << "EXTERN ExitProcess:PROC\n";
        }
    } else {
        output.text << ".intel_syntax noprefix\n";
    }
    if (output.masm) {
        output.text << ".const\n";
    } else {
#if defined(__APPLE__)
        output.text << ".section __TEXT,__const\n";
#elif defined(_WIN32)
        output.text << ".section .rdata,\"dr\"\n";
#else
        output.text << ".section .rodata\n";
#endif
    }
    for (std::size_t index = 0; index < program.constants.size(); ++index) {
        if (const auto* value = std::get_if<std::string>(&program.constants[index])) {
            output.text << (output.masm ? "ALIGN 8\n" : ".balign 8\n");
            output.label("axiom_str_" + std::to_string(index));
            output.line(std::string(output.masm ? "DQ " : ".quad ") + std::to_string(value->size()));
            for (const unsigned char byte : *value) {
                output.line(std::string(output.masm ? "DB " : ".byte ") + std::to_string(byte));
            }
        }
    }
    output.text << (output.masm ? "ALIGN 8\n" : ".balign 8\n");
    output.label("axiom_empty_str");
    output.line(output.masm ? "DQ 0" : ".quad 0");
    if (object_runtime) {
        if (output.masm) {
            output.text << ".data?\nALIGN 8\naxiom_arena_used DQ ?\n"
                "axiom_object_arena BYTE 1048576 DUP(?)\n";
        } else {
#if defined(__APPLE__)
            output.text << ".zerofill __DATA,__bss,axiom_arena_used,8,3\n"
                ".zerofill __DATA,__bss,axiom_object_arena,1048576,3\n";
#else
            output.text << ".bss\n.balign 8\naxiom_arena_used:\n.zero 8\n"
                "axiom_object_arena:\n.zero 1048576\n";
#endif
        }
    }
    output.text << ".data\n";
    for (std::size_t index = 0; index < static_count; ++index) {
        if (output.masm) {
            output.text << "axiom_static_" << index << " DQ 0\n";
        } else {
            output.label("axiom_static_" + std::to_string(index));
            output.line(".quad 0");
        }
    }
    output.text << (output.masm ? ".code\n" : ".text\n");
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        if (reachable[index]) {
            if (supported_builtin(program.functions[index])) {
                emit_builtin(output, program.functions[index], index, signatures[index]);
                continue;
            }
            const auto analysis = analyze(program, program.functions[index], signatures, static_count, objects, members);
            emit_function(output, program, index, signatures, analysis, members);
        }
    }
    if (object_runtime) {
        emit_object_helpers(output);
        emit_list_helpers(output);
    }
    std::vector<std::string> native_exports;
    for (std::size_t number = 0; number < exports.size(); ++number) {
        const auto index = exports[number];
        const auto& symbol = program.functions[index].symbol;
        native_exports.push_back(symbol);
        output.comment("export[" + std::to_string(number) + "] " + symbol);
        const auto alias = "axiom_export_" + std::to_string(number);
        output.comment("axiom-export: " + symbol + "=" + alias);
        output.begin(alias, true);
        output.line("xor r10d, r10d");
        output.line("jmp " + fn_label(index));
        output.end(alias);
        if (!output.masm) {
#if defined(__APPLE__)
            output.text << ".globl \"_" << symbol << "\"\n\"_" << symbol << "\":\n";
#else
            output.text << ".globl \"" << symbol << "\"\n\"" << symbol << "\":\n";
#endif
            output.line("jmp " + alias);
        }
    }
    const std::string entry = library_mode ? "axiom_aot_library_entry" : "axiom_aot_entry";
    output.begin(entry, true);
    if (library_mode) {
        // Capability/version marker only. Public functions are ordinary native exports.
        output.line("mov eax, 1");
        output.line("ret");
    } else {
        const auto& type = signatures[program.entry_function];
        if (!type.arguments.empty() || (type.result != Kind::integer && type.result != Kind::empty)) {
            fail(program.functions[program.entry_function], program.functions[program.entry_function].code_offset,
                "executable main must take no parameters and return int or void");
        }
#if defined(_WIN32)
        output.line("sub rsp, 40");
        output.line("xor r10d, r10d");
        output.line("call " + fn_label(program.entry_function));
        output.line("mov ecx, eax");
        output.line("call ExitProcess");
#elif defined(__APPLE__)
        output.line("and rsp, -16");
        output.line("xor r10d, r10d");
        output.line("call " + fn_label(program.entry_function));
        output.line("mov rdi, rax");
        output.line("mov eax, 33554433");
        output.line("syscall");
#else
        output.line("and rsp, -16");
        output.line("xor r10d, r10d");
        output.line("call " + fn_label(program.entry_function));
        output.line("mov rdi, rax");
        output.line("mov eax, 60");
        output.line("syscall");
#endif
        output.line("ud2");
    }
    output.end(entry);
    output.label("axiom_native_trap");
    output.line("ud2");
    if (output.masm) {
        output.text << "END\n";
    } else {
#if !defined(_WIN32) && !defined(__APPLE__)
        output.text << ".section .note.GNU-stack,\"\",@progbits\n";
#endif
    }
    return {configured_assembly_syntax(), output.text.str(), native_exports};
}

} // namespace axiom
