#requires -Version 7.0
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
foreach ($entry in @('build.ps1','src/build.ps1')) {
    $output = & pwsh -NoProfile -File (Join-Path $root $entry) -Check -j 3 2>&1
    if ($LASTEXITCODE -ne 0 -or "$output" -notmatch 'jobs=3') {
        throw "Parallel count was not forwarded: $entry $output"
    }
    $output = & pwsh -NoProfile -File (Join-Path $root $entry) -Check -j -1 2>&1
    if ($LASTEXITCODE -eq 0) { throw "Negative parallel count accepted: $entry" }
}
Write-Host 'PowerShell -j forwarding and invalid count checks passed'
