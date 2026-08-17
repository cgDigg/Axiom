"""Compiler, static checker and runtime for the language documented in md/."""
from __future__ import annotations

from dataclasses import dataclass
import ast
import re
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
    r"(?P<BYTE>0b[01]+)|(?P<INT>\d+)|(?P<STRING>\"(?:\\.|[^\"\\])*\")|"
    r"(?P<ID>[A-Za-z_][A-Za-z_0-9]*)|(?P<OP>//|[+*/=:\-,;(){}])"
)


def lex(source: str) -> list[Token]:
    result: list[Token] = []
    pos = 0
    while pos < len(source):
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
class VarDecl: name: str; type: str; value: Expr | None
@dataclass
class Assign: name: str; value: Expr
@dataclass
class Return: value: Expr | None
@dataclass
class ExprStmt: value: Expr
@dataclass
class Function:
    name: str; return_type: str; params: list[tuple[str, str]]; body: list[Any]
    @property
    def symbol(self) -> str:
        return "_F" + self.name + "".join(TYPE_CODES[t] for _, t in self.params) + TYPE_CODES[self.return_type]


class Parser:
    def __init__(self, source: str): self.tokens, self.i = lex(source), 0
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
        if value not in TYPE_CODES: self.error(f"未知类型 {value}")
        return value
    def parse(self) -> list[Function]:
        functions = []
        while self.current.kind != "EOF": functions.append(self.function())
        return functions
    def function(self) -> Function:
        self.expect("func"); name = self.ident(); self.expect(":"); ret = self.type_name(); self.expect("(")
        params = []
        if self.current.text != ")":
            while True:
                pn = self.ident(); self.expect(":"); params.append((pn, self.type_name()))
                if not self.accept(","): break
        self.expect(")"); self.expect("{"); body = []
        while self.current.text != "}":
            if self.current.kind == "EOF": self.error("函数体缺少 '}'")
            body.append(self.statement())
        self.expect("}"); return Function(name, ret, params, body)
    def statement(self):
        if self.accept("value"):
            name = self.ident(); self.expect(":"); typ = self.type_name()
            value = self.expression() if self.accept("=") else None
            self.expect(";"); return VarDecl(name, typ, value)
        if self.accept("return"):
            value = None if self.current.text == ";" else self.expression()
            self.expect(";"); return Return(value)
        if self.current.kind == "ID" and self.tokens[self.i + 1].text == "=":
            name = self.ident(); self.expect("="); value = self.expression(); self.expect(";"); return Assign(name, value)
        value = self.expression(); self.expect(";"); return ExprStmt(value)
    def expression(self, minimum=0) -> Expr:
        if self.accept("-"): left = Binary(Literal(0, "int"), "-", self.expression(30))
        elif self.accept("("): left = self.expression(); self.expect(")")
        elif self.current.kind in {"INT", "FLOAT", "BYTE", "STRING"} or self.current.text in {"true", "false"}:
            token = self.current; self.i += 1
            if token.kind == "INT": left = Literal(int(token.text), "int")
            elif token.kind == "FLOAT": left = Literal(float(token.text), "float")
            elif token.kind == "BYTE": left = Literal(int(token.text, 2), "byte")
            elif token.kind == "STRING": left = Literal(ast.literal_eval(token.text), "str")
            else: left = Literal(token.text == "true", "bool")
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
        precedence = {"+": 10, "-": 10, "*": 20, "/": 20, "//": 20}
        while precedence.get(self.current.text, -1) >= minimum:
            op = self.current.text; self.i += 1
            left = Binary(left, op, self.expression(precedence[op] + 1))
        return left


class Compiler:
    def __init__(self, source: str):
        self.functions = Parser(source).parse()
        self.by_signature: dict[tuple[str, tuple[str, ...]], Function] = {}
        self.expression_types: dict[int, str] = {}
    def compile(self) -> "Program":
        for fn in self.functions:
            key = (fn.name, tuple(t for _, t in fn.params))
            if key in self.by_signature: raise LangError(f"重复函数：{fn.name}{key[1]}")
            self.by_signature[key] = fn
        for fn in self.functions: self.check_function(fn)
        return Program(self.functions, self.by_signature, self.expression_types)
    def check_function(self, fn: Function):
        env = dict(fn.params)
        returned = False
        for stmt in fn.body:
            if isinstance(stmt, VarDecl):
                if stmt.name in env: raise LangError(f"{fn.name}: 变量 {stmt.name} 重复定义")
                if stmt.value and not assignable(self.expr_type(stmt.value, env), stmt.type): raise LangError(f"{fn.name}: 无法赋值给 {stmt.name}:{stmt.type}")
                env[stmt.name] = stmt.type
            elif isinstance(stmt, Assign):
                if stmt.name not in env: raise LangError(f"{fn.name}: 未定义变量 {stmt.name}")
                if not assignable(self.expr_type(stmt.value, env), env[stmt.name]): raise LangError(f"{fn.name}: 给 {stmt.name} 的赋值类型不匹配")
            elif isinstance(stmt, Return):
                if stmt.value is None: raise LangError(f"{fn.name}: {fn.return_type} 函数不能空 return")
                if not assignable(self.expr_type(stmt.value, env), fn.return_type): raise LangError(f"{fn.name}: return 类型与 {fn.return_type} 不匹配")
                returned = True
            else: self.expr_type(stmt.value, env)
        if not returned: raise LangError(f"{fn.name}: 每个函数都必须有 return 值")
    def expr_type(self, expr: Expr, env: dict[str, str]) -> str:
        if isinstance(expr, Literal):
            typ = expr.type
            if typ == "int" and not INT_MIN <= expr.value <= INT_MAX:
                raise LangError("int 超出 -2^32 到 2^32 的范围")
            if typ == "str" and len(expr.value) > 512:
                raise LangError("字符串超过 512 个字符")
        elif isinstance(expr, Name):
            if expr.name not in env: raise LangError(f"未定义变量 {expr.name}")
            typ = env[expr.name]
        elif isinstance(expr, Call):
            types = tuple(self.expr_type(a, env) for a in expr.args)
            fn = self.by_signature.get((expr.name, types))
            if not fn: raise LangError(f"没有匹配的重载：{expr.name}{types}")
            typ = fn.return_type
        else:
            lt, rt = self.expr_type(expr.left, env), self.expr_type(expr.right, env)
            if expr.op == "+" and lt == rt == "str": typ = "str"
            elif lt in NUMERIC and rt in NUMERIC: typ = "float" if "float" in (lt, rt) or expr.op == "/" else "int"
            else: raise LangError(f"运算符 {expr.op} 不支持 {lt} 和 {rt}")
        self.expression_types[id(expr)] = typ; return typ


def assignable(source: str, target: str) -> bool:
    return source == target or (source == "int" and target == "float")


class ReturnSignal(Exception):
    def __init__(self, value): self.value = value


class Program:
    def __init__(self, functions, signatures, types): self.functions, self.signatures, self.types = functions, signatures, types
    def symbols(self): return {fn.symbol: fn for fn in self.functions}
    def call(self, name: str, args: list[Any], arg_types: list[str] | None = None):
        types = tuple(arg_types or [runtime_type(v) for v in args])
        fn = self.signatures.get((name, types))
        if not fn: raise LangError(f"没有匹配的重载：{name}{types}")
        env = dict(zip((n for n, _ in fn.params), args))
        try:
            for stmt in fn.body: self.execute(stmt, env)
        except ReturnSignal as result: return result.value
        raise LangError(f"函数 {name} 没有返回")
    def execute(self, stmt, env):
        if isinstance(stmt, VarDecl): env[stmt.name] = self.eval(stmt.value, env) if stmt.value else None
        elif isinstance(stmt, Assign): env[stmt.name] = self.eval(stmt.value, env)
        elif isinstance(stmt, Return): raise ReturnSignal(self.eval(stmt.value, env))
        else: self.eval(stmt.value, env)
    def eval(self, expr, env):
        if isinstance(expr, Literal): return expr.value
        if isinstance(expr, Name): return env[expr.name]
        if isinstance(expr, Call):
            values = [self.eval(a, env) for a in expr.args]
            return self.call(expr.name, values, [self.types[id(a)] for a in expr.args])
        left, right = self.eval(expr.left, env), self.eval(expr.right, env)
        if expr.op == "+": value = left + right
        elif expr.op == "-": value = left - right
        elif expr.op == "*": value = left * right
        elif expr.op == "/": value = left / right
        else: value = left % right
        if isinstance(value, str) and len(value) > 512: raise LangError("字符串超过 512 个字符")
        if isinstance(value, int) and not INT_MIN <= value <= INT_MAX: raise LangError("int 超出范围")
        return value


def runtime_type(value):
    if type(value) is bool: return "bool"
    if type(value) is int: return "int"
    if type(value) is float: return "float"
    if type(value) is str: return "str"
    raise LangError(f"不支持的运行时值 {value!r}")


def compile_source(source: str) -> Program:
    return Compiler(source).compile()
