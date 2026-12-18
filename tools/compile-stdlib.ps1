#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$Compiler,
    [string]$OutputDirectory,
    [string]$LibraryDirectory,
    [string]$SourceDirectory = (Join-Path $PSScriptRoot '../src/std'),
    [string]$Runtime
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
. (Join-Path $PSScriptRoot 'build-diagnostics.ps1')
if (-not $LibraryDirectory) { $LibraryDirectory = Join-Path $PSScriptRoot '../src/dist/bin' }
if (-not $Compiler) { $Compiler = Join-Path $LibraryDirectory $(if ($IsWindows) { 'axiomc.exe' } else { 'axiomc' }) }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $LibraryDirectory 'std' }
if (-not (Test-Path -LiteralPath $Compiler -PathType Leaf)) { throw 'Compiler does not exist' }
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path
$LibraryDirectory = (Resolve-Path -LiteralPath $LibraryDirectory).Path
if (-not $Runtime) { $Runtime = Join-Path (Split-Path $Compiler) $(if ($IsWindows) { 'axiom.exe' } else { 'axiom' }) }
$Runtime = (Resolve-Path -LiteralPath $Runtime).Path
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
    $builder = Join-Path $stage 'axbuild.axbin'
    $artifacts = Join-Path $stage 'modules'
    Invoke-AxiomBuildStep 'Standard library: compile axbuild' $Compiler @((Join-Path $PSScriptRoot '../src/lib/axbuild.ax'),'-I',$LibraryDirectory,'-o',$builder) $stage
    Push-Location -LiteralPath $source
    try {
        Invoke-AxiomBuildStep 'Standard library: build modules' $Runtime @('--vm',$builder,'build','--compiler',$Compiler,'--output-dir',$artifacts) $stage
    } finally { Pop-Location }
    $modules = @(Get-ChildItem -LiteralPath $artifacts -Filter '*.axbin' -File | ForEach-Object BaseName)
    if (-not $modules.Count) { throw 'axbuild did not produce standard-library bytecode' }
    foreach ($module in $modules) {
        if (-not (Test-Path -LiteralPath (Join-Path $artifacts "$module.symbol") -PathType Leaf)) {
            throw "Missing symbol table: $module.symbol"
        }
    }
    foreach ($module in $modules) {
        foreach ($suffix in @('axbin','symbol')) { Copy-Item -LiteralPath (Join-Path $artifacts "$module.$suffix") -Destination $output -Force }
        $debugFile = Join-Path $artifacts "$module.axdb"
        $oldDebug = Join-Path $output "$module.axdb"
        if (Test-Path -LiteralPath $debugFile) { Copy-Item -LiteralPath $debugFile -Destination $oldDebug -Force }
        elseif (Test-Path -LiteralPath $oldDebug -PathType Leaf) { Remove-Item -LiteralPath $oldDebug }
    }
    $resolved = RealDirectory $stage
    if (-not $resolved.StartsWith($output + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe staging cleanup target' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
    Write-Host "Standard-library modules compiled: $($modules -join ', ')"
} finally { Remove-Item -LiteralPath $lock -Force -ErrorAction Stop }
