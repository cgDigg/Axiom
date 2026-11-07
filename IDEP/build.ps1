<#
.SYNOPSIS
Build, test and package the Axiom editor extensions.
.EXAMPLE
./IDEP/build.ps1
.EXAMPLE
./IDEP/build.ps1 -Target VSCode -SkipInstall
#>
[CmdletBinding()]
param(
    [ValidateSet('All', 'VSCode', 'VisualStudio')][string]$Target = 'All',
    [string]$CompilerPath = $env:AXIOM_COMPILER,
    [string]$MSBuildPath,
    [string]$OutputDirectory,
    [switch]$SkipInstall
)
$ErrorActionPreference = 'Stop'
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $PSScriptRoot 'dist' }

function Find-BuildTool([string]$Name, [string]$ExplicitPath) {
    if ($ExplicitPath) {
        if (-not (Test-Path -LiteralPath $ExplicitPath -PathType Leaf)) { throw "Tool not found: $ExplicitPath" }
        return (Resolve-Path -LiteralPath $ExplicitPath).Path
    }
    $command = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { return $command.Source }
    throw "Cannot find $Name in PATH. Install the required build tools or supply its path."
}

function Invoke-BuildTool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Build command failed ($LASTEXITCODE): $Tool $($Arguments -join ' ')" }
}

$buildVSCode = $Target -in @('All', 'VSCode')
$buildVisualStudio = $Target -in @('All', 'VisualStudio')
$node = Find-BuildTool 'node' ''
$npm = $null
if ($buildVSCode) {
    $compiler = Find-BuildTool 'axiomc' $CompilerPath
    $npm = Find-BuildTool 'npm.cmd' ''
    if ($SkipInstall -and -not (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'vscodep/node_modules/.bin/tsc.cmd'))) {
        throw 'Dependencies are missing. Run the build without -SkipInstall first.'
    }
}
if ($buildVisualStudio) {
    if (-not $MSBuildPath) {
        $found = Get-Command 'MSBuild.exe' -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found) { $MSBuildPath = $found.Source }
        else {
            $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
            if (Test-Path -LiteralPath $vswhere) {
                $MSBuildPath = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
            }
        }
    }
    $msbuild = Find-BuildTool 'MSBuild.exe' $MSBuildPath
}

$output = if ([IO.Path]::IsPathRooted($OutputDirectory)) { [IO.Path]::GetFullPath($OutputDirectory) }
    else { [IO.Path]::GetFullPath((Join-Path (Get-Location).Path $OutputDirectory)) }
foreach ($relative in @('vscodep/out', 'visualstudio/bin', 'visualstudio/obj')) {
    $cache = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot $relative))
    if ($output -eq $cache -or $output.StartsWith($cache + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'OutputDirectory must not be inside a build cache that is cleaned after the build.'
    }
}
$temporary = Join-Path $PSScriptRoot ('.build-' + [Guid]::NewGuid().ToString('N'))
$lock = Join-Path $PSScriptRoot '.build.lock'
$oldCompiler = $env:AXIOM_COMPILER
$locked = $false
try {
    New-Item -ItemType Directory -Path $lock -ErrorAction Stop | Out-Null
    $locked = $true
    New-Item -ItemType Directory -Path $temporary | Out-Null
    Invoke-BuildTool $node @((Join-Path $PSScriptRoot 'prepare.js'))
    & (Join-Path $PSScriptRoot 'tests/manifest-encoding.test.ps1')
    & (Join-Path $PSScriptRoot 'tests/file-associations.test.ps1')
    if ($buildVSCode) {
        $env:AXIOM_COMPILER = $compiler
        Push-Location (Join-Path $PSScriptRoot 'vscodep')
        try {
            if (-not $SkipInstall) {
                Invoke-BuildTool $npm @('ci', '--no-audit', '--no-fund', '--cache', (Join-Path $temporary 'npm-cache'))
            }
            Invoke-BuildTool $npm @('test')
            $manifest = Get-Content -LiteralPath 'package.json' -Encoding UTF8 -Raw | ConvertFrom-Json
            $vscodePackage = "$($manifest.name)-$($manifest.version).vsix"
            Invoke-BuildTool $npm @('run', 'package', '--', '--out', (Join-Path $temporary $vscodePackage))
        } finally { Pop-Location }
    }
    if ($buildVisualStudio) {
        $project = Join-Path $PSScriptRoot 'visualstudio/Axiom.VisualStudio.csproj'
        $arguments = @($project, '/p:Configuration=Release', '/verbosity:minimal', '/warnaserror')
        # Native MSBuild must restore even with -SkipInstall: obj is intentionally cleaned.
        $arguments += @('/restore', "/p:RestorePackagesPath=$(Join-Path $temporary 'nuget')")
        Invoke-BuildTool $msbuild $arguments
        [xml]$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'visualstudio/source.extension.vsixmanifest') -Encoding UTF8 -Raw
        $visualStudioPackage = "Axiom.VisualStudio-$($manifest.PackageManifest.Metadata.Identity.Version).vsix"
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'visualstudio/bin/Release/Axiom.VisualStudio.vsix') -Destination (Join-Path $temporary $visualStudioPackage)
    }
    & (Join-Path $PSScriptRoot 'tests/packages.test.ps1') -Target $Target -PackageDirectory $temporary
    New-Item -ItemType Directory -Force -Path $output | Out-Null
    Get-ChildItem -LiteralPath $temporary -Filter '*.vsix' | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $output $_.Name) -Force
        Write-Output "Built: $(Join-Path $output $_.Name)"
    }
} finally {
    $env:AXIOM_COMPILER = $oldCompiler
    if ($locked) {
        $cleanup = @($temporary, $lock)
        if ($buildVSCode) { $cleanup += Join-Path $PSScriptRoot 'vscodep/out' }
        if ($buildVisualStudio) {
            $cleanup += (Join-Path $PSScriptRoot 'visualstudio/bin'), (Join-Path $PSScriptRoot 'visualstudio/obj')
        }
        foreach ($entry in $cleanup) {
            $resolved = [IO.Path]::GetFullPath($entry)
            if (-not $resolved.StartsWith([IO.Path]::GetFullPath($PSScriptRoot) + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
                throw "Cleanup outside IDEP refused: $resolved"
            }
            if (Test-Path -LiteralPath $resolved) { Remove-Item -LiteralPath $resolved -Recurse -Force }
        }
    }
}
