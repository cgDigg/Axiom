#requires -Version 7.0
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
$ErrorActionPreference = 'Stop'
foreach ($relative in @('build.ps1','src/build.ps1','tools-refuse/build.ps1','src/std/compile.ps1','docs/make/docs/make.ps1','tools/build-common.ps1','tools/build-diagnostics.ps1')) {
    if ($relative -in @('build.ps1','src/std/compile.ps1','tools-refuse/build.ps1') -and -not (Test-Path (Join-Path $Root $relative))) { continue }
    $tokens = $null; $errors = $null
    [void][Management.Automation.Language.Parser]::ParseFile((Join-Path $Root $relative), [ref]$tokens, [ref]$errors)
    if ($errors.Count) { throw "$relative contains syntax errors: $errors" }
}
foreach ($relative in @('src/build.ps1','tools-refuse/build.ps1')) {
    if (-not (Test-Path (Join-Path $Root $relative))) { continue }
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
    $pdbOptions = [Collections.Generic.List[string]]::new()
    $featureOptions = [Collections.Generic.List[string]]::new()
    New-Item -ItemType File -Path (Join-Path $fixture 'Makefile.msvc') | Out-Null
    function cmake {
        if ($args[0] -eq '--build') {
            [void][IO.Directory]::CreateDirectory($args[1])
            $stages.Add('build')
        } elseif ($args[0] -eq '--install') {
            $stages.Add('install')
        } else {
            $pdbOptions.AddRange([string[]]@($args -like '-DAXIOM_WITH_PDB=*'))
            $featureOptions.AddRange([string[]]@($args | Where-Object { $_ -like '-DBUILD_TESTING=*' -or $_ -like '-DAXIOM_WITH_LTO=*' }))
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
    if (($pdbOptions -join ',') -ne '-DAXIOM_WITH_PDB=OFF') { throw 'PDB should be opt-in' }
    if (($featureOptions -join ',') -ne '-DBUILD_TESTING=OFF,-DAXIOM_WITH_LTO=OFF') {
        throw '--notest must disable compilation; LTO must be opt-in'
    }
    $featureOptions.Clear()
    & (Join-Path $Root 'tools/build-common.ps1') -SourceDirectory $fixture -ModeArguments @('--notest','--lto')
    if (($featureOptions -join ',') -ne '-DBUILD_TESTING=OFF,-DAXIOM_WITH_LTO=ON') {
        throw '--lto was not forwarded to CMake'
    }
    if ($IsWindows) {
        $pdbOptions.Clear()
        $stages.Clear()
        & (Join-Path $Root 'tools/build-common.ps1') -SourceDirectory $fixture -ModeArguments @('--with-pdb','--notest')
        if ($LASTEXITCODE -ne 0 -or ($pdbOptions -join ',') -ne '-DAXIOM_WITH_PDB=ON' -or
            ($stages -join ',') -ne 'build,install') {
            throw '--with-pdb was not forwarded to the CMake configure stage'
        }
    }
    $stages.Clear()
    & (Join-Path $Root 'tools/build-common.ps1') -SourceDirectory $fixture -ModeArguments @('--notest','--save-cache')
    $platform = if ($IsWindows) { 'windows' } elseif ($IsMacOS) { 'macos' } else { 'linux' }
    $cache = Join-Path $fixture "build-cmake/$platform/Debug"
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $cache)) {
        throw '--save-cache removed the CMake cache'
    }
    $stages.Clear()
    $featureOptions.Clear()
    & (Join-Path $Root 'tools/build-common.ps1') -SourceDirectory $fixture
    if ($LASTEXITCODE -ne 0 -or ($stages -join ',') -ne 'build,test,install') {
        throw "Default build used unexpected stages: $stages"
    }
    if (Test-Path -LiteralPath $cache) { throw 'Default build did not clean its cache' }
    if (($featureOptions -join ',') -ne '-DBUILD_TESTING=ON,-DAXIOM_WITH_LTO=OFF') {
        throw 'Default build must restore tests and disable LTO'
    }
} finally {
    $env:AXIOM_BUILD_SYSTEM = $previousBackend
    if ((Resolve-Path -LiteralPath $fixture).Path -eq $fixture -and
        -not ((Get-Item -LiteralPath $fixture).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $fixture -Recurse -Force
    }
}
Write-Host 'PowerShell build scripts passed syntax and non-destructive checks'
& (Join-Path $PSScriptRoot 'build_packaging_test.ps1') -Root $Root
& (Join-Path $PSScriptRoot 'stdlib_entry_test.ps1') -Root $Root
& (Join-Path $PSScriptRoot 'build_cache_test.ps1') -Root $Root
if ($IsWindows) {
    & pwsh -NoProfile -File (Join-Path $Root 'tools/tests/build-selection-test.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'Platform cache isolation regression failed' }
}
