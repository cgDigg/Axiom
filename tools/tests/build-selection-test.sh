#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)"
work="$(mktemp -d)"
trap 'rm -r -- "$work"' EXIT
mkdir -p "$work/tools/make" "$work/src" "$work/bin"
cp "$root/tools/build-common.sh" "$work/tools/"
cp "$root/tools/build-options.sh" "$work/tools/"
printf '%s\n' '#!/bin/bash' 'printf "MAKE %s\n" "$*"' > "$work/tools/make/build.sh"
for tool in cmake ctest; do
    cat > "$work/bin/$tool" <<'EOF'
#!/bin/bash
tool="${0##*/}"
printf '%s %s\n' "$tool" "$*" >> "$AXIOM_SELECTION_LOG"
[[ "${AXIOM_SELECTION_FAIL:-}" != "$tool" ]] || exit 19
while [[ $# -gt 0 ]]; do
    if [[ "$1" == -B ]]; then mkdir -p "$2"; fi
    shift
done
EOF
    chmod +x "$work/bin/$tool"
done
export PATH="$work/bin:$PATH"
export AXIOM_SELECTION_LOG="$work/commands.log"
export AXIOM_BUILD_SYSTEM=auto
for mode in Debug Release; do
    : > "$AXIOM_SELECTION_LOG"
    bash "$work/tools/build-common.sh" --config "$mode" -j3
    grep -q -- '--parallel 3' "$AXIOM_SELECTION_LOG"
    grep -q 'ctest --test-dir' "$AXIOM_SELECTION_LOG"
    grep -q 'cmake --install' "$AXIOM_SELECTION_LOG"
    [[ ! -d "$work/src/build-cmake/$mode" ]]
    if [[ "$mode" == Release ]]; then grep -q -- '--target axiom_runtime_object' "$AXIOM_SELECTION_LOG"; fi
done
: > "$AXIOM_SELECTION_LOG"
bash "$work/tools/build-common.sh" --release --notest --lto -j3
if grep -q 'ctest ' "$AXIOM_SELECTION_LOG"; then exit 1; fi
grep -q -- '-DBUILD_TESTING=OFF' "$AXIOM_SELECTION_LOG"
[[ "$(grep -c -- '-DAXIOM_WITH_LTO=ON' "$AXIOM_SELECTION_LOG")" == 2 ]]
: > "$AXIOM_SELECTION_LOG"
CMAKE_GENERATOR='Ninja Multi-Config' bash "$work/tools/build-common.sh" -j3
if grep -q CMAKE_BUILD_TYPE "$AXIOM_SELECTION_LOG"; then exit 1; fi
for stage in cmake ctest; do
    export AXIOM_SELECTION_FAIL="$stage"
    : > "$AXIOM_SELECTION_LOG"
    if bash "$work/tools/build-common.sh" -j3; then exit 1; fi
    if grep -q -- '--install' "$AXIOM_SELECTION_LOG"; then exit 1; fi
done
unset AXIOM_SELECTION_FAIL
output="$(AXIOM_BUILD_SYSTEM=make bash "$work/tools/build-common.sh" -j3 --check)"
[[ "$output" == 'MAKE -j3 --check' ]]
rm "$work/bin/cmake"
ln -s /bin/bash "$work/bin/bash"
ln -s /usr/bin/dirname "$work/bin/dirname"
ln -s /usr/bin/uname "$work/bin/uname"
output="$(PATH="$work/bin" /bin/bash "$work/tools/build-common.sh" -j3 --check)"
[[ "$output" == 'MAKE -j3 --check' ]]
if AXIOM_BUILD_SYSTEM=cmake PATH="$work/bin" /bin/bash "$work/tools/build-common.sh" --check; then exit 1; fi
printf '%s\n' 'CMake priority, parallelism, bootstrap, fallback and failure checks passed'
