"""Compiler, static checker and runtime for the language documented in md/."""
from __future__ import annotations

from dataclasses import dataclass
import ast
import json
import re
import struct
import zlib
from pathlib import Path
from typing import Any


TYPE_CODES = {"int": "i", "float": "f", "str": "s", "bool": "b", "byte": "y"}
NUMERIC = {"int", "float"}
INT_MIN, INT_MAX = -(2**32), 2**32


class LangError(Exception):
    pass


@dataclass
class Token:
    kind: str
    text: str
    line: int
    column: int


TOKEN_RE = re.compile(
    r"(?P<WS>\s+)|(?P<COMMENT>\#[^\r\n]*)|(?P<FLOAT>\d+\.\d+)|"
    r"(?P<BYTE>0b[01]+)|(?P<INT>\d+)|(?P<STRING>\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*')|"
    r"(?P<ID>[A-Za-z_][A-Za-z_0-9]*)|(?P<OP>//|==|!=|=<|=>|<=|>=|[+*/%=<>!&|:\-,;(){}\[\].])"
)


def lex(source: str) -> list[Token]:
    result: list[Token] = []
    pos = 0
    while pos < len(source):
        # `//` is a line comment. For compatibility with the original modulo
        # spelling, a tightly written expression such as `7//4` remains modulo.
        if source.startswith("//", pos):
            tight_left = pos > 0 and (source[pos - 1].isalnum() or source[pos - 1] in '")]')
            tight_right = pos + 2 < len(source) and (source[pos + 2].isalnum() or source[pos + 2] in '"(')
            if not (tight_left and tight_right):
                newline = source.find("\n", pos)
                pos = len(source) if newline < 0 else newline
                continue
        match = TOKEN_RE.match(source, pos)
        if not match:
            line = source.count("\n", 0, pos) + 1
            col = pos - source.rfind("\n", 0, pos)
            raise LangError(f"{line}:{col}: 无法识别的字符 {source[pos]!r}")
        text, kind = match.group(), match.lastgroup or ""
        line = source.count("\n", 0, pos) + 1
        col = pos - source.rfind("\n", 0, pos)
        if kind not in {"WS", "COMMENT"}:
            result.append(Token(kind, text, line, col))
        pos = match.end()
    result.append(Token("EOF", "", source.count("\n") + 1, 1))
    return result


@dataclass
class Expr: pass
@dataclass
class Literal(Expr): value: Any; type: str
@dataclass
class Name(Expr): name: str
@dataclass
class Binary(Expr): left: Expr; op: str; right: Expr
@dataclass
class Call(Expr): name: str; args: list[Expr]
@dataclass
class ArrayLiteral(Expr): values: list[Expr]
@dataclass
class InitTuple(Expr):
    values: list[Expr]
    owner: str | None = None
@dataclass
class Index(Expr): value: Expr; index: Expr
@dataclass
class MemberCall(Expr): value: Expr; name: str; args: list[Expr]
@dataclass
class Member(Expr): value: Expr; name: str
@dataclass
class VarDecl: name: str; type: str; value: Expr | None; const: bool = False; visibility: str = "public"
@dataclass
class Assign: target: Expr; value: Expr
@dataclass
class Return: value: Expr | None
@dataclass
class ExprStmt: value: Expr
@dataclass
class IfStmt: branches: list[tuple[Expr, list[Any]]]; otherwise: list[Any] | None
@dataclass
class LoopStmt: body: list[Any]
@dataclass
class WhileStmt: condition: Expr; body: list[Any]
@dataclass
class BreakStmt: pass
@dataclass
class ContinueStmt: pass
@dataclass
class SwitchStmt: value: Expr; cases: list[tuple[Literal, list[Any]]]; default: list[Any] | None
@dataclass
class Function:
    name: str; return_type: str; params: list[tuple[str, str]]; body: list[Any]
    visibility: str = "public"; owner: str | None = None; native: str | None = None; non_type_owner: bool = False
    @property
    def symbol(self) -> str:
        base = "_F" + self.name + "".join(type_code(t) for _, t in self.params) + type_code(self.return_type)
        if not self.owner: return base
        return ("_NI" if self.non_type_owner else "") + f"_C{self.owner}@{base}"

@dataclass
class ClassDecl:
    name: str; members: list[VarDecl]; methods: list[Function]; visibility: str = "public"; non_type: bool = False

def array_base(typ: str) -> str:
    return typ.split("[", 1)[0]

def is_array(typ: str) -> bool:
    return "[" in typ and typ.endswith("]")

def array_length(typ: str) -> int | None:
    if not is_array(typ): return None
    text = typ[typ.index("[") + 1:-1]
    return int(text) if text else None

def type_code(typ: str) -> str:
    if is_array(typ): return type_code(array_base(typ)) + "a"
    return TYPE_CODES.get(typ, typ)

def canonical_type(typ: str) -> str:
    return array_base(typ) + "[]" if is_array(typ) else typ


class Parser:
    def __init__(self, source: str):
        self.tokens, self.i = lex(source), 0
        self.imports: list[str] = []
        self.exported = False
    @property
    def current(self): return self.tokens[self.i]
    def error(self, msg: str):
        t = self.current; raise LangError(f"{t.line}:{t.column}: {msg}，实际为 {t.text or '文件末尾'}")
    def accept(self, text: str) -> bool:
        if self.current.text == text: self.i += 1; return True
        return False
    def expect(self, text: str):
        if not self.accept(text): self.error(f"需要 {text!r}")
    def ident(self) -> str:
        if self.current.kind != "ID": self.error("需要标识符")
        value = self.current.text; self.i += 1; return value
    def type_name(self) -> str:
        value = self.ident()
        if self.accept("["):
            length = ""
            if self.current.kind == "INT": length = self.current.text; self.i += 1
            self.expect("]"); value += f"[{length}]"
        return value
    def parse(self) -> tuple[list[Function], list[ClassDecl]]:
        functions, classes = [], []
        if self.accept("export"):
            self.exported = True; self.accept(";")
        while self.accept("import"):
            self.imports.append(self.ident()); self.expect(";")
        while self.current.kind != "EOF":
            if self.current.text == "class" or (self.current.text in {"public", "private", "static"} and self.tokens[self.i + 1].text == "class"):
                classes.append(self.class_decl())
            else: functions.append(self.function())
        return functions, classes
    def class_decl(self) -> ClassDecl:
        visibility = "public"
        if self.current.text in {"public", "private", "static"}: visibility = self.ident()
        self.expect("class"); name = self.ident(); self.expect("{")
        members, methods = [], []
        while self.current.text != "}":
            if self.current.text == "value": members.append(self.variable_decl())
            else:
                method = self.function(); method.owner = name; methods.append(method)
        self.expect("}"); return ClassDecl(name, members, methods, visibility)
    def function(self) -> Function:
        if not (self.accept("func") or self.accept("function")): self.error("需要 'func' 或 'function'")
        name = self.ident()
        if self.accept(":"):
            pass
        else:
            # `func main()` is accepted as shorthand for `func main:int()`.
            if self.current.text != "(": self.error("函数名后需要 ':' 或 '('")
            ret = "int"
            self.expect("(")
            params = self.parameters()
            return self.function_body(name, ret, params, "public")
        visibility = "public"
        if self.current.text in {"public", "private", "static"}: visibility = self.ident()
        ret = self.type_name(); self.expect("(")
        params = self.parameters()
        return self.function_body(name, ret, params, visibility)
    def parameters(self) -> list[tuple[str, str]]:
        params = []
        if self.current.text != ")":
            while True:
                first = self.ident()
                if self.accept(":"):
                    pn, typ = first, self.type_name()
                else:
                    typ, pn = first, self.ident()
                params.append((pn, typ))
                if not self.accept(","): break
        self.expect(")")
        return params
    def function_body(self, name, ret, params, visibility) -> Function:
        body = self.block()
        return Function(name, ret, params, body, visibility)
    def block(self) -> list[Any]:
        self.expect("{"); body = []
        while self.current.text != "}":
            if self.current.kind == "EOF": self.error("函数体缺少 '}'")
            body.append(self.statement())
        self.expect("}"); return body
    def variable_decl(self) -> VarDecl:
        self.expect("value"); name = self.ident(); self.expect(":")
        visibility = "public"
        if self.current.text in {"public", "private"}: visibility = self.ident()
        const = self.accept("const"); typ = self.type_name()
        value = self.expression() if self.accept("=") else None
        self.expect(";"); return VarDecl(name, typ, value, const, visibility)
    def statement(self):
        if self.current.text == "value": return self.variable_decl()
        if self.accept("if"):
            condition = self.expression(); self.accept(";"); branches = [(condition, self.block())]
            while self.accept("elif"):
                condition = self.expression(); self.accept(";"); branches.append((condition, self.block()))
            otherwise = self.block() if self.accept("else") else None
            return IfStmt(branches, otherwise)
        if self.accept("loop"):
            return LoopStmt(self.block())
        if self.accept("while"):
            condition = self.expression(); self.accept(";"); return WhileStmt(condition, self.block())
        if self.accept("break"):
            self.expect(";"); return BreakStmt()
        if self.accept("continue"):
            self.expect(";"); return ContinueStmt()
        if self.accept("switch"):
            self.expect("("); value = self.expression(); self.expect(")"); self.expect("{")
            cases, default, seen = [], None, set()
            while self.current.text != "}":
                self.expect("case")
                if self.accept("default"):
                    if default is not None: self.error("switch 只能有一个 default")
                    default = self.block(); continue
                literal = self.primary_literal()
                key = (literal.type, repr(literal.value))
                if key in seen: self.error("switch case 常量不能重复")
                seen.add(key); cases.append((literal, self.block()))
            self.expect("}"); return SwitchStmt(value, cases, default)
        if self.accept("return"):
            value = None if self.current.text == ";" else self.expression()
            self.expect(";"); return Return(value)
        target = self.expression()
        if self.accept("="):
            if not isinstance(target, (Name, Member, Index)): self.error("赋值左侧必须是变量、成员或数组元素")
            value = self.expression(); self.expect(";"); return Assign(target, value)
        self.expect(";"); return ExprStmt(target)
    def primary_literal(self) -> Literal:
        token = self.current
        if token.kind == "INT": value, typ = int(token.text), "int"
        elif token.kind == "FLOAT": value, typ = float(token.text), "float"
        elif token.kind == "BYTE": value, typ = int(token.text, 2), "byte"
        elif token.kind == "STRING": value, typ = ast.literal_eval(token.text), "str"
        elif token.text in {"true", "false"}: value, typ = token.text == "true", "bool"
        else: self.error("case 后必须是常量")
        self.i += 1; return Literal(value, typ)
    def expression(self, minimum=0) -> Expr:
        if self.accept("-"): left = Binary(Literal(0, "int"), "-", self.expression(50))
        elif self.accept("not") or self.accept("!"): left = Binary(self.expression(50), "not", Literal(True, "bool"))
        elif self.accept("("):
            first = self.expression()
            if self.accept(","):
                values = [first]
                while True:
                    values.append(self.expression())
                    if not self.accept(","): break
                self.expect(")"); left = InitTuple(values)
            else:
                self.expect(")"); left = first
        elif self.accept("{"):
            values = []
            if self.current.text != "}":
                while True:
                    values.append(self.expression())
                    if not self.accept(","): break
            self.expect("}"); left = ArrayLiteral(values)
        elif self.current.kind in {"INT", "FLOAT", "BYTE", "STRING"} or self.current.text in {"true", "false"}:
            left = self.primary_literal()
        else:
            name = self.ident()
            if self.accept("("):
                args = []
                if self.current.text != ")":
                    while True:
                        args.append(self.expression())
                        if not self.accept(","): break
                self.expect(")"); left = Call(name, args)
            else: left = Name(name)
        while True:
            if self.accept("["):
                index = self.expression(); self.expect("]"); left = Index(left, index)
            elif self.accept("."):
                member = self.ident()
                if self.accept("("):
                    args = []
                    if self.current.text != ")":
                        while True:
                            args.append(self.expression())
                            if not self.accept(","): break
                    self.expect(")"); left = MemberCall(left, member, args)
                else: left = Member(left, member)
            else: break
        precedence = {"or": 5, "|": 5, "and": 6, "&": 6,
                      "==": 8, "!=": 8, "<": 8, ">": 8, "=<": 8, "=>": 8, "<=": 8, ">=": 8,
                      "+": 10, "-": 10, "*": 20, "/": 20, "//": 20, "%": 20}
        while precedence.get(self.current.text, -1) >= minimum:
            op = self.current.text; self.i += 1
            left = Binary(left, op, self.expression(precedence[op] + 1))
        return left


class Compiler:
    def __init__(self, source: str):
        parser = Parser(source)
        self.functions, self.classes = parser.parse()
        self.imports, self.exported = parser.imports, parser.exported
        if "std" in self.imports: self._install_std()
        for item in self.classes:
            if not item.non_type:
                item.non_type = not any(fn.name == "init" and fn.visibility == "public" for fn in item.methods)
            for fn in item.methods: fn.non_type_owner = item.non_type
        self.class_table = {item.name: item for item in self.classes}
        for item in self.classes: self.functions.extend(item.methods)
        self.by_signature: dict[tuple[str, tuple[str, ...]], Function] = {}
        self.expression_types: dict[int, str] = {}
    def _install_std(self):
        def method(owner, name, ret, params, native):
            return Function(name, ret, params, [], "public", owner, native)
        string_methods = [
            method("string", "init", "int", [("value", "str")], "string.init"),
            method("string", "size", "int", [], "string.size"),
            method("string", "index", "str", [("index", "int")], "string.index"),
            method("string", "paste", "string", [("text1", "string"), ("text2", "string")], "string.paste"),
            method("string", "int_str", "string", [("num", "int")], "string.int_str"),
        ]
        file_methods = [
            method("file", "init", "int", [("name", "str")], "file.init"),
            method("file", "read", "string", [], "file.read"),
            method("file", "write", "int", [("content", "string")], "file.write"),
            method("file", "overwrite", "int", [("content", "string")], "file.overwrite"),
            method("file", "size", "int", [], "file.size"),
            method("file", "binary", "bool", [], "file.binary"),
            method("file", "bread", "byte[]", [], "file.bread"),
            method("file", "bwrite", "int", [("content", "byte[]")], "file.bwrite"),
            method("file", "boverwrite", "int", [("content", "byte[]")], "file.boverwrite"),
        ]
        output_methods = [
            method("oiput", "printf", "int", [("text", "string")], "oiput.printf"),
            method("oiput", "input", "string", [("text", "string")], "oiput.input"),
        ]
        conversions = []
        types = ["int", "float", "str", "bool", "byte", "string"]
        for source in types:
            for target in types:
                if source != target:
                    conversions.append(method("object", f"{source}_{target}", target, [("value", source)], f"object.convert.{source}.{target}"))
        self.classes.extend([
            ClassDecl("string", [], string_methods),
            ClassDecl("file", [], file_methods, non_type=True),
            ClassDecl("oiput", [], output_methods, non_type=True),
            ClassDecl("object", [], conversions, non_type=True),
        ])
    def compile(self) -> "Program":
        for fn in self.functions:
            key = ((fn.owner + "." if fn.owner else "") + fn.name, tuple(canonical_type(t) for _, t in fn.params))
            if key in self.by_signature: raise LangError(f"重复函数：{fn.name}{key[1]}")
            self.by_signature[key] = fn
        for fn in self.functions: self.check_function(fn)
        return Program(self.functions, self.by_signature, self.expression_types, self.class_table, self.imports, self.exported)
    def check_function(self, fn: Function):
        if fn.native: return
        for _, typ in fn.params:
            if typ in self.class_table and self.class_table[typ].non_type: raise LangError(f"非类型空间 {typ} 不能作为参数类型")
        if fn.return_type in self.class_table and self.class_table[fn.return_type].non_type: raise LangError(f"非类型空间 {fn.return_type} 不能作为返回类型")
        env = {name: canonical_type(typ) for name, typ in fn.params}
        consts: set[str] = set()
        if fn.owner:
            env["self"] = fn.owner
            for member in self.class_table[fn.owner].members:
                env[member.name] = canonical_type(member.type)
        returned = self.check_statements(fn.body, env, consts, fn, 0, False)
        if not returned: raise LangError(f"{fn.name}: 每个函数都必须有 return 值")
    def check_statements(self, statements, env, consts, fn, loop_depth, inside_loop):
        returned = False
        for stmt in statements:
            if isinstance(stmt, VarDecl):
                if stmt.name in env: raise LangError(f"{fn.name}: 变量 {stmt.name} 重复定义")
                target = canonical_type(stmt.type)
                if target in self.class_table and self.class_table[target].non_type: raise LangError(f"非类型空间 {target} 不能用于声明变量")
                if stmt.const and stmt.value is None: raise LangError(f"{fn.name}: const 变量 {stmt.name} 必须初始化")
                if stmt.value:
                    actual = self.expr_type(stmt.value, env)
                    if not assignable(actual, target): raise LangError(f"{fn.name}: 无法赋值给 {stmt.name}:{stmt.type}")
                    expected_len = array_length(stmt.type)
                    if expected_len is not None and isinstance(stmt.value, ArrayLiteral) and len(stmt.value.values) != expected_len:
                        raise LangError(f"{fn.name}: 数组 {stmt.name} 需要 {expected_len} 个元素")
                env[stmt.name] = target
                if stmt.const: consts.add(stmt.name)
            elif isinstance(stmt, Assign):
                if isinstance(stmt.target, Name):
                    name = stmt.target.name
                    if name not in env: raise LangError(f"{fn.name}: 未定义变量 {name}")
                    if name in consts: raise LangError(f"{fn.name}: const 变量 {name} 不能作为左值")
                    target_type = env[name]
                else:
                    root = stmt.target
                    while isinstance(root, (Member, Index)): root = root.value
                    if isinstance(root, Name) and root.name in consts: raise LangError(f"{fn.name}: const 变量 {root.name} 不能作为左值")
                    target_type = self.expr_type(stmt.target, env)
                if isinstance(stmt.value, InitTuple):
                    if target_type not in self.class_table: raise LangError("圆括号参数只能用于初始化空间类型")
                    types = tuple(self.expr_type(value, env) for value in stmt.value.values)
                    if (target_type + ".init", types) not in self.by_signature:
                        raise LangError(f"空间 {target_type} 没有匹配的 init{types}")
                    stmt.value.owner = target_type
                    actual = target_type
                else:
                    actual = self.expr_type(stmt.value, env)
                    if target_type in self.class_table and actual != target_type:
                        types = (actual,)
                        if (target_type + ".init", types) not in self.by_signature:
                            raise LangError(f"空间 {target_type} 没有匹配的 init{types}")
                        stmt.value = InitTuple([stmt.value], target_type)
                        actual = target_type
                if not assignable(actual, target_type): raise LangError(f"{fn.name}: 赋值类型不匹配")
            elif isinstance(stmt, Return):
                if stmt.value is None: raise LangError(f"{fn.name}: {fn.return_type} 函数不能空 return")
                if not assignable(self.expr_type(stmt.value, env), fn.return_type): raise LangError(f"{fn.name}: return 类型与 {fn.return_type} 不匹配")
                returned = True
            elif isinstance(stmt, ExprStmt): self.expr_type(stmt.value, env)
            elif isinstance(stmt, IfStmt):
                branch_returns = []
                for condition, body in stmt.branches:
                    if self.expr_type(condition, env) != "bool": raise LangError("if/elif 条件必须是 bool")
                    branch_returns.append(self.check_statements(body, env.copy(), consts.copy(), fn, loop_depth, inside_loop))
                else_returns = stmt.otherwise is not None and self.check_statements(stmt.otherwise, env.copy(), consts.copy(), fn, loop_depth, inside_loop)
                returned |= bool(branch_returns) and all(branch_returns) and else_returns
            elif isinstance(stmt, WhileStmt):
                if self.expr_type(stmt.condition, env) != "bool": raise LangError("while 条件必须是 bool")
                self.check_statements(stmt.body, env.copy(), consts.copy(), fn, loop_depth + 1, inside_loop)
            elif isinstance(stmt, LoopStmt):
                if inside_loop: raise LangError("loop 内不能嵌套 loop")
                self.check_statements(stmt.body, env.copy(), consts.copy(), fn, loop_depth + 1, True)
            elif isinstance(stmt, (BreakStmt, ContinueStmt)):
                if loop_depth == 0: raise LangError(f"{type(stmt).__name__} 只能在循环中使用")
            elif isinstance(stmt, SwitchStmt):
                choice_type = self.expr_type(stmt.value, env)
                case_returns = []
                for literal, body in stmt.cases:
                    if not assignable(literal.type, choice_type): raise LangError("case 常量类型与 switch 值不兼容")
                    case_returns.append(self.check_statements(body, env.copy(), consts.copy(), fn, loop_depth, inside_loop))
                default_returns = stmt.default is not None and self.check_statements(stmt.default, env.copy(), consts.copy(), fn, loop_depth, inside_loop)
                returned |= bool(case_returns) and all(case_returns) and default_returns
        return returned
    def expr_type(self, expr: Expr, env: dict[str, str]) -> str:
        if isinstance(expr, Literal):
            typ = expr.type
            if typ == "int" and not INT_MIN <= expr.value <= INT_MAX:
                raise LangError("int 超出 -2^32 到 2^32 的范围")
            if typ == "str" and len(expr.value) > 512:
                raise LangError("字符串超过 512 个字符")
        elif isinstance(expr, Name):
            if expr.name in env: typ = env[expr.name]
            elif expr.name in self.class_table: typ = "@namespace:" + expr.name
            else: raise LangError(f"未定义变量 {expr.name}")
        elif isinstance(expr, ArrayLiteral):
            if not expr.values: raise LangError("无法推断空数组的类型")
            element_types = [self.expr_type(value, env) for value in expr.values]
            typ = element_types[0]
            if any(item != typ for item in element_types): raise LangError("数组元素类型必须一致")
            typ += "[]"
        elif isinstance(expr, InitTuple):
            if expr.owner is None: raise LangError("圆括号参数必须赋值给一个空间变量")
            typ = expr.owner
        elif isinstance(expr, Index):
            container = self.expr_type(expr.value, env)
            if not is_array(container): raise LangError("只能对数组使用下标")
            if self.expr_type(expr.index, env) != "int": raise LangError("数组下标必须是 int")
            typ = array_base(container)
        elif isinstance(expr, MemberCall):
            owner_type = self.expr_type(expr.value, env)
            namespace = owner_type.startswith("@namespace:")
            if namespace: owner_type = owner_type.split(":", 1)[1]
            if is_array(owner_type) and expr.name == "size" and not expr.args: typ = "int"
            elif owner_type in self.class_table:
                types = tuple(self.expr_type(arg, env) for arg in expr.args)
                fn = self.by_signature.get((owner_type + "." + expr.name, types))
                if not fn: raise LangError(f"空间 {owner_type} 没有匹配的函数 {expr.name}{types}")
                if fn.visibility == "private" and env.get("self") != owner_type: raise LangError(f"{owner_type}.{expr.name} 是 private")
                typ = canonical_type(fn.return_type)
            else: raise LangError(f"类型 {owner_type} 没有空间函数 {expr.name}")
        elif isinstance(expr, Member):
            owner_type = self.expr_type(expr.value, env)
            if owner_type not in self.class_table: raise LangError(f"类型 {owner_type} 不是空间")
            member = next((item for item in self.class_table[owner_type].members if item.name == expr.name), None)
            if not member: raise LangError(f"空间 {owner_type} 没有变量 {expr.name}")
            if member.visibility == "private" and env.get("self") != owner_type: raise LangError(f"{owner_type}.{expr.name} 是 private")
            typ = canonical_type(member.type)
        elif isinstance(expr, Call):
            types = tuple(self.expr_type(a, env) for a in expr.args)
            if expr.name in self.class_table:
                if self.class_table[expr.name].non_type: raise LangError(f"非类型空间 {expr.name} 不能被初始化为对象")
                init = self.by_signature.get((expr.name + ".init", types))
                if not init: raise LangError(f"空间 {expr.name} 没有匹配的 init{types}")
                typ = expr.name
                self.expression_types[id(expr)] = typ; return typ
            fn = self.by_signature.get((expr.name, types))
            if not fn: raise LangError(f"没有匹配的重载：{expr.name}{types}")
            typ = fn.return_type
        else:
            lt, rt = self.expr_type(expr.left, env), self.expr_type(expr.right, env)
            if expr.op == "not" and lt == "bool": typ = "bool"
            elif expr.op in {"and", "&", "or", "|"} and lt == rt == "bool": typ = "bool"
            elif expr.op in {"==", "!="} and (lt == rt or (lt in NUMERIC and rt in NUMERIC)): typ = "bool"
            elif expr.op in {"<", ">", "=<", "=>", "<=", ">="} and lt in NUMERIC and rt in NUMERIC: typ = "bool"
            elif expr.op == "+" and lt == rt == "str": typ = "str"
            elif lt in NUMERIC and rt in NUMERIC: typ = "float" if "float" in (lt, rt) or expr.op == "/" else "int"
            else: raise LangError(f"运算符 {expr.op} 不支持 {lt} 和 {rt}")
        self.expression_types[id(expr)] = typ; return typ


def assignable(source: str, target: str) -> bool:
    return canonical_type(source) == canonical_type(target) or (source == "int" and target == "float")


class ReturnSignal(Exception):
    def __init__(self, value): self.value = value
class BreakSignal(Exception): pass
class ContinueSignal(Exception): pass


class Program:
    def __init__(self, functions, signatures, types, classes=None, imports=None, exported=False):
        self.functions, self.signatures, self.types = functions, signatures, types
        self.classes, self.imports, self.exported = classes or {}, imports or [], exported
    def symbols(self): return {fn.symbol: fn for fn in self.functions}
    def call(self, name: str, args: list[Any], arg_types: list[str] | None = None):
        types = tuple(canonical_type(t) for t in (arg_types or [runtime_type(v) for v in args]))
        fn = self.signatures.get((name, types))
        if not fn: raise LangError(f"没有匹配的重载：{name}{types}")
        env = dict(zip((n for n, _ in fn.params), args))
        try:
            for stmt in fn.body: self.execute(stmt, env)
        except ReturnSignal as result: return result.value
        raise LangError(f"函数 {name} 没有返回")
    def call_method(self, obj: dict[str, Any], name: str, args: list[Any], arg_types: list[str]):
        owner = obj["__class__"]
        fn = self.signatures.get((owner + "." + name, tuple(arg_types)))
        if not fn: raise LangError(f"没有匹配的空间函数：{owner}.{name}{tuple(arg_types)}")
        env = dict(zip((n for n, _ in fn.params), args)); env["self"] = obj
        env.update(obj["fields"])
        try:
            for stmt in fn.body: self.execute(stmt, env)
        except ReturnSignal as result:
            for key in obj["fields"]: obj["fields"][key] = env[key]
            return result.value
        raise LangError(f"函数 {owner}.{name} 没有返回")
    def execute(self, stmt, env):
        if isinstance(stmt, VarDecl): env[stmt.name] = self.eval(stmt.value, env) if stmt.value else None
        elif isinstance(stmt, Assign):
            value = self.eval(stmt.value, env)
            if isinstance(stmt.target, Name): env[stmt.target.name] = value
            elif isinstance(stmt.target, Member): self.eval(stmt.target.value, env)["fields"][stmt.target.name] = value
            else:
                values, index = self.eval(stmt.target.value, env), self.eval(stmt.target.index, env)
                if index < 0 or index >= len(values): raise LangError(f"数组下标 {index} 越界")
                values[index] = value
        elif isinstance(stmt, Return): raise ReturnSignal(self.eval(stmt.value, env))
        elif isinstance(stmt, ExprStmt): self.eval(stmt.value, env)
        elif isinstance(stmt, IfStmt):
            for condition, body in stmt.branches:
                if self.eval(condition, env):
                    for item in body: self.execute(item, env)
                    break
            else:
                if stmt.otherwise:
                    for item in stmt.otherwise: self.execute(item, env)
        elif isinstance(stmt, (LoopStmt, WhileStmt)):
            while isinstance(stmt, LoopStmt) or self.eval(stmt.condition, env):
                try:
                    for item in stmt.body: self.execute(item, env)
                except ContinueSignal: continue
                except BreakSignal: break
        elif isinstance(stmt, BreakStmt): raise BreakSignal()
        elif isinstance(stmt, ContinueStmt): raise ContinueSignal()
        elif isinstance(stmt, SwitchStmt):
            value = self.eval(stmt.value, env); selected = stmt.default
            for literal, body in stmt.cases:
                if value == literal.value: selected = body; break
            if selected:
                for item in selected: self.execute(item, env)
    def eval(self, expr, env):
        if isinstance(expr, Literal): return expr.value
        if isinstance(expr, Name): return env[expr.name]
        if isinstance(expr, ArrayLiteral): return [self.eval(value, env) for value in expr.values]
        if isinstance(expr, InitTuple):
            obj = {"__class__": expr.owner, "fields": {member.name: None for member in self.classes[expr.owner].members}}
            values = [self.eval(value, env) for value in expr.values]
            self.call_method(obj, "init", values, [self.types[id(value)] for value in expr.values])
            return obj
        if isinstance(expr, Index):
            values, index = self.eval(expr.value, env), self.eval(expr.index, env)
            if index < 0 or index >= len(values): raise LangError(f"数组下标 {index} 越界")
            return values[index]
        if isinstance(expr, MemberCall):
            value = self.eval(expr.value, env)
            if isinstance(value, list) and expr.name == "size" and not expr.args: return len(value)
            args = [self.eval(arg, env) for arg in expr.args]
            return self.call_method(value, expr.name, args, [self.types[id(arg)] for arg in expr.args])
        if isinstance(expr, Member): return self.eval(expr.value, env)["fields"][expr.name]
        if isinstance(expr, Call):
            values = [self.eval(a, env) for a in expr.args]
            if expr.name in self.classes:
                obj = {"__class__": expr.name, "fields": {member.name: None for member in self.classes[expr.name].members}}
                self.call_method(obj, "init", values, [self.types[id(a)] for a in expr.args])
                return obj
            return self.call(expr.name, values, [self.types[id(a)] for a in expr.args])
        left = self.eval(expr.left, env)
        if expr.op == "not": return not left
        if expr.op in {"and", "&"} and not left: return False
        if expr.op in {"or", "|"} and left: return True
        right = self.eval(expr.right, env)
        if expr.op == "+": value = left + right
        elif expr.op == "-": value = left - right
        elif expr.op == "*": value = left * right
        elif expr.op == "/": value = left / right
        elif expr.op in {"//", "%"}: value = left % right
        elif expr.op == "==": value = left == right
        elif expr.op == "!=": value = left != right
        elif expr.op == "<": value = left < right
        elif expr.op == ">": value = left > right
        elif expr.op in {"=<", "<="}: value = left <= right
        elif expr.op in {"=>", ">="}: value = left >= right
        elif expr.op in {"and", "&"}: value = bool(left and right)
        elif expr.op in {"or", "|"}: value = bool(left or right)
        else: raise LangError(f"未知运算符 {expr.op}")
        if isinstance(value, str) and len(value) > 512: raise LangError("字符串超过 512 个字符")
        if isinstance(value, int) and not INT_MIN <= value <= INT_MAX: raise LangError("int 超出范围")
        return value


def runtime_type(value):
    if type(value) is bool: return "bool"
    if type(value) is int: return "int"
    if type(value) is float: return "float"
    if type(value) is str: return "str"
    if type(value) is list:
        if not value: raise LangError("无法推断空数组的运行时类型")
        return runtime_type(value[0]) + "[]"
    if type(value) is dict and "__class__" in value: return value["__class__"]
    raise LangError(f"不支持的运行时值 {value!r}")


def compile_source(source: str) -> Program:
    return Compiler(source).compile()


# Binary bytecode format and stack virtual machine
MAGIC = b"LANGLBC1"
VERSION = 1
HEADER = struct.Struct(">8sBII")  # magic, version, compressed size, crc32
MAX_PAYLOAD = 64 * 1024 * 1024


class BytecodeError(LangError):
    pass


def build_bytecode(program: Program) -> dict[str, Any]:
    functions: dict[str, Any] = {}
    overloads: dict[str, dict[str, str]] = {}
    for fn in program.functions:
        functions[fn.symbol] = _compile_function(fn, program)
        signature = ",".join(canonical_type(t) for _, t in fn.params)
        key = (fn.owner + "." if fn.owner else "") + fn.name
        overloads.setdefault(key, {})[signature] = fn.symbol
    classes = {name: [member.name for member in item.members] for name, item in program.classes.items()}
    return {"format": VERSION, "functions": functions, "overloads": overloads, "classes": classes,
            "imports": program.imports, "exported": program.exported}


def _compile_function(fn: Function, program: Program) -> dict[str, Any]:
    slots = {name: index for index, (name, _) in enumerate(fn.params)}
    if fn.owner:
        slots["self"] = len(slots)
        for member in program.classes[fn.owner].members: slots[member.name] = len(slots)
    code: list[list[Any]] = []

    def expression(expr):
        if isinstance(expr, Literal):
            code.append(["CONST", expr.type, expr.value])
        elif isinstance(expr, Name):
            if expr.name in slots: code.append(["LOAD", slots[expr.name]])
            elif expr.name in program.classes: code.append(["NAMESPACE", expr.name])
            else: raise BytecodeError(f"未知名称 {expr.name}")
        elif isinstance(expr, ArrayLiteral):
            for value in expr.values: expression(value)
            code.append(["ARRAY", len(expr.values)])
        elif isinstance(expr, InitTuple):
            for value in expr.values: expression(value)
            types = tuple(program.types[id(value)] for value in expr.values)
            target = program.signatures[(expr.owner + ".init", types)]
            code.append(["NEW", expr.owner, target.symbol, len(expr.values)])
        elif isinstance(expr, Index):
            expression(expr.value); expression(expr.index); code.append(["INDEX"])
        elif isinstance(expr, MemberCall):
            expression(expr.value)
            for arg in expr.args: expression(arg)
            owner = program.types[id(expr.value)]
            if owner.startswith("@namespace:"): owner = owner.split(":", 1)[1]
            if expr.name == "size" and owner.endswith("[]"): code.append(["SIZE"])
            else:
                types = tuple(program.types[id(arg)] for arg in expr.args)
                target = program.signatures[(owner + "." + expr.name, types)]
                code.append(["MCALL", target.symbol, len(expr.args)])
        elif isinstance(expr, Member):
            expression(expr.value); code.append(["GETFIELD", expr.name])
        elif isinstance(expr, Binary):
            expression(expr.left)
            if expr.op == "not": code.append(["NOT"])
            else:
                expression(expr.right)
                code.append([{ "+": "ADD", "-": "SUB", "*": "MUL", "/": "DIV", "//": "MOD", "%": "MOD",
                              "==": "EQ", "!=": "NE", "<": "LT", ">": "GT", "=<": "LE", "<=": "LE", "=>": "GE", ">=": "GE",
                              "and": "AND", "&": "AND", "or": "OR", "|": "OR"}[expr.op]])
        elif isinstance(expr, Call):
            for arg in expr.args: expression(arg)
            types = tuple(program.types[id(arg)] for arg in expr.args)
            if expr.name in program.classes:
                target = program.signatures[(expr.name + ".init", types)]
                code.append(["NEW", expr.name, target.symbol, len(expr.args)])
            else:
                target = program.signatures[(expr.name, types)]
                code.append(["CALL", target.symbol, len(expr.args)])
        else:
            raise BytecodeError(f"不支持的表达式节点：{type(expr).__name__}")

    loop_stack: list[tuple[int, list[int]]] = []
    def block(statements):
      for stmt in statements:
        if isinstance(stmt, VarDecl):
            slot = len(slots); slots[stmt.name] = slot
            if stmt.value is None: code.append(["CONST", stmt.type, None])
            else: expression(stmt.value)
            code.append(["STORE", slot])
        elif isinstance(stmt, Assign):
            if isinstance(stmt.target, Name):
                expression(stmt.value); code.append(["STORE", slots[stmt.target.name]])
            elif isinstance(stmt.target, Member):
                expression(stmt.target.value); expression(stmt.value); code.append(["SETFIELD", stmt.target.name])
            else:
                expression(stmt.target.value); expression(stmt.target.index); expression(stmt.value); code.append(["SETINDEX"])
        elif isinstance(stmt, Return):
            expression(stmt.value); code.append(["RETURN"])
        elif isinstance(stmt, ExprStmt):
            expression(stmt.value); code.append(["POP"])
        elif isinstance(stmt, IfStmt):
            end_jumps = []
            for condition, body in stmt.branches:
                expression(condition); false_jump = len(code); code.append(["JUMP_IF_FALSE", 0])
                block(body); end_jumps.append(len(code)); code.append(["JUMP", 0])
                code[false_jump][1] = len(code)
            if stmt.otherwise: block(stmt.otherwise)
            for jump in end_jumps: code[jump][1] = len(code)
        elif isinstance(stmt, (LoopStmt, WhileStmt)):
            start = len(code); exit_jump = None
            if isinstance(stmt, WhileStmt):
                expression(stmt.condition); exit_jump = len(code); code.append(["JUMP_IF_FALSE", 0])
            breaks = []; loop_stack.append((start, breaks)); block(stmt.body); loop_stack.pop()
            code.append(["JUMP", start]); end = len(code)
            if exit_jump is not None: code[exit_jump][1] = end
            for jump in breaks: code[jump][1] = end
        elif isinstance(stmt, BreakStmt):
            jump = len(code); code.append(["JUMP", 0]); loop_stack[-1][1].append(jump)
        elif isinstance(stmt, ContinueStmt): code.append(["JUMP", loop_stack[-1][0]])
        elif isinstance(stmt, SwitchStmt):
            slot = len(slots); slots[f"__switch_{slot}"] = slot
            expression(stmt.value); code.append(["STORE", slot]); end_jumps = []
            for literal, body in stmt.cases:
                code.append(["LOAD", slot]); expression(literal); code.append(["EQ"])
                next_case = len(code); code.append(["JUMP_IF_FALSE", 0])
                block(body); end_jumps.append(len(code)); code.append(["JUMP", 0]); code[next_case][1] = len(code)
            if stmt.default: block(stmt.default)
            for jump in end_jumps: code[jump][1] = len(code)
    block(fn.body)
    return {
        "name": fn.name,
        "return": fn.return_type,
        "params": [typ for _, typ in fn.params],
        "owner": fn.owner,
        "native": fn.native,
        "locals": len(slots),
        "code": code,
    }


def encode_bytecode(bytecode: dict[str, Any]) -> bytes:
    raw = json.dumps(bytecode, ensure_ascii=False, separators=(",", ":"), sort_keys=True).encode("utf-8")
    compressed = zlib.compress(raw, level=9)
    checksum = zlib.crc32(compressed) & 0xFFFFFFFF
    return HEADER.pack(MAGIC, VERSION, len(compressed), checksum) + compressed


def decode_bytecode(data: bytes) -> dict[str, Any]:
    if len(data) < HEADER.size: raise BytecodeError("文件太短，不是有效字节码")
    magic, version, size, checksum = HEADER.unpack_from(data)
    if magic != MAGIC: raise BytecodeError("无效的字节码文件标记")
    if version != VERSION: raise BytecodeError(f"不支持的字节码版本 {version}")
    payload = data[HEADER.size:]
    if size != len(payload): raise BytecodeError("字节码长度损坏")
    if size > MAX_PAYLOAD: raise BytecodeError("字节码文件过大")
    if zlib.crc32(payload) & 0xFFFFFFFF != checksum: raise BytecodeError("字节码校验失败")
    try:
        decompressor = zlib.decompressobj()
        raw = decompressor.decompress(payload, MAX_PAYLOAD + 1)
        if len(raw) > MAX_PAYLOAD or decompressor.unconsumed_tail:
            raise BytecodeError("解压后的字节码内容过大")
        raw += decompressor.flush()
        if len(raw) > MAX_PAYLOAD: raise BytecodeError("解压后的字节码内容过大")
        value = json.loads(raw.decode("utf-8"))
    except (zlib.error, UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise BytecodeError(f"字节码内容损坏：{exc}") from exc
    _validate(value)
    return value


def write_bytecode(program: Program, path: Path) -> None:
    path.write_bytes(encode_bytecode(build_bytecode(program)))


def read_bytecode(path: Path) -> dict[str, Any]:
    try: return decode_bytecode(path.read_bytes())
    except OSError as exc: raise BytecodeError(f"无法读取 {path}: {exc}") from exc


def _validate(value):
    if not isinstance(value, dict) or value.get("format") != VERSION: raise BytecodeError("字节码结构无效")
    if not isinstance(value.get("functions"), dict) or not isinstance(value.get("overloads"), dict):
        raise BytecodeError("字节码缺少函数表")


class VirtualMachine:
    def __init__(self, bytecode: dict[str, Any]):
        _validate(bytecode)
        self.functions = bytecode["functions"]
        self.overloads = bytecode["overloads"]
        self.classes = bytecode.get("classes", {})
        self.native_spaces: dict[str, dict[str, Any]] = {}
        self.max_depth = 1000

    def call_entry(self, name: str, args: list[Any], arg_types: list[str] | None = None):
        types = arg_types or [runtime_type(value) for value in args]
        symbol = self.overloads.get(name, {}).get(",".join(types))
        if symbol is None: raise BytecodeError(f"没有匹配的入口函数：{name}{tuple(types)}")
        return self._call(symbol, args, 0)

    def _call(self, symbol: str, args: list[Any], depth: int, self_obj=None):
        if depth >= self.max_depth: raise BytecodeError("函数调用层数过深")
        fn = self.functions.get(symbol)
        if not isinstance(fn, dict): raise BytecodeError(f"找不到函数符号 {symbol}")
        if len(args) != len(fn["params"]): raise BytecodeError(f"函数 {symbol} 参数数量错误")
        if fn.get("native"):
            return self._native(fn["native"], self_obj, args)
        locals_ = list(args)
        if fn.get("owner"):
            if self_obj is None: raise BytecodeError(f"空间函数 {symbol} 缺少对象")
            locals_.append(self_obj)
            locals_.extend(self_obj["fields"].get(name) for name in self.classes[fn["owner"]])
        locals_ += [None] * (fn["locals"] - len(locals_))
        stack: list[Any] = []
        pc = 0
        while pc < len(fn["code"]):
            instruction = fn["code"][pc]; pc += 1
            if not isinstance(instruction, list) or not instruction: raise BytecodeError("非法指令")
            op = instruction[0]
            try:
                if op == "CONST": stack.append(instruction[2])
                elif op == "LOAD": stack.append(locals_[instruction[1]])
                elif op == "NAMESPACE":
                    name = instruction[1]
                    stack.append(self.native_spaces.setdefault(name, {"__class__": name, "fields": {}, "native": {}}))
                elif op == "STORE": locals_[instruction[1]] = stack.pop()
                elif op == "POP": stack.pop()
                elif op == "ARRAY":
                    count = instruction[1]; value = stack[-count:] if count else []
                    if count: del stack[-count:]
                    stack.append(value)
                elif op == "INDEX":
                    index, values = stack.pop(), stack.pop()
                    if index < 0 or index >= len(values): raise BytecodeError(f"数组下标 {index} 越界")
                    stack.append(values[index])
                elif op == "SIZE": stack.append(len(stack.pop()))
                elif op == "GETFIELD": stack.append(stack.pop()["fields"][instruction[1]])
                elif op == "SETFIELD":
                    value, obj = stack.pop(), stack.pop(); obj["fields"][instruction[1]] = value
                elif op == "SETINDEX":
                    value, index, values = stack.pop(), stack.pop(), stack.pop()
                    if index < 0 or index >= len(values): raise BytecodeError(f"数组下标 {index} 越界")
                    values[index] = value
                elif op == "NOT": stack.append(not stack.pop())
                elif op in {"EQ", "NE", "LT", "GT", "LE", "GE", "AND", "OR"}:
                    right, left = stack.pop(), stack.pop()
                    if op == "EQ": value = left == right
                    elif op == "NE": value = left != right
                    elif op == "LT": value = left < right
                    elif op == "GT": value = left > right
                    elif op == "LE": value = left <= right
                    elif op == "GE": value = left >= right
                    elif op == "AND": value = bool(left and right)
                    else: value = bool(left or right)
                    stack.append(value)
                elif op == "JUMP": pc = instruction[1]
                elif op == "JUMP_IF_FALSE":
                    if not stack.pop(): pc = instruction[1]
                elif op in {"ADD", "SUB", "MUL", "DIV", "MOD"}:
                    right, left = stack.pop(), stack.pop()
                    if op == "ADD": value = left + right
                    elif op == "SUB": value = left - right
                    elif op == "MUL": value = left * right
                    elif op == "DIV": value = left / right
                    else: value = left % right
                    stack.append(_checked(value))
                elif op == "CALL":
                    argc = instruction[2]
                    call_args = stack[-argc:] if argc else []
                    if argc: del stack[-argc:]
                    stack.append(self._call(instruction[1], call_args, depth + 1))
                elif op == "MCALL":
                    argc = instruction[2]
                    call_args = stack[-argc:] if argc else []
                    if argc: del stack[-argc:]
                    obj = stack.pop(); stack.append(self._call(instruction[1], call_args, depth + 1, obj))
                elif op == "NEW":
                    argc = instruction[3]
                    call_args = stack[-argc:] if argc else []
                    if argc: del stack[-argc:]
                    obj = {"__class__": instruction[1], "fields": {name: None for name in self.classes[instruction[1]]}}
                    self._call(instruction[2], call_args, depth + 1, obj); stack.append(obj)
                elif op == "RETURN":
                    if fn.get("owner"):
                        offset = len(fn["params"]) + 1
                        for i, name in enumerate(self.classes[fn["owner"]]): self_obj["fields"][name] = locals_[offset + i]
                    return stack.pop()
                else: raise BytecodeError(f"未知指令 {op}")
            except (IndexError, TypeError, ZeroDivisionError) as exc:
                raise BytecodeError(f"执行 {symbol} 的 {op} 指令失败：{exc}") from exc
        raise BytecodeError(f"函数 {symbol} 执行结束但没有 RETURN")

    def _native(self, name: str, obj: dict[str, Any] | None, args: list[Any]):
        if obj is None: raise BytecodeError(f"原生成员 {name} 缺少空间实例")
        state = obj.setdefault("native", {})
        if name == "string.init": state["value"] = args[0]; return 0
        if name == "string.size": return len(state.get("value", ""))
        if name == "string.index":
            value, index = state.get("value", ""), args[0]
            if index < 0 or index >= len(value): raise BytecodeError(f"字符串下标 {index} 越界")
            return value[index]
        if name == "string.paste":
            value = args[0].get("native", {}).get("value", "") + args[1].get("native", {}).get("value", "")
            return {"__class__": "string", "fields": {}, "native": {"value": value}}
        if name == "string.int_str":
            return {"__class__": "string", "fields": {}, "native": {"value": str(args[0])}}
        if name == "file.init":
            path = Path(args[0]); path.touch(exist_ok=True); state["path"] = str(path); return 0
        path = Path(state.get("path", ""))
        if name.startswith("file.") and not state.get("path"): raise BytecodeError("file 尚未初始化")
        if name == "file.read":
            value = path.read_text(encoding="utf-8")
            return {"__class__": "string", "fields": {}, "native": {"value": value}}
        if name in {"file.write", "file.overwrite"}:
            content = args[0].get("native", {}).get("value", "")
            with path.open("a" if name.endswith("write") and not name.endswith("overwrite") else "w", encoding="utf-8") as stream: stream.write(content)
            return len(content)
        if name == "file.size": return path.stat().st_size
        if name == "file.binary":
            try: path.read_bytes().decode("utf-8"); return False
            except UnicodeDecodeError: return True
        if name == "file.bread": return list(path.read_bytes())
        if name in {"file.bwrite", "file.boverwrite"}:
            content = bytes(args[0])
            with path.open("ab" if name == "file.bwrite" else "wb") as stream: stream.write(content)
            return len(content)
        if name == "oiput.printf":
            text = args[0].get("native", {}).get("value", ""); print(text, end=""); return len(text)
        if name == "oiput.input":
            prompt = args[0].get("native", {}).get("value", "")
            return {"__class__": "string", "fields": {}, "native": {"value": input(prompt)}}
        if name.startswith("object.convert."):
            _, _, source, target = name.split(".")
            value = args[0]
            if source == "string": value = value.get("native", {}).get("value", "")
            if target in {"int", "byte"}: converted = int(value)
            elif target == "float": converted = float(value)
            elif target == "bool": converted = value.lower() == "true" if isinstance(value, str) else bool(value)
            elif target == "str": converted = str(value)
            elif target == "string": return {"__class__": "string", "fields": {}, "native": {"value": str(value)}}
            else: raise BytecodeError(f"不支持转换到 {target}")
            return _checked(converted)
        raise BytecodeError(f"未知原生成员 {name}")


def _checked(value):
    if type(value) is int and not INT_MIN <= value <= INT_MAX:
        raise BytecodeError("int 超出 -2^32 到 2^32 的范围")
    if type(value) is str and len(value) > 512:
        raise BytecodeError("字符串超过 512 个字符")
    return value
