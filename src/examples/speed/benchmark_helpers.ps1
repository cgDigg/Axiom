Set-StrictMode -Version Latest

function Get-BenchmarkStatistics {
    param([double[]]$Samples)

    if ($Samples.Count -eq 0 -or @($Samples | Where-Object { $_ -lt 0 -or -not [double]::IsFinite($_) }).Count -ne 0) {
        throw 'Samples must contain finite, non-negative timings'
    }
    $sorted = @($Samples | Sort-Object)
    $middle = [int][math]::Floor($sorted.Count / 2)
    $median = if ($sorted.Count % 2) { $sorted[$middle] } else { ($sorted[$middle - 1] + $sorted[$middle]) / 2 }
    [pscustomobject]@{
        samples = $Samples.Count
        median_ms = $median
        p95_ms = $sorted[[int][math]::Ceiling($sorted.Count * 0.95) - 1]
        minimum_ms = $sorted[0]
        maximum_ms = $sorted[-1]
        mean_ms = ($Samples | Measure-Object -Average).Average
        raw_ms = $Samples
    }
}

function New-CompileStressSource {
    param([int]$FunctionCount)

    if ($FunctionCount -lt 1 -or $FunctionCount -gt 20000) {
        throw 'FunctionCount must be between 1 and 20000'
    }
    $text = [Text.StringBuilder]::new()
    [long]$expected = 0
    for ($index = 0; $index -lt $FunctionCount; $index++) {
        $name = 'work_{0:D5}' -f $index
        [void]$text.AppendLine("func ${name}:int(int input) {")
        [void]$text.AppendLine("    return input + $($index % 17);")
        [void]$text.AppendLine('}')
        $expected += ($index % 7) + ($index % 17)
    }
    [void]$text.AppendLine('func main:int() {')
    [void]$text.AppendLine('    value total:int = 0;')
    for ($index = 0; $index -lt $FunctionCount; $index++) {
        $name = 'work_{0:D5}' -f $index
        [void]$text.AppendLine("    total = total + $name($($index % 7));")
    }
    [void]$text.AppendLine("    return total - $expected;")
    [void]$text.AppendLine('}')
    $text.ToString()
}

function Invoke-BenchmarkProcess {
    param(
        [string]$FilePath,
        [string[]]$Arguments = @(),
        [string]$WorkingDirectory,
        [string]$LibraryDirectory,
        [int]$TimeoutSeconds = 60
    )

    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = $FilePath
    $info.WorkingDirectory = $WorkingDirectory
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    foreach ($argument in $Arguments) {
        [void]$info.ArgumentList.Add($argument)
    }
    if ($LibraryDirectory) {
        $info.Environment['LIB'] = $LibraryDirectory
    }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $info
    $watch = [Diagnostics.Stopwatch]::StartNew()
    try {
        [void]$process.Start()
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
            $process.Kill($true)
            throw "Process timed out: $FilePath"
        }
        $output = $stdout.GetAwaiter().GetResult()
        $errorOutput = $stderr.GetAwaiter().GetResult()
        $watch.Stop()
        if ($process.ExitCode -ne 0) {
            throw "Process failed ($($process.ExitCode)): $FilePath $($Arguments -join ' ')`n$output`n$errorOutput"
        }
        [pscustomobject]@{
            milliseconds = $watch.Elapsed.TotalMilliseconds
            stdout = $output
            stderr = $errorOutput
        }
    } finally {
        $process.Dispose()
    }
}
