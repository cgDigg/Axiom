#requires -Version 7.0
param([string]$Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..')))
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
foreach ($file in @('Makefile','Makefile.msvc')) {
    $text = Get-Content -LiteralPath "$Root/src/$file" -Raw
    if ($text -match '/mnt/|CMAKE_COMMAND|CMakeFiles|\bctest\b') { throw "Generated/dependent build rules remain: $file" }
}
foreach ($file in Get-ChildItem -LiteralPath $PSScriptRoot -Filter '*.ps1') {
    $tokens = $null
    $errors = $null
    [void][Management.Automation.Language.Parser]::ParseFile($file.FullName,[ref]$tokens,[ref]$errors)
    if ($errors.Count) { throw "PowerShell syntax errors: $($file.Name) $errors" }
}
$manifest = Get-Content -LiteralPath "$PSScriptRoot/targets.mk" -Raw
$sources = Get-ChildItem "$Root/src/src/cpp" -Recurse -Filter '*.cpp' -File
foreach ($source in $sources) {
    $name = [IO.Path]::GetRelativePath("$Root/src", $source.FullName).Replace('\','/')
    if ($name -eq 'src/cpp/runtime/runtime.cpp') { continue }
    if (-not $manifest.Contains($name)) { throw "Unlisted SDK translation unit: $name" }
}
$script = Get-Content -LiteralPath "$PSScriptRoot/windows.ps1" -Raw
foreach ($required in @('/MP$Jobs','runtime-object','-Action Test','-Action Install','RUNTIME_REWRITE')) {
    if (-not $script.Contains($required)) { throw "Missing NMake workflow: $required" }
}
foreach ($mode in @('Debug','Release')) {
    & pwsh -NoProfile -File "$Root/build.ps1" -Check --config $mode -Jobs 2
    if ($LASTEXITCODE -ne 0) { throw 'Total build environment check failed' }
}
& pwsh -NoProfile -File "$Root/build.ps1" -Check --debug --release 2>$null
if ($LASTEXITCODE -eq 0) { throw 'Conflicting modes were accepted' }
Write-Host 'Independent Make manifests, scripts and CLI checks passed'
& pwsh -NoProfile -File (Join-Path $PSScriptRoot 'jobs-test.ps1')
if ($LASTEXITCODE -ne 0) { throw 'Parallel argument regression failed' }
& pwsh -NoProfile -File (Join-Path $Root 'docs/dynamic-import-test.ps1')
if ($LASTEXITCODE -ne 0) { throw 'Dynamic import documentation regression failed' }
& pwsh -NoProfile -File (Join-Path $Root 'tools/tests/build-selection-test.ps1')
if ($LASTEXITCODE -ne 0) { throw 'Build backend selection regression failed' }
