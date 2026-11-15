param([string]$Payload, [int]$ExitCode = 0, [int]$DelaySeconds = 0)
if ($DelaySeconds) {
    Start-Sleep -Seconds $DelaySeconds
}
[Console]::Write($Payload + '|' + $env:LIB)
[Console]::Error.Write('probe stderr')
exit $ExitCode
