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
$fixture = Join-Path ([IO.Path]::GetTempPath()) "axiom-notest-$([guid]::NewGuid())"
[void][IO.Directory]::CreateDirectory($fixture)
$previousBackend = $env:AXIOM_BUILD_SYSTEM
try {
    $env:AXIOM_BUILD_SYSTEM = 'cmake'
    $stages = [Collections.Generic.List[string]]::new()
    function cmake {
        if ($args[0] -eq '--build') {
            [void][IO.Directory]::CreateDirectory($args[1])
            $stages.Add('build')
        } elseif ($args[0] -eq '--install') {
            $stages.Add('install')
        }
        $global:LASTEXITCODE = 0
    }
    function ctest {
        $stages.Add('test')
        $global:LASTEXITCODE = 0
    }
    & (Join-Path $Root 'tools/build-common.ps1') -SourceDirectory $fixture -ModeArguments @('--notest')
    if ($LASTEXITCODE -ne 0 -or ($stages -join ',') -ne 'build,install') {
        throw "--notest used unexpected stages: $stages"
    }
    $stages.Clear()
    & (Join-Path $Root 'tools/build-common.ps1') -SourceDirectory $fixture
    if ($LASTEXITCODE -ne 0 -or ($stages -join ',') -ne 'build,test,install') {
        throw "Default build used unexpected stages: $stages"
    }
} finally {
    $env:AXIOM_BUILD_SYSTEM = $previousBackend
    if ((Resolve-Path -LiteralPath $fixture).Path -eq $fixture -and
        -not ((Get-Item -LiteralPath $fixture).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $fixture -Recurse -Force
    }
}
Write-Host 'PowerShell build scripts passed syntax and non-destructive checks'
& (Join-Path $PSScriptRoot 'stdlib_entry_test.ps1') -Root $Root
