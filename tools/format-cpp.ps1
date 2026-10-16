#requires -Version 7.0
param([switch]$Check, [switch]$ListFiles, [string]$Formatter,
      [string]$Root = (Split-Path $PSScriptRoot -Parent))
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$targets = @(& git -C $Root ls-files -- '*.cpp' '*.hpp' '*.h' |
    Where-Object { $_ -match '^(src|stdlib|tools-refuse)/' -and
        $_ -notmatch '(^src/libs/|/dist/|/build/|^src/tools/tools/)' } | Sort-Object)
if ($LASTEXITCODE -ne 0) { throw 'Cannot enumerate tracked C++ sources' }
if ($ListFiles) { $targets; exit 0 }
if (-not $Formatter) {
    $tool = Get-Command clang-format.exe,clang-format -CommandType Application -ErrorAction SilentlyContinue |
        Where-Object { $_.Extension -notin @('.bat','.cmd') } | Select-Object -First 1
    if ($tool) { $Formatter = $tool.Source }
    elseif ($IsWindows) {
        $candidate = Join-Path $env:ProgramFiles 'Microsoft Visual Studio/18/Community/VC/Tools/Llvm/x64/bin/clang-format.exe'
        if (Test-Path -LiteralPath $candidate) { $Formatter = $candidate }
    }
}
if (-not $Formatter) { throw 'Pass -Formatter with a clang-format 22 executable path' }
$paths = @($targets | ForEach-Object { Join-Path $Root $_ })
$options = if ($Check) { @('--dry-run','--Werror','--style=file') } else { @('-i','--style=file') }
& $Formatter @options @paths
if ($LASTEXITCODE -ne 0) { throw 'C++ format check failed' }
Write-Host "C++ formatting complete: $($paths.Count) first-party files; check=$Check"
