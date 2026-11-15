param(
    [Parameter(Mandatory)][string]$Compiler,
    [Parameter(Mandatory)][string]$Vm,
    [Parameter(Mandatory)][string]$NativeLibrary,
    [Parameter(Mandatory)][string]$FailingCompiler,
    [Parameter(Mandatory)][string]$SourceDirectory,
    [string]$AotCompiler,
    [string]$Assembler,
    [string]$Linker
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$directory = Join-Path ([IO.Path]::GetTempPath()) ('axiom std build ' + [guid]::NewGuid().ToString('N'))
$output = Join-Path $directory 'std'
$builder = Join-Path $SourceDirectory 'std/build.ps1'
foreach ($required in @('build.ps1', 'text.ax', 'numbers.ax', 'collections.ax', 'process.ax')) {
    $requiredPath = Join-Path $SourceDirectory ('std/' + $required)
    if (-not (Test-Path -LiteralPath $requiredPath -PathType Leaf)) {
        throw "Required standard library file is missing: $requiredPath"
    }
}
New-Item -ItemType Directory -Path $output -Force | Out-Null
try {
    Copy-Item -LiteralPath $NativeLibrary -Destination $output
    [IO.File]::WriteAllText((Join-Path $output 'keep.txt'), 'keep existing files')
    & $builder -Compiler $Compiler -OutputDirectory $output -Modules @('text', 'numbers', 'collections', 'process')
    foreach ($module in @('text', 'numbers', 'collections', 'process')) {
        foreach ($extension in @('ax', 'axbin', 'symbol')) {
            if (-not (Test-Path -LiteralPath (Join-Path $output "$module.$extension"))) {
                throw "Missing packaged module: $module.$extension"
            }
        }
    }
    $fixture = Join-Path $SourceDirectory 'tools/tests/practical_stdlib.ax'
    $application = Join-Path $output 'application.axbin'
    & $Compiler $fixture -I $output -o $application
    if ($LASTEXITCODE -ne 0) {
        throw 'Packaged library application did not compile'
    }
    & $Vm $application
    if ($LASTEXITCODE -ne 42) {
        throw 'Packaged standard libraries did not execute correctly'
    }
    $processSource = Join-Path $directory 'process-test.ax'
    [IO.File]::WriteAllText($processSource, @'
import process;
func main:int() {
    if std::Process::run("") != -1 or std::Process::start(""); {
        return 1;
    }
    return 42;
}
'@)
    & $Compiler $processSource -I $output -o (Join-Path $output 'process-test.axbin')
    if ($LASTEXITCODE -ne 0) {
        throw 'Packaged Process module did not compile'
    }
    & $Vm (Join-Path $output 'process-test.axbin')
    if ($LASTEXITCODE -ne 42) {
        throw 'Packaged Process module did not execute correctly'
    }
    $before = (Get-FileHash -LiteralPath (Join-Path $output 'text.axbin')).Hash
    $rejected = $false
    try {
        & $builder -Compiler $FailingCompiler -OutputDirectory $output -Modules @('text')
    } catch {
        $rejected = $_.Exception.Message.Contains('Standard-library compilation failed')
    }
    if (-not $rejected -or (Get-FileHash -LiteralPath (Join-Path $output 'text.axbin')).Hash -ne $before) {
        throw 'Failed builds must not publish partial module artifacts'
    }
    if ($AotCompiler -and $Assembler -and $Linker) {
        & $builder -Compiler $Compiler -AotCompiler $AotCompiler -OutputDirectory $output -Aot `
            -Assembler $Assembler -Linker $Linker
        $suffix = if ($env:OS -eq 'Windows_NT') { '.dll' } else { '.so' }
        foreach ($module in @('text', 'numbers', 'collections')) {
            if (-not (Test-Path -LiteralPath (Join-Path $output ($module + $suffix)))) {
                throw "Missing AOT library: $module$suffix"
            }
        }
    }
    if ([IO.File]::ReadAllText((Join-Path $output 'keep.txt')) -ne 'keep existing files' -or
        @(Get-ChildItem -LiteralPath $output -Directory -Filter '.std-build-*').Count -ne 0) {
        throw 'The builder removed unrelated files or left staging artifacts'
    }
    Write-Host 'Standard-library build script tests passed'
} finally {
    $resolved = [IO.Path]::GetFullPath($directory)
    $tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd([IO.Path]::DirectorySeparatorChar)
    if (-not $resolved.StartsWith($tempRoot + [IO.Path]::DirectorySeparatorChar) -or
        -not ([IO.Path]::GetFileName($resolved)).StartsWith('axiom std build ')) {
        throw 'Unsafe test cleanup path'
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
