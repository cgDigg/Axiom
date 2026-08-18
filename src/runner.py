"""Execute a compiled .lbc binary bytecode file."""
import argparse
import json
from pathlib import Path

from bytecode import BytecodeError, VirtualMachine, read_bytecode
from lang import LangError


def main() -> int:
    parser = argparse.ArgumentParser(description="运行二进制字节码")
    parser.add_argument("input", type=Path, help=".lbc 字节码文件")
    parser.add_argument("--entry", default="main", help="入口函数（默认 main）")
    parser.add_argument("args", nargs="*", help="JSON 格式参数")
    ns = parser.parse_args()
    try:
        args = [json.loads(item) for item in ns.args]
        bytecode = read_bytecode(ns.input)
        for name in bytecode.get("imports", []):
            if name != "std" and not (ns.input.parent / f"{name}.lbc").is_file():
                raise BytecodeError(f"运行时缺少库 {name}.lbc（必须与主字节码位于同一目录）")
        result = VirtualMachine(bytecode).call_entry(ns.entry, args)
        if result is not None: print(result)
        return 0
    except (OSError, LangError, BytecodeError, json.JSONDecodeError) as exc:
        print(f"运行错误: {exc}")
        return 1


if __name__ == "__main__": raise SystemExit(main())
