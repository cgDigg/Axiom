#include "axiom/aot.hpp"
#include "axiom/language.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
using namespace axiom::bytecode;

void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

Program program(std::vector<Instruction> code, std::vector<Constant> constants = {},
                std::uint32_t parameters = 0, std::uint32_t locals = 2) {
    Program result;
    result.functions.push_back({"main", "_Fmaini", 0, parameters, locals, 64, 0,
                                static_cast<std::uint32_t>(code.size()), 0});
    result.code = std::move(code);
    result.constants = std::move(constants);
    return result;
}

std::int64_t run(const Program &value, const std::vector<axiom::Value> &arguments = {}) {
    return std::get<std::int64_t>(axiom::VirtualMachine(value).call("main", arguments));
}

template <class Operation> void reject(Operation operation, const std::string &message) {
    try {
        operation();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(message) != std::string::npos, error.what());
        return;
    }
    throw std::runtime_error("expected rejection: " + message);
}

void compare(Program input, const std::vector<axiom::Value> &arguments = {}) {
    const auto expected = run(input, arguments);
    const auto stats = optimize(input);
    require(stats.instructions_after <= stats.instructions_before, "optimization grew code");
    require(run(decode(encode(input)), arguments) == expected, "VM semantics changed");
    const auto once = input;
    const auto again = optimize(input);
    require(input.code == once.code && input.functions == once.functions && again.rewrites == 0,
            "optimization must reach an idempotent fixed point");
}

void local_pairs() {
    auto forward = program({{OpCode::constant, 0, 0, 0},
                            {OpCode::SLCL, 0, 0, 0},
                            {OpCode::LLCL, 0, 0, 0},
                            {OpCode::RET, 0, 0, 1}},
                           {std::int64_t{42}});
    const auto stats = optimize(forward);
    require(stats.instructions_before == 4 && stats.instructions_after == 3,
            "store/load not fused");
    require(forward.code[1].opcode == OpCode::SLCL &&
                forward.code[1].flags == local_store_keep_flag,
            "store must keep both the local write and the stack value");
    require(run(forward) == 42, "fused store lost return value");
    compare(program({{OpCode::constant, 0, 0, 0},
                     {OpCode::SLCL, 0, 0, 0},
                     {OpCode::LLCL, 0, 0, 0},
                     {OpCode::pop},
                     {OpCode::LLCL, 0, 0, 0},
                     {OpCode::RET, 0, 0, 1}},
                    {std::int64_t{42}}));
    require(instruction_annotation(forward, forward.code[1]).find("keep, checked") !=
                std::string::npos,
            "dump must explain fused SLCL");
    require(axiom::generate_aot(forward).assembly.find("SLCL") != std::string::npos,
            "native AOT cannot lower fused SLCL");
    auto reverse = program({{OpCode::constant, 0, 0, 0},
                            {OpCode::SLCL, 0, 0, 0},
                            {OpCode::constant, 0, 0, 1},
                            {OpCode::pop},
                            {OpCode::LLCL, 0, 0, 0},
                            {OpCode::SLCL, 0, 0, 0},
                            {OpCode::LLCL, 0, 0, 0},
                            {OpCode::RET, 0, 0, 1}},
                           {std::int64_t{42}, std::int64_t{1}});
    compare(reverse);
    (void)optimize(reverse);
    require(reverse.code.size() == 3, "initialized load/store or unused constant remains");

    auto uninitialized = program({{OpCode::LLCL, 0, 0, 0},
                                  {OpCode::SLCL, 0, 0, 0},
                                  {OpCode::constant, 0, 0, 0},
                                  {OpCode::RET, 0, 0, 1}},
                                 {std::int64_t{42}}, 1);
    (void)optimize(uninitialized);
    require(uninitialized.code[0].opcode == OpCode::LLCL, "unknown parameter read was deleted");
    reject(
        [&] {
            (void)run(uninitialized, {std::monostate{}});
        },
        "uninitialized local");
    require(run(uninitialized, {std::int64_t{1}}) == 42, "valid parameter rejected");

    auto null_store = program({{OpCode::constant, 0, 0, 0},
                               {OpCode::SLCL, 0, 0, 0},
                               {OpCode::LLCL, 0, 0, 0},
                               {OpCode::pop},
                               {OpCode::constant, 0, 0, 1},
                               {OpCode::RET, 0, 0, 1}},
                              {std::monostate{}, std::int64_t{42}});
    reject(
        [&] {
            (void)run(null_store);
        },
        "uninitialized local");
    (void)optimize(null_store);
    reject(
        [&] {
            (void)run(null_store);
        },
        "uninitialized local");
    require(std::any_of(null_store.code.begin(), null_store.code.end(),
                        [](const auto &instruction) {
                            return instruction.opcode == OpCode::SLCL &&
                                   instruction.flags == local_store_keep_flag;
                        }),
            "null read check was removed");
    auto caught_null = program(
        {{OpCode::try_begin, 0, typed_catch_flag | catch_group_first_flag, 8, UINT32_MAX, 1},
         {OpCode::constant, 0, 0, 0},
         {OpCode::SLCL, 0, 0, 0},
         {OpCode::LLCL, 0, 0, 0},
         {OpCode::pop},
         {OpCode::try_end},
         {OpCode::constant, 0, 0, 1},
         {OpCode::RET, 0, 0, 1},
         {OpCode::LLCL, 0, 0, 1},
         {OpCode::pop},
         {OpCode::constant, 0, 0, 2},
         {OpCode::RET, 0, 0, 1}},
        {std::monostate{}, std::int64_t{1}, std::int64_t{42}});
    compare(caught_null);
    require(run(caught_null) == 42, "uninitialized read did not reach its catch");

    auto freed = program({{OpCode::constant, 0, 0, 0},
                          {OpCode::SLCL, 0, 0, 0},
                          {OpCode::free_local, 0, 0, 0},
                          {OpCode::LLCL, 0, 0, 0},
                          {OpCode::pop},
                          {OpCode::constant, 0, 0, 0},
                          {OpCode::RET, 0, 0, 1}},
                         {std::int64_t{42}});
    (void)optimize(freed);
    reject(
        [&] {
            (void)run(freed);
        },
        "uninitialized local");
}

void control_flow() {
    auto loop = program({{OpCode::constant, 0, 0, 0},
                         {OpCode::SLCL, 0, 0, 0},
                         {OpCode::constant, 0, 0, 1},
                         {OpCode::SLCL, 0, 0, 1},
                         {OpCode::LLCL, 0, 0, 0},
                         {OpCode::LLCL, 0, 0, 1},
                         {OpCode::less},
                         {OpCode::BR, 0, 0, 8, 14},
                         {OpCode::LLCL, 0, 0, 0},
                         {OpCode::constant, 0, 0, 2},
                         {OpCode::ADD},
                         {OpCode::SLCL, 0, 0, 0},
                         {OpCode::jump, 0, 0, 4},
                         {OpCode::nop},
                         {OpCode::LLCL, 0, 0, 0},
                         {OpCode::RET, 0, 0, 1}},
                        {std::int64_t{0}, std::int64_t{5}, std::int64_t{1}});
    compare(loop);
    require(run(loop) == 5, "loop fixture is incorrect");
    auto branch = program({{OpCode::constant, 0, 0, 0},
                           {OpCode::BR, 0, 0, 2, 5},
                           {OpCode::nop},
                           {OpCode::jump, 0, 0, 4},
                           {OpCode::jump, 0, 0, 7},
                           {OpCode::constant, 0, 0, 1},
                           {OpCode::RET, 0, 0, 1},
                           {OpCode::constant, 0, 0, 2},
                           {OpCode::RET, 0, 0, 1}},
                          {true, std::int64_t{1}, std::int64_t{42}});
    compare(branch);
    (void)optimize(branch);
    require(branch.code.size() == 2 && run(branch) == 42,
            "branch/jump/dead-code optimization failed");

    // A valid incoming edge to LLCL must retain a separate store and load.
    auto shared_load = program({{OpCode::LLCL, 0, 0, 0},
                                {OpCode::BR, 0, 0, 2, 4},
                                {OpCode::constant, 0, 0, 0},
                                {OpCode::SLCL, 0, 0, 1},
                                {OpCode::LLCL, 0, 0, 1},
                                {OpCode::RET, 0, 0, 1}},
                               {std::int64_t{42}}, 2);
    compare(shared_load, {true, std::int64_t{88}});
    compare(shared_load, {false, std::int64_t{88}});
    (void)optimize(shared_load);
    require(std::none_of(shared_load.code.begin(), shared_load.code.end(),
                         [](const auto &instruction) {
                             return instruction.opcode == OpCode::SLCL &&
                                    instruction.flags == local_store_keep_flag;
                         }),
            "fusion crossed an interior branch target");

    auto shared_store = program({{OpCode::LLCL, 0, 0, 0},
                                 {OpCode::BR, 0, 0, 2, 6},
                                 {OpCode::constant, 0, 0, 0},
                                 {OpCode::SLCL, 0, 0, 1},
                                 {OpCode::LLCL, 0, 0, 1},
                                 {OpCode::jump, 0, 0, 9},
                                 {OpCode::constant, 0, 0, 1},
                                 {OpCode::SLCL, 0, 0, 1},
                                 {OpCode::LLCL, 0, 0, 1},
                                 {OpCode::SLCL, 0, 0, 1},
                                 {OpCode::LLCL, 0, 0, 1},
                                 {OpCode::RET, 0, 0, 1}},
                                {std::int64_t{42}, std::int64_t{99}}, 1);
    compare(shared_store, {true});
    compare(shared_store, {false});

    // An invalid edge must be rejected, not optimized away.
    auto interior = program({{OpCode::LLCL, 0, 0, 0},
                             {OpCode::BR, 0, 0, 2, 5},
                             {OpCode::constant, 0, 0, 0},
                             {OpCode::SLCL, 0, 0, 1},
                             {OpCode::LLCL, 0, 0, 1},
                             {OpCode::SLCL, 0, 0, 1},
                             {OpCode::constant, 0, 0, 0},
                             {OpCode::RET, 0, 0, 1}},
                            {std::int64_t{42}}, 1);
    // The false edge is deliberately ill-formed and must be rejected, not optimized away.
    reject(
        [&] {
            (void)optimize(interior);
        },
        "stack");
}

void slots_and_calls() {
    auto arithmetic = program({{OpCode::LLCL, 0, 0, 0},
                               {OpCode::LLCL, 0, 0, 1},
                               {OpCode::ADD},
                               {OpCode::SLCL, 0, 0, 2},
                               {OpCode::LLCL, 0, 0, 2},
                               {OpCode::RET, 0, 0, 1}},
                              {}, 2, 3);
    const auto unfused_arithmetic = arithmetic;
    compare(arithmetic, {std::int64_t{20}, std::int64_t{22}});
    (void)optimize(arithmetic);
    require(arithmetic.code[0].opcode == OpCode::LADD, "stack arithmetic was not fused");
    std::mt19937 random(20261004);
    for (int index = 0; index < 200; ++index) {
        compare(unfused_arithmetic, {static_cast<std::int64_t>(random() % 100),
                                     static_cast<std::int64_t>(random() % 100)});
    }
    auto call = program({{OpCode::call, 0, 0, 1, 0},
                         {OpCode::SLCL, 0, 0, 0},
                         {OpCode::LLCL, 0, 0, 0},
                         {OpCode::RET, 0, 0, 1},
                         {OpCode::nop},
                         {OpCode::constant, 0, 0, 0},
                         {OpCode::RET, 0, 0, 1}},
                        {std::int64_t{42}});
    call.functions[0].code_count = 4;
    call.functions.push_back({"answer", "_Fansweri", 0, 0, 0, 1, 4, 3, 0});
    compare(call);
    (void)optimize(call);
    require(call.code[0].opcode == OpCode::LCALL && call.functions[1].code_offset == 3,
            "CALL/SLCL fusion or function offset relocation failed");
    auto wide_slot = program({{OpCode::call, 0, 0, 1, 0},
                              {OpCode::SLCL, 0, 0, 16},
                              {OpCode::LLCL, 0, 0, 16},
                              {OpCode::RET, 0, 0, 1},
                              {OpCode::constant, 0, 0, 0},
                              {OpCode::RET, 0, 0, 1}},
                             {std::int64_t{42}}, 0, 17);
    wide_slot.functions[0].code_count = 4;
    wide_slot.functions.push_back({"answer", "_Fansweri", 0, 0, 0, 1, 4, 2, 0});
    compare(wide_slot);
    (void)optimize(wide_slot);
    require(wide_slot.code[0].opcode == OpCode::call, "LCALL exceeded its 16-slot operand window");
}

void verification() {
    auto underflow = program({{OpCode::pop}, {OpCode::RET}});
    reject(
        [&] {
            verify(underflow);
        },
        "function main (_Fmaini), instruction 0: operand stack underflow");
    auto local = program({{OpCode::LLCL, 0, 0, 5}, {OpCode::RET, 0, 0, 1}});
    reject(
        [&] {
            verify(local);
        },
        "local slot");
    auto cross_function = program({{OpCode::jump, 0, 0, 1}, {OpCode::RET}});
    cross_function.functions[0].code_count = 1;
    cross_function.functions.push_back({"other", "_Fotherv", 7, 0, 0, 0, 1, 1, 0});
    reject(
        [&] {
            verify(cross_function);
        },
        "outside function");
    auto legacy =
        program({{OpCode::constant, 0, 0, 0}, {OpCode::RET, 0, 0, 1}}, {std::int64_t{42}});
    legacy.minor = 2;
    require(run(decode(encode(legacy))) == 42, "AXBIN 1.2 compatibility lost");
    legacy.code.insert(legacy.code.begin() + 1, {OpCode::SLCL, 0, local_store_keep_flag, 0});
    ++legacy.functions[0].code_count;
    reject(
        [&] {
            (void)encode(legacy);
        },
        "requires AXBIN 1.3");

    // A large initializer must not require quadratic stack-state storage.
    auto large = program({}, {std::int64_t{1}});
    large.code.assign(20000, {OpCode::constant, 0, 0, 0});
    large.code.push_back({OpCode::make_array, 0, 0, 20000});
    large.code.push_back({OpCode::array_size});
    large.code.push_back({OpCode::RET, 0, 0, 1});
    large.functions[0].code_count = static_cast<std::uint32_t>(large.code.size());
    (void)optimize(large);
    require(large.functions[0].max_stack == 20000 && run(large) == 20000,
            "max_stack recomputation failed");
}

void language_pipeline() {
    const auto compiled = axiom::compile_source(R"(
import std;
func main:int() {
    value total:int = 0;
    value index:int = 0;
    while index < 10 {
        try {
            if index == 3; {
                throw Error("three");
            }
            if index == 5; {
                index++;
                continue;
            }
            total += index;
        } catch(Error) {
            if Error.message == "three"; {
                total += 30;
            }
        }
        index++;
    }
    return total;
}
)");
    require(run(compiled) == 67, "loop/typed catch relocation failed");
    verify(compiled);
    require(std::none_of(compiled.code.begin(), compiled.code.end(),
                         [](const auto &instruction) {
                             return instruction.opcode == OpCode::nop;
                         }),
            "compiler did not run post-generation optimizer");
}
} // namespace

int main() {
    try {
        local_pairs();
        control_flow();
        slots_and_calls();
        verification();
        language_pipeline();
        std::cout << "bytecode optimizer regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
