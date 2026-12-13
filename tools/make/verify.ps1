#requires -Version 7.0
param([ValidateSet('Debug','Release')][string]$Mode = 'Release', [int]$Jobs = 4)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$source = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../src'))
& (Join-Path $PSScriptRoot 'build.ps1') -SourceDirectory $source -Configuration $Mode -Check -Jobs $Jobs
$poison = Join-Path $source ('build-nmake/windows/no-cmake-' + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($poison)
$prefix = Join-Path $source "build-nmake/windows/package-$Mode"
$previousPath = $env:PATH
try {
    foreach ($tool in @('cmake','ctest')) { [IO.File]::WriteAllText("$poison/$tool.cmd","@echo Forbidden build-framework invocation 1>&2`r`n@exit /b 99`r`n") }
    $env:PATH = "$poison;$env:PATH"
    if ((Get-Command cmake).Source -ne (Join-Path $poison 'cmake.cmd')) { throw 'Forbidden-tool fixture is not active' }
    & (Join-Path $PSScriptRoot 'build.ps1') -SourceDirectory $source -Configuration $Mode -Jobs $Jobs -InstallDirectory $prefix
    if ($LASTEXITCODE -ne 0) { throw 'Independent total build failed' }
    if (Test-Path -LiteralPath (Join-Path $source "build-nmake/windows/$Mode")) { throw 'Successful build cache was not cleaned' }
    $env:PATH = "$prefix/bin;$env:PATH"
    [IO.File]::WriteAllText("$poison/proof.ax",'import os;func main:int(){os::sleep(0);return 42;}')
    & "$prefix/bin/axiomc.exe" "$poison/proof.ax" -o "$poison/proof.axbin"
    if ($LASTEXITCODE -ne 0) { throw 'Installed compiler failed' }
    & "$prefix/bin/axiom-aot.exe" "$poison/proof.axbin" --system-tools --assembler (Get-Command ml64).Source --linker (Get-Command link).Source -o "$poison/proof.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Installed AOT toolchain failed' }
    & "$poison/proof.exe"
    if ($LASTEXITCODE -ne 42) { throw 'Relocated AOT returned the wrong result' }
    Write-Host "Complete $Mode pipeline verified without CMake/CTest; relocated SDK works after cache cleanup"
} finally {
    $env:PATH = $previousPath
    & (Join-Path $PSScriptRoot 'windows.ps1') -Action Clean -Build $poison
}
