[CmdletBinding()]
param(
    [string]$BinaryDirectory = (Join-Path $PSScriptRoot '..\..\dist\bin'),
    [string]$OutputDirectory = (Join-Path ([IO.Path]::GetTempPath()) ('axiom-assembly-aot-' + [guid]::NewGuid().ToString('N'))),
    [int[]]$FunctionCounts = @(1000, 5000, 10000),
    [ValidateRange(1, 100)][int]$ShortSamples = 21,
    [ValidateRange(1, 100)][int]$LongSamples = 7,
    [ValidateRange(0, 10)][int]$Warmups = 2,
    [string]$Assembler,
    [string]$Linker,
    [string]$LibraryDirectory
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'benchmark_helpers.ps1')
if (-not $IsWindows) {
    throw 'This benchmark measures the Windows x64 MASM toolchain; it does not claim Linux/macOS results'
}
$BinaryDirectory = (Resolve-Path -LiteralPath $BinaryDirectory).Path
if (-not $Assembler) {
    $candidates = @(Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\bin\Hostx64\x64\ml64.exe')
    $Assembler = ($candidates | Sort-Object { [version]$_.Directory.Parent.Parent.Parent.Name } -Descending | Select-Object -First 1).FullName
}
if (-not $Linker) {
    $Linker = Join-Path (Split-Path -Parent $Assembler) 'link.exe'
}
if (-not $LibraryDirectory) {
    $sdk = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\Lib' -Directory |
        Sort-Object { [version]$_.Name } -Descending | Where-Object { Test-Path (Join-Path $_.FullName 'um\x64\kernel32.lib') } |
        Select-Object -First 1
    $LibraryDirectory = Join-Path $sdk.FullName 'um\x64'
}
foreach ($path in @($Assembler, $Linker, (Join-Path $LibraryDirectory 'kernel32.lib'))) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Required real toolchain file is missing: $path"
    }
}
$Assembler = (Resolve-Path -LiteralPath $Assembler).Path
$Linker = (Resolve-Path -LiteralPath $Linker).Path
$LibraryDirectory = (Resolve-Path -LiteralPath $LibraryDirectory).Path
[void](New-Item -ItemType Directory -Path $OutputDirectory -Force)
$OutputDirectory = (Resolve-Path -LiteralPath $OutputDirectory).Path
$snapshot = Join-Path $OutputDirectory 'tools'
[void](New-Item -ItemType Directory -Path $snapshot -Force)
$binaryNames = @('axiomc.exe', 'axiom.exe', 'axiom-aot.exe', 'axbin-dump.exe', 'AxiomCore.dll')
$binaries = foreach ($name in $binaryNames) {
    $original = Join-Path $BinaryDirectory $name
    Copy-Item -LiteralPath $original -Destination (Join-Path $snapshot $name) -Force
    [pscustomobject]@{
        name = $name
        sha256 = (Get-FileHash -LiteralPath (Join-Path $snapshot $name)).Hash
        bytes = (Get-Item -LiteralPath (Join-Path $snapshot $name)).Length
        original_path = $original
        original_write_time = (Get-Item -LiteralPath $original).LastWriteTime.ToString('o')
    }
}
$rows = [Collections.Generic.List[object]]::new()
$artifacts = [Collections.Generic.List[object]]::new()
$utf8 = [Text.UTF8Encoding]::new($false)
$compiler = Join-Path $snapshot 'axiomc.exe'
$vm = Join-Path $snapshot 'axiom.exe'
$aot = Join-Path $snapshot 'axiom-aot.exe'
$dump = Join-Path $snapshot 'axbin-dump.exe'

function Measure-Stage {
    param([string]$Workload, [string]$Stage, [string]$Program, [string[]]$CommandArguments, [int]$Count)

    for ($iteration = 0; $iteration -lt $Warmups; $iteration++) {
        [void](Invoke-BenchmarkProcess $Program $CommandArguments $OutputDirectory $LibraryDirectory)
    }
    $timings = for ($iteration = 0; $iteration -lt $Count; $iteration++) {
        (Invoke-BenchmarkProcess $Program $CommandArguments $OutputDirectory $LibraryDirectory).milliseconds
    }
    $statistics = Get-BenchmarkStatistics $timings
    $row = [ordered]@{ workload = $Workload; stage = $Stage }
    foreach ($property in $statistics.PSObject.Properties) {
        $row[$property.Name] = $property.Value
    }
    $rows.Add([pscustomobject]$row)
    Write-Host ('{0,-16} {1,-14} median={2,10:N3} ms  P95={3,10:N3} ms' -f $Workload, $Stage, $statistics.median_ms, $statistics.p95_ms)
}

$workloads = [Collections.Generic.List[object]]::new()
$workloads.Add([pscustomobject]@{ name = 'empty'; source = "func main:int() {`n    return 0;`n}`n"; count = $ShortSamples; iterations = 0; functions = 1 })
foreach ($name in @('integer_loop', 'call_loop', 'branch_loop')) {
    $workloads.Add([pscustomobject]@{ name = $name; source = [IO.File]::ReadAllText((Join-Path $PSScriptRoot "$name.ax")); count = $LongSamples; iterations = $(if ($name -eq 'call_loop') { 2000000 } else { 10000000 }); functions = $(if ($name -eq 'call_loop') { 3 } else { 2 }) })
}
foreach ($count in $FunctionCounts) {
    $workloads.Add([pscustomobject]@{ name = "functions_$count"; source = New-CompileStressSource $count; count = $LongSamples; iterations = 0; functions = $count + 1 })
}
foreach ($workload in $workloads) {
    $source = Join-Path $OutputDirectory "$($workload.name).ax"
    $binary = Join-Path $OutputDirectory "$($workload.name).axbin"
    $assembly = Join-Path $OutputDirectory "$($workload.name).asm"
    $object = Join-Path $OutputDirectory "$($workload.name).obj"
    $executable = Join-Path $OutputDirectory "$($workload.name).exe"
    [IO.File]::WriteAllText($source, $workload.source, $utf8)
    Measure-Stage $workload.name 'compile' $compiler @($source, '-o', $binary) $workload.count
    Measure-Stage $workload.name 'aot_pipeline' $aot @($binary, '--assembly', $assembly, '--object', $object, '-o', $executable, '--assembler', $Assembler, '--linker', $Linker, '--system-tools') $workload.count
    # Validate the complete pipeline output before independent assembly/linking overwrites it.
    [void](Invoke-BenchmarkProcess $executable @() $OutputDirectory $LibraryDirectory)
    Measure-Stage $workload.name 'assemble' $Assembler @('/nologo', '/c', "/Fo$object", $assembly) $workload.count
    Measure-Stage $workload.name 'link' $Linker @('/NOLOGO', '/NODEFAULTLIB', '/SUBSYSTEM:CONSOLE', '/ENTRY:axiom_aot_entry', "/OUT:$executable", $object, 'kernel32.lib') $workload.count
    Measure-Stage $workload.name 'vm_run' $vm @($binary) $workload.count
    Measure-Stage $workload.name 'native_run' $executable @() $workload.count
    Measure-Stage $workload.name 'dump' $dump @($binary) $workload.count
    $assemblyText = [IO.File]::ReadAllText($assembly)
    if ($assemblyText -notmatch '\bret\b' -or $assemblyText -notmatch '\bcall axiom_fn_' -or
        $assemblyText -match 'axiom_aot_execute|axiom_program:' -or
        ($workload.iterations -gt 0 -and $assemblyText -notmatch '\b(?:jnz|jmp) axiom_pc_')) {
        throw "Generated assembly is not a native AOT program: $assembly"
    }
    $listing = Invoke-BenchmarkProcess $dump @($binary) $OutputDirectory $LibraryDirectory
    [IO.File]::WriteAllText((Join-Path $OutputDirectory "$($workload.name).dump.txt"), $listing.stdout, $utf8)
    $artifacts.Add([pscustomobject]@{
        workload = $workload.name
        iterations = $workload.iterations
        functions = $workload.functions
        source_bytes = (Get-Item -LiteralPath $source).Length
        source_sha256 = (Get-FileHash -LiteralPath $source).Hash
        axbin_bytes = (Get-Item -LiteralPath $binary).Length
        assembly_bytes = (Get-Item -LiteralPath $assembly).Length
        object_bytes = (Get-Item -LiteralPath $object).Length
        executable_bytes = (Get-Item -LiteralPath $executable).Length
        native_function_calls = [regex]::Matches($assemblyText, '\bcall axiom_fn_').Count
        native_jumps = [regex]::Matches($assemblyText, '\b(?:jmp|jnz) axiom_pc_').Count
    })
}
$result = [ordered]@{
    measured_at = [DateTimeOffset]::Now.ToString('o')
    os = [Environment]::OSVersion.VersionString
    processor = $env:PROCESSOR_IDENTIFIER
    logical_processors = [Environment]::ProcessorCount
    powershell = $PSVersionTable.PSVersion.ToString()
    binary_directory = $BinaryDirectory
    output_directory = $OutputDirectory
    assembler = $Assembler
    assembler_sha256 = (Get-FileHash -LiteralPath $Assembler).Hash
    linker = $Linker
    linker_sha256 = (Get-FileHash -LiteralPath $Linker).Hash
    library_directory = $LibraryDirectory
    warmups = $Warmups
    short_samples = $ShortSamples
    long_samples = $LongSamples
    binaries = @($binaries)
    artifacts = @($artifacts)
    rows = @($rows)
    measurement = 'Wall clock, including process startup, input/output and captured output. aot_pipeline includes generation, real assembly and linking; no isolated generation measurement.'
}
$resultPath = Join-Path $OutputDirectory 'results.json'
[IO.File]::WriteAllText($resultPath, ($result | ConvertTo-Json -Depth 8), $utf8)
Write-Host "Results: $resultPath"
