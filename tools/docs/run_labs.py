"""Run the documentation experiments without executing stale compiler output."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def run(command, timeout):
    return subprocess.run(command, capture_output=True, text=True, encoding='utf-8',
                          errors='replace', timeout=timeout, shell=False,
                          creationflags=subprocess.CREATE_NO_WINDOW if os.name == 'nt' else 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bin', type=Path, default=ROOT / 'src/dist/bin')
    parser.add_argument('--mode', choices=('vm', 'mixed'), default='vm')
    parser.add_argument('--case', help='Run one experiment ID, including its bad and fixed variants')
    parser.add_argument('--timeout', type=int, default=10)
    parser.add_argument('--aot-assembly', action='store_true', help='Also lower supported fixed cases to native assembly')
    args = parser.parse_args()
    if args.timeout < 1:
        parser.error('--timeout must be positive')
    manifest = json.loads((ROOT / 'docs/labs/manifest.json').read_text(encoding='utf-8'))
    cases = [case for case in manifest['cases'] if not args.case or case['id'] == args.case]
    if not cases:
        parser.error('unknown experiment ID')
    suffix = '.exe' if os.name == 'nt' else ''
    compiler, runner = [args.bin.resolve() / (name + suffix) for name in ('axiomc', 'axiom')]
    if not compiler.is_file() or not runner.is_file():
        parser.error('SDK tools not found; pass --bin with a built SDK bin directory')
    aot = args.bin.resolve() / ('axiom-aot' + suffix)
    if args.aot_assembly and not aot.is_file():
        parser.error('axiom-aot not found')
    checks = 0
    aot_checks = 0
    with tempfile.TemporaryDirectory(prefix='axiom-doc-labs-') as temporary:
        for case in cases:
            for variant in ('bad', 'fixed'):
                spec = case[variant]
                source = (ROOT / 'docs/labs' / spec['file']).resolve()
                if source.parent != (ROOT / 'docs/labs').resolve():
                    raise RuntimeError('experiment source escaped docs/labs')
                output = Path(temporary) / (case['id'] + '-' + variant + '.axbin')
                compiled = run([str(compiler), str(source), '-o', str(output)], args.timeout)
                text = compiled.stdout + compiled.stderr
                if spec['stage'] == 'compile':
                    if compiled.returncode != 1 or spec['message'] not in text:
                        raise RuntimeError(f"{case['id']} {variant}: unexpected compiler result\n{text}")
                else:
                    if compiled.returncode != 0 or not output.is_file():
                        raise RuntimeError(f"{case['id']} {variant}: compilation failed\n{text}")
                    command = [str(runner)] + (['--vm'] if args.mode == 'vm' else []) + [str(output)]
                    executed = run(command, args.timeout)
                    text = executed.stdout + executed.stderr
                    if executed.returncode != spec['exit'] or spec.get('message', '') not in text:
                        raise RuntimeError(f"{case['id']} {variant}: unexpected runtime result {executed.returncode}\n{text}")
                    if args.aot_assembly and variant == 'fixed' and spec.get('native', True):
                        assembly = output.with_suffix('.asm')
                        lowered = run([str(aot), str(output), '--asm', '-o', str(assembly)], args.timeout)
                        if lowered.returncode != 0 or not assembly.is_file() or not assembly.stat().st_size:
                            raise RuntimeError(f"{case['id']}: native lowering failed\n{lowered.stdout}{lowered.stderr}")
                        aot_checks += 1
                checks += 1
                print(f"PASS {case['id']} {variant}: {spec['stage']}")
    print(f'Documentation experiments passed: {checks} checks ({args.mode}), {aot_checks} native assembly checks')


if __name__ == '__main__':
    main()
