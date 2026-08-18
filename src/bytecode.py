"""Portable binary bytecode format and stack virtual machine."""
from __future__ import annotations

import json
import struct
import zlib
from pathlib import Path
from typing import Any

from lang import (
    ArrayLiteral, Assign, Binary, Call, ExprStmt, Function, Index, InitTuple, LangError,
    Literal, Member, MemberCall, Name, Program, Return, VarDecl, INT_MAX, INT_MIN,
    canonical_type, runtime_type,
)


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
            code.append(["LOAD", slots[expr.name]])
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
            if expr.name == "size" and owner.endswith("[]"): code.append(["SIZE"])
            else:
                types = tuple(program.types[id(arg)] for arg in expr.args)
                target = program.signatures[(owner + "." + expr.name, types)]
                code.append(["MCALL", target.symbol, len(expr.args)])
        elif isinstance(expr, Member):
            expression(expr.value); code.append(["GETFIELD", expr.name])
        elif isinstance(expr, Binary):
            expression(expr.left); expression(expr.right)
            code.append([{"+": "ADD", "-": "SUB", "*": "MUL", "/": "DIV", "//": "MOD", "%": "MOD"}[expr.op]])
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

    for stmt in fn.body:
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
        for instruction in fn["code"]:
            if not isinstance(instruction, list) or not instruction: raise BytecodeError("非法指令")
            op = instruction[0]
            try:
                if op == "CONST": stack.append(instruction[2])
                elif op == "LOAD": stack.append(locals_[instruction[1]])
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
        if name == "file.init":
            path = Path(args[0]); path.touch(exist_ok=True); state["path"] = str(path); return 0
        path = Path(state.get("path", ""))
        if not state.get("path"): raise BytecodeError("file 尚未初始化")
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
        raise BytecodeError(f"未知原生成员 {name}")


def _checked(value):
    if type(value) is int and not INT_MIN <= value <= INT_MAX:
        raise BytecodeError("int 超出 -2^32 到 2^32 的范围")
    if type(value) is str and len(value) > 512:
        raise BytecodeError("字符串超过 512 个字符")
    return value
