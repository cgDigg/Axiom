#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$Compiler,
    [string]$OutputDirectory,
    [string]$LibraryDirectory,
    [string]$SourceDirectory = (Join-Path $PSScriptRoot '../src/std'),
    [string]$Manifest = (Join-Path $PSScriptRoot 'stdlib-modules.txt')
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if (-not $LibraryDirectory) { $LibraryDirectory = Join-Path $PSScriptRoot '../src/dist/bin' }
if (-not $Compiler) { $Compiler = Join-Path $LibraryDirectory $(if ($IsWindows) { 'axiomc.exe' } else { 'axiomc' }) }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $LibraryDirectory 'std' }
& cmake "-DCOMPILER=$Compiler" "-DSOURCE_DIRECTORY=$SourceDirectory" `
    "-DLIBRARY_DIRECTORY=$LibraryDirectory" "-DOUTPUT_DIRECTORY=$OutputDirectory" `
    "-DMANIFEST=$Manifest" -P (Join-Path $PSScriptRoot 'compile-stdlib.cmake')
if ($LASTEXITCODE -ne 0) { throw 'Standard-library compilation failed' }
