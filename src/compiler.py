"""Compile a source file into a .lbc binary bytecode file."""
import argparse
import re
import shutil
from pathlib import Path

from bytecode import BytecodeError, write_bytecode
from lang import LangError, compile_source


IMPORT_RE = re.compile(r"(?m)^\s*import\s+([A-Za-z_][A-Za-z_0-9]*)\s*;\s*$")
EXPORT_RE = re.compile(r"(?m)^\s*export\s*;?\s*$")


def _strip_directives(source: str) -> str:
    return EXPORT_RE.sub("", IMPORT_RE.sub("", source))


def _namespace_static(source: str, library: str) -> str:
    """Keep file-local helpers usable inside a library but invisible by their public name."""
    names = re.findall(r"\b(?:func|function)\s+([A-Za-z_][A-Za-z_0-9]*)\s*:\s*static\b", source)
    for name in names:
        source = re.sub(
            rf"\b(func|function)(\s+){re.escape(name)}(?=\s*:)",
            rf"\1\2__{library}_{name}",
            source,
        )
        source = re.sub(rf"\b{re.escape(name)}\s*\(", f"__{library}_{name}(", source)
    public_classes = set(re.findall(r"\bpublic\s+class\s+([A-Za-z_][A-Za-z_0-9]*)", source))
    all_classes = set(re.findall(r"\b(?:public\s+|private\s+|static\s+)?class\s+([A-Za-z_][A-Za-z_0-9]*)", source))
    for name in all_classes - public_classes:
        source = re.sub(rf"\b{re.escape(name)}\b", f"__{library}_{name}", source)
    return source


def _find_library(name: str, current: Path, search_paths: list[Path]) -> Path:
    for directory in [current, *search_paths]:
        candidate = directory / f"{name}.lang"
        if candidate.is_file(): return candidate.resolve()
    raise LangError(f"找不到库 {name}.lang")


def _symbol_text(program, public_classes: set[str] | None = None) -> str:
    lines = []
    for fn in program.functions:
        if fn.visibility != "public" or fn.native: continue
        name = f"{fn.owner}.{fn.name}" if fn.owner else fn.name
        params = ",".join(typ for _, typ in fn.params)
        lines.append(f"{name}|函数|{fn.symbol}|{fn.return_type}|{params}")
    for item in program.classes.values():
        allowed = item.visibility == "public" if public_classes is None else item.name in public_classes
        if allowed and item.name not in {"string", "file"}:
            lines.append(f"{item.name}|空间|_C{item.name}|{item.name}|")
    return "\n".join(lines) + ("\n" if lines else "")


def _load_dependencies(source: str, source_path: Path, search_paths: list[Path], stack=None):
    stack = set() if stack is None else stack
    merged, libraries, uses_std = [], [], "std" in IMPORT_RE.findall(source)
    for name in IMPORT_RE.findall(source):
        if name == "std": continue
        path = _find_library(name, source_path.parent, search_paths)
        if path in stack: raise LangError(f"检测到循环导入：{path.name}")
        library_source = path.read_text(encoding="utf-8")
        if not EXPORT_RE.search(library_source): raise LangError(f"库 {path.name} 缺少文件头 export")
        child_source, child_libs, child_std = _load_dependencies(library_source, path, search_paths, stack | {path})
        library_program = compile_source(("import std;\n" if child_std else "") + child_source + "\n" + _strip_directives(library_source))
        write_bytecode(library_program, path.with_suffix(".lbc"))
        public_classes = set(re.findall(r"\bpublic\s+class\s+([A-Za-z_][A-Za-z_0-9]*)", library_source))
        path.with_suffix(".symbol").write_text(_symbol_text(library_program, public_classes), encoding="utf-8")
        merged.extend([child_source, _namespace_static(_strip_directives(library_source), name)])
        libraries.extend(child_libs + [(name, path.with_suffix(".lbc"))])
        uses_std |= child_std
    return "\n".join(merged), libraries, uses_std


def main() -> int:
    parser = argparse.ArgumentParser(description="将语言源文件编译为二进制字节码")
    parser.add_argument("input", type=Path, help="源文件")
    parser.add_argument("-o", "--output", type=Path, help="输出文件（默认同名 .lbc）")
    parser.add_argument("-I", "--library-path", action="append", type=Path, default=[], help="附加库搜索目录，可重复指定")
    ns = parser.parse_args()
    output = ns.output or ns.input.with_suffix(".lbc")
    try:
        source_path = ns.input.resolve()
        source = source_path.read_text(encoding="utf-8")
        dependencies, libraries, uses_std = _load_dependencies(source, source_path, [item.resolve() for item in ns.library_path])
        merged = ("import std;\n" if uses_std else "") + dependencies + "\n" + _strip_directives(source)
        program = compile_source(merged)
        program.imports = IMPORT_RE.findall(source)
        program.exported = bool(EXPORT_RE.search(source))
        write_bytecode(program, output)
        if program.exported or EXPORT_RE.search(source):
            public_classes = set(re.findall(r"\bpublic\s+class\s+([A-Za-z_][A-Za-z_0-9]*)", source))
            output.with_suffix(".symbol").write_text(_symbol_text(program, public_classes), encoding="utf-8")
        for name, library_binary in libraries:
            destination = output.parent / f"{name}.lbc"
            if library_binary.resolve() != destination.resolve(): shutil.copy2(library_binary, destination)
        print(f"已生成 {output}（{output.stat().st_size} 字节）")
        return 0
    except (OSError, LangError, BytecodeError) as exc:
        print(f"编译错误: {exc}")
        return 1


if __name__ == "__main__": raise SystemExit(main())
