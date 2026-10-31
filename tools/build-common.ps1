#requires -Version 7.0
param([Parameter(Mandatory)][string]$SourceDirectory, [switch]$Check,
      [string]$BuildDirectory, [string]$InstallDirectory,
      [int]$Jobs = 0, [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
      [string[]]$ModeArguments = @())
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
try {
    $requestedModes = @()
    for ($modeIndex = 0; $modeIndex -lt $ModeArguments.Count; ++$modeIndex) {
        $argument = $ModeArguments[$modeIndex]
        switch ($argument) {
            '--config' {
                if (++$modeIndex -ge $ModeArguments.Count -or $ModeArguments[$modeIndex] -notin @('Debug','Release')) {
                    throw '--config requires Debug or Release'
                }
                $Configuration = if ($ModeArguments[$modeIndex] -ieq 'Debug') { 'Debug' } else { 'Release' }
            }
            '--debug' { $requestedModes += 'Debug' }
            '--release' { $requestedModes += 'Release' }
            default { throw "Unknown build argument: $argument" }
        }
    }
    $requestedModes = @($requestedModes | Select-Object -Unique)
    if ($requestedModes.Count -gt 1) { throw '--debug and --release cannot be combined' }
    if ($requestedModes.Count -eq 1) { $Configuration = $requestedModes[0] }
    $source = (Resolve-Path -LiteralPath $SourceDirectory).Path
    if (-not $BuildDirectory) { $BuildDirectory = Join-Path $source 'build-pwsh' }
    if (-not $InstallDirectory) { $InstallDirectory = Join-Path $source 'dist' }
    if ($Jobs -eq 0) {
        $Jobs = if ($env:AXIOM_BUILD_JOBS) { [int]$env:AXIOM_BUILD_JOBS } elseif ($env:CMAKE_BUILD_PARALLEL_LEVEL) { [int]$env:CMAKE_BUILD_PARALLEL_LEVEL } else { [Math]::Min(8,[Environment]::ProcessorCount) }
    }
    if ($Jobs -lt 1) { throw 'Jobs must be positive' }
    if (Test-Path -LiteralPath (Join-Path $source 'Makefile.msvc')) {
        & (Join-Path $PSScriptRoot 'make/build.ps1') -SourceDirectory $source -Check:$Check -Jobs $Jobs -Configuration $Configuration -InstallDirectory $InstallDirectory
        exit $LASTEXITCODE
    }
    # Compatibility path for separate, optional legacy projects, not the SDK.
    foreach ($command in @('cmake', 'ctest')) { Get-Command $command -ErrorAction Stop | Out-Null }
    if ($Check) { Write-Host "Build environment ready; configuration=$Configuration; parallel jobs=$Jobs"; exit 0 }
    $buildPath = [IO.Path]::GetFullPath($BuildDirectory)
    if ([IO.Path]::GetDirectoryName($buildPath).TrimEnd('\','/') -ne $source.TrimEnd('\','/') -or
        [IO.Path]::GetFileName($buildPath) -ne 'build-pwsh') { throw 'Build cache must be source/build-pwsh' }
    # Exclusive handle prevents two PowerShell builds from cleaning the same cache.
    $lockPath = Join-Path $source '.build-pwsh.lock'
    $lock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        $configure = @('-S', $source, '-B', $buildPath)
        if ($IsWindows) { $configure += @('-A', 'x64') }
        $configure += "-DCMAKE_BUILD_TYPE=$Configuration"
        if (Test-Path -LiteralPath (Join-Path $source 'src/axiom/crc32.ax')) {
            if ($Configuration -eq 'Release') {
                $bootstrap = Join-Path $buildPath 'bootstrap'
                $bootstrapArguments = @('-S',$source,'-B',$bootstrap,'-DCMAKE_BUILD_TYPE=Release',
                    '-DAXIOM_RUNTIME_REWRITE=OFF','-DAXIOM_BUILD_RUNTIME_OBJECT=ON')
                if ($IsWindows) { $bootstrapArguments += @('-A','x64') }
                & cmake @bootstrapArguments
                if ($LASTEXITCODE -ne 0) { throw 'Bootstrap configure failed' }
                & cmake --build $bootstrap --config Release --target axiom_runtime_object --parallel $Jobs
                if ($LASTEXITCODE -ne 0) { throw 'Bootstrap compiler/AOT or runtime object build failed' }
                $objectExtension = if ($IsWindows) { 'obj' } else { 'o' }
                $runtimeObject = Join-Path $bootstrap "runtime/primitives.$objectExtension"
                $configure += @('-DAXIOM_RUNTIME_REWRITE=ON',"-DAXIOM_RUNTIME_REWRITE_OBJECT=$runtimeObject")
            } else {
                $configure += '-DAXIOM_RUNTIME_REWRITE=OFF'
            }
        }
        & cmake @configure
        if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
        & cmake --build $buildPath --config $Configuration --parallel $Jobs
        if ($LASTEXITCODE -ne 0) { throw 'Compilation failed' }
        & ctest --test-dir $buildPath -C $Configuration --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
        & cmake --install $buildPath --config $Configuration --prefix $InstallDirectory
        if ($LASTEXITCODE -ne 0) { throw 'Installation failed' }
        Remove-Item -LiteralPath $buildPath -Recurse -Force
    } finally { $lock.Dispose() }
    Write-Host 'Build and installation completed'
} catch { Write-Error $_ -ErrorAction Continue; exit 1 }
