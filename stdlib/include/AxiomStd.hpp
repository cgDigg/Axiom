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
#pragma pop_macro("AXIOM_C_EXPORT")
