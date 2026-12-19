param(
    [Parameter(Mandatory)][string]$Compiler,
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$StdDirectory,
    [Parameter(Mandatory)][string]$SourceStd,
    [Parameter(Mandatory)][string]$Work
)
$ErrorActionPreference = 'Stop'
$Work = [IO.Path]::GetFullPath($Work)
$std = Join-Path $Work 'std'
[void][IO.Directory]::CreateDirectory($std)
Copy-Item (Join-Path $SourceStd '*.ax') $std -Force
Copy-Item (Join-Path $StdDirectory '*.axbin') $std -Force
Copy-Item (Join-Path $StdDirectory '*.symbol') $std -Force
Push-Location $Work
try {
    foreach ($mode in @('source-first','symbol-first')) {
        $program = Join-Path $Work "$mode.axbin"
        & $Compiler (Join-Path $PSScriptRoot 'portable_stdlib.ax') -I $std "--$mode" -o $program
        if ($LASTEXITCODE -ne 0) { throw "Standard library compile failed ($LASTEXITCODE)" }
        foreach ($runtimeMode in @('--vm','--silent')) {
            & $Runtime $runtimeMode $program $Work
            if ($LASTEXITCODE -ne 42) { throw "Standard library runtime failed ($LASTEXITCODE)" }
        }
    }
} finally { Pop-Location }
