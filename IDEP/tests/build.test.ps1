$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$script = Join-Path $root 'build.ps1'
$errors = $null
$tokens = $null
[void][Management.Automation.Language.Parser]::ParseFile($script, [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw ($errors | Out-String) }
$missing = Join-Path $root ('missing-' + [Guid]::NewGuid().ToString('N') + '.exe')
$hadLock = Test-Path -LiteralPath (Join-Path $root '.build.lock')
foreach ($case in @(
    @{ Target = 'VSCode'; CompilerPath = $missing },
    @{ Target = 'VisualStudio'; MSBuildPath = $missing }
)) {
    $failed = $false
    try { & $script @case } catch {
        if ($_.Exception.Message -notlike "*Tool not found: $missing*") { throw }
        $failed = $true
    }
    if (-not $failed) { throw 'Missing tools must fail before building' }
    if ((Test-Path -LiteralPath (Join-Path $root '.build.lock')) -ne $hadLock) { throw 'Preflight failure changed the build lock' }
}
Write-Output 'PASS build script syntax and missing-tool preflight'

if (Get-Command axiomc -CommandType Application -ErrorAction SilentlyContinue) {
    $failed = $false
    try { & $script -Target VSCode -OutputDirectory (Join-Path $root 'vscodep/out') } catch {
        if ($_.Exception.Message -notlike '*OutputDirectory must not be inside a build cache*') { throw }
        $failed = $true
    }
    if (-not $failed) { throw 'A cleaned cache must not be accepted as the output directory' }
    Write-Output 'PASS output directory is protected from cache cleanup'
}

# Isolate the failure-path test from real checkout caches and packages.
$fixture = Join-Path ([IO.Path]::GetTempPath()) ('axiom build test ' + [Guid]::NewGuid().ToString('N'))
try {
    New-Item -ItemType Directory -Path $fixture | Out-Null
    Copy-Item -LiteralPath $script -Destination (Join-Path $fixture 'build.ps1')
    [IO.File]::WriteAllText((Join-Path $fixture 'prepare.js'), '// test fixture')
    New-Item -ItemType Directory -Path (Join-Path $fixture 'tests') | Out-Null
    [IO.File]::WriteAllText((Join-Path $fixture 'tests/file-associations.test.ps1'), '# isolated build fixture')
    [IO.File]::WriteAllText((Join-Path $fixture 'tests/manifest-encoding.test.ps1'), '# isolated build fixture')
    [IO.File]::WriteAllText((Join-Path $fixture 'fail.cmd'), "@exit /b 7`r`n")
    $packages = Join-Path $fixture 'packages'
    New-Item -ItemType Directory -Path $packages | Out-Null
    [IO.File]::WriteAllText((Join-Path $packages 'old.vsix'), 'keep previous package')
    $failed = $false
    try {
        & (Join-Path $fixture 'build.ps1') -Target VisualStudio -MSBuildPath (Join-Path $fixture 'fail.cmd') -OutputDirectory $packages
    } catch {
        if ($_.Exception.Message -notlike '*Build command failed (7)*') { throw }
        $failed = $true
    }
    if (-not $failed) { throw 'Native build failure must stop the script' }
    if ([IO.File]::ReadAllText((Join-Path $packages 'old.vsix')) -ne 'keep previous package') { throw 'Old package was overwritten' }
    if (Test-Path -LiteralPath (Join-Path $fixture '.build.lock')) { throw 'Failed build left a lock' }
    if (@(Get-ChildItem -LiteralPath $fixture -Filter '.build-*').Count) { throw 'Failed build left temporary caches' }
    Write-Output 'PASS tool exit-code propagation, old package preservation and failure cleanup (paths with spaces)'
} finally {
    $resolvedFixture = [IO.Path]::GetFullPath($fixture)
    if (-not $resolvedFixture.StartsWith([IO.Path]::GetFullPath([IO.Path]::GetTempPath()), [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Unexpected test cleanup path'
    }
    if (Test-Path -LiteralPath $resolvedFixture) { Remove-Item -LiteralPath $resolvedFixture -Recurse -Force }
}
