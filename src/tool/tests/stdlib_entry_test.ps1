#requires -Version 7.0
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
$ErrorActionPreference = 'Stop'
$cmake = Get-Content -Raw (Join-Path $Root 'src/CMakeLists.txt')
foreach ($file in @('tools/compile-stdlib.cmake', 'tools/compile-stdlib.ps1', 'tools/compile-stdlib.sh', 'tools/stdlib-modules.txt')) {
    if (-not (Test-Path (Join-Path $Root $file))) { throw "Missing standalone standard-library file: $file" }
}
if (-not $cmake.Contains('-P "${CMAKE_CURRENT_SOURCE_DIR}/../tools/compile-stdlib.cmake"')) {
    throw 'The standard library target must call the shared tools script'
}
if ($cmake.Contains('/std/compile.ps1')) { throw 'Obsolete standard-library script reference' }
if ($cmake -notmatch 'add_dependencies\(axiom_system_library "\$\{native_target\}"\)' -or
    $cmake.LastIndexOf('function(axiom_stdlib_after_native_targets') -lt $cmake.LastIndexOf('add_executable(') -or
    $cmake -notmatch 'PROPERTY SUBDIRECTORIES') {
    throw 'Standard-library compilation must follow all native targets'
}
$tokens = $null
$errors = $null
[void][Management.Automation.Language.Parser]::ParseFile((Join-Path $Root 'tools/compile-stdlib.ps1'), [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw 'Invalid PowerShell entry syntax' }
Write-Host 'Standalone standard-library entry and ordering checks passed'
