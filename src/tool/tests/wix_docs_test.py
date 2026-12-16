import contextlib
import io
from pathlib import Path
import runpy
import tempfile


sdk = Path(__file__).resolve().parents[2]
collect_files = runpy.run_path(str(sdk / "generate_wix_v3.py"))["collect_files"]
with tempfile.TemporaryDirectory() as directory:
    base = Path(directory)
    binary = base / "dist/bin/axiom.exe"
    binary.parent.mkdir(parents=True)
    binary.touch()
    patterns = ["*", "?^dist/docs/**/*"]
    config = base / "build.json"
    output = base / "dist/wix/axiom.wxs"
    diagnostics = io.StringIO()
    with contextlib.redirect_stderr(diagnostics):
        assert collect_files(binary.parent, patterns, config, output, base)[0] == [Path("axiom.exe")]
    assert not diagnostics.getvalue()
    guide = base / "dist/docs/html/_sources/index.rst.txt"
    guide.parent.mkdir(parents=True)
    guide.touch()
    _, files = collect_files(binary.parent, patterns, config, output, base)
    assert files[guide.relative_to(base)] == guide
