#!/usr/bin/env bash
set -euo pipefail
root="$1"
bash -n "$root/build.sh" "$root/src/build.sh"
bash "$root/build.sh" --check
bash "$root/build.sh" --config Debug --check
bash "$root/build.sh" --config Release --check
bash "$root/build.sh" --debug --check
bash "$root/build.sh" --release --check
bash "$root/build.sh" --notest --check
if bash "$root/build.sh" --debug --release --check >/dev/null 2>&1; then
    printf 'Build script accepted conflicting modes\n' >&2
    exit 1
fi
if bash "$root/build.sh" --config invalid --check >/dev/null 2>&1; then
    printf 'Build script accepted invalid configuration\n' >&2
    exit 1
fi
if bash "$root/src/build.sh" 0 >/dev/null 2>&1; then
    printf 'Build script accepted zero jobs\n' >&2
    exit 1
fi
fixture="$(mktemp -d "${TMPDIR:-/tmp}/axiom-notest.XXXXXXXX")"
trap 'rm -r -- "$fixture"' EXIT
mkdir "$fixture/tools" "$fixture/src" "$fixture/bin"
cp "$root/tools/build-common.sh" "$root/tools/build-options.sh" "$root/tools/build-cache.sh" "$root/tools/build-cache-version.txt" "$fixture/tools/"
cat > "$fixture/bin/cmake" <<'EOF'
#!/usr/bin/env bash
case "$1" in
    --build) mkdir -p "$2"; printf 'build\n' >> "$AXIOM_TEST_STAGES" ;;
    --install) printf 'install\n' >> "$AXIOM_TEST_STAGES" ;;
esac
EOF
cat > "$fixture/bin/ctest" <<'EOF'
#!/usr/bin/env bash
printf 'test\n' >> "$AXIOM_TEST_STAGES"
EOF
chmod +x "$fixture/bin/cmake" "$fixture/bin/ctest"
export AXIOM_TEST_STAGES="$fixture/stages"
export AXIOM_BUILD_SYSTEM=cmake
export PATH="$fixture/bin:$PATH"
bash "$fixture/tools/build-common.sh" --notest
[[ "$(cat "$AXIOM_TEST_STAGES")" == $'build\ninstall' ]]
: > "$AXIOM_TEST_STAGES"
bash "$fixture/tools/build-common.sh"
[[ "$(cat "$AXIOM_TEST_STAGES")" == $'build\ntest\ninstall' ]]
printf 'Bash build scripts passed\n'
bash "$root/tools/tests/build-selection-test.sh"
