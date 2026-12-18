/*
 * Module: Adaptive compilation profiling records and native-region hooks.
 */

#pragma once
#include "axiom/language.hpp"
#include <chrono>

namespace axiom {
struct JitProfile {
    std::uint32_t function{}, instruction{};
    bool loop{}, side{};
    std::uint64_t executions{}, observations{}, compilations{}, native_entries{}, evictions{},
        failures{};
    std::size_t cached_regions{};
    std::size_t register_locals{};
};

// A monotonic clock can be injected for deterministic expiration tests.
using JitClock = std::function<std::chrono::steady_clock::time_point()>;

class AdaptiveJit {
  public:
    AdaptiveJit(const bytecode::Program &, JitClock = {});
    ~AdaptiveJit();
    VirtualMachine::ExecutionHooks hooks();
    std::vector<JitProfile> profiles() const;
    void collect();
    bool used_native() const;
    void reset_native();
    bool has_control_flow(std::uint32_t) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace axiom
