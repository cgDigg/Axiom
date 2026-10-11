#requires -Version 7.0
param([string]$Compiler = (Join-Path $PSScriptRoot '../dist/bin/axiomc.exe'))
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    & $Compiler 'String.ax' --library
    if ($LASTEXITCODE -ne 0) { throw "Standard library compilation failed: $LASTEXITCODE" }
} finally { Pop-Location }
