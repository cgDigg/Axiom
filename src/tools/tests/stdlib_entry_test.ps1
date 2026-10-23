#requires -Version 7.0
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
$ErrorActionPreference = 'Stop'
$cmake = Get-Content -Raw (Join-Path $Root 'src/CMakeLists.txt')
if (-not (Test-Path (Join-Path $Root 'src/std/compile.ps1'))) {
    if (-not $cmake.Contains('if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/std/compile.ps1")')) {
        throw 'Missing optional standard-library packaging guard'
    }
    Write-Host 'Standard library packaging absent: guarded skip verified'
    return
}
$script = Get-Content -Raw (Join-Path $Root 'src/std/compile.ps1')
if ($cmake -notmatch '-File "\$\{CMAKE_CURRENT_SOURCE_DIR\}/std/compile.ps1"') {
    throw 'The standard library target must call compile.ps1'
}
if ($cmake -match 'COMMAND \$<TARGET_FILE:axiomc> "\$\{CMAKE_CURRENT_SOURCE_DIR\}/std/') {
    throw 'CMake must not maintain a separate standard library source list'
}
foreach ($parameter in @('Compiler', 'OutputDirectory', 'IncludeDirectory')) {
    if ($script -notmatch ('\[string\]\$' + $parameter)) {
        throw "Missing build integration parameter: $parameter"
    }
}
Write-Host 'Standard library build entry checks passed'
if ($cmake -notmatch 'add_dependencies\(axiom_system_library "\$\{native_target\}"\)' -or
    $cmake.LastIndexOf('function(axiom_stdlib_after_native_targets') -lt $cmake.LastIndexOf('add_executable(') -or
    $cmake -notmatch 'PROPERTY SUBDIRECTORIES') {
    throw 'Standard library compilation must depend on all native targets, collected after their declarations'
}
if ($cmake -match 'add_dependencies\(system_language_tests axiom_system_library\)') {
    throw 'Wrapper tests must not create a build dependency cycle'
}
