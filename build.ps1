#requires -Version 7.0
param([switch]$Check, [int]$Jobs = 0)
& (Join-Path $PSScriptRoot 'src/build.ps1') -Check:$Check -Jobs $Jobs
exit $LASTEXITCODE
