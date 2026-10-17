#requires -Version 7.0
param([string]$Compiler = (Join-Path $PSScriptRoot '../dist/bin/axiomc.exe'))
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    foreach ($source in @('string.ax','system.ax')) {
        & $Compiler $source --library -I (Split-Path -Parent $Compiler)
        if ($LASTEXITCODE -ne 0) { throw "Standard library compilation failed: $source ($LASTEXITCODE)" }
    }
} finally { Pop-Location }
