/*
 * Module: Execution engine interface and choices for interpreted and native
 * execution.
 */

#pragma once
#include "axiom/language.hpp"
#include "axiom/jit_profile.hpp"

namespace axiom {
class ExecutionEngine {
  public:
    ExecutionEngine(bytecode::Program, const std::filesystem::path &,
                    std::vector<std::string> arguments = {}, bool jit_only = false,
                    JitClock clock = {});
    ~ExecutionEngine();
    ExecutionEngine(const ExecutionEngine &) = delete;
    Value call(std::string_view, const std::vector<Value> &arguments = {});
    bool last_call_native() const noexcept;
    std::vector<JitProfile> jit_profiles() const;
    void collect_jit();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace axiom
