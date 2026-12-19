#pragma once
#include "object.hpp"
#pragma push_macro("AXIOM_C_EXPORT")
#undef AXIOM_C_EXPORT
#if defined(_WIN32) && !defined(AXIOM_STDLIB_BUILD)
#define AXIOM_C_EXPORT extern "C" __declspec(dllimport)
#elif defined(_WIN32)
#define AXIOM_C_EXPORT extern "C" __declspec(dllexport)
#else
#define AXIOM_C_EXPORT extern "C" __attribute__((visibility("default")))
#endif

AXIOM_C_EXPORT Axiom::Int message_box(Axiom::Str title, Axiom::Str text, Axiom::Int kind);
AXIOM_C_EXPORT Axiom::Str system_error();
AXIOM_C_EXPORT Axiom::Bool path_exists(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool path_is_file(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool path_is_dir(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str path_filename(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str path_parent(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str path_join(Axiom::Str left, Axiom::Str right);
AXIOM_C_EXPORT Axiom::Str path_extension(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str path_stem(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str path_absolute(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool path_is_absolute(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str _Fpath_extensionss(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str _Fpath_stemss(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str _Fpath_absolutess(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool _Fpath_is_absolutesb(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool _Fpath_existssb(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool _Fpath_is_filesb(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool _Fpath_is_dirsb(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str _Fpath_filenamess(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str _Fpath_parentss(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str _Fpath_joinsss(Axiom::Str left, Axiom::Str right);
AXIOM_C_EXPORT Axiom::Str config_get(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                     Axiom::Str fallback);
AXIOM_C_EXPORT Axiom::Int config_int(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                     Axiom::Int fallback);
AXIOM_C_EXPORT Axiom::Bool config_bool(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                       Axiom::Bool fallback);
AXIOM_C_EXPORT Axiom::Bool config_set(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                      Axiom::Str value);
AXIOM_C_EXPORT Axiom::Bool config_set_int(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                          Axiom::Int value);
AXIOM_C_EXPORT Axiom::Bool config_set_bool(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                           Axiom::Bool value);
AXIOM_C_EXPORT Axiom::Bool config_has(Axiom::Str path, Axiom::Str section, Axiom::Str key);
AXIOM_C_EXPORT Axiom::Bool config_erase(Axiom::Str path, Axiom::Str section, Axiom::Str key);

AXIOM_C_EXPORT Axiom::Int _Fmessage_boxssii(Axiom::Str title, Axiom::Str text, Axiom::Int kind);
AXIOM_C_EXPORT Axiom::Str _Fsystem_errors();
AXIOM_C_EXPORT Axiom::Str _Fconfig_getsssss(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                            Axiom::Str fallback);
AXIOM_C_EXPORT Axiom::Int _Fconfig_intsssii(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                            Axiom::Int fallback);
AXIOM_C_EXPORT Axiom::Bool _Fconfig_boolsssbb(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                              Axiom::Bool fallback);
AXIOM_C_EXPORT Axiom::Bool _Fconfig_setssssb(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                                             Axiom::Str value);
AXIOM_C_EXPORT Axiom::Bool _Fconfig_set_intsssib(Axiom::Str path, Axiom::Str section,
                                                 Axiom::Str key, Axiom::Int value);
AXIOM_C_EXPORT Axiom::Bool _Fconfig_set_boolsssbb(Axiom::Str path, Axiom::Str section,
                                                  Axiom::Str key, Axiom::Bool value);
AXIOM_C_EXPORT Axiom::Bool _Fconfig_hassssb(Axiom::Str path, Axiom::Str section, Axiom::Str key);
AXIOM_C_EXPORT Axiom::Bool _Fconfig_erasesssb(Axiom::Str path, Axiom::Str section, Axiom::Str key);
AXIOM_C_EXPORT Axiom::Float axmath_sqrt(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_exp(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_expm1(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_log(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_log10(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_log2(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_log1p(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_sin(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_cos(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_tan(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_asin(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_acos(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_atan(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_sinh(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_cosh(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_tanh(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_asinh(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_acosh(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_atanh(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_floor(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_ceil(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_trunc(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_fabs(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_erf(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_erfc(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_gamma(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_lgamma(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_cbrt(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Float axmath_pow(Axiom::Float x, Axiom::Float y);
AXIOM_C_EXPORT Axiom::Float axmath_atan2(Axiom::Float x, Axiom::Float y);
AXIOM_C_EXPORT Axiom::Float axmath_hypot(Axiom::Float x, Axiom::Float y);
AXIOM_C_EXPORT Axiom::Float axmath_fmod(Axiom::Float x, Axiom::Float y);
AXIOM_C_EXPORT Axiom::Float axmath_copysign(Axiom::Float x, Axiom::Float y);
AXIOM_C_EXPORT Axiom::Float axmath_remainder(Axiom::Float x, Axiom::Float y);
AXIOM_C_EXPORT Axiom::Bool axmath_isfinite(Axiom::Float x);
AXIOM_C_EXPORT Axiom::Int axdatetime_time();
AXIOM_C_EXPORT Axiom::Bool axre_valid(Axiom::Str pattern);
AXIOM_C_EXPORT Axiom::Int axre_bound(Axiom::Str pattern, Axiom::Str text, Axiom::Int offset, Axiom::Bool end);
AXIOM_C_EXPORT Axiom::Bool axre_fullmatch(Axiom::Str pattern, Axiom::Str text);
AXIOM_C_EXPORT Axiom::Str axre_sub(Axiom::Str pattern, Axiom::Str replacement, Axiom::Str text);
AXIOM_C_EXPORT Axiom::Str axjson_root(Axiom::Str text);
AXIOM_C_EXPORT Axiom::Int axjson_length(Axiom::Str text);
AXIOM_C_EXPORT Axiom::Bool axjson_valid(Axiom::Str text);
AXIOM_C_EXPORT Axiom::Int axjson_kind(Axiom::Str text);
AXIOM_C_EXPORT Axiom::Int axjson_size(Axiom::Str text);
AXIOM_C_EXPORT Axiom::Str axjson_get(Axiom::Str text, Axiom::Str key);
AXIOM_C_EXPORT Axiom::Str axjson_at(Axiom::Str text, Axiom::Int index);
AXIOM_C_EXPORT Axiom::Str axjson_decode(Axiom::Str text);
AXIOM_C_EXPORT Axiom::Str axjson_quote(Axiom::Str text);
AXIOM_C_EXPORT Axiom::Bool axos_mkdir(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool axos_makedirs(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool axos_remove(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool axos_rename(Axiom::Str source, Axiom::Str destination);
AXIOM_C_EXPORT Axiom::Str axos_listdir(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str axos_getenv(Axiom::Str name, Axiom::Str fallback);
AXIOM_C_EXPORT Axiom::Bool _Faxos_mkdirsb(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool _Faxos_makedirssb(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool _Faxos_removesb(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Bool _Faxos_renamessb(Axiom::Str source, Axiom::Str destination);
AXIOM_C_EXPORT Axiom::Str _Faxos_listdirss(Axiom::Str path);
AXIOM_C_EXPORT Axiom::Str _Faxos_getenvsss(Axiom::Str name, Axiom::Str fallback);
#pragma pop_macro("AXIOM_C_EXPORT")
