#requires -Version 7.0
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
$ErrorActionPreference = 'Stop'
$common = Get-Content -Raw (Join-Path $Root 'tools/make/build.ps1')
$bash = Get-Content -Raw (Join-Path $Root 'tools/make/build.sh')
foreach ($script in @($common,$bash)) {
    if ($script.IndexOf('runtime-object') -lt 0 -or
        $script.IndexOf('runtime-object') -gt $script.LastIndexOf('install')) {
        throw 'Bootstrap must complete before final tests'
    }
    foreach ($required in @('RUNTIME_REWRITE=0','RUNTIME_REWRITE=','RUNTIME_OBJECT=')) {
        if (-not $script.Contains($required)) { throw "Missing runtime build stage: $required" }
    }
}
foreach ($configuration in @('Debug','Release')) {
    & pwsh -NoProfile -File (Join-Path $Root 'build.ps1') -Check -Jobs 2 -Configuration $configuration
    if ($LASTEXITCODE -ne 0) { throw "Configuration check failed: $configuration" }
    $output = & pwsh -NoProfile -File (Join-Path $Root 'build.ps1') -Check -Jobs 2 ("--" + $configuration.ToLowerInvariant())
    if ($LASTEXITCODE -ne 0 -or -not ($output -join '').Contains("configuration=$configuration")) {
        throw "Mode flag check failed: $configuration"
    }
}
foreach ($entry in @('build.ps1','src/build.ps1','tools-refuse/build.ps1')) {
    if (-not (Test-Path (Join-Path $Root $entry))) { continue }
    foreach ($mode in @(@('--debug'),@('--release'),@('--config','Release'),@('--config','Debug'))) {
        & pwsh -NoProfile -File (Join-Path $Root $entry) @mode -Check
        if ($LASTEXITCODE -ne 0) { throw "Mode without Jobs failed: $entry $mode" }
    }
}
& pwsh -NoProfile -File (Join-Path $Root 'build.ps1') -Check --debug --release 2>$null
if ($LASTEXITCODE -eq 0) { throw 'Conflicting build modes accepted' }
foreach ($file in Get-ChildItem (Join-Path $Root 'src/src') -File) {
    throw "Unclassified source file: $($file.Name)"
}
if (-not (Test-Path (Join-Path $Root 'src/src/cpp/language/compiler.cpp')) -or
    -not (Test-Path (Join-Path $Root 'src/src/axiom/crc32.ax')) -or
    -not (Test-Path (Join-Path $Root 'src/src/axiom/numeric.ax')) -or
    -not (Test-Path (Join-Path $Root 'src/src/axiom/text.ax'))) { throw 'Missing runtime source files' }
foreach ($script in @($common,$bash)) {
    if (-not $script.Contains('runtime/primitives.')) { throw 'Runtime object path is stale' }
}
Write-Host 'Runtime build mode and source layout checks passed'
exit 0
