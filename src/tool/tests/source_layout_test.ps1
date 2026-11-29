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
foreach ($fixture in @('bytecode_tests.cpp','axi_provider.axi','aot_stdlib.ax')) {
    if (-not (Test-Path (Join-Path $source "tool/tests/$fixture"))) { throw "Missing relocated fixture: $fixture" }
}
& git -C $Root check-ignore --no-index src/tool/tests/bytecode_tests.cpp *> $null
if ($LASTEXITCODE -eq 0) { throw 'Relocated test sources are ignored by Git' }
Write-Host 'SDK tool/ source, fixture and build-reference checks passed'
