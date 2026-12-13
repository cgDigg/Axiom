#requires -Version 7.0
param([string]$Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..')),
      [string]$NoTestBuild)
$ErrorActionPreference = 'Stop'
$cache = Join-Path $Root "src/build-nmake/windows/options-$([guid]::NewGuid().ToString('N'))"
try {
    $foreignRejected = $false
    try { & (Join-Path $Root 'tools/make/windows.ps1') -Action Clean -Build 'build-nmake/linux/foreign' }
    catch { $foreignRejected = $_.Exception.Message.Contains('src/build-nmake/windows') }
    if (-not $foreignRejected) { throw 'NMake accepted another platform cache' }
    if ($NoTestBuild) {
        $images = @(Get-ChildItem (Join-Path $NoTestBuild 'Release') -Recurse -File |
            Where-Object Extension -In @('.exe','.dll'))
        if ($images.Name -match '_tests|_probe|run_list_c_test') { throw 'No-test build produced test images' }
        foreach ($name in @('axiomc.exe','axiom.exe','axiom-aot.exe','axbin-as.exe','axbin-dump.exe','axiom-debug.exe','AxiomCore.dll','AxiomStd.dll')) {
            if ($name -notin $images.Name) { throw "No-test build lost SDK image: $name" }
        }
        $count = & ctest --test-dir $NoTestBuild -C Release -N
        if ($LASTEXITCODE -ne 0 -or ($count -join '') -notmatch 'Total Tests: 0') { throw 'Disabled tests remained registered' }
        $project = Get-Content (Join-Path $NoTestBuild 'axiomc.vcxproj') -Raw
        if (-not $project.Contains('<WholeProgramOptimization>true')) { throw 'CMake LTO property is missing' }
        Write-Host 'Actual CMake no-test build and LTO properties passed'
    }
    foreach ($enabled in @(0,1,0)) {
        & (Join-Path $Root 'tools/make/windows.ps1') -Action Configure -Build $cache -Mode Release -Lto $enabled -NoTest $enabled
        $flags = Get-Content -LiteralPath (Join-Path $cache 'flags.txt') -Raw
        $rules = Get-Content -LiteralPath (Join-Path $cache 'rules.mak') -Raw
        $native = @($rules -split "`n" | Where-Object { $_.StartsWith('native:') }) -join "`n"
        if ($enabled -eq 1) {
            if (-not $flags.Contains(' /GL') -or -not $rules.Contains(' /LTCG /INCREMENTAL:NO')) { throw 'MSVC LTO flags missing' }
            if ($native -match '_tests\.exe|probe\.exe|dynamic_import_probe|run_list_c_test') { throw 'No-test native graph includes test programs' }
        } else {
            if ($flags.Contains(' /GL') -or $rules.Contains(' /LTCG')) { throw 'LTO is enabled without --lto' }
            if ($native -notmatch 'bytecode_tests\.exe' -or $native -notmatch 'run_list_c_test') { throw 'Default native graph lost tests' }
        }
        foreach ($required in @('axiomc.exe','axiom.exe','AxiomCore.dll','sample.dll')) {
            if (-not $rules.Contains($required)) { throw "SDK target missing: $required" }
        }
    }
    Write-Host 'NMake test exclusion, LTO flags and cache toggle checks passed'
} finally {
    if (Test-Path -LiteralPath $cache) {
        & (Join-Path $Root 'tools/make/windows.ps1') -Action Clean -Build $cache
    }
}
