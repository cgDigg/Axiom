"""Exercise Linux setup without changing packages or contacting repositories."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]

@unittest.skipUnless(shutil.which('bash') and os.name != 'nt', 'Linux Bash required')
class LinuxSetupTests(unittest.TestCase):
    def run_setup(self, missing='', old='', broken=False):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            versions = {'cmake':'3.28.3', 'ctest':'3.28.3', 'ninja':'1.11.1',
                        'git':'2.43.0', 'make':'4.3', 'as':'2.42', 'ld':'2.42',
                        'tar':'1.35', 'curl':'8.5.0', 'python3':'3.12.3', 'pwsh':'7.4.0', 'c++':'13.3.0'}
            for tool, version in versions.items():
                text = '#!/bin/bash\n'
                if tool == 'python3':
                    text += 'if [[ "$1" == -c ]]; then exit 0; fi\n'
                if tool == 'c++':
                    text += f'if [[ "$1" != --version ]]; then cat >/dev/null; exit {int(broken)}; fi\n'
                text += f'echo "{tool} {"0.1" if tool == old else version}"\n'
                (root/tool).write_text(text)
                (root/tool).chmod(0o755)
            (root/'apt-get').write_text('#!/bin/bash\necho "$*" >> "$TEST_APT_LOG"\ntouch "$TEST_INSTALLED"\n')
            (root/'apt-get').chmod(0o755)
            env = os.environ.copy()
            env.update(PATH=str(root)+':'+env['PATH'], TEST_APT_LOG=str(root/'apt.log'),
                       TEST_INSTALLED=str(root/'installed'))
            # Simulate absence until the mocked package install has completed.
            prelude = root/'env.sh'
            prelude.write_text('command() { if [[ "$1" == -v && "$2" == "'+missing+'" && ! -e "$TEST_INSTALLED" ]]; then return 1; fi; builtin command "$@"; }\n')
            env['BASH_ENV'] = str(prelude)
            result = subprocess.run(['bash',str(ROOT/'tools/ci/setup-linux.sh')], env=env, text=True, capture_output=True)
            calls = (root/'apt.log').read_text() if (root/'apt.log').exists() else ''
            return result, calls

    def test_complete_environment_never_installs(self):
        result, calls = self.run_setup()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(calls, '')
        self.assertIn('no installation', result.stdout)

    def test_only_missing_package_is_installed(self):
        result, calls = self.run_setup(missing='ninja')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(calls.splitlines(), ['update','install -y --no-install-recommends ninja-build'])

    def test_incompatible_tool_fails_without_installing(self):
        result, calls = self.run_setup(old='cmake')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('incompatible', result.stderr)
        self.assertEqual(calls, '')

    def test_broken_cpp20_compiler_fails_without_installing(self):
        result, calls = self.run_setup(broken=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('C++20', result.stderr)
        self.assertEqual(calls, '')
