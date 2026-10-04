[CmdletBinding()]
param(
    [string]$Compiler = (Join-Path $PSScriptRoot '../dist/bin/axiomc.exe'),
    [string]$AotCompiler = (Join-Path $PSScriptRoot '../dist/bin/axiom-aot.exe'),
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '../dist/bin/std'),
    [string[]]$Modules = @('text', 'numbers', 'collections'),
    [switch]$Native,
    [switch]$Aot,
    [string]$Assembler,
    [string]$Linker,
    [string]$NativeBuildDirectory = (Join-Path $PSScriptRoot '../build/std-native'),
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Resolve-Executable {
    param([string]$Name)
    $resolved = Get-Command $Name -CommandType Application -ErrorAction Stop | Select-Object -First 1
    return $resolved.Source
}

$compilerPath = Resolve-Executable $Compiler
$selected = @($Modules | Select-Object -Unique)
if ($Native -and $selected -notcontains 'process') {
    $selected += 'process'
}
if ($selected.Count -eq 0) {
    throw 'Select at least one module'
}
foreach ($module in $selected) {
    if ($module -notmatch '^[A-Za-z_][A-Za-z0-9_]*$' -or
        -not (Test-Path -LiteralPath (Join-Path $PSScriptRoot "$module.ax") -PathType Leaf)) {
        throw "Unknown standard-library module: $module"
    }
}
if ($Aot -and $selected -contains 'process') {
    throw 'process uses a C extension, which the current AOT backend cannot lower; build it separately without -Aot'
}
$aotPath = if ($Aot) { Resolve-Executable $AotCompiler } else { '' }
$outputRoot = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputRoot -Force | Out-Null
$stage = Join-Path $outputRoot ('.std-build-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
$windowsHost = $env:OS -eq 'Windows_NT'
$nativeName = if ($windowsHost) { 'axiom_process.dll' } else { 'libaxiom_process.so' }
if (-not $windowsHost -and [Runtime.InteropServices.RuntimeInformation]::IsOSPlatform(
        [Runtime.InteropServices.OSPlatform]::OSX)) {
    # The existing C-extension loader looks for .so on Unix, including macOS.
    $nativeName = 'libaxiom_process.so'
}

try {
    if ($selected -contains 'process') {
        New-Item -ItemType Directory -Path (Join-Path $stage 'include') | Out-Null
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'native/include/axiom_process.hpp') -Destination (Join-Path $stage 'include')
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot '../Clib/include/object.hpp') -Destination (Join-Path $stage 'include')
        if ($Native) {
            $cmake = Resolve-Executable 'cmake'
            $nativeRoot = [IO.Path]::GetFullPath($NativeBuildDirectory)
            & $cmake -S (Join-Path $PSScriptRoot 'native') -B $nativeRoot "-DCMAKE_BUILD_TYPE=$Configuration"
            if ($LASTEXITCODE -ne 0) {
                throw 'C++ process extension configuration failed'
            }
            & $cmake --build $nativeRoot --config $Configuration --parallel
            if ($LASTEXITCODE -ne 0) {
                throw 'C++ process extension build failed'
            }
            $candidates = @((Join-Path $nativeRoot "$Configuration/$nativeName"), (Join-Path $nativeRoot $nativeName))
            $library = @($candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf })
            if ($library.Count -eq 0) {
                throw "Native extension output is missing: $nativeName"
            }
            Copy-Item -LiteralPath $library[0] -Destination (Join-Path $stage $nativeName)
        } else {
            Copy-Item -LiteralPath (Join-Path $outputRoot $nativeName) -Destination (Join-Path $stage $nativeName)
        }
    }

    foreach ($module in $selected) {
        $source = Join-Path $PSScriptRoot "$module.ax"
        $binary = Join-Path $stage "$module.axbin"
        & $compilerPath $source --library -I $stage -o $binary
        if ($LASTEXITCODE -ne 0) {
            throw "Standard-library compilation failed: $module"
        }
        Copy-Item -LiteralPath $source -Destination (Join-Path $stage "$module.ax")
        if ($Aot) {
            $arguments = @($binary, '--library', '--system-tools')
            if ($Assembler) {
                $arguments += @('--assembler', $Assembler)
            }
            if ($Linker) {
                $arguments += @('--linker', $Linker)
            }
            & $aotPath @arguments
            if ($LASTEXITCODE -ne 0) {
                throw "Standard-library AOT build failed: $module"
            }
        }
    }

    # Publish only after every selected module has succeeded. Other modules and
    # files already present in the output directory are not removed.
    foreach ($item in Get-ChildItem -LiteralPath $stage -File) {
        $destination = Join-Path $outputRoot $item.Name
        if ($selected -contains $item.BaseName -and $item.Extension -eq '.ax' -and
            [IO.Path]::GetFullPath((Join-Path $PSScriptRoot $item.Name)) -eq $destination) {
            continue
        }
        Copy-Item -LiteralPath $item.FullName -Destination $destination -Force
    }
    if (Test-Path -LiteralPath (Join-Path $stage 'include')) {
        New-Item -ItemType Directory -Path (Join-Path $outputRoot 'include') -Force | Out-Null
        Get-ChildItem -LiteralPath (Join-Path $stage 'include') -File |
            Copy-Item -Destination (Join-Path $outputRoot 'include') -Force
    }
    Write-Host "Built $($selected -join ', ') in $outputRoot"
} finally {
    $resolvedStage = [IO.Path]::GetFullPath($stage)
    $prefix = $outputRoot.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
    if (-not $resolvedStage.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase) -or
        -not ([IO.Path]::GetFileName($resolvedStage)).StartsWith('.std-build-')) {
        throw 'Refusing to clean a staging directory outside the selected output directory'
    }
    if (Test-Path -LiteralPath $resolvedStage) {
        Remove-Item -LiteralPath $resolvedStage -Recurse -Force
    }
}
