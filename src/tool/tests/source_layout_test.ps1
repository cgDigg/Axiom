#requires -Version 7.0
param([string]$Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..')))
$ErrorActionPreference = 'Stop'
$source = Join-Path $Root 'src'
$manifest = Get-Content (Join-Path $Root 'tools/make/targets.mk') -Raw
foreach ($name in @('axiom_debug','axbin_as','axbin_dump','fake_assembler','fake_linker')) {
    $relative = "tool/$name.cpp"
    if (-not (Test-Path (Join-Path $source $relative)) -or -not $manifest.Contains($relative)) {
        throw "CLI source/manifest mismatch: $relative"
    }
}
foreach ($file in @('src/CMakeLists.txt','src/Makefile','tools/make/windows.ps1','tools/make/test.ps1','tools/make/test.sh')) {
    if ((Get-Content (Join-Path $Root $file) -Raw).Contains('tools/tests/')) {
        throw "Old SDK test directory in $file"
    }
}
foreach ($fixture in @('axi_provider.axi','aot_stdlib.ax')) {
    if (-not (Test-Path (Join-Path $source "tool/tests/$fixture"))) { throw "Missing relocated fixture: $fixture" }
}
& git -C $Root check-ignore --no-index src/src/cpp/tests/bytecode_tests.cpp *> $null
if ($LASTEXITCODE -eq 0) { throw 'Relocated test sources are ignored by Git' }
if (-not (Test-Path (Join-Path $source 'src/cpp/tests/bytecode_tests.cpp'))) { throw 'Missing relocated native test' }
if (@(Get-ChildItem (Join-Path $source 'tool/tests') -File | Where-Object Extension -in '.cpp','.c','.h','.hpp').Count) { throw 'Native tests remain under tool/tests' }
# Each native implementation belongs to exactly one subsystem and build manifest.
$cpp = Join-Path $source 'src/cpp'
$cmake = Get-Content (Join-Path $source 'CMakeLists.txt') -Raw
foreach ($group in @('language','vm','jit','aot','bytecode','debug','runtime','tests')) {
    if (-not (Test-Path (Join-Path $cpp $group) -PathType Container)) { throw "Missing C++ module: $group" }
}
if (@(Get-ChildItem $cpp -File).Count) { throw 'Unclassified first-party C++ implementation' }
$native = @(Get-ChildItem $cpp -Recurse -Filter '*.cpp' -File | Where-Object DirectoryName -ne (Join-Path $cpp 'tests'))
foreach ($unit in $native) {
    $relative = [IO.Path]::GetRelativePath($source, $unit.FullName).Replace('\','/')
    if (-not $cmake.Contains($relative)) { throw "CMake is missing $relative" }
    if ($relative -ne 'src/cpp/runtime/runtime.cpp' -and -not $manifest.Contains($relative)) {
        throw "Make is missing $relative"
    }
}
if (@($native | Group-Object BaseName | Where-Object Count -gt 1).Count) {
    throw 'NMake object file basenames collide'
}
foreach ($name in @('class','function','type','library','lto','lexer','parser','compiler','type_checker','optimizer')) {
    if (-not (Test-Path (Join-Path $cpp "language/$name.cpp"))) { throw "Missing independent language unit: $name" }
}
# New first-party core modules and public interfaces must document their responsibility.
$commented = @(Get-ChildItem $cpp -Recurse -File | Where-Object { $_.Extension -in '.cpp','.hpp' -and $_.DirectoryName -ne (Join-Path $cpp 'tests') })
$commented += @(Get-ChildItem (Join-Path $source 'include/axiom') -File | Where-Object Extension -in '.h','.hpp')
foreach ($unit in $commented) {
    $content = Get-Content $unit.FullName -Raw
    if ($content -notmatch '^/\*\r?\n \* Module: .+') {
        throw "Missing module responsibility comment: $($unit.FullName)"
    }
}
Write-Host 'SDK tool/ source, fixture and build-reference checks passed'
