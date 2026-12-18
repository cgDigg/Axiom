#requires -Version 7.0
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$work = Join-Path ([IO.Path]::GetTempPath()) ('axiom-build-selection-' + [guid]::NewGuid().ToString('N'))
$previousPath = $env:PATH
$previousBackend = $env:AXIOM_BUILD_SYSTEM
$previousGenerator = $env:CMAKE_GENERATOR
$pwsh = (Get-Command pwsh).Source
try {
    foreach ($path in @('tools/make','src/src/axiom','bin')) { [void][IO.Directory]::CreateDirectory((Join-Path $work $path)) }
    Copy-Item -LiteralPath @("$root/tools/build-common.ps1","$root/tools/build-diagnostics.ps1","$root/tools/msbuild-cache.ps1","$root/tools/build-cache.ps1","$root/tools/build-cache-version.txt") -Destination "$work/tools"
    [IO.File]::WriteAllText("$work/src/Makefile.msvc",'fixture')
    [IO.File]::WriteAllText("$work/src/src/axiom/crc32.ax",'fixture')
    [IO.File]::WriteAllText("$work/tools/make/build.ps1",'param($SourceDirectory,$Check,$Jobs,$Configuration,$InstallDirectory) Write-Host "MAKE jobs=$Jobs"; exit 0')
    [IO.File]::WriteAllText("$work/tool.ps1",@'
$tool = $args[0]
$arguments = @($args | Select-Object -Skip 1)
Add-Content -LiteralPath $env:AXIOM_SELECTION_LOG -Value ($tool + ' ' + ($arguments -join ' '))
if ($env:AXIOM_SELECTION_FAIL -eq $tool) { Write-Output 'compiler output line'; [Console]::Error.WriteLine('source.ax:3:5: error: fixture failure'); exit 19 }
for ($index=0; $index -lt $arguments.Count; ++$index) {
    if ($arguments[$index] -eq '-B') { [void][IO.Directory]::CreateDirectory($arguments[$index+1]) }
}
exit 0
'@)
    foreach ($tool in @('cmake','ctest')) {
        [IO.File]::WriteAllText("$work/bin/$tool.cmd", "@echo off`r`n@`"$pwsh`" -NoProfile -File `"$work/tool.ps1`" $tool %*`r`n@exit /b %errorlevel%`r`n")
    }
    $env:PATH = "$work/bin;$previousPath"
    $env:AXIOM_SELECTION_LOG = "$work/commands.log"
    $env:AXIOM_BUILD_SYSTEM = 'auto'
    foreach ($mode in @('Debug','Release')) {
        Remove-Item $env:AXIOM_SELECTION_LOG -ErrorAction SilentlyContinue
        & $pwsh -NoProfile -File "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Jobs 3 -Configuration $mode
        if ($LASTEXITCODE -ne 0) { throw 'CMake pipeline failed' }
        $log = Get-Content $env:AXIOM_SELECTION_LOG -Raw
        foreach ($text in @('--parallel 3','ctest --test-dir','cmake --install')) {
            if (-not $log.Contains($text)) { throw "Missing stage: $text" }
        }
        if ($mode -eq 'Release' -and -not $log.Contains('--target axiom_runtime_object')) { throw 'Release bootstrap missing' }
        if (Test-Path "$work/src/build-cmake/windows/$mode") { throw 'Successful cache was not cleaned' }
    }
    $foreign = Join-Path $work 'src/build-cmake/linux/Release'
    $legacy = Join-Path $work 'src/build-cmake/Release'
    foreach ($path in @($foreign,$legacy)) { [void][IO.Directory]::CreateDirectory($path); Set-Content (Join-Path $path 'keep') 'sentinel' }
    & "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Configuration Release -ModeArguments @('--save-cache')
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path "$work/src/build-cmake/windows/Release/bootstrap")) { throw 'Platform cache was not saved' }
    $cache = Join-Path $work 'src/build-cmake/windows/Release'
    $current = (Get-Content "$work/tools/build-cache-version.txt" -Raw).Trim()
    if ((Get-Content "$cache/.axiom-build-version" -Raw).Trim() -ne $current -or
        (Get-Content "$cache/bootstrap/.axiom-build-version" -Raw).Trim() -ne $current) {
        throw 'CMake and bootstrap did not save their cache format versions'
    }
    Set-Content "$cache/keep" 'same-format'
    Set-Content "$cache/bootstrap/obsolete" 'old-bootstrap'
    Set-Content "$cache/bootstrap/.axiom-build-version" '1'
    & "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Configuration Release -ModeArguments @('--save-cache')
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path "$cache/keep") -or (Test-Path "$cache/bootstrap/obsolete")) {
        throw 'Bootstrap version change did not invalidate only the bootstrap'
    }
    Set-Content "$cache/.axiom-build-version" '1'
    & "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Configuration Release -ModeArguments @('--save-cache')
    if ($LASTEXITCODE -ne 0 -or (Test-Path "$cache/keep")) { throw 'Old CMake cache was reused' }
    & "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Configuration Release
    if ($LASTEXITCODE -ne 0 -or (Test-Path "$work/src/build-cmake/windows/Release") -or -not (Test-Path "$foreign/keep") -or -not (Test-Path "$legacy/keep")) { throw 'Cross-platform cache cleanup was not isolated' }
    Remove-Item $env:AXIOM_SELECTION_LOG
    & "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Jobs 3 -Configuration Release -ModeArguments @('--notest','--lto')
    $log = Get-Content $env:AXIOM_SELECTION_LOG -Raw
    if ($LASTEXITCODE -ne 0 -or $log.Contains('ctest ') -or
        -not $log.Contains('-DBUILD_TESTING=OFF') -or
        ([regex]::Matches($log,'-DAXIOM_WITH_LTO=ON')).Count -ne 2) {
        throw 'Release bootstrap/final no-test and LTO options were not forwarded'
    }
    $env:CMAKE_GENERATOR = 'Ninja Multi-Config'
    Remove-Item $env:AXIOM_SELECTION_LOG
    & $pwsh -NoProfile -File "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Jobs 3
    $log = Get-Content $env:AXIOM_SELECTION_LOG -Raw
    if ($LASTEXITCODE -ne 0 -or $log.Contains('CMAKE_BUILD_TYPE') -or $log.Contains(' -A ')) { throw 'Multi-config received invalid generator options' }
    $env:CMAKE_GENERATOR = $previousGenerator
    foreach ($stage in @('cmake','ctest')) {
        $env:AXIOM_SELECTION_FAIL = $stage
        Remove-Item $env:AXIOM_SELECTION_LOG
        $diagnostics = & $pwsh -NoProfile -File "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Jobs 3 2>&1 | Out-String
        foreach ($expected in @('compiler output line','source.ax:3:5: error: fixture failure','exit code 19','Working directory:','Command:','Artifacts retained at:')) {
            if (-not $diagnostics.Contains($expected)) { throw "Missing diagnostic: $expected" }
        }
        if ($LASTEXITCODE -eq 0 -or (Get-Content $env:AXIOM_SELECTION_LOG -Raw).Contains('--install')) { throw 'Failed pipeline did not stop installation' }
    }
    $env:AXIOM_SELECTION_FAIL = ''
    $env:AXIOM_BUILD_SYSTEM = 'make'
    $output = & $pwsh -NoProfile -File "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Check -Jobs 3
    if ($LASTEXITCODE -ne 0 -or "$output" -notmatch 'MAKE jobs=3') { throw 'Explicit Make selection failed' }
    $env:AXIOM_BUILD_SYSTEM = 'auto'
    $env:PATH = "$work/bin"
    Remove-Item "$work/bin/cmake.cmd"
    $output = & $pwsh -NoProfile -File "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Check -Jobs 3
    if ($LASTEXITCODE -ne 0 -or "$output" -notmatch 'MAKE jobs=3') { throw 'Missing CMake fallback failed' }
    $env:AXIOM_BUILD_SYSTEM = 'cmake'
    & $pwsh -NoProfile -File "$work/tools/build-common.ps1" -SourceDirectory "$work/src" -Check 2>$null
    if ($LASTEXITCODE -eq 0) { throw 'Forced CMake silently used the fallback' }
    Write-Host 'CMake priority, parallelism, bootstrap, fallback and failure checks passed'
} finally {
    $env:PATH = $previousPath
    $env:AXIOM_BUILD_SYSTEM = $previousBackend
    $env:CMAKE_GENERATOR = $previousGenerator
    Remove-Item Env:AXIOM_SELECTION_LOG,Env:AXIOM_SELECTION_FAIL -ErrorAction SilentlyContinue
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
}
