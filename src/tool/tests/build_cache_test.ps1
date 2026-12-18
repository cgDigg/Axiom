#requires -Version 7.0
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
$ErrorActionPreference = 'Stop'
. (Join-Path $Root 'tools/build-cache.ps1')
$work = Join-Path ([IO.Path]::GetTempPath()) "axiom-cache-version-$([guid]::NewGuid())"
[void][IO.Directory]::CreateDirectory($work)
try {
    $cache = Join-Path $work 'build-nmake/windows/Release'
    $other = Join-Path $work 'build-nmake/windows/Debug'
    $current = (Get-Content (Join-Path $Root 'tools/build-cache-version.txt') -Raw).Trim()
    [void][IO.Directory]::CreateDirectory($cache)
    [void][IO.Directory]::CreateDirectory($other)
    Set-Content (Join-Path $cache 'obsolete.obj') 'legacy'
    Set-Content (Join-Path $other 'keep') 'other configuration'
    Initialize-AxiomBuildCache $work $cache
    $marker = Join-Path $cache '.axiom-build-version'
    if ((Test-Path (Join-Path $cache 'obsolete.obj')) -or (Get-Content $marker -Raw).Trim() -ne $current) {
        throw 'Unversioned cache was not invalidated'
    }
    Set-Content (Join-Path $cache 'keep') 'current cache'
    Initialize-AxiomBuildCache $work $cache
    if (-not (Test-Path (Join-Path $cache 'keep'))) { throw 'Current cache was discarded' }
    Set-Content $marker '1'
    Initialize-AxiomBuildCache $work $cache
    if ((Test-Path (Join-Path $cache 'keep')) -or -not (Test-Path (Join-Path $other 'keep'))) {
        throw 'Version invalidation affected the wrong configuration'
    }
    Set-Content (Join-Path $cache 'future') 'do not discard'
    Set-Content $marker ([int]$current + 1)
    $rejected = $false
    try { Initialize-AxiomBuildCache $work $cache } catch { $rejected = $true }
    if (-not $rejected -or -not (Test-Path (Join-Path $cache 'future'))) {
        throw 'Future cache format was silently downgraded'
    }
    $fileTarget = Join-Path $work 'ordinary-file'
    Set-Content $fileTarget 'preserve'
    $rejected = $false
    try { Initialize-AxiomBuildCache $work $fileTarget } catch { $rejected = $true }
    if (-not $rejected -or -not (Test-Path -LiteralPath $fileTarget)) { throw 'Non-directory cache target was removed' }
    $rejected = $false
    try { Initialize-AxiomBuildCache $work $work } catch { $rejected = $true }
    if (-not $rejected) { throw 'Cache helper accepted its root as a cleanup target' }
} finally {
    $resolved = (Resolve-Path -LiteralPath $work).Path
    if ($resolved -eq $work -and -not ((Get-Item -LiteralPath $work).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $work -Recurse -Force
    }
}
Write-Host 'Build cache format, reuse, upgrade and isolation checks passed'
