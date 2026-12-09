#!/usr/bin/env bash
# GitLab's Ubuntu 24.04 Docker runner executes this as root.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends ca-certificates curl git cmake ninja-build g++ make binutils python3 python3-yaml
if ! command -v pwsh >/dev/null; then
    repo_package="$(mktemp --suffix=.deb)"
    trap 'rm -f -- "$repo_package"' EXIT
    curl --fail --silent --show-error --location https://packages.microsoft.com/config/ubuntu/24.04/packages-microsoft-prod.deb -o "$repo_package"
    dpkg -i "$repo_package"
    apt-get update
    apt-get install -y --no-install-recommends powershell
fi
