#requires -Version 7.0
param([Parameter(Mandatory)][string]$Compiler,
      [Parameter(Mandatory)][string]$SourceDirectory)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$directory = Join-Path ([IO.Path]::GetTempPath()) "axiom-std-path-$([guid]::NewGuid())"
$oldPath = $env:PATH
$oldLocation = Get-Location
try {
    $bin = Join-Path $directory 'sdk bin'
    $work = Join-Path $directory 'project'
    [void][IO.Directory]::CreateDirectory((Join-Path $bin 'std'))
    [void][IO.Directory]::CreateDirectory($work)
    $extension = [IO.Path]::GetExtension($Compiler)
    $probe = Join-Path $bin "axiomc-path-probe$extension"
    Copy-Item -LiteralPath $Compiler -Destination $probe
    Get-ChildItem -LiteralPath (Split-Path $Compiler) -File |
        Where-Object { $_.Extension -in '.dll', '.so', '.dylib' } |
        Copy-Item -Destination $bin
    [IO.File]::WriteAllText((Join-Path $bin 'std/path_probe.ax'),
        'export; func answer:public int(){return 42;}')
    Copy-Item -LiteralPath (Join-Path (Split-Path $Compiler) 'include') -Destination $bin -Recurse
    $source = Join-Path $work 'main.ax'
    [IO.File]::WriteAllText($source,
        'from std import path_probe;func main:int(){return answer();}')
    $env:PATH = $bin + [IO.Path]::PathSeparator + $oldPath
    Set-Location -LiteralPath $work
    # A shell PATH lookup preserves the bare command name in argv[0].
    if ($IsWindows) {
        & $env:ComSpec /d /c 'axiomc-path-probe main.ax -o main.axbin'
    } else {
        & /bin/sh -c 'axiomc-path-probe main.ax -o main.axbin'
    }
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath 'main.axbin')) {
        throw 'Compiler launched through PATH did not find its adjacent standard library'
    }
    & $probe main.ax -o absolute.axbin
    if ($LASTEXITCODE -ne 0) { throw 'Absolute compiler invocation failed' }
    if ([Convert]::ToHexString([IO.File]::ReadAllBytes((Join-Path $work 'main.axbin'))) -ne
        [Convert]::ToHexString([IO.File]::ReadAllBytes((Join-Path $work 'absolute.axbin')))) {
        throw 'PATH and absolute invocations produced different programs'
    }
} finally {
    Set-Location -LiteralPath $oldLocation.Path
    $env:PATH = $oldPath
    if (Test-Path -LiteralPath $directory) {
        Remove-Item -LiteralPath $directory -Recurse -Force
    }
}
