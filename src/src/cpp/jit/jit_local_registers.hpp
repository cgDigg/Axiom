/*
 * Module: Assigns scalar local slots to physical registers and defines the
 * synchronization boundary with VM state.
 */

#pragma once

#include <asmjit/x86.h>
#include <array>
#include <cstddef>

namespace axiom {

// Scalar JIT bodies are leaf routines. Keep the hottest slots in integer
// registers and use the low 64 bits of one XMM register for each extra slot.
/*
 * Maps local scalar slots to native registers, including their transfer to and
 * from VM storage.
 */
class JitLocalRegisters {
    inline static constexpr std::array gp{
        asmjit::x86::rbx, asmjit::x86::r12, asmjit::x86::r13, asmjit::x86::r14, asmjit::x86::r15};
    asmjit::x86::Assembler &assembler;
    std::size_t used;

    [[nodiscard]] std::size_t gp_count() const {
        return used < gp.size() ? used : gp.size();
    }

    [[nodiscard]] int saved_xmm_count() const {
#ifdef _WIN32
        constexpr auto volatile_count = gp.size() + 6;
        return used > volatile_count ? static_cast<int>(used - volatile_count) : 0;
#else
        return 0;
#endif
    }

  public:
    static constexpr unsigned capacity = 16;

    JitLocalRegisters(asmjit::x86::Assembler &emitter, std::size_t count)
        : assembler(emitter), used(count) {
    }

    void save() const {
        using namespace asmjit::x86;
        for (std::size_t index = 0; index < gp_count(); ++index)
            assembler.push(gp[index]);
        const int count = saved_xmm_count();
        if (count)
            assembler.sub(rsp, count * 16);
        for (int index = 0; index < count; ++index)
            assembler.movdqu(oword_ptr(rsp, index * 16), xmm(index + 6));
    }

    void restore() const {
        using namespace asmjit::x86;
        const int count = saved_xmm_count();
        for (int index = 0; index < count; ++index)
            assembler.movdqu(xmm(index + 6), oword_ptr(rsp, index * 16));
        if (count)
            assembler.add(rsp, count * 16);
        for (std::size_t index = gp_count(); index-- > 0;)
            assembler.pop(gp[index]);
    }

    [[nodiscard]] asmjit::Operand slot(int index, const asmjit::x86::Mem &spill) const {
        if (index < 0)
            return spill;
        const auto number = static_cast<std::size_t>(index);
        if (number < gp.size())
            return gp[number];
        return asmjit::x86::xmm(static_cast<unsigned>(number - gp.size()));
    }

    void load(const asmjit::x86::Gp &target, const asmjit::Operand &source) const {
        if (source.is_reg(asmjit::RegType::kVec128))
            assembler.movq(target, source.as<asmjit::x86::Vec>());
        else
            assembler.emit(asmjit::x86::Inst::kIdMov, target, source);
    }

    void store(const asmjit::Operand &target, const asmjit::x86::Gp &source) const {
        if (target.is_reg(asmjit::RegType::kVec128))
            assembler.movq(target.as<asmjit::x86::Vec>(), source);
        else
            assembler.emit(asmjit::x86::Inst::kIdMov, target, source);
    }
};

} // namespace axiom
