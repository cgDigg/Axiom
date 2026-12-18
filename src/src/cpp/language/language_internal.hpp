/*
 * Module: Declares the shared private contracts of the language front end and
 * compile-time evaluator.
 */

#pragma once
#include "axiom/language.hpp"
#include "axiom/library_paths.hpp"
#include "axiom/lto.hpp"
#include "axiom/assembler.hpp"
#include "axiom/dynamic_import.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <functional>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <regex>
#include <sstream>
#include <type_traits>
#include <unordered_set>
#include "axiom/os_command.hpp"
#include "axiom/os_radom.hpp"
#include "axiom/os_sleep.hpp"
#include "axiom/crc32.hpp"
#include "axiom/runtime_primitives.hpp"
#include "axiom/binary_bytes.hpp"
#include "axiom/bitwise.hpp"
#include "axiom/shifts.hpp"
#include "axiom/symbol_fields.hpp"

namespace axiom::language_detail {

inline constexpr std::int64_t axiom_int_min = -4294967296LL;
inline constexpr std::int64_t axiom_int_max = 4294967296LL;
inline constexpr std::size_t axiom_str_max = std::numeric_limits<std::uint32_t>::max();
inline constexpr std::size_t axiom_call_depth_max = 32;
inline constexpr std::uint32_t native_flag = 0x80000000u;
inline constexpr std::uint32_t external_flag = 0x40000000u;
inline constexpr std::uint32_t c_external_flag = 0x20000000u;

struct GenericBindings {
    std::vector<std::optional<Type>> parameters;
    std::optional<Type> primary;
};


/*
 * Fold only operations with known scalar operands, preserving error behavior
 * for invalid constant expressions.
 */
std::optional<bytecode::Constant> fold_binary(const std::string &op, const bytecode::Constant &left,
                                              const bytecode::Constant &right,
                                              bool byte_operand = false);

bool contains_generic(const Type &type);
std::optional<std::string_view> binary_operator_spelling(std::string_view name);
bool is_binary_operator_name(std::string_view name);
bool is_unary_operator_name(std::string_view name);
bool is_unary_expression(std::string_view op);
std::string unary_spelling(const std::string &op);
bool is_null_operator_name(std::string_view name);
bool is_single_utf8_character(std::string_view value);
bool unsigned_literal(const Type &target, Expr &source);
void check_signed_literal(const LiteralExpr &literal);
double number(const Value &v);
bytecode::OpCode unsigned_opcode(std::string_view operation);
Value evaluate_unsigned(bytecode::OpCode operation, bool floating, const Value &left,
                        const Value &right);
std::int64_t checked_axiom_int(long double value);
bool is_shift(std::string_view op);
std::uint8_t shift_kind(const Type &type);
bytecode::Constant shift_scalar(const bytecode::Constant &value, std::int64_t count, bool left,
                                std::uint8_t kind);
Value shift_value(const Value &value, const Value &count, bool left, std::uint8_t kind);
std::string lower_namespace_name(std::string name);
const std::vector<std::string> &native_names();
std::uint32_t native_id(const std::string &name);
Type named_type(std::string_view name);
void install_std(ModuleAst &module);
void install_cpp(ModuleAst &module);
void install_os(ModuleAst &module);
std::string interpolation_text(const Value &value);
void install_core(ModuleAst &module);
/*
 * Recursively replace the specified template parameter, including inside
 * compound types.
 */
Type substitute_generic(const Type &type, const Type &concrete, std::string_view parameter = {});
/*
 * Check the allowed type set before a candidate can participate in generic
 * overload resolution.
 */
bool generic_accepts(const Type &generic, const Type &concrete);
/*
 * Unify a pattern with a concrete argument without allowing an existing
 * binding to change incompatibly.
 */
bool bind_generic(const Type &pattern, const Type &actual, std::optional<Type> &binding);
/*
 * Deep-copy syntax ownership and apply substitutions so separate instances can
 * be checked independently.
 */
ExprPtr clone_expression(const Expr *source, const Type *concrete = nullptr,
                         std::string_view generic_name = {});
std::vector<StmtPtr> clone_statements(const std::vector<StmtPtr> &source, const Type *concrete = nullptr,
                                      std::string_view generic_name = {});
bool contains_model_parameter(const Type &type, std::string_view name);
GenericBindings uniform_bindings(const FunctionAst &source, const Type &concrete);
Type specialized_parameter(const FunctionAst &source, std::size_t index,
                           const GenericBindings &bindings);
/*
 * Construct a concrete function instance using its resolved type bindings and
 * a separately owned body.
 */
FunctionAst specialize_function(const FunctionAst &source, const GenericBindings &bindings,
                                std::string_view class_parameter = {});
Type symbol_type(std::string text);
/*
 * Validate copies against their base declarations before rebinding references
 * and installing bodies.
 */
void apply_declaration_moves(ModuleAst &module);
const Annotation *data_annotation(const std::vector<Annotation> &attributes, std::string_view name);
}
