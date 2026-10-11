#requires -Version 7.0
param([Parameter(Mandatory)][string]$SourceDirectory, [switch]$Check,
      [string]$BuildDirectory, [string]$InstallDirectory,
      [int]$Jobs = 0)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
try {
    $source = (Resolve-Path -LiteralPath $SourceDirectory).Path
    if (-not $BuildDirectory) { $BuildDirectory = Join-Path $source 'build-pwsh' }
    if (-not $InstallDirectory) { $InstallDirectory = Join-Path $source 'dist' }
    if ($Jobs -eq 0) {
        $Jobs = if ($env:CMAKE_BUILD_PARALLEL_LEVEL) { [int]$env:CMAKE_BUILD_PARALLEL_LEVEL } else { [Environment]::ProcessorCount }
    }
    if ($Jobs -lt 1) { throw 'Jobs must be positive' }
    foreach ($command in @('cmake', 'ctest')) { Get-Command $command -ErrorAction Stop | Out-Null }
    if ($Check) { Write-Host "Build environment ready; parallel jobs=$Jobs"; exit 0 }
    $buildPath = [IO.Path]::GetFullPath($BuildDirectory)
    if ([IO.Path]::GetDirectoryName($buildPath).TrimEnd('\','/') -ne $source.TrimEnd('\','/') -or
        [IO.Path]::GetFileName($buildPath) -ne 'build-pwsh') { throw 'Build cache must be source/build-pwsh' }
    # Exclusive handle prevents two PowerShell builds from cleaning the same cache.
    $lockPath = Join-Path $source '.build-pwsh.lock'
    $lock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        $configure = @('-S', $source, '-B', $buildPath)
        if ($IsWindows) { $configure += @('-A', 'x64') }
        & cmake @configure
        if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
        & cmake --build $buildPath --config Release --parallel $Jobs
        if ($LASTEXITCODE -ne 0) { throw 'Compilation failed' }
        & ctest --test-dir $buildPath -C Release --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
        & cmake --install $buildPath --config Release --prefix $InstallDirectory
        if ($LASTEXITCODE -ne 0) { throw 'Installation failed' }
        Remove-Item -LiteralPath $buildPath -Recurse -Force
    } finally { $lock.Dispose() }
    Write-Host 'Build and installation completed'
} catch { Write-Error $_ -ErrorAction Continue; exit 1 }
