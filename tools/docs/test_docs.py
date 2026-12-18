"""Regression checks for the documentation inventory and executable experiment sources."""
from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('axiom_diagnostics', ROOT / 'tools/docs/diagnostics.py')
diagnostics = importlib.util.module_from_spec(spec)
spec.loader.exec_module(diagnostics)


class DiagnosticInventoryTests(unittest.TestCase):
    def test_relocated_tool_diagnostics_keep_legacy_ids(self):
        import hashlib
        for entry in diagnostics.inventory():
            if entry['source'].startswith('src/tool/'):
                key = (entry['source'].replace('src/tool/', 'src/tools/', 1),
                       entry['emitter'], entry['expression'])
                expected = 'DX-' + hashlib.sha256('\0'.join(key).encode()).hexdigest()[:10].upper()
                self.assertEqual(entry['id'], expected)

    def test_sources_and_generated_reference_match(self):
        data = json.loads((ROOT / 'docs/diagnostics.json').read_text(encoding='utf-8'))
        self.assertEqual(data['schema'], 1)
        self.assertEqual(data['entries'], diagnostics.inventory())
        self.assertEqual(diagnostics.render(data['entries']),
                         (ROOT / 'docs/rst/diagnostic-reference.rst').read_text(encoding='utf-8'))
        self.assertGreater(len(data['entries']), 700)
        self.assertEqual(len({entry['id'] for entry in data['entries']}), len(data['entries']))
        for entry in data['entries']:
            self.assertTrue(entry['reason'] and entry['fix'])
            self.assertTrue((ROOT / entry['source']).is_file())
            self.assertGreater(entry['line'], 0)

    def test_relocated_diagnostic_identity(self):
        identity = diagnostics.diagnostic_source_identity
        self.assertEqual(identity('src/src/cpp/language/compiler.cpp', '', 0),
                         'src/src/cpp/language.cpp')
        self.assertEqual(identity('src/src/cpp/vm/vm_execute.cpp', '', 0),
                         'src/src/cpp/language.cpp')
        self.assertEqual(identity('src/src/cpp/aot/aot_native.cpp', '', 0),
                         'src/src/cpp/aot_native.cpp')
        text = 'class parser\nnamespace language_detail {'
        self.assertEqual(identity('src/src/cpp/language/class.cpp', text, 0),
                         'src/src/cpp/language.cpp')
        self.assertEqual(identity('src/src/cpp/language/class.cpp', text, len(text)),
                         'src/src/cpp/declaration_moves.inc')

    def test_cpp_comments_raw_strings_and_helpers(self):
        with tempfile.TemporaryDirectory(prefix='axiom-doc-inventory-') as temporary:
            root = Path(temporary)
            directory = root / 'src/src/cpp'
            directory.mkdir(parents=True)
            source = directory / 'sample.cpp'
            text = '''
// throw SourceError("comment must not be indexed");
/* require(false, "comment must not be indexed either"); */
const char *example = R"tag(throw SourceError("raw literal is not code"))tag";
void error(std::string_view message) const;
void require(bool ok, const char *message) { throw SourceError(message); }
throw SourceError("real failure: " + name);
fail(function, pc, "native instruction failed");
require(ok && name == "not the message", "required message");
condition ? throw SourceError("first branch") : throw SourceError("second branch");
write_error(output, capacity, "C ABI fallback");
error_text = "system failure";
'''
            source.write_text(text, encoding='utf-8')
            entries = diagnostics.inventory(root)
            patterns = [entry['pattern'] for entry in entries]
            self.assertEqual(len(entries), 8)
            self.assertIn('required message', patterns)
            self.assertIn('first branch', patterns)
            self.assertIn('second branch', patterns)
            self.assertIn('C ABI fallback', patterns)
            self.assertIn('system failure', patterns)
            self.assertFalse(any('not be indexed' in message or 'not code' in message for message in patterns))
            source.write_text('\n' + text, encoding='utf-8')
            moved = diagnostics.inventory(root)
            self.assertEqual([entry['id'] for entry in entries], [entry['id'] for entry in moved])
            self.assertNotEqual(entries[0]['line'], moved[0]['line'])
            source.write_text(text + '\nthrow SourceError("newly added error");', encoding='utf-8')
            self.assertEqual(len(diagnostics.inventory(root)), len(entries) + 1)


class ExperimentDocumentationTests(unittest.TestCase):
    def test_every_source_has_expectations_and_an_exact_documented_copy(self):
        manifest = json.loads((ROOT / 'docs/labs/manifest.json').read_text(encoding='utf-8'))
        self.assertEqual(manifest['schema'], 1)
        self.assertEqual(len(manifest['cases']), 21)
        self.assertEqual(len({case['id'] for case in manifest['cases']}), 21)
        document = (ROOT / 'docs/rst/source-labs.rst').read_text(encoding='utf-8')
        files = set()
        for case in manifest['cases']:
            self.assertTrue(case['explanation'] and case['fix'])
            for variant in ('bad', 'fixed'):
                item = case[variant]
                path = ROOT / 'docs/labs' / item['file']
                self.assertEqual(path.resolve().parent, (ROOT / 'docs/labs').resolve())
                self.assertNotIn(item['file'], files)
                files.add(item['file'])
                self.assertIn(item['stage'], ('compile', 'run'))
                self.assertEqual(item['exit'], 1 if variant == 'bad' else (22 if case['id'] == 'R02' else 42))
                self.assertIn(item['file'], document)
                embedded = '\n'.join('   ' + line if line else ''
                                     for line in path.read_text(encoding='utf-8').splitlines())
                self.assertIn(embedded, document)
                if variant == 'bad':
                    self.assertTrue(item['message'])
        self.assertEqual(files, {path.name for path in (ROOT / 'docs/labs').glob('*.ax')})

    def test_navigation_covers_all_reader_chapters(self):
        index = (ROOT / 'docs/rst/index.rst').read_text(encoding='utf-8')
        for path in (ROOT / 'docs/rst').glob('*.rst'):
            if path.stem not in ('index', 'README'):
                self.assertIn('   ' + path.stem + '\n', index)
        self.assertIn('diagnostic-reference', index)
        self.assertIn('source-labs', index)
        start = (ROOT / 'docs/rst/getting-started.rst').read_text(encoding='utf-8')
        self.assertNotIn('src\\build.bat', start)
        self.assertIn('--release -j 4 --check', start)
        self.assertIn('./build.ps1 --release -j 4 -Check', start)
        self.assertIn('只检查环境，不执行编译和安装', start)
        functions = (ROOT / 'docs/rst/functions.rst').read_text(encoding='utf-8')
        self.assertNotIn('不能用于类方法', functions)
        for name in ('string', 'standard-library', 'os-library', 'bytecode-and-aot'):
            text = (ROOT / f'docs/rst/{name}.rst').read_text(encoding='utf-8')
            self.assertNotIn('AxiomNative', text)


if __name__ == '__main__':
    unittest.main()
