"""Compile a source file into a .lbc binary bytecode file."""
import argparse
from pathlib import Path

from bytecode import BytecodeError, write_bytecode
from lang import LangError, compile_source


def main() -> int:
    parser = argparse.ArgumentParser(description="将语言源文件编译为二进制字节码")
    parser.add_argument("input", type=Path, help="源文件")
    parser.add_argument("-o", "--output", type=Path, help="输出文件（默认同名 .lbc）")
    ns = parser.parse_args()
    output = ns.output or ns.input.with_suffix(".lbc")
    try:
        source = ns.input.read_text(encoding="utf-8")
        program = compile_source(source)
        write_bytecode(program, output)
        print(f"已生成 {output}（{output.stat().st_size} 字节）")
        return 0
    except (OSError, LangError, BytecodeError) as exc:
        print(f"编译错误: {exc}")
        return 1


if __name__ == "__main__": raise SystemExit(main())
