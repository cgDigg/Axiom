#requires -Version 7.0
param([Parameter(Mandatory)][string]$SourceDirectory,
      [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
      [int]$Jobs = 2, [string]$InstallDirectory, [switch]$Check, [switch]$NoTest, [switch]$WithPdb, [switch]$WithLto,
      [switch]$SaveCache, [switch]$AddDocs, [switch]$BuildWix, [switch]$WixUpdate)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
. (Join-Path $PSScriptRoot '../build-diagnostics.ps1')
if ($Jobs -lt 1) { throw 'Jobs must be positive' }
$source = (Resolve-Path -LiteralPath $SourceDirectory).Path
if (-not $IsWindows) {
    if ($BuildWix -or $WixUpdate) { throw 'WiX MSI builds require Windows' }
    if ($WithPdb) { throw '--with-pdb requires Windows with MSVC' }
    $arguments = @((Join-Path $PSScriptRoot 'build.sh'),"$Jobs",'--config',$Configuration)
    if ($Check) { $arguments += '--check' }
    if ($WithLto) { $arguments += '--lto' }
    if ($NoTest) { $arguments += '--notest' }
    if ($SaveCache) { $arguments += '--save-cache' }
    if ($AddDocs) { $arguments += '--add-docs' }
    if ($InstallDirectory) { $env:AXIOM_INSTALL_PREFIX = [IO.Path]::GetFullPath($InstallDirectory) }
    & bash @arguments
    exit $LASTEXITCODE
}
if (@(@('cl.exe','nmake.exe','rc.exe','ml64.exe','link.exe') | Where-Object { -not (Get-Command $_ -ErrorAction SilentlyContinue) }).Count) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Use an x64 MSVC developer terminal' }
    $installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $installation) { throw 'MSVC x64 tools not found' }
    $environment = Join-Path $installation 'Common7/Tools/VsDevCmd.bat'
    $settings = & cmd.exe /d /c "chcp 65001 >nul && call `"$environment`" -arch=x64 -host_arch=x64 >nul && set"
    if ($LASTEXITCODE -ne 0) { throw 'MSVC environment initialization failed' }
    foreach ($line in $settings) {
        if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1],$Matches[2],'Process') }
    }
}
foreach ($command in @('cl.exe','nmake.exe','lib.exe','link.exe','ml64.exe','rc.exe','pwsh')) { Get-Command $command -ErrorAction Stop | Out-Null }
if ($Check) { Write-Host "NMake environment ready; configuration=$Configuration; parallel jobs=$Jobs"; exit 0 }
if (-not $InstallDirectory) { $InstallDirectory = Join-Path $source 'dist' }
$lock = [IO.File]::Open((Join-Path $source '.build-nmake.lock'),'OpenOrCreate','ReadWrite','None')
$previous = Get-Location
try {
    . (Join-Path $PSScriptRoot '../build-cache.ps1')
    Initialize-AxiomBuildCache $source (Join-Path $source "build-nmake/windows/$Configuration")
    Set-Location $source
    $ltoFlag = if ($WithLto) { 1 } else { 0 }
    $noTestFlag = if ($NoTest) { 1 } else { 0 }
    $rewrite = 0
    $runtime = ''
    if ($Configuration -eq 'Release') {
        Initialize-AxiomBuildCache $source (Join-Path $source 'build-nmake/windows/bootstrap')
        Invoke-AxiomBuildStep 'Bootstrap compiler/AOT/runtime object' nmake @('/nologo','/f','Makefile.msvc','BUILD=build-nmake/windows/bootstrap','MODE=Release','RUNTIME_REWRITE=0',"JOBS=$Jobs",'NOTEST=1',"WITH_LTO=$ltoFlag",'runtime-object') (Join-Path $source 'build-nmake/windows/bootstrap')
        $rewrite = 1
        $runtime = Join-Path $source 'build-nmake/windows/bootstrap/runtime/primitives.obj'
    }
    $pdbFlag = if ($WithPdb) { 1 } else { 0 }
    $options = @('/nologo','/f','Makefile.msvc',"BUILD=build-nmake/windows/$Configuration","MODE=$Configuration","JOBS=$Jobs","RUNTIME_REWRITE=$rewrite","RUNTIME_OBJECT=$runtime","WITH_PDB=$pdbFlag","WITH_LTO=$ltoFlag","NOTEST=$noTestFlag")
    Invoke-AxiomBuildStep 'NMake SDK and standard-library compilation' nmake ($options + 'all') (Join-Path $source "build-nmake/windows/$Configuration")
    $noTestFlag = if ($NoTest) { 1 } else { 0 }
    Invoke-AxiomBuildStep 'NMake tests and installation' nmake ($options + @("PREFIX=$InstallDirectory","NOTEST=$noTestFlag",'install')) (Join-Path $source "build-nmake/windows/$Configuration")
    if ($AddDocs -or $BuildWix -or $WixUpdate) {
        & (Join-Path $PSScriptRoot '../package-sdk.ps1') -SourceDirectory $source -InstallDirectory $InstallDirectory `
            -AddDocs:$AddDocs -BuildWix:$BuildWix -WixUpdate:$WixUpdate
    }
    if (-not $SaveCache) {
        & (Join-Path $PSScriptRoot 'windows.ps1') -Action Clean -Build "build-nmake/windows/$Configuration"
        if ($Configuration -eq 'Release') { & (Join-Path $PSScriptRoot 'windows.ps1') -Action Clean -Build 'build-nmake/windows/bootstrap' }
    }
} finally { Set-Location $previous; $lock.Dispose() }
Write-Host 'NMake build and installation completed'
