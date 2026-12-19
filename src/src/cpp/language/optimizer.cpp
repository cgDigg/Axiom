/*
 * Module: Rewrites checked syntax trees using constant propagation, control-
 * flow simplification and unused-code elimination.
 */

#include "language_internal.hpp"
#include "compile_time.hpp"

namespace axiom {
using namespace language_detail;

namespace language_detail {
/*
 * Fold only operations with known scalar operands, preserving error behavior
 * for invalid constant expressions.
 */
std::optional<bytecode::Constant> fold_binary(const std::string &op, const bytecode::Constant &left,
                                              const bytecode::Constant &right, bool byte_operand) {
    if (op == "u+" || op == "u-") {
        if (const auto *integer = std::get_if<std::int64_t>(&left)) {
            if (op == "u-" && *integer == INT64_MIN)
                return std::nullopt;
            return op == "u-" ? -*integer : *integer;
        }
        if (const auto *floating = std::get_if<double>(&left))
            return op == "u-" ? -*floating : *floating;
        return std::nullopt;
    }
    if (is_shift(op)) {
        const auto *count = std::get_if<std::int64_t>(&right);
        if (!count || *count < 0)
            return std::nullopt;
        const auto kind = byte_operand                           ? bytecode::ShiftKind::byte
                          : std::holds_alternative<double>(left) ? bytecode::ShiftKind::floating
                          : std::holds_alternative<bool>(left)   ? bytecode::ShiftKind::boolean
                          : std::holds_alternative<std::string>(left)
                              ? bytecode::ShiftKind::string
                              : bytecode::ShiftKind::integer;
        try {
            return shift_scalar(left, *count, op == "<<", static_cast<std::uint8_t>(kind));
        } catch (const SourceError &) {
            return std::nullopt;
        }
    }
    if (op == "!") {
        const auto *input = std::get_if<std::int64_t>(&left);
        if (!input)
            return std::nullopt;
        if (byte_operand && (*input < 0 || *input > 255))
            return std::nullopt;
        const auto result = detail::bitnot_value(*input, byte_operand);
        if (result < axiom_int_min || result > axiom_int_max)
            return std::nullopt;
        return result;
    }
    if (detail::is_bitwise(op)) {
        const auto *l = std::get_if<std::int64_t>(&left);
        const auto *r = std::get_if<std::int64_t>(&right);
        if (!l || !r)
            return std::nullopt;
        const auto result = detail::bitwise_value(op, *l, *r);
        if (result < axiom_int_min || result > axiom_int_max)
            return std::nullopt;
        return result;
    }
    if (op == "not") {
        if (auto *boolean = std::get_if<bool>(&left))
            return !*boolean;
        return std::nullopt;
    }
    const auto integer = [](const bytecode::Constant &value) {
        return std::get_if<std::int64_t>(&value);
    };
    const auto number = [](const bytecode::Constant &value) -> std::optional<double> {
        if (auto *v = std::get_if<double>(&value))
            return *v;
        if (auto *v = std::get_if<std::int64_t>(&value))
            return static_cast<double>(*v);
        return std::nullopt;
    };
    const auto checked_integer = [&](auto operation) -> std::optional<bytecode::Constant> {
        auto *l = integer(left), *r = integer(right);
        if (!l || !r)
            return std::nullopt;
        std::int64_t result{};
        if (operation(*l, *r, result))
            return bytecode::Constant{result};
        return std::nullopt;
    };
    if (op == "+") {
        if (auto *l = std::get_if<std::string>(&left)) {
            if (auto *r = std::get_if<std::string>(&right))
                return *l + *r;
        }
        if (auto value = checked_integer([](auto l, auto r, auto &out) {
                if ((r > 0 && l > std::numeric_limits<std::int64_t>::max() - r) ||
                    (r < 0 && l < std::numeric_limits<std::int64_t>::min() - r))
                    return false;
                out = l + r;
                return true;
            }))
            return value;
    } else if (op == "-") {
        if (auto value = checked_integer([](auto l, auto r, auto &out) {
                if ((r < 0 && l > std::numeric_limits<std::int64_t>::max() + r) ||
                    (r > 0 && l < std::numeric_limits<std::int64_t>::min() + r))
                    return false;
                out = l - r;
                return true;
            }))
            return value;
    } else if (op == "*") {
        if (auto value = checked_integer([](auto l, auto r, auto &out) {
                if (l == 0 || r == 0) {
                    out = 0;
                    return true;
                }
                if ((l == -1 && r == std::numeric_limits<std::int64_t>::min()) ||
                    (r == -1 && l == std::numeric_limits<std::int64_t>::min()))
                    return false;
                if (l > 0 ? (r > 0 ? l > std::numeric_limits<std::int64_t>::max() / r
                                   : r < std::numeric_limits<std::int64_t>::min() / l)
                          : (r > 0 ? l < std::numeric_limits<std::int64_t>::min() / r
                                   : l != 0 && r < std::numeric_limits<std::int64_t>::max() / l))
                    return false;
                out = l * r;
                return true;
            }))
            return value;
    } else if (op == "%") {
        if (auto *l = integer(left)) {
            if (auto *r = integer(right);
                r && *r != 0 && !(*l == std::numeric_limits<std::int64_t>::min() && *r == -1))
                return *l % *r;
        }
    } else if (op == "/") {
        auto l = number(left), r = number(right);
        if (l && r && *r != 0.0)
            return *l / *r;
    }
    auto compare = [&](auto predicate) -> std::optional<bytecode::Constant> {
        if (auto l = integer(left), r = integer(right); l && r)
            return bytecode::Constant{predicate(*l, *r)};
        if (const auto *l = std::get_if<std::uint64_t>(&left))
            if (const auto *r = std::get_if<std::uint64_t>(&right))
                return bytecode::Constant{predicate(*l, *r)};
        if (auto l = number(left), r = number(right); l && r)
            return bytecode::Constant{predicate(*l, *r)};
        if (auto *l = std::get_if<std::string>(&left)) {
            if (auto *r = std::get_if<std::string>(&right))
                return bytecode::Constant{predicate(*l, *r)};
        }
        if (auto *l = std::get_if<bool>(&left)) {
            if (auto *r = std::get_if<bool>(&right))
                return bytecode::Constant{predicate(*l, *r)};
        }
        return std::nullopt;
    };
    if (op == "==")
        return compare(std::equal_to<>{});
    if (op == "!=")
        return compare(std::not_equal_to<>{});
    if (op == "<")
        return compare(std::less<>{});
    if (op == ">")
        return compare(std::greater<>{});
    if (op == "<=" || op == "=<")
        return compare(std::less_equal<>{});
    if (op == ">=" || op == "=>")
        return compare(std::greater_equal<>{});
    if (op == "and") {
        if (auto *l = std::get_if<bool>(&left))
            if (auto *r = std::get_if<bool>(&right))
                return *l && *r;
    }
    if (op == "or") {
        if (auto *l = std::get_if<bool>(&left))
            if (auto *r = std::get_if<bool>(&right))
                return *l || *r;
    }
    if ((std::holds_alternative<double>(left) || std::holds_alternative<double>(right)) &&
        (op == "+" || op == "-" || op == "*")) {
        auto l = number(left), r = number(right);
        if (l && r) {
            if (op == "+")
                return *l + *r;
            if (op == "-")
                return *l - *r;
            return *l * *r;
        }
    }
    return std::nullopt;
}


} // namespace language_detail

namespace {
using ConstantEnvironment = std::unordered_map<std::string, bytecode::Constant>;

/*
 * Propagate constants into expressions while retaining operations whose
 * effects cannot be folded safely.
 */
void optimize_expression(ExprPtr &expression, ConstantEnvironment &constants) {
    if (!expression)
        return;
    if (auto *read = dynamic_cast<NullableReadExpr *>(expression.get())) {
        optimize_expression(read->value, constants);
        return;
    }
    if (dynamic_cast<NullExpr *>(expression.get()))
        return;
    if (auto *update = dynamic_cast<UpdateExpr *>(expression.get())) {
        // Never replace an lvalue by a constant or fold away its side effects.
        optimize_expression(update->calculation->right, constants);
        if (auto *name = dynamic_cast<NameExpr *>(update->target.get())) {
            constants.erase(name->name);
        }
        return;
    }
    if (auto *name = dynamic_cast<NameExpr *>(expression.get())) {
        if (name->global)
            return;
        auto found = constants.find(name->name);
        if (found != constants.end()) {
            auto replacement = std::make_unique<LiteralExpr>();
            replacement->value = found->second;
            replacement->inferred = expression->inferred;
            expression = std::move(replacement);
        }
        return;
    }
    if (auto *binary = dynamic_cast<BinaryExpr *>(expression.get())) {
        optimize_expression(binary->left, constants);
        optimize_expression(binary->right, constants);
        if (binary->overloaded || binary->none_test || binary->nullable_equality ||
            binary->inferred.is_unsigned_numeric())
            return;
        if ((binary->op == "==" || binary->op == "!=") &&
            binary->left->inferred != binary->right->inferred) {
            auto replacement = std::make_unique<LiteralExpr>();
            replacement->value = binary->op == "!=";
            replacement->inferred = Type::boolean;
            replacement->line = expression->line;
            replacement->column = expression->column;
            expression = std::move(replacement);
            return;
        }
        auto *left = dynamic_cast<LiteralExpr *>(binary->left.get());
        auto *right = dynamic_cast<LiteralExpr *>(binary->right.get());
        if (left && right)
            if (auto folded = fold_binary(binary->op, left->value, right->value,
                                          binary->left->inferred == Type::byte)) {
                auto replacement = std::make_unique<LiteralExpr>();
                replacement->value = std::move(*folded);
                replacement->inferred = expression->inferred;
                expression = std::move(replacement);
            }
        return;
    }
    auto optimize_many = [&](std::vector<ExprPtr> &values) {
        for (auto &value : values)
            optimize_expression(value, constants);
    };
    if (auto *cast_32 = dynamic_cast<CallExpr *>(expression.get())) {
        optimize_many(cast_32->arguments);
        if (cast_32->name == "$interpolate")
            if (const auto *literal = dynamic_cast<LiteralExpr *>(cast_32->arguments.at(0).get())) {
                auto replacement = std::make_unique<LiteralExpr>();
                const auto value = std::visit(
                    [](const auto &item) -> Value {
                        return item;
                    },
                    literal->value);
                replacement->value = interpolation_text(value);
                replacement->inferred = Type::string;
                replacement->line = expression->line;
                replacement->column = expression->column;
                expression = std::move(replacement);
            }
    } else if (auto *cast_33 = dynamic_cast<MethodCallExpr *>(expression.get())) {
        optimize_expression(cast_33->receiver, constants);
        optimize_many(cast_33->arguments);
    } else if (auto *cast_34 = dynamic_cast<HandleExpr *>(expression.get()))
        optimize_expression(cast_34->value, constants);
    else if (auto *cast_35 = dynamic_cast<DerefExpr *>(expression.get()))
        optimize_expression(cast_35->value, constants);
    else if (auto *cast_36 = dynamic_cast<InitListExpr *>(expression.get()))
        optimize_many(cast_36->arguments);
    else if (auto *cast_37 = dynamic_cast<ArrayLiteralExpr *>(expression.get()))
        optimize_many(cast_37->values);
    else if (auto *slice = dynamic_cast<SliceExpr *>(expression.get())) {
        optimize_expression(slice->value, constants);
        optimize_expression(slice->lower, constants);
        optimize_expression(slice->upper, constants);
    } else if (auto *cast_38 = dynamic_cast<IndexExpr *>(expression.get())) {
        optimize_expression(cast_38->value, constants);
        optimize_expression(cast_38->index, constants);
    } else if (auto *cast_39 = dynamic_cast<SizeExpr *>(expression.get()))
        optimize_expression(cast_39->value, constants);
    else if (auto *cast_40 = dynamic_cast<MemberExpr *>(expression.get());
             cast_40 && !cast_40->caught_message)
        optimize_expression(cast_40->value, constants);
}

void optimize_target(ExprPtr &target, ConstantEnvironment &constants) {
    if (auto *member = dynamic_cast<MemberExpr *>(target.get()))
        optimize_expression(member->value, constants);
    else if (auto *index = dynamic_cast<IndexExpr *>(target.get())) {
        optimize_expression(index->value, constants);
        optimize_expression(index->index, constants);
    }
}

/*
 * Track known constants across assignments and invalidate information when
 * control flow may change a value.
 */
void optimize_statements(std::vector<StmtPtr> &body, ConstantEnvironment &constants) {
    for (auto &statement : body) {
        if (auto *cast_41 = dynamic_cast<VariableStmt *>(statement.get())) {
            optimize_expression(cast_41->initializer, constants);
            if (cast_41->constant && !cast_41->type.is_nullable())
                if (auto *literal = dynamic_cast<LiteralExpr *>(cast_41->initializer.get()))
                    constants[cast_41->name] = literal->value;
        } else if (auto *cast_42 = dynamic_cast<FreeStmt *>(statement.get()))
            constants.erase(cast_42->name);
        else if (auto *cast_43 = dynamic_cast<AssignStmt *>(statement.get())) {
            optimize_target(cast_43->target, constants);
            optimize_expression(cast_43->value, constants);
            if (auto *name = dynamic_cast<NameExpr *>(cast_43->target.get()))
                constants.erase(name->name);
        } else if (auto *cast_44 = dynamic_cast<ReturnStmt *>(statement.get()))
            optimize_expression(cast_44->value, constants);
        else if (auto *cast_45 = dynamic_cast<ExprStmt *>(statement.get()))
            optimize_expression(cast_45->value, constants);
        else if (auto *thrown = dynamic_cast<ThrowStmt *>(statement.get())) {
            optimize_expression(thrown->value, constants);
        } else if (auto *attempt = dynamic_cast<TryStmt *>(statement.get())) {
            auto inner = constants;
            optimize_statements(attempt->body, inner);
            for (auto &clause : attempt->catches) {
                inner = constants;
                optimize_statements(clause.body, inner);
            }
            constants.clear();
        } else if (auto *cast_46 = dynamic_cast<CompIfStmt *>(statement.get())) {
            if (!cast_46->resolved)
                throw SourceError("unresolved compif reached optimizer");
            optimize_statements(cast_46->selected ? cast_46->then_body : cast_46->else_body,
                                constants);
        } else if (auto *cast_47 = dynamic_cast<IfStmt *>(statement.get())) {
            optimize_expression(cast_47->condition, constants);
            auto then_constants = constants, else_constants = constants;
            optimize_statements(cast_47->then_body, then_constants);
            optimize_statements(cast_47->else_body, else_constants);
        } else if (auto *cast_48 = dynamic_cast<WhileStmt *>(statement.get())) {
            optimize_expression(cast_48->condition, constants);
            auto inner = constants;
            optimize_statements(cast_48->body, inner);
        } else if (auto *cast_49 = dynamic_cast<LoopStmt *>(statement.get())) {
            auto inner = constants;
            optimize_statements(cast_49->body, inner);
        } else if (auto *cast_50 = dynamic_cast<SwitchStmt *>(statement.get())) {
            optimize_expression(cast_50->value, constants);
            for (auto &item : cast_50->cases) {
                auto inner = constants;
                optimize_expression(item.value, inner);
                optimize_statements(item.body, inner);
            }
            auto inner = constants;
            optimize_statements(cast_50->default_body, inner);
        }
    }
}

/*
 * Determine whether discarding an expression can remove observable behavior.
 */
bool expression_is_pure(const Expr &expression) {
    if (dynamic_cast<const LiteralExpr *>(&expression) ||
        dynamic_cast<const NameExpr *>(&expression))
        return true;
    if (dynamic_cast<const NullExpr *>(&expression))
        return false;
    if (auto *cast_51 = dynamic_cast<const BinaryExpr *>(&expression)) {
        // An unused checked unsigned result can still raise an exception.
        return !cast_51->inferred.is_unsigned_numeric() && !cast_51->overloaded &&
               expression_is_pure(*cast_51->left) && expression_is_pure(*cast_51->right);
    }
    if (auto *cast_52 = dynamic_cast<const HandleExpr *>(&expression))
        return expression_is_pure(*cast_52->value);
    if (auto *cast_53 = dynamic_cast<const DerefExpr *>(&expression))
        return expression_is_pure(*cast_53->value);
    if (auto *cast_54 = dynamic_cast<const ArrayLiteralExpr *>(&expression))
        return std::all_of(cast_54->values.begin(), cast_54->values.end(), [](const auto &value) {
            return expression_is_pure(*value);
        });
    return false;
}

bool body_terminates(const std::vector<StmtPtr> &body) {
    if (body.empty())
        return false;
    const auto &statement = *body.back();
    if (dynamic_cast<const ReturnStmt *>(&statement) ||
        dynamic_cast<const BreakStmt *>(&statement) ||
        dynamic_cast<const ContinueStmt *>(&statement))
        return true;
    if (auto *branch = dynamic_cast<const IfStmt *>(&statement))
        return !branch->else_body.empty() && body_terminates(branch->then_body) &&
               body_terminates(branch->else_body);
    return false;
}

/*
 * Simplify branches with known conditions and remove unreachable statements
 * without changing surviving control flow.
 */
void simplify_control_flow(std::vector<StmtPtr> &body) {
    std::vector<StmtPtr> result;
    for (auto &statement : body) {
        if (dynamic_cast<PassStmt *>(statement.get()))
            continue;
        if (auto *compile_branch = dynamic_cast<CompIfStmt *>(statement.get())) {
            if (!compile_branch->resolved)
                throw SourceError("unresolved compif reached optimizer");
            auto &selected =
                compile_branch->selected ? compile_branch->then_body : compile_branch->else_body;
            simplify_control_flow(selected);
            for (auto &selected_statement : selected) {
                result.push_back(std::move(selected_statement));
                if (body_terminates(result))
                    break;
            }
            if (body_terminates(result))
                break;
            continue;
        }
        if (auto *branch = dynamic_cast<IfStmt *>(statement.get())) {
            simplify_control_flow(branch->then_body);
            simplify_control_flow(branch->else_body);
            if (branch->annotations.empty())
                if (auto *literal = dynamic_cast<LiteralExpr *>(branch->condition.get()))
                    if (auto *condition = std::get_if<bool>(&literal->value)) {
                        auto &selected = *condition ? branch->then_body : branch->else_body;
                        for (auto &selected_statement : selected) {
                            result.push_back(std::move(selected_statement));
                            if (body_terminates(result))
                                break;
                        }
                        if (body_terminates(result))
                            break;
                        continue;
                    }
        } else if (auto *while_loop = dynamic_cast<WhileStmt *>(statement.get())) {
            simplify_control_flow(while_loop->body);
            if (while_loop->annotations.empty())
                if (auto *literal = dynamic_cast<LiteralExpr *>(while_loop->condition.get()))
                    if (auto *condition = std::get_if<bool>(&literal->value);
                        condition && !*condition)
                        continue;
        } else if (auto *infinite_loop = dynamic_cast<LoopStmt *>(statement.get()))
            simplify_control_flow(infinite_loop->body);
        else if (auto *selection = dynamic_cast<SwitchStmt *>(statement.get())) {
            for (auto &item : selection->cases)
                simplify_control_flow(item.body);
            simplify_control_flow(selection->default_body);
        } else if (auto *attempt = dynamic_cast<TryStmt *>(statement.get())) {
            simplify_control_flow(attempt->body);
            for (auto &clause : attempt->catches) {
                simplify_control_flow(clause.body);
            }
        }
        result.push_back(std::move(statement));
        if (body_terminates(result))
            break;
    }
    body = std::move(result);
}

void collect_reads(const Expr *expression, std::unordered_set<std::string> &reads) {
    if (!expression)
        return;
    if (auto *read = dynamic_cast<const NullableReadExpr *>(expression)) {
        collect_reads(read->value.get(), reads);
        return;
    }
    if (auto *update = dynamic_cast<const UpdateExpr *>(expression)) {
        collect_reads(update->target.get(), reads);
        collect_reads(update->calculation->right.get(), reads);
        return;
    }
    if (dynamic_cast<const NullExpr *>(expression))
        return;
    if (auto *name = dynamic_cast<const NameExpr *>(expression)) {
        reads.insert(name->name);
        return;
    }
    if (auto *cast_55 = dynamic_cast<const BinaryExpr *>(expression)) {
        collect_reads(cast_55->left.get(), reads);
        collect_reads(cast_55->right.get(), reads);
    } else if (auto *cast_56 = dynamic_cast<const HandleExpr *>(expression))
        collect_reads(cast_56->value.get(), reads);
    else if (auto *cast_57 = dynamic_cast<const DerefExpr *>(expression))
        collect_reads(cast_57->value.get(), reads);
    else if (auto *cast_58 = dynamic_cast<const CallExpr *>(expression))
        for (const auto &argument : cast_58->arguments)
            collect_reads(argument.get(), reads);
    else if (auto *cast_59 = dynamic_cast<const MethodCallExpr *>(expression)) {
        collect_reads(cast_59->receiver.get(), reads);
        for (const auto &argument : cast_59->arguments)
            collect_reads(argument.get(), reads);
    } else if (auto *cast_60 = dynamic_cast<const InitListExpr *>(expression))
        for (const auto &argument : cast_60->arguments)
            collect_reads(argument.get(), reads);
    else if (auto *cast_61 = dynamic_cast<const ArrayLiteralExpr *>(expression))
        for (const auto &value : cast_61->values)
            collect_reads(value.get(), reads);
    else if (auto *slice = dynamic_cast<const SliceExpr *>(expression)) {
        collect_reads(slice->value.get(), reads);
        collect_reads(slice->lower.get(), reads);
        collect_reads(slice->upper.get(), reads);
    } else if (auto *cast_62 = dynamic_cast<const IndexExpr *>(expression)) {
        collect_reads(cast_62->value.get(), reads);
        collect_reads(cast_62->index.get(), reads);
    } else if (auto *cast_63 = dynamic_cast<const SizeExpr *>(expression))
        collect_reads(cast_63->value.get(), reads);
    else if (auto *cast_64 = dynamic_cast<const MemberExpr *>(expression))
        collect_reads(cast_64->value.get(), reads);
}

void collect_reads(const std::vector<StmtPtr> &body, std::unordered_set<std::string> &reads) {
    for (const auto &statement : body) {
        if (auto *assembly = dynamic_cast<const AsmStmt *>(statement.get()))
            reads.insert(assembly->referenced_locals.begin(), assembly->referenced_locals.end());
        else if (auto *cast_65 = dynamic_cast<const VariableStmt *>(statement.get()))
            collect_reads(cast_65->initializer.get(), reads);
        else if (auto *cast_66 = dynamic_cast<const FreeStmt *>(statement.get()))
            reads.insert(cast_66->name);
        else if (auto *cast_67 = dynamic_cast<const AssignStmt *>(statement.get())) {
            if (!dynamic_cast<const NameExpr *>(cast_67->target.get()))
                collect_reads(cast_67->target.get(), reads);
            collect_reads(cast_67->value.get(), reads);
        } else if (auto *cast_68 = dynamic_cast<const ReturnStmt *>(statement.get()))
            collect_reads(cast_68->value.get(), reads);
        else if (auto *cast_69 = dynamic_cast<const ExprStmt *>(statement.get()))
            collect_reads(cast_69->value.get(), reads);
        else if (auto *thrown = dynamic_cast<const ThrowStmt *>(statement.get())) {
            collect_reads(thrown->value.get(), reads);
        } else if (auto *attempt = dynamic_cast<const TryStmt *>(statement.get())) {
            collect_reads(attempt->body, reads);
            for (const auto &clause : attempt->catches) {
                collect_reads(clause.body, reads);
            }
        } else if (auto *cast_70 = dynamic_cast<const IfStmt *>(statement.get())) {
            collect_reads(cast_70->condition.get(), reads);
            collect_reads(cast_70->then_body, reads);
            collect_reads(cast_70->else_body, reads);
        } else if (auto *cast_71 = dynamic_cast<const WhileStmt *>(statement.get())) {
            collect_reads(cast_71->condition.get(), reads);
            collect_reads(cast_71->body, reads);
        } else if (auto *cast_72 = dynamic_cast<const LoopStmt *>(statement.get()))
            collect_reads(cast_72->body, reads);
        else if (auto *cast_73 = dynamic_cast<const SwitchStmt *>(statement.get())) {
            collect_reads(cast_73->value.get(), reads);
            for (const auto &item : cast_73->cases) {
                collect_reads(item.value.get(), reads);
                collect_reads(item.body, reads);
            }
            collect_reads(cast_73->default_body, reads);
        }
    }
}

/*
 * Remove unread declarations only when their initializer can also be discarded
 * safely.
 */
void eliminate_unused_variables(std::vector<StmtPtr> &body,
                                const std::unordered_set<std::string> &reads) {
    std::vector<StmtPtr> result;
    for (auto &statement : body) {
        if (auto *cast_74 = dynamic_cast<IfStmt *>(statement.get())) {
            eliminate_unused_variables(cast_74->then_body, reads);
            eliminate_unused_variables(cast_74->else_body, reads);
        } else if (auto *cast_75 = dynamic_cast<WhileStmt *>(statement.get()))
            eliminate_unused_variables(cast_75->body, reads);
        else if (auto *cast_76 = dynamic_cast<LoopStmt *>(statement.get()))
            eliminate_unused_variables(cast_76->body, reads);
        else if (auto *cast_77 = dynamic_cast<SwitchStmt *>(statement.get())) {
            for (auto &item : cast_77->cases)
                eliminate_unused_variables(item.body, reads);
            eliminate_unused_variables(cast_77->default_body, reads);
        } else if (auto *attempt = dynamic_cast<TryStmt *>(statement.get())) {
            eliminate_unused_variables(attempt->body, reads);
            for (auto &clause : attempt->catches) {
                eliminate_unused_variables(clause.body, reads);
            }
        }
        if (auto *variable = dynamic_cast<VariableStmt *>(statement.get());
            variable && !reads.contains(variable->name)) {
            if (variable->initializer && !expression_is_pure(*variable->initializer)) {
                auto effect = std::make_unique<ExprStmt>();
                effect->value = std::move(variable->initializer);
                result.push_back(std::move(effect));
            }
            continue;
        }
        if (auto *assignment = dynamic_cast<AssignStmt *>(statement.get()))
            if (auto *name = dynamic_cast<NameExpr *>(assignment->target.get());
                name && !reads.contains(name->name)) {
                if (!expression_is_pure(*assignment->value)) {
                    auto effect = std::make_unique<ExprStmt>();
                    effect->value = std::move(assignment->value);
                    result.push_back(std::move(effect));
                }
                continue;
            }
        result.push_back(std::move(statement));
    }
    body = std::move(result);
}

/*
 * Apply reachability and unused-value cleanup to the function body.
 */
void eliminate_dead_code(std::vector<StmtPtr> &body) {
    simplify_control_flow(body);
    const auto statement_count = [](const std::vector<StmtPtr> &root) {
        std::size_t count{};
        std::function<void(const std::vector<StmtPtr> &)> visit = [&](const auto &items) {
            count += items.size();
            for (const auto &item : items) {
                if (auto *cast_78 = dynamic_cast<const IfStmt *>(item.get())) {
                    visit(cast_78->then_body);
                    visit(cast_78->else_body);
                } else if (auto *cast_79 = dynamic_cast<const WhileStmt *>(item.get()))
                    visit(cast_79->body);
                else if (auto *cast_80 = dynamic_cast<const LoopStmt *>(item.get()))
                    visit(cast_80->body);
                else if (auto *cast_81 = dynamic_cast<const SwitchStmt *>(item.get())) {
                    for (const auto &entry : cast_81->cases)
                        visit(entry.body);
                    visit(cast_81->default_body);
                }
            }
        };
        visit(root);
        return count;
    };
    for (;;) {
        const auto before = statement_count(body);
        std::unordered_set<std::string> reads;
        collect_reads(body, reads);
        eliminate_unused_variables(body, reads);
        if (statement_count(body) == before)
            break;
    }
}
} // namespace

/*
 * Run source-level simplification on function implementations after semantic
 * analysis.
 */
void Optimizer::optimize(ModuleAst &module) {
    CompileTimeEngine(module).lower();
    ConstantEnvironment empty;
    for (auto &global : module.globals)
        optimize_expression(global.initializer, empty);
    for (auto &space : module.spaces) {
        for (auto &member : space.members)
            optimize_expression(member.initializer, empty);
        for (auto &method : space.methods)
            if (!method.generic_template) {
                ConstantEnvironment constants;
                optimize_statements(method.body, constants);
                eliminate_dead_code(method.body);
            }
    }
    for (auto &function : module.functions)
        if (!function.generic_template) {
            ConstantEnvironment constants;
            optimize_statements(function.body, constants);
            eliminate_dead_code(function.body);
        }
}

} // namespace axiom
