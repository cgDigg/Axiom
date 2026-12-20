/*
 * Module: Stable IDs for libm primitives exposed through the virtual cpp
 * namespace. The Axiom math module implements its own higher-level policies.
 */
#pragma once

#define AXIOM_MATH_UNARY_INTRINSICS(X) \
    X(exp, exp, 97, 118) \
    X(expm1, expm1, 98, 119) \
    X(log, log, 99, 120) \
    X(log10, log10, 100, 121) \
    X(log2, log2, 101, 122) \
    X(log1p, log1p, 102, 123) \
    X(tan, tan, 103, 124) \
    X(asin, asin, 104, 125) \
    X(acos, acos, 105, 126) \
    X(atan, atan, 106, 127) \
    X(sinh, sinh, 107, 128) \
    X(cosh, cosh, 108, 129) \
    X(tanh, tanh, 109, 130) \
    X(asinh, asinh, 110, 131) \
    X(acosh, acosh, 111, 132) \
    X(atanh, atanh, 112, 133) \
    X(erf, erf, 113, 134) \
    X(erfc, erfc, 114, 135) \
    X(gamma, tgamma, 115, 136) \
    X(lgamma, lgamma, 116, 137) \
    X(cbrt, cbrt, 117, 138)

#define AXIOM_MATH_BINARY_INTRINSICS(X) \
    X(atan2, atan2, 118, 139) \
    X(fmod, fmod, 119, 140) \
    X(copysign, copysign, 120, 141) \
    X(remainder, remainder, 121, 142)

#define AXIOM_CLOCK_NATIVE_ID 122
#define AXIOM_CLOCK_RUNTIME_ID 143
