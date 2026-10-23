#requires -Version 7.0
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
$ErrorActionPreference = 'Stop'
foreach ($relative in @('build.ps1','src/build.ps1','tools-refuse/build.ps1','src/std/compile.ps1','docs/make/docs/make.ps1','tools/build-common.ps1')) {
    if ($relative -eq 'src/std/compile.ps1' -and -not (Test-Path (Join-Path $Root $relative))) { continue }
    $tokens = $null; $errors = $null
    [void][Management.Automation.Language.Parser]::ParseFile((Join-Path $Root $relative), [ref]$tokens, [ref]$errors)
    if ($errors.Count) { throw "$relative contains syntax errors: $errors" }
}
foreach ($relative in @('src/build.ps1','tools-refuse/build.ps1')) {
    & pwsh -NoProfile -File (Join-Path $Root $relative) -Check -Jobs 2
    if ($LASTEXITCODE -ne 0) { throw "$relative check failed" }
    & pwsh -NoProfile -File (Join-Path $Root $relative) -Check -Jobs -1 2>$null
    if ($LASTEXITCODE -eq 0) { throw "$relative accepted negative jobs" }
}
Write-Host 'PowerShell build scripts passed syntax and non-destructive checks'
& (Join-Path $PSScriptRoot 'stdlib_entry_test.ps1') -Root $Root
