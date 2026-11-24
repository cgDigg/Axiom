"""Process-level Axiom toolchain throughput; Python is needed only for this benchmark."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess
import tempfile
import time


def workload(statements):
    if statements < 1:
        raise ValueError("statements must be positive")
    lines = []
    expected = 0
    functions = (statements + 99) // 100
    for index in range(functions):
        lines += [f"func work_{index}:int(seed:int){{", "    value x:int=seed;"]
        value = index + 1
        for offset in range(min(100, statements - index * 100)):
            salt = offset % 97 + 1
            lines.append(f"    x=x*3+{salt} & 65535;")
            value = (value * 3 + salt) & 65535
        expected += value
        lines += ["    return x;", "}"]
    lines += ["func main:int(){", "    value total:int=0;"]
    lines += [f"    total=total+work_{i}({i+1});" for i in range(functions)]
    lines += [f"    if total!={expected};{{return 1;}}", "    return 42;", "}"]
    return "\n".join(lines) + "\n"


def invoke(command, expected=0):
    start = time.perf_counter_ns()
    result = subprocess.run([str(x) for x in command], capture_output=True, timeout=180)
    seconds = (time.perf_counter_ns() - start) / 1e9
    if result.returncode != expected or result.stderr:
        raise RuntimeError(f"Command failed: {command!r}\n"
                           f"exit={result.returncode}\n"
                           f"{result.stdout.decode(errors='replace')}\n"
                           f"{result.stderr.decode(errors='replace')}")
    return seconds, result.stdout.decode(errors="replace")


def bytecode_count(listing):
    return len(re.findall(r"^\s*\d+\s+\S+\s+-?\d+\s+-?\d+\s+-?\d+", listing, re.M))


def native_count(assembly):
    # Axiom emits lowercase native instructions with indentation; directives and
    # labels are not counted. MASM data directives are uppercase, GAS start with '.'.
    return len(re.findall(r"^[ \t]+[a-z][a-z0-9]*(?:[ \t]+|$)", assembly, re.M))


def summary(samples, units):
    median = statistics.median(samples)
    return {"samples_seconds": samples, "median_seconds": median,
            "min_seconds": min(samples), "max_seconds": max(samples),
            "units": units, "units_per_second": units / median}


def fingerprint(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def benchmark(bin_dir, sizes, repeats, output, assembler=None):
    if repeats < 1 or not sizes or any(size < 1 for size in sizes):
        raise ValueError("positive sizes and repeat count required")
    suffix = ".exe" if os.name == "nt" else ""
    tools = {name: (bin_dir / (name + suffix)).resolve()
             for name in ("axiomc", "axiom", "axiom-aot", "axbin-as", "axbin-dump")}
    versions = {name: invoke([path, "--version"])[1].strip() for name, path in tools.items()}
    cpu = platform.processor()
    if os.name == "nt":
        import winreg
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                            r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
            cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
    results = {"date": time.strftime("%Y-%m-%d"), "platform": platform.platform(),
               "cpu": cpu, "logical_processors": os.cpu_count(), "python": platform.python_version(),
               "versions": versions, "tool_sha256": {name: fingerprint(path) for name, path in tools.items()},
               "native_assembler": str(assembler) if assembler else None,
               "native_assembler_sha256": fingerprint(assembler) if assembler else None,
               "repeats": repeats, "warmups": 1,
               "timing": "whole process including startup, input, processing and output; warm file cache",
               "rows": []}
    with tempfile.TemporaryDirectory(prefix="axiom-toolchain-benchmark-") as scratch:
        root = Path(scratch)
        for size in sizes:
            source = root / "work.ax"
            binary = root / "work.axbin"
            text = root / "work.axasm"
            rebuilt = root / "rebuilt.axbin"
            assembly = root / ("work.asm" if os.name == "nt" else "work.s")
            obj = root / ("work.obj" if os.name == "nt" else "work.o")
            source.write_text(workload(size), encoding="utf-8", newline="\n")
            compile_cmd = [tools["axiomc"], "--silent", source, "-o", binary]
            invoke(compile_cmd)
            original = fingerprint(binary)
            invoke(compile_cmd + ["/asm"])
            if fingerprint(binary) != original:
                raise RuntimeError("/asm changed bytecode")
            listing = invoke([tools["axbin-dump"], "--silent", binary])[1]
            instructions = bytecode_count(listing)
            if not instructions:
                raise RuntimeError("bytecode instruction count is zero")
            assemble_cmd = [tools["axbin-as"], "--silent", text, "-o", rebuilt]
            invoke(assemble_cmd)
            if fingerprint(rebuilt) != original:
                raise RuntimeError("AXASM round trip changed bytecode")
            invoke([tools["axiom"], "--silent", "--vm", binary], expected=42)
            invoke([tools["axiom"], "--silent", "--vm", rebuilt], expected=42)
            aot_cmd = [tools["axiom-aot"], "--silent", "--asm", binary, "-o", assembly]
            invoke(aot_cmd)
            native_text = assembly.read_text(encoding="utf-8")
            lines = len(source.read_text().splitlines())
            asm_lines = len(native_text.splitlines())
            axasm_lines = len(text.read_text(encoding="utf-8").splitlines())
            asm_instructions = native_count(native_text)
            stages = [("compile", compile_cmd, lines, "source_lines"),
                      ("compile_axasm", compile_cmd + ["/asm"], lines, "source_lines"),
                      ("axasm_assemble", assemble_cmd, instructions, "bytecode_instructions"),
                      ("aot_asm", aot_cmd, instructions, "bytecode_instructions")]
            if assembler:
                native_cmd = ([assembler, "/nologo", "/c", f"/Fo{obj}", assembly]
                              if os.name == "nt" else
                              [assembler, *(["-arch", "x86_64"] if platform.system() == "Darwin" else ["--64"]),
                               assembly, "-o", obj])
                stages.append(("native_assemble", native_cmd, asm_instructions, "native_instructions"))
            # All inputs are prepared before timing. Rotate stage order between
            # rounds to reduce fixed-order drift; keep every raw sample.
            samples = {stage[0]: [] for stage in stages}
            for stage, command, _, _ in stages:
                invoke(command)
            for round_index in range(repeats):
                order = stages[round_index % len(stages):] + stages[:round_index % len(stages)]
                for stage, command, _, _ in order:
                    samples[stage].append(invoke(command)[0])
            for stage, command, units, unit_name in stages:
                row = {"statements": size, "stage": stage, "unit_name": unit_name,
                       "source_lines": lines, "bytecode_instructions": instructions,
                       "asm_lines": asm_lines, "axasm_lines": axasm_lines,
                       "native_instructions": asm_instructions,
                       "source_sha256": fingerprint(source), "bytecode_sha256": original,
                       "command": [str(x).replace(str(root), "<work>") for x in command],
                       **summary(samples[stage], units)}
                if stage == "aot_asm":
                    row["asm_lines_per_second"] = asm_lines / row["median_seconds"]
                if stage == "compile_axasm":
                    row["axasm_lines_per_second"] = axasm_lines / row["median_seconds"]
                results["rows"].append(row)
                print(f"{size:6} {stage:18} {row['median_seconds']:.6f} s "
                      f"{row['units_per_second']:,.0f} {unit_name}/s", flush=True)
            if assembler and (not obj.is_file() or obj.read_bytes().startswith(b"AXIOM_FAKE_OBJECT")):
                raise RuntimeError("native assembler did not produce a real object")
    output.mkdir(parents=True, exist_ok=True)
    (output / "results.json").write_text(json.dumps(results, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    columns = ["statements", "stage", "unit_name", "units", "median_seconds", "min_seconds",
               "max_seconds", "units_per_second", "source_lines", "bytecode_instructions", "asm_lines", "native_instructions"]
    with (output / "results.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=columns, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(results["rows"])
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=Path(__file__).resolve().parents[2] / "src/dist/bin")
    parser.add_argument("--sizes", type=int, nargs="+", default=[1000, 10000, 30000])
    parser.add_argument("--repeats", type=int, default=7)
    parser.add_argument("--assembler", type=Path, help="real ml64/as, never the placeholder axiom-as")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    benchmark(args.bin, args.sizes, args.repeats, args.output, args.assembler)
