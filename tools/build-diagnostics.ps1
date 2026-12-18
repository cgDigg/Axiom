# Preserve native stdout/stderr and report the exact failing invocation.
function Invoke-AxiomBuildStep {
    param([string]$Stage, [string]$Executable, [string[]]$Arguments, [string]$CacheDirectory)
    & $Executable @Arguments
    $status = $LASTEXITCODE
    if ($status -eq 0) { return }
    $invocation = '& ' + ((@($Executable) + $Arguments | ForEach-Object { "'" + $_.Replace("'", "''") + "'" }) -join ' ')
    throw ("Build failed: $Stage (exit code $status)`nWorking directory: $((Get-Location).Path)`nCommand: $invocation`nArtifacts retained at: $CacheDirectory")
}
