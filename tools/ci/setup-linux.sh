#!/usr/bin/env bash
# Reuse compatible preinstalled tools; only missing packages require apt/network access.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
missing=()
check_version() {
    local tool="$1" minimum="$2" package="$3" output version
    if ! command -v "$tool" >/dev/null; then
        missing+=("$package")
        return
    fi
    output="$("$tool" --version 2>&1)" || { printf 'Cannot query %s version\n' "$tool" >&2; return 1; }
    version="$(printf '%s\n' "$output" | head -n 1 | grep -oE '[0-9]+\.[0-9]+(\.[0-9]+)?' | head -n 1 || true)"
    if [[ -z "$version" || "$(printf '%s\n%s\n' "$minimum" "$version" | sort -V | head -n 1)" != "$minimum" ]]; then
        printf '%s %s is incompatible; requires >= %s (update the Runner image)\n' "$tool" "${version:-unknown}" "$minimum" >&2
        return 1
    fi
    printf 'Compatible: %s %s (>= %s)\n' "$tool" "$version" "$minimum"
}
check_environment() {
    missing=()
    check_version cmake 3.24 cmake
    check_version ctest 3.24 cmake
    check_version ninja 1.11 ninja-build
    check_version git 2.34 git
    check_version make 4.3 make
    check_version as 2.38 binutils
    check_version ld 2.38 binutils
    check_version tar 1.34 tar
    check_version curl 7.81 curl
    check_version python3 3.10 python3
    check_version pwsh 7.0 powershell
    if command -v c++ >/dev/null; then
        # A compiler capability probe also handles Clang and non-default GCC installations.
        printf '#include <span>\n#include <bit>\nint main(){unsigned a[1]={};return std::popcount(std::span(a)[0]);}\n' |
            c++ -std=c++20 -x c++ -fsyntax-only - || { printf 'c++ requires working C++20 support\n' >&2; return 1; }
        c++ --version | head -n 1
    else
        missing+=(g++)
    fi
    if command -v python3 >/dev/null; then
        if python3 -c 'import importlib.util,sys; sys.exit(0 if importlib.util.find_spec("yaml") else 1)'; then
            python3 -c 'import yaml; v=tuple(int(x) for x in yaml.__version__.split(".")[:2]); assert v >= (6,0), "PyYAML >= 6.0 required; update the Runner image"'
        else
            missing+=(python3-yaml)
        fi
    else
        missing+=(python3-yaml)
    fi
    if [[ ! -s /etc/ssl/certs/ca-certificates.crt ]]; then missing+=(ca-certificates); fi
}
check_environment
if ((${#missing[@]} == 0)); then
    printf 'CI environment is compatible; no installation or repository update required\n'
    exit 0
fi
packages=()
need_pwsh=false
for package in "${missing[@]}"; do
    if [[ "$package" == powershell ]]; then need_pwsh=true; else packages+=("$package"); fi
done
if ((${#packages[@]})); then
    mapfile -t packages < <(printf '%s\n' "${packages[@]}" | sort -u)
    apt-get update
    apt-get install -y --no-install-recommends "${packages[@]}"
fi
if $need_pwsh; then
    repo_package="$(mktemp --suffix=.deb)"
    trap 'rm -f -- "$repo_package"' EXIT
    curl --fail --silent --show-error --location https://packages.microsoft.com/config/ubuntu/24.04/packages-microsoft-prod.deb -o "$repo_package"
    dpkg -i "$repo_package"
    apt-get update
    apt-get install -y --no-install-recommends powershell
fi
check_environment
if ((${#missing[@]})); then printf 'Tools still missing: %s\n' "${missing[*]}" >&2; exit 1; fi
