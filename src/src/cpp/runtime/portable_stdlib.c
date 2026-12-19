/*
 * Module: Portable C numerical and UTC clock kernels for the Axiom standard library.
 * The SDK exposes these through the existing AxiomStd C ABI.
 */
#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>

#if defined(_WIN32)
#define AX_EXPORT __declspec(dllexport)
#else
#define AX_EXPORT __attribute__((visibility("default")))
#endif

AX_EXPORT double axmath_sqrt(double x) {
    return sqrt(x);
}

AX_EXPORT double axmath_exp(double x) {
    return exp(x);
}

AX_EXPORT double axmath_expm1(double x) {
    return expm1(x);
}

AX_EXPORT double axmath_log(double x) {
    return log(x);
}

AX_EXPORT double axmath_log10(double x) {
    return log10(x);
}

AX_EXPORT double axmath_log2(double x) {
    return log2(x);
}

AX_EXPORT double axmath_log1p(double x) {
    return log1p(x);
}

AX_EXPORT double axmath_sin(double x) {
    return sin(x);
}

AX_EXPORT double axmath_cos(double x) {
    return cos(x);
}

AX_EXPORT double axmath_tan(double x) {
    return tan(x);
}

AX_EXPORT double axmath_asin(double x) {
    return asin(x);
}

AX_EXPORT double axmath_acos(double x) {
    return acos(x);
}

AX_EXPORT double axmath_atan(double x) {
    return atan(x);
}

AX_EXPORT double axmath_sinh(double x) {
    return sinh(x);
}

AX_EXPORT double axmath_cosh(double x) {
    return cosh(x);
}

AX_EXPORT double axmath_tanh(double x) {
    return tanh(x);
}

AX_EXPORT double axmath_asinh(double x) {
    return asinh(x);
}

AX_EXPORT double axmath_acosh(double x) {
    return acosh(x);
}

AX_EXPORT double axmath_atanh(double x) {
    return atanh(x);
}

AX_EXPORT double axmath_floor(double x) {
    return floor(x);
}

AX_EXPORT double axmath_ceil(double x) {
    return ceil(x);
}

AX_EXPORT double axmath_trunc(double x) {
    return trunc(x);
}

AX_EXPORT double axmath_fabs(double x) {
    return fabs(x);
}

AX_EXPORT double axmath_erf(double x) {
    return erf(x);
}

AX_EXPORT double axmath_erfc(double x) {
    return erfc(x);
}

AX_EXPORT double axmath_gamma(double x) {
    return tgamma(x);
}

AX_EXPORT double axmath_lgamma(double x) {
    return lgamma(x);
}

AX_EXPORT double axmath_cbrt(double x) {
    return cbrt(x);
}

AX_EXPORT double axmath_pow(double x, double y) {
    return pow(x, y);
}

AX_EXPORT double axmath_atan2(double x, double y) {
    return atan2(x, y);
}

AX_EXPORT double axmath_hypot(double x, double y) {
    return hypot(x, y);
}

AX_EXPORT double axmath_fmod(double x, double y) {
    return fmod(x, y);
}

AX_EXPORT double axmath_copysign(double x, double y) {
    return copysign(x, y);
}

AX_EXPORT double axmath_remainder(double x, double y) {
    return remainder(x, y);
}

AX_EXPORT bool axmath_isfinite(double x) {
    return isfinite(x) != 0;
}

AX_EXPORT int64_t axdatetime_time(void) {
    return (int64_t)time(NULL);
}

/* Axiom imports use the stable signature-mangled C symbol. */
AX_EXPORT double _Faxmath_sqrtff(double x) {
    return axmath_sqrt(x);
}

AX_EXPORT double _Faxmath_expff(double x) {
    return axmath_exp(x);
}

AX_EXPORT double _Faxmath_expm1ff(double x) {
    return axmath_expm1(x);
}

AX_EXPORT double _Faxmath_logff(double x) {
    return axmath_log(x);
}

AX_EXPORT double _Faxmath_log10ff(double x) {
    return axmath_log10(x);
}

AX_EXPORT double _Faxmath_log2ff(double x) {
    return axmath_log2(x);
}

AX_EXPORT double _Faxmath_log1pff(double x) {
    return axmath_log1p(x);
}

AX_EXPORT double _Faxmath_sinff(double x) {
    return axmath_sin(x);
}

AX_EXPORT double _Faxmath_cosff(double x) {
    return axmath_cos(x);
}

AX_EXPORT double _Faxmath_tanff(double x) {
    return axmath_tan(x);
}

AX_EXPORT double _Faxmath_asinff(double x) {
    return axmath_asin(x);
}

AX_EXPORT double _Faxmath_acosff(double x) {
    return axmath_acos(x);
}

AX_EXPORT double _Faxmath_atanff(double x) {
    return axmath_atan(x);
}

AX_EXPORT double _Faxmath_sinhff(double x) {
    return axmath_sinh(x);
}

AX_EXPORT double _Faxmath_coshff(double x) {
    return axmath_cosh(x);
}

AX_EXPORT double _Faxmath_tanhff(double x) {
    return axmath_tanh(x);
}

AX_EXPORT double _Faxmath_asinhff(double x) {
    return axmath_asinh(x);
}

AX_EXPORT double _Faxmath_acoshff(double x) {
    return axmath_acosh(x);
}

AX_EXPORT double _Faxmath_atanhff(double x) {
    return axmath_atanh(x);
}

AX_EXPORT double _Faxmath_floorff(double x) {
    return axmath_floor(x);
}

AX_EXPORT double _Faxmath_ceilff(double x) {
    return axmath_ceil(x);
}

AX_EXPORT double _Faxmath_truncff(double x) {
    return axmath_trunc(x);
}

AX_EXPORT double _Faxmath_fabsff(double x) {
    return axmath_fabs(x);
}

AX_EXPORT double _Faxmath_erfff(double x) {
    return axmath_erf(x);
}

AX_EXPORT double _Faxmath_erfcff(double x) {
    return axmath_erfc(x);
}

AX_EXPORT double _Faxmath_gammaff(double x) {
    return axmath_gamma(x);
}

AX_EXPORT double _Faxmath_lgammaff(double x) {
    return axmath_lgamma(x);
}

AX_EXPORT double _Faxmath_cbrtff(double x) {
    return axmath_cbrt(x);
}

AX_EXPORT double _Faxmath_powfff(double x, double y) {
    return axmath_pow(x, y);
}

AX_EXPORT double _Faxmath_atan2fff(double x, double y) {
    return axmath_atan2(x, y);
}

AX_EXPORT double _Faxmath_hypotfff(double x, double y) {
    return axmath_hypot(x, y);
}

AX_EXPORT double _Faxmath_fmodfff(double x, double y) {
    return axmath_fmod(x, y);
}

AX_EXPORT double _Faxmath_copysignfff(double x, double y) {
    return axmath_copysign(x, y);
}

AX_EXPORT double _Faxmath_remainderfff(double x, double y) {
    return axmath_remainder(x, y);
}

AX_EXPORT bool _Faxmath_isfinitefb(double x) {
    return axmath_isfinite(x);
}

AX_EXPORT int64_t _Faxdatetime_timei(void) {
    return axdatetime_time();
}
