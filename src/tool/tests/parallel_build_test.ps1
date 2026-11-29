[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$SourceDirectory)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText((Join-Path $SourceDirectory 'build.bat'))
$cmake = [IO.File]::ReadAllText((Join-Path $SourceDirectory 'CMakeLists.txt'))
foreach ($required in @(
    'set "BUILD_JOBS=%CMAKE_BUILD_PARALLEL_LEVEL%"',
    'if not defined BUILD_JOBS set "BUILD_JOBS=%NUMBER_OF_PROCESSORS%"',
    'if not defined BUILD_JOBS set "BUILD_JOBS=1"',
    'cmake --build "%BUILD_DIR%" --config Release --parallel "%BUILD_JOBS%" || goto :failed'
)) {
    if (-not $source.Contains($required)) {
        throw "Missing parallel build behavior: $required"
    }
}
if (-not $cmake.Contains('target_compile_options(axiom_bytecode PRIVATE /W4 /utf-8 /permissive- /MP)')) {
    throw 'MSVC compilation must enable /MP inside the compiler project'
}
# Execute only the non-destructive check branch in an isolated checkout. The
# normal build script intentionally clears build/dist, so never run it here.
$temporaryRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$temporaryDirectory = Join-Path $temporaryRoot ('axiom-parallel-build-' + [guid]::NewGuid().ToString('N'))
try {
    New-Item -ItemType Directory -Path $temporaryDirectory | Out-Null
    $script = Join-Path $temporaryDirectory 'build.bat'
    Copy-Item -LiteralPath (Join-Path $SourceDirectory 'build.bat') -Destination $script
    New-Item -ItemType Directory -Path (Join-Path $temporaryDirectory 'build'), (Join-Path $temporaryDirectory 'dist') | Out-Null
    $buildSentinel = Join-Path $temporaryDirectory 'build/preserve.txt'
    $distSentinel = Join-Path $temporaryDirectory 'dist/preserve.txt'
    [IO.File]::WriteAllText($buildSentinel, 'preserve')
    [IO.File]::WriteAllText($distSentinel, 'preserve')
    & $script --check
    if ($LASTEXITCODE -ne 0) { throw 'Non-destructive build check failed' }
    if (-not (Test-Path -LiteralPath $buildSentinel) -or -not (Test-Path -LiteralPath $distSentinel)) {
        throw '--check must not remove build/dist files'
    }
    $probe = Join-Path $temporaryDirectory 'jobs.bat'
    $settings = ($source -split "`r?`n" | Where-Object {
        $_.StartsWith('set "BUILD_JOBS=') -or $_.StartsWith('if not defined BUILD_JOBS ')
    }) -join "`r`n"
    $settings = $settings.Replace('%NUMBER_OF_PROCESSORS%', '%AXIOM_TEST_CPUS%')
    foreach ($case in @(@('2', '7', '2'), @('', '7', '7'), @('', '', '1'))) {
        # Mock the processor input with a task-specific variable; never change
        # Windows' common processor variable or the calling shell environment.
        $prefix = "@echo off`r`nsetlocal`r`nset `"CMAKE_BUILD_PARALLEL_LEVEL=$($case[0])`"`r`nset `"AXIOM_TEST_CPUS=$($case[1])`"`r`n"
        [IO.File]::WriteAllText($probe, "$prefix$settings`r`necho %BUILD_JOBS%`r`n")
        $output = @(& $probe)
        if ($LASTEXITCODE -ne 0 -or $output[-1].Trim() -ne $case[2]) {
            throw "Incorrect parallel count selection: expected $($case[2]), got '$($output -join ',')'"
        }
    }
    Write-Host 'Parallel build configuration and non-destructive check passed'
} finally {
    if (Test-Path -LiteralPath $temporaryDirectory) {
        $resolved = [IO.Path]::GetFullPath($temporaryDirectory)
        if ([IO.Directory]::GetParent($resolved).FullName.TrimEnd('\', '/') -ne $temporaryRoot.TrimEnd('\', '/') -or
            -not [IO.Path]::GetFileName($resolved).StartsWith('axiom-parallel-build-')) {
            throw 'Unsafe temporary cleanup path'
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
