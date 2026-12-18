#requires -Version 7.0
[CmdletBinding()]
param(
    [ValidateSet('Release')][string]$Configuration = 'Release',
    [ValidateRange(1,32)][int]$Jobs = 2,
    [string]$RepositoryRoot = (Join-Path $PSScriptRoot '../..')
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = (Resolve-Path -LiteralPath $RepositoryRoot).Path
$platform = if ($IsWindows) { 'windows' } elseif ($IsLinux) { 'linux' } else { throw 'CI supports Windows/Linux x64' }
if ([Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64') { throw 'CI requires an x64 runner' }
$id = "$platform-x64-$Configuration"
$output = Join-Path $root ".ci-out/$id"
$build = Join-Path $output 'build'
$bootstrap = Join-Path $output 'bootstrap'
$package = Join-Path $output 'package'
$archiveExtension = if ($IsWindows) { 'zip' } else { 'tar.gz' }
$archive = Join-Path $output "axiom-$id.$archiveExtension"
foreach ($path in @((Join-Path $root '.ci-out'),$output,$build,$package)) {
    if ((Test-Path -LiteralPath $path) -and ((Get-Item -Force -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'CI paths must not be symbolic links or junctions'
    }
}
[void][IO.Directory]::CreateDirectory((Join-Path $output 'logs'))
# A retried job must never upload an archive left by a previous successful build.
foreach ($path in @($package,(Join-Path $output "axiom-$id.zip"),(Join-Path $output "axiom-$id.tar.gz"),(Join-Path $output 'junit.xml'))) {
    if (Test-Path -LiteralPath $path) {
        $resolved = (Resolve-Path -LiteralPath $path).Path
        if (-not $resolved.StartsWith($output + [IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) {
            throw 'Unsafe CI cleanup path'
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}

if ($IsWindows -and @(@('cl.exe','ml64.exe','link.exe','rc.exe','mt.exe') |
        Where-Object { -not (Get-Command $_ -ErrorAction SilentlyContinue) }).Count) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC x64 tools not found' }
    $environment = Join-Path $installation 'Common7/Tools/VsDevCmd.bat'
    $settings = & cmd.exe /d /c "call `"$environment`" -arch=x64 -host_arch=x64 >nul && set"
    if ($LASTEXITCODE -ne 0) { throw 'MSVC environment initialization failed' }
    foreach ($line in $settings) {
        if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1],$Matches[2],'Process') }
    }
}
foreach ($tool in @('cmake','ctest','ninja')) { Get-Command $tool -ErrorAction Stop | Out-Null }
foreach ($requirement in @(@('cmake','3.24'),@('ctest','3.24'),@('ninja','1.11'))) {
    $tool = $requirement[0]
    $text = (& $tool --version 2>&1 | Out-String)
    if ($LASTEXITCODE -ne 0 -or $text -notmatch '(\d+\.\d+(?:\.\d+)?)' -or
        [version]$Matches[1] -lt [version]$requirement[1]) {
        throw "$tool requires version >= $($requirement[1]); update the Runner environment"
    }
    Write-Host "Compatible: $tool $($Matches[1])"
}
if ($IsWindows) {
    foreach ($tool in @('cl.exe','ml64.exe','link.exe','rc.exe','mt.exe')) { Get-Command $tool -ErrorAction Stop | Out-Null }
} else {
    foreach ($tool in @('c++','as','ld','tar')) { Get-Command $tool -ErrorAction Stop | Out-Null }
}

function Invoke-CiCommand([string]$Stage,[string]$Tool,[string[]]$Options) {
    Write-Host "$Stage`: $Tool $($Options -join ' ')"
    & $Tool @Options 2>&1 | Tee-Object -FilePath (Join-Path $output "logs/$Stage.log")
    if ($LASTEXITCODE -ne 0) { throw "$Stage failed with exit code $LASTEXITCODE" }
}
try {
    . (Join-Path $PSScriptRoot '../build-cache.ps1')
    Initialize-AxiomBuildCache $output $build
    $source = Join-Path $root 'src'
    $common = @('-G','Ninja',"-DCMAKE_BUILD_TYPE=$Configuration",'-DCMAKE_COMPILE_WARNING_AS_ERROR=ON')
    $options = @('-S',$source,'-B',$build) + $common + @('-DBUILD_TESTING=ON','-DAXIOM_RUNTIME_REWRITE=OFF')
    if ($Configuration -eq 'Release') {
        if ((Test-Path -LiteralPath $bootstrap) -and ((Get-Item -Force -LiteralPath $bootstrap).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw 'Bootstrap cache must not be a symbolic link or junction'
        }
        Initialize-AxiomBuildCache $output $bootstrap
        Invoke-CiCommand 'bootstrap-configure' 'cmake' (@('-S',$source,'-B',$bootstrap) + $common + @(
            '-DBUILD_TESTING=OFF','-DAXIOM_RUNTIME_REWRITE=OFF','-DAXIOM_BUILD_RUNTIME_OBJECT=ON'))
        Invoke-CiCommand 'bootstrap-build' 'cmake' @('--build',$bootstrap,'--config','Release','--target','axiom_runtime_object','--parallel',"$Jobs")
        $extension = if ($IsWindows) { 'obj' } else { 'o' }
        $options = @('-S',$source,'-B',$build) + $common + @('-DBUILD_TESTING=ON','-DAXIOM_RUNTIME_REWRITE=ON',
            "-DAXIOM_RUNTIME_REWRITE_OBJECT=$bootstrap/runtime/primitives.$extension")
    }
    Invoke-CiCommand 'configure' 'cmake' $options
    Invoke-CiCommand 'build' 'cmake' @('--build',$build,'--config',$Configuration,'--parallel',"$Jobs")
    Invoke-CiCommand 'test' 'ctest' @('--test-dir',$build,'-C',$Configuration,'--output-on-failure','--no-tests=error',
        '--parallel',"$Jobs",'--output-junit',(Join-Path $output 'junit.xml'))
    Invoke-CiCommand 'install' 'cmake' @('--install',$build,'--config',$Configuration,'--prefix',$package)
    $versionHeader = Get-Content -LiteralPath (Join-Path $source 'include/axiom/config.hpp') -Raw
    if ($versionHeader -notmatch '#define VERSION "([^"]+)"') { throw 'SDK version macro not found' }
    $version = $Matches[1]
    @{ version=$version; platform=$platform; configuration=$Configuration; architecture='x64';
       commit=$(if ($env:GITHUB_SHA) { $env:GITHUB_SHA } else { $env:CI_COMMIT_SHA }) } |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $package 'build-info.json') -Encoding utf8
    if ($IsWindows) {
        Compress-Archive -Path (Join-Path $package '*') -DestinationPath $archive -CompressionLevel Optimal
    } else {
        Invoke-CiCommand 'archive' 'tar' @('-czf',$archive,'-C',$package,'.')
    }
    Write-Host "Validated SDK: $archive"
} finally {
    foreach ($cache in @($build,$bootstrap)) {
        if (Test-Path -LiteralPath $cache) {
            $resolved = (Resolve-Path -LiteralPath $cache).Path
            if (-not $resolved.StartsWith($output + [IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or
                ((Get-Item -Force -LiteralPath $cache).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw 'Unsafe CI cache cleanup path'
            }
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
    }
}
