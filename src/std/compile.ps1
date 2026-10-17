#requires -Version 7.0
param(
    [string]$Compiler = (Join-Path $PSScriptRoot '../dist/bin/axiomc.exe'),
    [string]$OutputDirectory = $PSScriptRoot,
    [string]$IncludeDirectory = (Join-Path $PSScriptRoot '../../stdlib/include')
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
[void][IO.Directory]::CreateDirectory($OutputDirectory)
Push-Location $PSScriptRoot
try {
    foreach ($source in @('string.ax','system.ax')) {
        & $Compiler $source --library -I (Split-Path -Parent $Compiler) -I $IncludeDirectory `
            -o (Join-Path $OutputDirectory ([IO.Path]::GetFileNameWithoutExtension($source) + '.axbin'))
        if ($LASTEXITCODE -ne 0) { throw "Standard library compilation failed: $source ($LASTEXITCODE)" }
    }
} finally { Pop-Location }
