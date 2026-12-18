#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)"
work="$(mktemp -d)"
trap 'rm -r -- "$work"' EXIT
mkdir -p "$work/tools/make" "$work/src" "$work/bin"
cp "$root/tools/build-common.sh" "$work/tools/"
cp "$root/tools/build-options.sh" "$root/tools/build-cache.sh" "$root/tools/build-cache-version.txt" "$work/tools/"
printf '%s\n' '#!/bin/bash' 'printf "MAKE %s\n" "$*"' > "$work/tools/make/build.sh"
for tool in cmake ctest; do
    cat > "$work/bin/$tool" <<'EOF'
#!/bin/bash
tool="${0##*/}"
printf '%s %s\n' "$tool" "$*" >> "$AXIOM_SELECTION_LOG"
if [[ "${AXIOM_SELECTION_FAIL:-}" == "$tool" ]]; then
    printf 'compiler output line\n'
    printf 'source.ax:3:5: error: fixture failure\n' >&2
    exit 19
fi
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
    [[ ! -d "$work/src/build-cmake/linux/$mode" ]]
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
    if diagnostic="$(bash "$work/tools/build-common.sh" -j3 2>&1)"; then exit 1; else [[ $? == 19 ]]; fi
    for expected in 'compiler output line' 'source.ax:3:5: error: fixture failure' 'exit code 19' 'Working directory:' 'Command:' 'Artifacts retained at:'; do
        [[ "$diagnostic" == *"$expected"* ]]
    done
    if grep -q -- '--install' "$AXIOM_SELECTION_LOG"; then exit 1; fi
done
unset AXIOM_SELECTION_FAIL
cat > "$work/bin/uname" <<'EOF'
#!/bin/bash
printf '%s\n' "${AXIOM_FAKE_OS:-Linux}"
EOF
chmod +x "$work/bin/uname"
for pair in Linux:linux Darwin:macos; do
    export AXIOM_FAKE_OS="${pair%:*}"
    platform="${pair#*:}"
    : > "$AXIOM_SELECTION_LOG"
    bash "$work/tools/build-common.sh" --release --save-cache -j3
    [[ -d "$work/src/build-cmake/$platform/Release/bootstrap" ]]
    grep -q "build-cmake/$platform/Release" "$AXIOM_SELECTION_LOG"
done
current="$(cat "$work/tools/build-cache-version.txt")"
cache="$work/src/build-cmake/linux/Release"
[[ "$(cat "$cache/.axiom-build-version")" == "$current" && "$(cat "$cache/bootstrap/.axiom-build-version")" == "$current" ]]
touch "$cache/keep" "$cache/bootstrap/obsolete"
printf '1\n' > "$cache/bootstrap/.axiom-build-version"
AXIOM_FAKE_OS=Linux bash "$work/tools/build-common.sh" --release --save-cache -j3
[[ -f "$cache/keep" && ! -f "$cache/bootstrap/obsolete" ]]
printf '1\n' > "$cache/.axiom-build-version"
AXIOM_FAKE_OS=Linux bash "$work/tools/build-common.sh" --release --save-cache -j3
[[ ! -f "$cache/keep" && "$(cat "$cache/.axiom-build-version")" == "$current" ]]
touch "$cache/future"
printf '%s\n' "$((current + 1))" > "$cache/.axiom-build-version"
if AXIOM_FAKE_OS=Linux bash "$work/tools/build-common.sh" --release --save-cache -j3; then exit 1; fi
[[ -f "$cache/future" ]]
printf '%s\n' "$current" > "$cache/.axiom-build-version"
mkdir -p "$work/src/build-cmake/Release"
touch "$work/src/build-cmake/Release/legacy"
AXIOM_FAKE_OS=Linux bash "$work/tools/build-common.sh" --release -j3
[[ ! -d "$work/src/build-cmake/linux/Release" && -d "$work/src/build-cmake/macos/Release" && -f "$work/src/build-cmake/Release/legacy" ]]
unset AXIOM_FAKE_OS
output="$(AXIOM_BUILD_SYSTEM=make bash "$work/tools/build-common.sh" -j3 --check)"
[[ "$output" == 'MAKE -j3 --check' ]]
rm "$work/bin/cmake"
ln -s /bin/bash "$work/bin/bash"
ln -s /usr/bin/dirname "$work/bin/dirname"
output="$(PATH="$work/bin" /bin/bash "$work/tools/build-common.sh" -j3 --check)"
[[ "$output" == 'MAKE -j3 --check' ]]
if AXIOM_BUILD_SYSTEM=cmake PATH="$work/bin" /bin/bash "$work/tools/build-common.sh" --check; then exit 1; fi
cp "$root/tools/make/build.sh" "$root/tools/make/clean.sh" "$work/tools/make/"
cat > "$work/bin/fake-make" <<'EOF'
#!/bin/bash
if [[ "$1" == --version ]]; then printf 'GNU Make 4.3\n'; exit 0; fi
printf 'make %s\n' "$*" >> "$AXIOM_SELECTION_LOG"
for arg in "$@"; do
    if [[ "$arg" == BUILD=* ]]; then mkdir -p "${arg#BUILD=}"; fi
done
EOF
chmod +x "$work/bin/fake-make"
for pair in Linux:linux Darwin:macos; do
    export AXIOM_FAKE_OS="${pair%:*}"
    platform="${pair#*:}"
    MAKE="$work/bin/fake-make" bash "$work/tools/make/build.sh" --release --save-cache
    [[ -d "$work/src/build-make/$platform/Release" && -d "$work/src/build-make/$platform/bootstrap" ]]
done
make_cache="$work/src/build-make/linux/Release"
[[ "$(cat "$make_cache/.axiom-build-version")" == "$current" ]]
touch "$make_cache/obsolete"
printf '1\n' > "$make_cache/.axiom-build-version"
AXIOM_FAKE_OS=Linux MAKE="$work/bin/fake-make" bash "$work/tools/make/build.sh" --release --save-cache
[[ ! -f "$make_cache/obsolete" && "$(cat "$make_cache/.axiom-build-version")" == "$current" ]]
mkdir -p "$work/src/build-make/Release"
touch "$work/src/build-make/Release/legacy"
AXIOM_FAKE_OS=Linux MAKE="$work/bin/fake-make" bash "$work/tools/make/build.sh" --release
[[ ! -d "$work/src/build-make/linux/Release" && ! -d "$work/src/build-make/linux/bootstrap" && -d "$work/src/build-make/macos/Release" && -f "$work/src/build-make/Release/legacy" ]]
if AXIOM_FAKE_OS=Linux bash "$work/tools/make/clean.sh" "$work/src/build-make/macos/Release"; then exit 1; fi
[[ -d "$work/src/build-make/macos/Release" ]]
unset AXIOM_FAKE_OS
for pair in Linux:linux Darwin:macos; do
    reported="$(AXIOM_FAKE_OS="${pair%:*}" make -s -C "$root/src" --eval='cache-probe:;@echo $(BUILD)' cache-probe)"
    [[ "$reported" == "build-make/${pair#*:}/Release" ]]
done
printf '%s\n' 'CMake priority, parallelism, bootstrap, fallback and failure checks passed'
