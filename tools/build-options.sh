# Shared options for the CMake and GNU Make SDK build entry points.
axiom_build_help() {
    cat <<'EOF'
Usage: build.sh [--debug|--release] [-j JOBS] [--check] [--notest]
                [--save-cache] [--add-docs] [--with-pdb] [--lto]
                [--build-wix|--wix-update]
  --help        Show this help and exit.
  --notest      Skip compiling and running test programs.
  --lto         Enable link-time optimization.
  --save-cache  Keep the build and bootstrap caches after installation.
  --add-docs    Copy documentation to dist/docs.
  --with-pdb    Install MSVC PDB files (Windows SDK).
  --build-wix   Build dist/wix/axiom.msi (Windows SDK; alias: build_wix).
  --wix-update  Update build.json and build the MSI (Windows SDK; alias: wix_update).
EOF
}

axiom_copy_docs() {
    local docs="$1" destination="$2/docs"
    mkdir -p -- "$destination"
    cp -R -- "$docs/html" "$docs/fts" "$docs/rst" "$docs/labs" "$docs/version" "$destination"
}

# Run directly so both native output streams retain every diagnostic line.
axiom_build_step() {
    local stage="$1" cache="$2" status
    shift 2
    if "$@"; then return 0; else status=$?; fi
    {
        printf 'Build failed: %s (exit code %s)\n' "$stage" "$status"
        printf 'Working directory: %s\nCommand:' "$PWD"
        printf ' %q' "$@"
        printf '\nArtifacts retained at: %s\n' "$cache"
    } >&2
    return "$status"
}
