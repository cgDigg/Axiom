#requires -Version 7.0
param([switch]$Check, [int]$Jobs = 0)
& (Join-Path $PSScriptRoot '../tools/build-common.ps1') -SourceDirectory $PSScriptRoot -Check:$Check -Jobs $Jobs
exit $LASTEXITCODE
