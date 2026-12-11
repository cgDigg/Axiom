#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$Compiler,
    [string]$OutputDirectory,
    [string]$LibraryDirectory,
    [string]$SourceDirectory = (Join-Path $PSScriptRoot '../src/std'),
    [string]$Manifest = (Join-Path $PSScriptRoot 'stdlib-modules.txt')
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if (-not $LibraryDirectory) { $LibraryDirectory = Join-Path $PSScriptRoot '../src/dist/bin' }
if (-not $Compiler) { $Compiler = Join-Path $LibraryDirectory $(if ($IsWindows) { 'axiomc.exe' } else { 'axiomc' }) }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $LibraryDirectory 'std' }
if (-not (Test-Path -LiteralPath $Compiler -PathType Leaf)) { throw 'Compiler does not exist' }
$modules = @()
foreach ($line in Get-Content -LiteralPath $Manifest) {
    $module = $line.Trim()
    if (-not $module -or $module.StartsWith('#')) { continue }
    if ($module -cnotmatch '^[A-Za-z_][A-Za-z0-9_]*$' -or $module -cin $modules) { throw "Invalid or duplicate module: $module" }
    if (-not (Test-Path -LiteralPath (Join-Path $SourceDirectory "$module.ax") -PathType Leaf)) { throw "Missing standard-library source: $module.ax" }
    $modules += $module
}
if (-not $modules.Count) { throw 'Module manifest is empty' }
function RealDirectory([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { return (RealDirectory $item.ResolveLinkTarget($true).FullName) }
    if (-not $item.Parent) { return $item.FullName }
    return Join-Path (RealDirectory $item.Parent.FullName) $item.Name
}
[void][IO.Directory]::CreateDirectory([IO.Path]::GetFullPath($OutputDirectory))
$output = RealDirectory $OutputDirectory
$source = RealDirectory $SourceDirectory
if ($output -eq $source) { throw 'Output must not be the source directory' }
$lock = Join-Path $output '.compile-stdlib.lockdir'
New-Item -ItemType Directory -Path $lock -ErrorAction Stop | Out-Null
try {
    $stage = Join-Path $output ('.stdlib-stage-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $stage -ErrorAction Stop | Out-Null
    foreach ($module in $modules) {
        & $Compiler (Join-Path $source "$module.ax") --library -I $LibraryDirectory -I $stage -o (Join-Path $stage "$module.axbin")
        if ($LASTEXITCODE -ne 0) { throw "Standard-library compilation failed: $module; staging kept at $stage" }
        foreach ($suffix in @('axbin','symbol')) {
            if (-not (Test-Path -LiteralPath (Join-Path $stage "$module.$suffix") -PathType Leaf)) { throw "Compiler did not produce $module.$suffix" }
        }
    }
    foreach ($module in $modules) {
        foreach ($suffix in @('axbin','symbol')) { Copy-Item -LiteralPath (Join-Path $stage "$module.$suffix") -Destination $output -Force }
        $debugFile = Join-Path $stage "$module.axdb"
        $oldDebug = Join-Path $output "$module.axdb"
        if (Test-Path -LiteralPath $debugFile) { Copy-Item -LiteralPath $debugFile -Destination $oldDebug -Force }
        elseif (Test-Path -LiteralPath $oldDebug -PathType Leaf) { Remove-Item -LiteralPath $oldDebug }
    }
    $resolved = RealDirectory $stage
    if (-not $resolved.StartsWith($output + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe staging cleanup target' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
    Write-Host "Standard-library modules compiled: $($modules -join ', ')"
} finally { Remove-Item -LiteralPath $lock -Force -ErrorAction Stop }
