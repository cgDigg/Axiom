/*
 * Module: Shared scalar representations and checked x86-64 operations for
 * whole-function and regional JIT code.
 */

#pragma once

#include "axiom/language.hpp"
#include <asmjit/x86.h>
#include <bit>

namespace axiom::jit_detail {

inline constexpr int integer = 1;
inline constexpr int boolean = 2;
inline constexpr int unsigned_integer = 3;
inline constexpr int floating = 4;

template <class Scalar> int scalar_kind(const Scalar &value) {
    if (std::holds_alternative<std::int64_t>(value))
        return integer;
    if (std::holds_alternative<bool>(value))
        return boolean;
    if (std::holds_alternative<std::uint64_t>(value))
        return unsigned_integer;
    if (std::holds_alternative<double>(value))
        return floating;
    return 0;
}

// Keep the complete machine word, including unsigned values above INT64_MAX.
template <class Scalar> std::int64_t scalar_bits(const Scalar &value) {
    if (const auto *word = std::get_if<std::uint64_t>(&value))
        return std::bit_cast<std::int64_t>(*word);
    if (const auto *real = std::get_if<double>(&value))
        return std::bit_cast<std::int64_t>(*real);
    if (const auto *word = std::get_if<std::int64_t>(&value))
        return *word;
    return std::get<bool>(value) ? 1 : 0;
}

inline Value scalar_value(int kind, std::int64_t bits) {
    if (kind == unsigned_integer)
        return std::bit_cast<std::uint64_t>(bits);
    if (kind == floating)
        return std::bit_cast<double>(bits);
    if (kind == boolean)
        return bits != 0;
    return bits;
}

inline bool comparison(bytecode::OpCode op) {
    using O = bytecode::OpCode;
    return op >= O::equal && op <= O::greater_equal;
}

// Mode 2 is integer division producing an unsigned float. Mode 3 is a
// checked conversion from signed int. Older bytecode may use signed inputs
// for mode 0; the emitter checks their nonnegativity at runtime.
inline int unsigned_result(const bytecode::Instruction &i, int left, int right) {
    using O = bytecode::OpCode;
    const auto op = static_cast<O>(i.a);
    const bool unary = op == O::nop;
    const auto integral = [](int kind) { return kind == integer || kind == unsigned_integer; };
    if (i.b == 2)
        return left == unsigned_integer && right == unsigned_integer && op == O::divide
                   ? floating : 0;
    if (i.b == 1)
        return right == floating && (unary || left == floating) ? floating : 0;
    if (!integral(right) || (!unary && !integral(left)))
        return 0;
    return comparison(op) ? boolean : unsigned_integer;
}

// The register allocator uses xmm0..xmm10 for locals. Three disjoint scratch
// registers suffice for exact unsigned-to-double conversion. Win64 requires
// these nonvolatile registers to be restored before a return or fallback.
class FloatScratch {
    asmjit::x86::Assembler &a;

  public:
    explicit FloatScratch(asmjit::x86::Assembler &assembler) : a(assembler) {
#ifdef _WIN32
        using namespace asmjit::x86;
        a.sub(rsp, 48);
        a.movdqu(oword_ptr(rsp), xmm11);
        a.movdqu(oword_ptr(rsp, 16), xmm12);
        a.movdqu(oword_ptr(rsp, 32), xmm13);
#endif
    }

    ~FloatScratch() {
#ifdef _WIN32
        using namespace asmjit::x86;
        a.movdqu(xmm11, oword_ptr(rsp));
        a.movdqu(xmm12, oword_ptr(rsp, 16));
        a.movdqu(xmm13, oword_ptr(rsp, 32));
        a.add(rsp, 48);
#endif
    }
};

inline void emit_comparison(asmjit::x86::Assembler &a, bytecode::OpCode op, int kind) {
    using O = bytecode::OpCode;
    using namespace asmjit::x86;
    if (op == O::LEQ) op = O::equal;
    if (op == O::LNE) op = O::not_equal;
    if (op == O::LLT) op = O::less;
    if (op == O::LLE) op = O::less_equal;
    if (op == O::LGT) op = O::greater;
    if (op == O::LGE) op = O::greater_equal;
    if (kind == floating) {
        FloatScratch scratch(a);
        a.movq(xmm11, rax);
        a.movq(xmm12, r8);
        a.ucomisd(xmm11, xmm12);
        if (op == O::equal) {
            a.sete(al);
            a.setnp(r9b);
            a.and_(al, r9b);
        } else if (op == O::not_equal) {
            a.setne(al);
            a.setp(r9b);
            a.or_(al, r9b);
        } else if (op == O::less || op == O::less_equal) {
            if (op == O::less) a.setb(al);
            else a.setbe(al);
            a.setnp(r9b);
            a.and_(al, r9b);
        } else if (op == O::greater)
            a.seta(al);
        else
            a.setae(al);
        a.movzx(eax, al);
        return;
    }
    a.cmp(rax, r8);
    if (op == O::equal) a.sete(al);
    else if (op == O::not_equal) a.setne(al);
    else if (op == O::less) {
        if (kind == unsigned_integer) a.setb(al);
        else a.setl(al);
    } else if (op == O::less_equal) {
        if (kind == unsigned_integer) a.setbe(al);
        else a.setle(al);
    } else if (op == O::greater) {
        if (kind == unsigned_integer) a.seta(al);
        else a.setg(al);
    } else {
        if (kind == unsigned_integer) a.setae(al);
        else a.setge(al);
    }
    a.movzx(eax, al);
}

inline void unsigned_to_double(asmjit::x86::Assembler &a, const asmjit::x86::Vec &dest,
                               const asmjit::x86::Gp &src) {
    using namespace asmjit::x86;
    // Split into exact 32-bit halves; the final addition rounds the uint64
    // value once to binary64, including values above the signed limit.
    a.mov(r9, src);
    a.shr(r9, 32);
    a.cvtsi2sd(dest, r9);
    a.mov(r9, std::int64_t{0x41f0000000000000});
    a.movq(xmm13, r9);
    a.mulsd(dest, xmm13);
    a.mov(r9d, src.r32());
    a.cvtsi2sd(xmm13, r9);
    a.addsd(dest, xmm13);
}

// Inputs are rax (left) and r8 (right), or rax for a unary check. On any
// failure the caller's original operand storage remains unchanged.
inline void emit_unsigned(asmjit::x86::Assembler &a, const bytecode::Instruction &i,
                          int left, int right, const asmjit::Label &failed) {
    using O = bytecode::OpCode;
    using namespace asmjit::x86;
    const auto op = static_cast<O>(i.a);
    if (i.b == 1 || i.b == 2) {
        if (op == O::divide) {
            if (i.b == 2)
                a.test(r8, r8);
            else {
                a.mov(r9, r8);
                a.shl(r9, 1);
            }
            a.jz(failed);
        }
        if (op != O::nop) {
            FloatScratch scratch(a);
            if (i.b == 2) {
                unsigned_to_double(a, xmm11, rax);
                unsigned_to_double(a, xmm12, r8);
            } else {
                a.movq(xmm11, rax);
                a.movq(xmm12, r8);
            }
            switch (op) {
            case O::ADD: a.addsd(xmm11, xmm12); break;
            case O::LSUB: a.subsd(xmm11, xmm12); break;
            case O::multiply: a.mulsd(xmm11, xmm12); break;
            case O::divide: a.divsd(xmm11, xmm12); break;
            default: break;
            }
            a.movq(rax, xmm11);
        }
        // Normalize negative zero before testing sign and finiteness.
        a.mov(r9, INT64_MIN);
        a.cmp(rax, r9);
        a.mov(r9, 0);
        a.cmove(rax, r9);
        a.mov(r9, std::int64_t{0x7ff0000000000000});
        a.cmp(rax, r9);
        a.jae(failed);
        return;
    }

    if (left == integer || (op == O::nop && right == integer)) {
        a.test(rax, rax);
        a.js(failed);
    }
    if (op != O::nop && right == integer) {
        a.test(r8, r8);
        a.js(failed);
    }
    if (comparison(op)) {
        emit_comparison(a, op, unsigned_integer);
        return;
    }
    switch (op) {
    case O::nop:
        break;
    case O::ADD:
        a.add(rax, r8);
        a.jc(failed);
        break;
    case O::LSUB:
        a.sub(rax, r8);
        a.jc(failed);
        break;
    case O::multiply:
        // rdx is the Win64 region operand-stack base; preserve it even
        // on the overflow edge. POP preserves the carry flag from MUL.
        a.push(rdx);
        a.mul(r8);
        a.pop(rdx);
        a.jc(failed);
        break;
    case O::modulo:
    case O::floor_divide:
        a.test(r8, r8);
        a.jz(failed);
        a.push(rdx);
        a.xor_(edx, edx);
        a.div(r8);
        if (op == O::modulo)
            a.mov(rax, rdx);
        a.pop(rdx);
        break;
    case O::BITAND: a.and_(rax, r8); break;
    case O::BITOR: a.or_(rax, r8); break;
    case O::BITXOR: a.xor_(rax, r8); break;
    default:
        break;
    }
}

} // namespace axiom::jit_detail
