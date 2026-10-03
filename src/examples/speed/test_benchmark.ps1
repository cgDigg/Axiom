Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'benchmark_helpers.ps1')

function Assert-Equal {
    param($Actual, $Expected)
    if ($Actual -ne $Expected) {
        throw "Expected $Expected, got $Actual"
    }
}

$statistics = Get-BenchmarkStatistics @(5, 1, 4, 2, 3)
Assert-Equal $statistics.median_ms 3
Assert-Equal $statistics.p95_ms 5
Assert-Equal $statistics.mean_ms 3
Assert-Equal (Get-BenchmarkStatistics @(1, 4, 2, 3)).median_ms 2.5
Assert-Equal (Get-BenchmarkStatistics @(8)).p95_ms 8
Assert-Equal (Get-BenchmarkStatistics (1..20)).p95_ms 19
foreach ($samples in @(@(), @(-1), @([double]::NaN))) {
    $failed = $false
    try {
        [void](Get-BenchmarkStatistics $samples)
    } catch {
        $failed = $true
    }
    Assert-Equal $failed $true
}
$source = New-CompileStressSource 3
Assert-Equal ([regex]::Matches($source, 'func work_').Count) 3
Assert-Equal ([regex]::Matches($source, 'total = total \+ work_').Count) 3
Assert-Equal $source.Contains('return total - 6;') $true
foreach ($count in @(0, 20001)) {
    $failed = $false
    try {
        [void](New-CompileStressSource $count)
    } catch {
        $failed = $true
    }
    Assert-Equal $failed $true
}
$parserErrors = $null
[void][Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot 'run_benchmark.ps1'), [ref]$null, [ref]$parserErrors)
Assert-Equal $parserErrors.Count 0
$probe = Join-Path $PSScriptRoot 'process_probe.ps1'
$arguments = @('-NoProfile', '-File', $probe, '-Payload', 'space ; & argument')
$process = Invoke-BenchmarkProcess ([Environment]::ProcessPath) $arguments $PSScriptRoot 'library with spaces'
Assert-Equal $process.stdout 'space ; & argument|library with spaces'
Assert-Equal $process.stderr 'probe stderr'
foreach ($case in @(
    @{ arguments = @('-NoProfile', '-File', $probe, '-ExitCode', '7'); expected = 'Process failed (7)' },
    @{ arguments = @('-NoProfile', '-File', $probe, '-DelaySeconds', '5'); expected = 'Process timed out' }
)) {
    $failed = $false
    try {
        [void](Invoke-BenchmarkProcess ([Environment]::ProcessPath) $case.arguments $PSScriptRoot '' 1)
    } catch {
        Assert-Equal $_.Exception.Message.Contains($case.expected) $true
        $failed = $true
    }
    Assert-Equal $failed $true
}
Write-Host 'Benchmark statistics, generator, process handling and runner syntax tests passed'
