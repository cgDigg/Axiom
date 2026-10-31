#requires -Version 7.0
[CmdletBinding(PositionalBinding=$false)]
param([switch]$Check, [Alias('j')][int]$Jobs = 0, [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
      [Parameter(ValueFromRemainingArguments=$true)][string[]]$ModeArguments = @())
if ($PSBoundParameters.ContainsKey('Debug') -and $PSBoundParameters['Debug']) {
    $ModeArguments = @('--debug') + $ModeArguments
}
& (Join-Path $PSScriptRoot '../tools/build-common.ps1') -SourceDirectory $PSScriptRoot -Check:$Check -Jobs $Jobs -Configuration $Configuration -ModeArguments $ModeArguments
exit $LASTEXITCODE
