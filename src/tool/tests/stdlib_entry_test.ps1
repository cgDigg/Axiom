#requires -Version 7.0
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
$ErrorActionPreference = 'Stop'
$cmake = Get-Content -Raw (Join-Path $Root 'src/CMakeLists.txt')
foreach ($file in @('tools/compile-stdlib.cmake', 'tools/compile-stdlib.ps1', 'tools/compile-stdlib.sh', 'src/lib/axbuild.ax')) {
    if (-not (Test-Path (Join-Path $Root $file))) { throw "Missing standalone standard-library file: $file" }
}
if (-not $cmake.Contains('-P "${CMAKE_CURRENT_SOURCE_DIR}/../tools/compile-stdlib.cmake"')) {
    throw 'The standard library target must call the shared tools script'
}
if ($cmake.Contains('/std/compile.ps1')) { throw 'Obsolete standard-library script reference' }
if ($cmake -notmatch 'add_dependencies\(axiom_system_library "\$\{native_target\}"\)' -or
    $cmake.LastIndexOf('function(axiom_stdlib_after_native_targets') -lt $cmake.LastIndexOf('add_executable(') -or
    $cmake -notmatch 'PROPERTY SUBDIRECTORIES') {
    throw 'Standard-library compilation must follow all native targets'
}
$tokens = $null
$errors = $null
[void][Management.Automation.Language.Parser]::ParseFile((Join-Path $Root 'tools/compile-stdlib.ps1'), [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw 'Invalid PowerShell entry syntax' }
if ($IsWindows) {
    . (Join-Path $Root 'tools/msbuild-cache.ps1')
    $rootDir = Join-Path ([IO.Path]::GetTempPath()) "axiom-msbuild-$([guid]::NewGuid())"
    $build = Join-Path $rootDir 'new-build'
    $markers = @()
    try {
        foreach ($config in @('Release','Debug')) {
            foreach ($label in @('old','local')) {
                $folder = Join-Path $build "x64/$config/axiom_runtime_object/$label.tlog"
                [void][IO.Directory]::CreateDirectory($folder)
                $marker = Join-Path $folder 'axiom_runtime_object.lastbuildstate'
                $location = if ($label -eq 'old') { Join-Path $rootDir 'old-build' } else { $build }
                Set-Content -LiteralPath $marker -Value "$config|x64|$location\|"
                $markers += $marker
            }
        }
        Clear-RelocatedMsbuildState $build Release
        if ((Test-Path -LiteralPath $markers[0]) -or @($markers[1..3] | Where-Object { -not (Test-Path -LiteralPath $_) }).Count) {
            throw 'MSBuild cache cleanup must remove only the relocated marker for this configuration'
        }
    } finally {
        $resolved = (Resolve-Path -LiteralPath $rootDir).Path
        if ($resolved -eq $rootDir) { Remove-Item -LiteralPath $resolved -Recurse -Force }
    }
}
Write-Host 'axbuild standard-library ordering and MSBuild cache checks passed'
