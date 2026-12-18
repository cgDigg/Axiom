#requires -Version 7.0
param([Parameter(Mandatory)][string]$SourceDirectory, [switch]$Check,
      [string]$BuildDirectory, [string]$InstallDirectory,
      [int]$Jobs = 0, [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
      [string[]]$ModeArguments = @())
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
. (Join-Path $PSScriptRoot 'build-diagnostics.ps1')
if ($ModeArguments -contains '--help') {
    Write-Host @'
Usage: build.ps1 [--debug|--release] [-j JOBS] [-Check] [--notest]
                 [--save-cache] [--add-docs] [--with-pdb] [--lto]
                 [--build-wix|--wix-update]
  --help        Show this help and exit.
  --notest      Skip compiling and running test programs.
  --lto         Enable link-time optimization.
  --save-cache  Keep the build and bootstrap caches after installation.
  --add-docs    Copy documentation to dist/docs.
  --with-pdb    Install MSVC PDB files (Windows SDK).
  --build-wix   Build dist/wix/axiom.msi (Windows SDK; alias: build_wix).
  --wix-update  Update build.json and build the MSI (Windows SDK; alias: wix_update).
'@
    exit 0
}
try {
    $requestedModes = @()
    $noTest = $false
    $withLto = $false
    $withPdb = $false
    $saveCache = $false
    $addDocs = $false
    $buildWix = $false
    $wixUpdate = $false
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
            '--notest' { $noTest = $true }
            '--lto' { $withLto = $true }
            '--with-pdb' { $withPdb = $true }
            '--save-cache' { $saveCache = $true }
            '--add-docs' { $addDocs = $true }
            { $_ -in @('--build-wix','build_wix','--build_wix') } { $buildWix = $true }
            { $_ -in @('--wix-update','wix_update','--wix_update') } { $wixUpdate = $true; $buildWix = $true }
            default { throw "Unknown build argument: $argument" }
        }
    }
    $requestedModes = @($requestedModes | Select-Object -Unique)
    if ($requestedModes.Count -gt 1) { throw '--debug and --release cannot be combined' }
    if ($requestedModes.Count -eq 1) { $Configuration = $requestedModes[0] }
    if ($buildWix -and -not $IsWindows) { throw 'WiX MSI builds require Windows' }
    if ($withPdb -and -not $IsWindows) { throw '--with-pdb requires Windows with MSVC' }
    $source = (Resolve-Path -LiteralPath $SourceDirectory).Path
    $sdk = Test-Path -LiteralPath (Join-Path $source 'Makefile.msvc')
    if (($withPdb -or $addDocs -or $buildWix) -and -not $sdk) {
        throw '--with-pdb, --add-docs and WiX are SDK build options'
    }
    if ($buildWix) {
        foreach ($tool in @('python','candle.exe','light.exe')) {
            Get-Command $tool -ErrorAction Stop | Out-Null
        }
    }
    $backend = if ($env:AXIOM_BUILD_SYSTEM) { $env:AXIOM_BUILD_SYSTEM.ToLowerInvariant() } else { 'auto' }
    if ($backend -notin @('auto','cmake','make')) { throw 'AXIOM_BUILD_SYSTEM must be auto, cmake or make' }
    $useMake = $backend -eq 'make' -or ($backend -eq 'auto' -and -not (Get-Command cmake -ErrorAction SilentlyContinue))
    $platform = if ($IsWindows) { 'windows' } elseif ($IsLinux) { 'linux' } elseif ($IsMacOS) { 'macos' } else { throw 'Unsupported build platform' }
    if (-not $BuildDirectory) {
        $BuildDirectory = if ($sdk) { Join-Path $source "build-cmake/$platform/$Configuration" } else { Join-Path $source "build-pwsh/$platform/$Configuration" }
    }
    if (-not $InstallDirectory) { $InstallDirectory = Join-Path $source 'dist' }
    if ($Jobs -eq 0) {
        $Jobs = if ($env:AXIOM_BUILD_JOBS) { [int]$env:AXIOM_BUILD_JOBS } elseif ($env:CMAKE_BUILD_PARALLEL_LEVEL) { [int]$env:CMAKE_BUILD_PARALLEL_LEVEL } else { [Math]::Min(8,[Environment]::ProcessorCount) }
    }
    if ($Jobs -lt 1) { throw 'Jobs must be positive' }
    if ($useMake -and $sdk) {
        & (Join-Path $PSScriptRoot 'make/build.ps1') -SourceDirectory $source -Check:$Check -NoTest:$noTest -WithPdb:$withPdb -WithLto:$withLto `
            -SaveCache:$saveCache -AddDocs:$addDocs -BuildWix:$buildWix -WixUpdate:$wixUpdate -Jobs $Jobs -Configuration $Configuration -InstallDirectory $InstallDirectory
        exit $LASTEXITCODE
    }
    # A failed CMake build is an error; only tool absence selects the fallback.
    Get-Command cmake -ErrorAction Stop | Out-Null
    if (-not $noTest) { Get-Command ctest -ErrorAction Stop | Out-Null }
    if ($Check) { Write-Host "CMake build environment ready; configuration=$Configuration; parallel jobs=$Jobs"; exit 0 }
    $buildPath = [IO.Path]::GetFullPath($BuildDirectory)
    $expected = if ($sdk) { Join-Path $source "build-cmake/$platform/$Configuration" } else { Join-Path $source "build-pwsh/$platform/$Configuration" }
    if ($buildPath.TrimEnd('\','/') -ne ([IO.Path]::GetFullPath($expected)).TrimEnd('\','/')) {
        throw "Build cache must be $expected"
    }
    foreach ($cache in @((Join-Path $source $(if ($sdk) { 'build-cmake' } else { 'build-pwsh' })),(Split-Path $buildPath -Parent),$buildPath,(Join-Path $buildPath 'bootstrap'))) {
        if ((Test-Path -LiteralPath $cache) -and ((Get-Item -LiteralPath $cache -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Build cache must not be a symbolic link or junction: $cache"
        }
    }
    $lockDirectory = Join-Path $source '.build-cmake.lockdir'
    $lock = $null
    if ($sdk) {
        New-Item -ItemType Directory -Path $lockDirectory -ErrorAction Stop | Out-Null
    } else {
        $lock = [IO.File]::Open((Join-Path $source '.build-pwsh.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
    }
    try {
        . (Join-Path $PSScriptRoot 'build-cache.ps1')
        Initialize-AxiomBuildCache $source $buildPath
        $visualStudio = $IsWindows -and (-not $env:CMAKE_GENERATOR -or $env:CMAKE_GENERATOR -like 'Visual Studio*')
        if ($visualStudio -and $sdk) {
            . (Join-Path $PSScriptRoot 'msbuild-cache.ps1')
            Clear-RelocatedMsbuildState $buildPath $Configuration
        }
        $multiConfig = $visualStudio -or $env:CMAKE_GENERATOR -in @('Ninja Multi-Config','Xcode')
        $pdbOption = if ($withPdb) { 'ON' } else { 'OFF' }
        $testingOption = if ($noTest) { 'OFF' } else { 'ON' }
        $ltoOption = if ($withLto) { 'ON' } else { 'OFF' }
        $configure = @('-S', $source, '-B', $buildPath, "-DBUILD_TESTING=$testingOption")
        if ($sdk) {
            $configure += @("-DAXIOM_WITH_LTO=$ltoOption", "-DAXIOM_WITH_PDB=$pdbOption")
        } else {
            $configure += "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=$ltoOption"
        }
        if ($visualStudio) { $configure += @('-A', 'x64') }
        if (-not $multiConfig) { $configure += "-DCMAKE_BUILD_TYPE=$Configuration" }
        if (Test-Path -LiteralPath (Join-Path $source 'src/axiom/crc32.ax')) {
            if ($Configuration -eq 'Release') {
                $bootstrap = Join-Path $buildPath 'bootstrap'
                Initialize-AxiomBuildCache $buildPath $bootstrap
                if ($visualStudio -and $sdk) { Clear-RelocatedMsbuildState $bootstrap Release }
                $bootstrapArguments = @('-S',$source,'-B',$bootstrap,
                    '-DAXIOM_RUNTIME_REWRITE=OFF','-DAXIOM_BUILD_RUNTIME_OBJECT=ON','-DBUILD_TESTING=OFF',
                    "-DAXIOM_WITH_LTO=$ltoOption")
                if ($visualStudio) { $bootstrapArguments += @('-A','x64') }
                if (-not $multiConfig) { $bootstrapArguments += '-DCMAKE_BUILD_TYPE=Release' }
                Invoke-AxiomBuildStep 'Bootstrap configure' cmake $bootstrapArguments $bootstrap
                Invoke-AxiomBuildStep 'Bootstrap compiler/AOT/runtime object' cmake @('--build',$bootstrap,'--config','Release','--target','axiom_runtime_object','--parallel',"$Jobs") $bootstrap
                $objectExtension = if ($IsWindows) { 'obj' } else { 'o' }
                $runtimeObject = Join-Path $bootstrap "runtime/primitives.$objectExtension"
                $configure += @('-DAXIOM_RUNTIME_REWRITE=ON',"-DAXIOM_RUNTIME_REWRITE_OBJECT=$runtimeObject")
            } else {
                $configure += '-DAXIOM_RUNTIME_REWRITE=OFF'
            }
        }
        Invoke-AxiomBuildStep 'CMake configure' cmake $configure $buildPath
        Invoke-AxiomBuildStep 'SDK and standard-library compilation' cmake @('--build',$buildPath,'--config',$Configuration,'--parallel',"$Jobs") $buildPath
        if (-not $noTest) {
            Invoke-AxiomBuildStep 'Tests' ctest @('--test-dir',$buildPath,'-C',$Configuration,'--output-on-failure') $buildPath
        }
        Invoke-AxiomBuildStep 'Installation' cmake @('--install',$buildPath,'--config',$Configuration,'--prefix',$InstallDirectory) $buildPath
        if ($addDocs -or $buildWix) {
            & (Join-Path $PSScriptRoot 'package-sdk.ps1') -SourceDirectory $source -InstallDirectory $InstallDirectory `
                -AddDocs:$addDocs -BuildWix:$buildWix -WixUpdate:$wixUpdate
        }
        foreach ($cache in @((Join-Path $source $(if ($sdk) { 'build-cmake' } else { 'build-pwsh' })),(Split-Path $buildPath -Parent),$buildPath)) {
            if ((Get-Item -LiteralPath $cache -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Refusing to clean a symbolic-link or junction cache: $cache"
            }
        }
        if (-not $saveCache) { Remove-Item -LiteralPath $buildPath -Recurse -Force }
    } finally {
        if ($null -ne $lock) { $lock.Dispose() }
        elseif ($sdk) { Remove-Item -LiteralPath $lockDirectory -Force }
    }
    Write-Host 'Build and installation completed'
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    if ($_.ScriptStackTrace) { [Console]::Error.WriteLine($_.ScriptStackTrace) }
    exit 1
}
