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
    r"(?P<BYTE>0b[01]+)|(?P<INT>\d+)|(?P<STRING>\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*')|"
    r"(?P<ID>[A-Za-z_][A-Za-z_0-9]*)|(?P<OP>//|[+*/%=:\-,;(){}\[\].])"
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
class Function:
    name: str; return_type: str; params: list[tuple[str, str]]; body: list[Any]
    visibility: str = "public"; owner: str | None = None; native: str | None = None
    @property
    def symbol(self) -> str:
        base = "_F" + self.name + "".join(type_code(t) for _, t in self.params) + type_code(self.return_type)
        return f"_C{self.owner}@{base}" if self.owner else base

@dataclass
class ClassDecl:
    name: str; members: list[VarDecl]; methods: list[Function]; visibility: str = "public"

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
        self.expect("{"); body = []
        while self.current.text != "}":
            if self.current.kind == "EOF": self.error("函数体缺少 '}'")
            body.append(self.statement())
        self.expect("}"); return Function(name, ret, params, body, visibility)
    def variable_decl(self) -> VarDecl:
        self.expect("value"); name = self.ident(); self.expect(":")
        visibility = "public"
        if self.current.text in {"public", "private"}: visibility = self.ident()
        const = self.accept("const"); typ = self.type_name()
        value = self.expression() if self.accept("=") else None
        self.expect(";"); return VarDecl(name, typ, value, const, visibility)
    def statement(self):
        if self.current.text == "value": return self.variable_decl()
        if self.accept("return"):
            value = None if self.current.text == ";" else self.expression()
            self.expect(";"); return Return(value)
        target = self.expression()
        if self.accept("="):
            if not isinstance(target, (Name, Member, Index)): self.error("赋值左侧必须是变量、成员或数组元素")
            value = self.expression(); self.expect(";"); return Assign(target, value)
        self.expect(";"); return ExprStmt(target)
    def expression(self, minimum=0) -> Expr:
        if self.accept("-"): left = Binary(Literal(0, "int"), "-", self.expression(30))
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
        precedence = {"+": 10, "-": 10, "*": 20, "/": 20, "//": 20, "%": 20}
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
        self.classes.extend([ClassDecl("string", [], string_methods), ClassDecl("file", [], file_methods)])
    def compile(self) -> "Program":
        for fn in self.functions:
            key = ((fn.owner + "." if fn.owner else "") + fn.name, tuple(canonical_type(t) for _, t in fn.params))
            if key in self.by_signature: raise LangError(f"重复函数：{fn.name}{key[1]}")
            self.by_signature[key] = fn
        for fn in self.functions: self.check_function(fn)
        return Program(self.functions, self.by_signature, self.expression_types, self.class_table, self.imports, self.exported)
    def check_function(self, fn: Function):
        if fn.native: return
        env = {name: canonical_type(typ) for name, typ in fn.params}
        consts: set[str] = set()
        if fn.owner:
            env["self"] = fn.owner
            for member in self.class_table[fn.owner].members:
                env[member.name] = canonical_type(member.type)
        returned = False
        for stmt in fn.body:
            if isinstance(stmt, VarDecl):
                if stmt.name in env: raise LangError(f"{fn.name}: 变量 {stmt.name} 重复定义")
                target = canonical_type(stmt.type)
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
                init = self.by_signature.get((expr.name + ".init", types))
                if not init: raise LangError(f"空间 {expr.name} 没有匹配的 init{types}")
                typ = expr.name
                self.expression_types[id(expr)] = typ; return typ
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
    return canonical_type(source) == canonical_type(target) or (source == "int" and target == "float")


class ReturnSignal(Exception):
    def __init__(self, value): self.value = value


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
        else: self.eval(stmt.value, env)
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
    if type(value) is list:
        if not value: raise LangError("无法推断空数组的运行时类型")
        return runtime_type(value[0]) + "[]"
    if type(value) is dict and "__class__" in value: return value["__class__"]
    raise LangError(f"不支持的运行时值 {value!r}")


def compile_source(source: str) -> Program:
    return Compiler(source).compile()
