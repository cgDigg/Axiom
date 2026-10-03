[CmdletBinding()]
param(
    [string]$RepositoryDirectory = (Join-Path $PSScriptRoot '..\..\..')
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'benchmark_helpers.ps1')
$RepositoryDirectory = (Resolve-Path -LiteralPath $RepositoryDirectory).Path
$invariant = [Globalization.CultureInfo]::InvariantCulture
$workloads = @('empty', 'integer_loop', 'call_loop', 'branch_loop', 'functions_1000', 'functions_5000', 'functions_10000')
$stages = @('compile', 'aot_pipeline', 'assemble', 'link', 'vm_run', 'native_run', 'dump')
$binaryNames = @('axiomc.exe', 'axiom.exe', 'axiom-aot.exe', 'axbin-dump.exe', 'AxiomCore.dll')
$statisticNames = @('median_ms', 'p95_ms', 'minimum_ms', 'maximum_ms', 'mean_ms')

function Assert-ReportCondition {
    param([bool]$Condition, [string]$Message)

    if (-not $Condition) {
        throw $Message
    }
}

function Assert-ValidHash {
    param([string]$Hash, [string]$Description)

    Assert-ReportCondition ($Hash -cmatch '^[0-9A-F]{64}$') "Invalid SHA-256 for $Description"
}

function Read-ValidatedResult {
    param([string]$Path)

    $result = Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
    $measurementDate = ([DateTimeOffset]$result.measured_at).ToString('yyyy-MM-dd', $invariant)
    Assert-ReportCondition ($measurementDate -eq '2026-10-03') "Unexpected measurement date in $Path"
    Assert-ReportCondition ($result.rows.Count -eq 49) "Expected 49 timing rows in $Path"
    Assert-ReportCondition ($result.artifacts.Count -eq 7) "Expected 7 artifacts in $Path"
    Assert-ReportCondition ($result.binaries.Count -eq 5) "Expected 5 tool binaries in $Path"
    Assert-ReportCondition ($result.warmups -eq 2) "Unexpected warm-up count in $Path"
    Assert-ReportCondition ($result.short_samples -eq 21) "Unexpected short sample count in $Path"
    Assert-ReportCondition ($result.long_samples -eq 7) "Unexpected long sample count in $Path"
    Assert-ValidHash $result.assembler_sha256 "$Path assembler"
    Assert-ValidHash $result.linker_sha256 "$Path linker"
    foreach ($name in $binaryNames) {
        $matching = @($result.binaries | Where-Object { $_.name -ceq $name })
        Assert-ReportCondition ($matching.Count -eq 1) "Missing or duplicated tool $name in $Path"
        Assert-ValidHash $matching[0].sha256 "$Path $name"
        Assert-ReportCondition ($matching[0].bytes -gt 0) "Invalid tool size for $name in $Path"
    }
    foreach ($workload in $workloads) {
        $matchingArtifacts = @($result.artifacts | Where-Object { $_.workload -ceq $workload })
        Assert-ReportCondition ($matchingArtifacts.Count -eq 1) "Missing or duplicated artifact $workload in $Path"
        $artifact = $matchingArtifacts[0]
        Assert-ValidHash $artifact.source_sha256 "$Path $workload source"
        foreach ($field in @('source_bytes', 'axbin_bytes', 'assembly_bytes', 'object_bytes', 'executable_bytes')) {
            Assert-ReportCondition ($artifact.$field -gt 0) "Invalid $field for $workload in $Path"
        }
        $matchingRows = @($result.rows | Where-Object { $_.workload -ceq $workload })
        Assert-ReportCondition ($matchingRows.Count -eq 7) "Expected 7 stages for $workload in $Path"
        foreach ($stage in $stages) {
            $matchingStage = @($matchingRows | Where-Object { $_.stage -ceq $stage })
            Assert-ReportCondition ($matchingStage.Count -eq 1) "Missing or duplicated $workload/$stage in $Path"
            $row = $matchingStage[0]
            $expectedSamples = if ($workload -eq 'empty') { 21 } else { 7 }
            Assert-ReportCondition ($row.samples -eq $expectedSamples) "Unexpected sample count for $workload/$stage in $Path"
            Assert-ReportCondition ($row.raw_ms.Count -eq $row.samples) "Raw sample count mismatch for $workload/$stage in $Path"
            $recomputed = Get-BenchmarkStatistics ([double[]]$row.raw_ms)
            foreach ($field in $statisticNames) {
                $actual = [double]$row.$field
                $expected = [double]$recomputed.$field
                Assert-ReportCondition ([double]::IsFinite($actual) -and $actual -ge 0) "Invalid $field for $workload/$stage in $Path"
                $tolerance = [math]::Max(1.0e-9, [math]::Abs($expected) * 1.0e-12)
                Assert-ReportCondition ([math]::Abs($actual - $expected) -le $tolerance) "Recomputed $field differs for $workload/$stage in $Path"
            }
        }
    }
    $result
}

$finalPath = Join-Path $RepositoryDirectory 'md\performance-aot-results.json'
$repeatPath = Join-Path $RepositoryDirectory 'md\performance-aot-repeat-results.json'
$final = Read-ValidatedResult $finalPath
$repeat = Read-ValidatedResult $repeatPath
foreach ($name in $binaryNames) {
    $finalBinary = @($final.binaries | Where-Object { $_.name -ceq $name })[0]
    $repeatBinary = @($repeat.binaries | Where-Object { $_.name -ceq $name })[0]
    Assert-ReportCondition ($finalBinary.sha256 -ceq $repeatBinary.sha256) "Tool snapshot changed between rounds: $name"
    Assert-ReportCondition ($finalBinary.bytes -eq $repeatBinary.bytes) "Tool size changed between rounds: $name"
}
foreach ($field in @('assembler_sha256', 'linker_sha256')) {
    Assert-ReportCondition ($final.$field -ceq $repeat.$field) "Toolchain changed between rounds: $field"
}
foreach ($workload in $workloads) {
    $finalArtifact = @($final.artifacts | Where-Object { $_.workload -ceq $workload })[0]
    $repeatArtifact = @($repeat.artifacts | Where-Object { $_.workload -ceq $workload })[0]
    # MASM includes the output path in OBJ records; the two run directories differ.
    foreach ($field in @('source_sha256', 'iterations', 'functions', 'source_bytes', 'axbin_bytes', 'assembly_bytes', 'executable_bytes', 'native_function_calls', 'native_jumps')) {
        Assert-ReportCondition ($finalArtifact.$field -ceq $repeatArtifact.$field) "Artifact metadata changed between rounds: $workload/$field"
    }
}
$utf8 = [Text.UTF8Encoding]::new($false)
foreach ($workload in @('integer_loop', 'call_loop', 'branch_loop')) {
    $sourcePath = Join-Path $PSScriptRoot "$workload.ax"
    $sourceText = [IO.File]::ReadAllText($sourcePath, [Text.Encoding]::UTF8)
    $sourceBytes = $utf8.GetBytes($sourceText)
    $sourceHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($sourceBytes))
    $artifact = @($final.artifacts | Where-Object { $_.workload -ceq $workload })[0]
    Assert-ReportCondition ($sourceHash -ceq $artifact.source_sha256) "Checked-in source differs from measured $workload"
    Assert-ReportCondition ($sourceBytes.Length -eq $artifact.source_bytes) "Checked-in source byte count differs from measured $workload"
}
foreach ($reportPath in @(
    (Join-Path $RepositoryDirectory 'md\性能测试.md'),
    (Join-Path $RepositoryDirectory 'docs\rst\performance.rst')
)) {
    $report = [IO.File]::ReadAllText($reportPath, [Text.Encoding]::UTF8)
    Assert-ReportCondition ($report.Contains('2026-10-03')) "Missing report date in $reportPath"
    foreach ($row in $final.rows) {
        foreach ($field in @('median_ms', 'p95_ms')) {
            $number = ([double]$row.$field).ToString('F3', $invariant)
            $pattern = '(?<![\d.])' + [regex]::Escape($number) + '(?![\d.])'
            Assert-ReportCondition ([regex]::IsMatch($report, $pattern)) "Missing $number ($($row.workload)/$($row.stage)/$field) in $reportPath"
        }
    }
    foreach ($workload in @('integer_loop', 'call_loop', 'branch_loop')) {
        $vm = @($final.rows | Where-Object { $_.workload -ceq $workload -and $_.stage -ceq 'vm_run' })[0]
        $native = @($final.rows | Where-Object { $_.workload -ceq $workload -and $_.stage -ceq 'native_run' })[0]
        Assert-ReportCondition ($native.median_ms -gt 0) "Cannot compute speedup for $workload"
        $speedup = ([double]$vm.median_ms / [double]$native.median_ms).ToString('F2', $invariant)
        $pattern = '(?<![\d.])' + [regex]::Escape($speedup) + '(?![\d.])'
        Assert-ReportCondition ([regex]::IsMatch($report, $pattern)) "Missing $speedup speedup for $workload in $reportPath"
    }
}
Write-Host 'Both result rounds, checked-in workloads and RST/Markdown report statistics passed consistency tests'
