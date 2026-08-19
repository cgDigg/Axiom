import argparse
import json
from pathlib import Path
from lang import LangError, VirtualMachine, build_bytecode, compile_source


def main() -> int:
    parser = argparse.ArgumentParser(description="语言编译器与运行时")
    parser.add_argument("file", type=Path)
    parser.add_argument("--check", action="store_true", help="只进行语法和类型检查")
    parser.add_argument("--entry", default="main", help="入口函数，默认 main")
    parser.add_argument("args", nargs="*", help="JSON 格式的入口参数")
    ns = parser.parse_args()
    try:
        program = compile_source(ns.file.read_text(encoding="utf-8"))
        if ns.check:
            print("检查通过")
            for symbol in program.symbols(): print(symbol)
        else:
            args = [json.loads(value) for value in ns.args]
            result = VirtualMachine(build_bytecode(program)).call_entry(ns.entry, args)
            if result is not None: print(result)
        return 0
    except (LangError, OSError, json.JSONDecodeError) as exc:
        print(f"错误: {exc}")
        return 1


if __name__ == "__main__": raise SystemExit(main())
