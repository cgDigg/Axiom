"""Validate both pipeline contracts and publication without contacting providers."""
import importlib.util
import json
import io
import tarfile
import os
from pathlib import Path
import re
import tempfile
import unittest
from unittest.mock import patch
from urllib.error import HTTPError
import zipfile

import yaml

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('publish', ROOT / 'tools/ci/publish.py')
publish = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publish)


class PipelineTests(unittest.TestCase):
    def test_gitlab_platform_tags(self):
        gitlab = yaml.safe_load((ROOT / '.gitlab-ci.yml').read_text())
        self.assertEqual(gitlab['.linux']['tags'], ['linux'])
        self.assertEqual(gitlab['configuration']['extends'], '.linux')
        self.assertIn('.linux', gitlab['sdk:linux']['extends'])
        self.assertEqual(gitlab['sdk:windows']['tags'], ['windows'])
        self.assertEqual(gitlab['publish:release']['tags'], ['linux'])

    def test_platform_matrix_and_permissions(self):
        github = yaml.safe_load((ROOT / '.github/workflows/ci.yml').read_text())
        gitlab = yaml.safe_load((ROOT / '.gitlab-ci.yml').read_text())
        self.assertEqual(github['permissions'], {'contents': 'read'})
        triggers = github.get('on', github.get(True))  # PyYAML's YAML 1.1 treats "on" as true.
        self.assertIn('pull_request', triggers)
        self.assertIn('workflow_dispatch', triggers)
        self.assertEqual(github['jobs']['sdk']['strategy']['matrix']['configuration'], ['Release'])
        self.assertEqual(github['jobs']['sdk']['needs'], 'configuration')
        self.assertIn('workflow_dispatch', github['jobs']['release']['if'])
        self.assertEqual(github['jobs']['release']['needs'], 'sdk')
        self.assertEqual(gitlab['variables']['GIT_SUBMODULE_STRATEGY'], 'none')
        self.assertEqual(gitlab['.sdk']['needs'], ['configuration'])
        self.assertEqual(gitlab['.sdk']['parallel']['matrix'], [{'CONFIGURATION': ['Release']}])
        self.assertIn('junit', gitlab['.sdk']['artifacts']['reports'])
        self.assertEqual(gitlab['publish:release']['rules'][0]['when'], 'manual')
        self.assertIn('CI_COMMIT_REF_PROTECTED', gitlab['publish:release']['rules'][0]['if'])
        self.assertEqual(len(gitlab['publish:release']['needs']), 2)

    def test_single_runner_and_failed_job_diagnostics(self):
        for name in ('.github/workflows/ci.yml', '.gitlab-ci.yml'):
            self.assertIn('tools/ci/run.ps1', (ROOT / name).read_text())
        runner = (ROOT / 'tools/ci/run.ps1').read_text()
        self.assertIn('--output-junit', runner)
        self.assertIn('--no-tests=error', runner)
        self.assertIn('-DCMAKE_COMPILE_WARNING_AS_ERROR=ON', runner)
        self.assertLess(runner.index("Invoke-CiCommand 'test'"), runner.index("Invoke-CiCommand 'install'"))
        self.assertNotIn('--notest', runner)


class PublicationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.directory = Path(self.temp.name)
        self.version = re.search(r'#define VERSION "([^"]+)"',
                                 (ROOT / 'src/include/axiom/config.hpp').read_text())[1]
        for platform in ('windows', 'linux'):
            info = {'version': self.version, 'configuration': 'Release', 'platform': platform,
                    'architecture': 'x64', 'commit': 'test-commit'}
            if platform == 'windows':
                with zipfile.ZipFile(self.directory / f'axiom-{platform}-x64-Release.zip', 'w') as archive:
                    archive.writestr('build-info.json', json.dumps(info))
            else:
                with tarfile.open(self.directory / f'axiom-{platform}-x64-Release.tar.gz', 'w:gz') as archive:
                    body = json.dumps(info).encode()
                    entry = tarfile.TarInfo('./build-info.json')
                    entry.size = len(body)
                    archive.addfile(entry, io.BytesIO(body))

    def tearDown(self):
        self.temp.cleanup()

    def test_validate_assets_and_reject_wrong_tag_commit_missing_platform(self):
        files = publish.assets(self.directory, 'v' + self.version, 'test-commit')
        self.assertEqual(len(files), 3)
        self.assertEqual(len(files[-1].read_text().splitlines()), 2)
        for tag, commit in (('v0.0.0', 'test-commit'), ('v' + self.version, 'other')):
            with self.assertRaises(ValueError):
                publish.assets(self.directory, tag, commit)
        files[0].unlink()
        with self.assertRaises(ValueError):
            publish.assets(self.directory, 'v' + self.version, 'test-commit')

    def test_gitlab_api_order_and_refuse_existing_release(self):
        events = []

        class Response:
            def __enter__(self): return self
            def __exit__(self, *args): pass

        def http(request, **kwargs):
            events.append(request)
            if request.method == 'GET':
                raise HTTPError(request.full_url, 404, 'missing', {}, None)
            return Response()

        environment = {'CI_COMMIT_REF_PROTECTED': 'true', 'CI_PROJECT_ID': '42',
                       'CI_API_V4_URL': 'https://gitlab.example/api/v4', 'CI_JOB_TOKEN': 'test-token'}
        files = publish.assets(self.directory, 'v' + self.version, 'test-commit')
        with patch.dict(os.environ, environment), patch.object(publish, 'urlopen', http):
            publish.gitlab(files, 'v' + self.version)
        self.assertEqual([event.method for event in events], ['GET', 'PUT', 'PUT', 'PUT', 'POST'])
        links = json.loads(events[-1].data)['assets']['links']
        self.assertEqual(len(links), 3)
        with patch.dict(os.environ, environment), patch.object(publish, 'urlopen', return_value=Response()):
            with self.assertRaises(ValueError):
                publish.gitlab(files, 'v' + self.version)

    def test_unprotected_or_failed_upload_never_creates_release(self):
        files = publish.assets(self.directory, 'v' + self.version, 'test-commit')
        with patch.dict(os.environ, {'CI_COMMIT_REF_PROTECTED': 'false'}), patch.object(publish, 'urlopen') as http:
            with self.assertRaises(ValueError):
                publish.gitlab(files, 'v' + self.version)
            http.assert_not_called()
        events = []

        def failure(request, **kwargs):
            events.append(request.method)
            raise HTTPError(request.full_url, 404 if request.method == 'GET' else 500, 'failure', {}, None)

        environment = {'CI_COMMIT_REF_PROTECTED': 'true', 'CI_PROJECT_ID': '42',
                       'CI_API_V4_URL': 'https://gitlab.example/api/v4', 'CI_JOB_TOKEN': 'test-token'}
        with patch.dict(os.environ, environment), patch.object(publish, 'urlopen', failure):
            with self.assertRaises(HTTPError):
                publish.gitlab(files, 'v' + self.version)
        self.assertEqual(events, ['GET', 'PUT'])


if __name__ == '__main__':
    unittest.main()
