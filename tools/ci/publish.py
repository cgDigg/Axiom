"""Explicit, tagged publication of SDKs already validated by the build jobs."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
from urllib.error import HTTPError
from urllib.request import Request, urlopen
import zipfile

ROOT = Path(__file__).resolve().parents[2]


def assets(directory: Path, tag: str, commit: str) -> list[Path]:
    version = re.search(r'#define VERSION "([^"]+)"',
                        (ROOT / 'src/include/axiom/config.hpp').read_text(encoding='utf-8'))
    if not version or tag != 'v' + version[1] or not re.fullmatch(r'v\d+\.\d+\.\d+', tag):
        raise ValueError('Release tag must match the existing SDK VERSION macro')
    files = []
    for platform in ('linux', 'windows'):
        extension = 'zip' if platform == 'windows' else 'tar.gz'
        matches = list(directory.rglob(f'axiom-{platform}-x64-Release.{extension}'))
        if len(matches) != 1:
            raise ValueError(f'Expected exactly one validated {platform} Release SDK')
        if platform == 'windows':
            with zipfile.ZipFile(matches[0]) as archive:
                info = json.loads(archive.read('build-info.json').decode('utf-8-sig'))
        else:
            with tarfile.open(matches[0], 'r:gz') as archive:
                stream = archive.extractfile('./build-info.json')
                if stream is None:
                    raise ValueError('Missing SDK build metadata')
                info = json.loads(stream.read().decode('utf-8-sig'))
        if (info.get('version') != version[1] or info.get('configuration') != 'Release'
                or info.get('platform') != platform or info.get('architecture') != 'x64'
                or not commit or info.get('commit') != commit):
            raise ValueError(f'SDK provenance mismatch: {matches[0].name}')
        files.append(matches[0])
    checksum = directory / 'SHA256SUMS.txt'
    checksum.write_text(''.join(f'{hashlib.sha256(file.read_bytes()).hexdigest()}  {file.name}\n'
                                for file in files), encoding='utf-8')
    return files + [checksum]


def gitlab(files: list[Path], tag: str) -> None:
    if os.environ.get('CI_COMMIT_REF_PROTECTED') != 'true':
        raise ValueError('GitLab publication requires a protected tag')
    project = os.environ['CI_PROJECT_ID']
    if not project.isdecimal():
        raise ValueError('Invalid GitLab project ID')
    base = os.environ['CI_API_V4_URL'].rstrip('/') + f'/projects/{project}'
    headers = {'JOB-TOKEN': os.environ['CI_JOB_TOKEN']}

    def request(url: str, method: str = 'GET', data: bytes | None = None,
                content_type: str = 'application/octet-stream') -> None:
        with urlopen(Request(url, data=data, method=method,
                             headers={**headers, 'Content-Type': content_type}), timeout=120):
            pass

    try:
        request(base + '/releases/' + tag)
    except HTTPError as error:
        if error.code != 404:
            raise
    else:
        raise ValueError('Release already exists; refusing to replace published assets')
    links = []
    for file in files:
        url = base + f'/packages/generic/axiom/{tag}/{file.name}'
        request(url, 'PUT', file.read_bytes())
        links.append({'name': file.name, 'url': url, 'link_type': 'package'})
    payload = {'name': f'Axiom {tag}', 'tag_name': tag,
               'description': 'Validated Windows/Linux x64 Release SDKs. See SHA256SUMS.txt.',
               'assets': {'links': links}}
    request(base + '/releases', 'POST', json.dumps(payload).encode(), 'application/json')


def main() -> None:
    provider, directory = sys.argv[1:]
    if provider not in ('github', 'gitlab'):
        raise ValueError('Provider must be github or gitlab')
    tag = os.environ.get('GITHUB_REF_NAME' if provider == 'github' else 'CI_COMMIT_TAG', '')
    commit = os.environ.get('GITHUB_SHA' if provider == 'github' else 'CI_COMMIT_SHA', '')
    files = assets(Path(directory), tag, commit)
    if provider == 'github':
        subprocess.run(['gh', 'release', 'create', tag, *(str(file) for file in files),
                        '--verify-tag', '--generate-notes'], check=True)
    else:
        gitlab(files, tag)


if __name__ == '__main__':
    main()
