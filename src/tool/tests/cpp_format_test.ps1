#requires -Version 7.0
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$style = Get-Content -LiteralPath (Join-Path $Root '.clang-format') -Raw
foreach ($setting in @('AllowShortFunctionsOnASingleLine: None','AllowShortIfStatementsOnASingleLine: Never',
    'AllowShortLoopsOnASingleLine: false','SortIncludes: Never','BreakStringLiterals: false')) {
    if (-not $style.Contains($setting)) { throw "Missing formatting rule: $setting" }
}
$files = @(& pwsh -NoProfile -File (Join-Path $Root 'tools/format-cpp.ps1') -Root $Root -ListFiles)
if ($LASTEXITCODE -ne 0 -or $files.Count -lt 50) { throw 'Missing first-party formatting targets' }
if ($files -match '(^src/libs/|/dist/|/build/|^src/tool/tools/)') { throw 'Formatting includes excluded files' }
if ('src/src/cpp/jit/jit_profile.cpp' -notin $files -or 'src/src/cpp/runtime/native_system.cpp' -notin $files) {
    throw 'Formatting omitted first-party runtime code'
}
Write-Host 'C++ format policy and source selection tests passed'
