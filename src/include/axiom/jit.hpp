#pragma once
#include "axiom/language.hpp"
namespace axiom {
class ExecutionEngine {
public:
    ExecutionEngine(bytecode::Program, const std::filesystem::path&, std::vector<std::string> arguments = {}, bool jit_only = false);
    ~ExecutionEngine();
    ExecutionEngine(const ExecutionEngine&) = delete;
    Value call(std::string_view, const std::vector<Value>& arguments = {});
    bool last_call_native() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
