#requires -Version 7.0
[CmdletBinding(PositionalBinding=$false)]
param([switch]$Check, [Alias('j')][int]$Jobs = 0, [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
      [Parameter(ValueFromRemainingArguments=$true)][string[]]$ModeArguments = @())
& (Join-Path $PSScriptRoot 'src/build.ps1') @PSBoundParameters
exit $LASTEXITCODE
