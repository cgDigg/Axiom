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
