#requires -Version 7.0
$ErrorActionPreference = 'Stop'
$work = Join-Path ([IO.Path]::GetTempPath()) "axiom-ci-test-$([guid]::NewGuid())"
[void][IO.Directory]::CreateDirectory((Join-Path $work 'src/include/axiom'))
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '../../src/include/axiom/config.hpp') -Destination (Join-Path $work 'src/include/axiom')
$global:ciEvents = [Collections.Generic.List[string]]::new()
$global:ciFailedStage = ''
$global:ciCmakeVersion = '3.28.3'
function global:cmake {
    if ($args[0] -eq '--version') { $global:LASTEXITCODE=0; "cmake version $global:ciCmakeVersion"; return }
    $global:ciEvents.Add("cmake $args")
    $global:LASTEXITCODE = 0
    if ($args[0] -eq '-S') {
        [void][IO.Directory]::CreateDirectory($args[[Array]::IndexOf($args,'-B') + 1])
    }
    if ($global:ciFailedStage -eq 'build' -and $args[0] -eq '--build') { $global:LASTEXITCODE=5; return }
    if ($args[0] -eq '--install') {
        $prefix = $args[[Array]::IndexOf($args,'--prefix') + 1]
        [void][IO.Directory]::CreateDirectory((Join-Path $prefix 'bin'))
        [IO.File]::WriteAllText((Join-Path $prefix 'bin/axiom'), 'fixture')
    }
}
function global:ctest {
    if ($args[0] -eq '--version') { $global:LASTEXITCODE=0; 'ctest version 3.28.3'; return }
    $global:ciEvents.Add("ctest $args")
    $report = $args[[Array]::IndexOf($args,'--output-junit') + 1]
    [IO.File]::WriteAllText($report,'<testsuite tests="1"/>')
    $global:LASTEXITCODE = if ($global:ciFailedStage -eq 'test') { 7 } else { 0 }
}
function global:ninja { $global:LASTEXITCODE=0; '1.11.1' }
function global:cl.exe { $global:LASTEXITCODE=0 }
function global:ml64.exe { $global:LASTEXITCODE=0 }
function global:link.exe { $global:LASTEXITCODE=0 }
function global:rc.exe { $global:LASTEXITCODE=0 }
function global:mt.exe { $global:LASTEXITCODE=0 }
function Assert([bool]$Condition,[string]$Message) { if (-not $Condition) { throw $Message } }
try {
    $global:ciCmakeVersion = '3.20.0'
    $rejected = $false
    try { & (Join-Path $PSScriptRoot 'run.ps1') -RepositoryRoot $work } catch { $rejected = $_.Exception.Message -like '*cmake requires version*' }
    Assert $rejected 'Incompatible CMake was accepted'
    Assert ($global:ciEvents.Count -eq 0) 'Build started before version validation'
    $global:ciCmakeVersion = '3.28.3'
    foreach ($mode in @('Release','Release')) {
        $global:ciEvents.Clear()
        & (Join-Path $PSScriptRoot 'run.ps1') -RepositoryRoot $work -Configuration $mode
        # Unix dot directories are hidden automatically; exercise that attribute on Windows too.
        if ($IsWindows) {
            $hiddenOutput = Get-Item -Force -LiteralPath (Join-Path $work '.ci-out')
            $hiddenOutput.Attributes = $hiddenOutput.Attributes -bor [IO.FileAttributes]::Hidden
        }
        Assert (@(Get-ChildItem -LiteralPath (Join-Path $work '.ci-out') -Recurse -Directory | Where-Object Name -In @('build','bootstrap')).Count -eq 0) 'Build caches survived'
        $platform = if ($IsWindows) { 'windows' } else { 'linux' }
        $output = Join-Path $work ".ci-out/$platform-x64-Release"
        Assert (Test-Path -LiteralPath (Join-Path $output 'junit.xml')) 'JUnit report was not preserved'
        $metadata = Get-Content -LiteralPath (Join-Path $output 'package/build-info.json') -Raw | ConvertFrom-Json
        Assert ($metadata.configuration -eq 'Release' -and $metadata.platform -eq $platform -and $metadata.architecture -eq 'x64') 'Wrong packaged build metadata'
        $extension = if ($IsWindows) { 'zip' } else { 'tar.gz' }
        Assert ((Get-Item -Force -LiteralPath (Join-Path $output "axiom-$platform-x64-Release.$extension")).Length -gt 0) 'SDK archive is missing or empty'
        Assert ($global:ciEvents[-1].StartsWith('cmake --install')) 'Installation must follow tests'
        Assert (@($global:ciEvents | Where-Object { $_ -match 'axiom_runtime_object' }).Count -eq $(if ($mode -eq 'Release') {1} else {0})) 'Wrong bootstrap mode'
    }
    $rejected = $false
    try { & (Join-Path $PSScriptRoot 'run.ps1') -RepositoryRoot $work -Configuration Debug } catch { $rejected = $true }
    Assert $rejected 'Debug CI build was accepted'
    foreach ($stage in @('build','test')) {
        $global:ciFailedStage = $stage
        $global:ciEvents.Clear()
        $rejected = $false
        try { & (Join-Path $PSScriptRoot 'run.ps1') -RepositoryRoot $work -Configuration Release } catch { $rejected=$true }
        Assert $rejected 'Failed native stage was accepted'
        Assert (@($global:ciEvents | Where-Object { $_ -match '--install' }).Count -eq 0) 'Failed build installed a package'
        Assert (@(Get-ChildItem -LiteralPath (Join-Path $work '.ci-out') -Filter 'axiom-*-Release.*' -Recurse).Count -eq 0) 'Stale SDK archive survived failure'
    }
    Write-Host 'CI bootstrap, ordering, report and failure regressions passed'
} finally {
    $resolvedWork = (Resolve-Path -LiteralPath $work).Path
    if (-not $resolvedWork.StartsWith([IO.Path]::GetTempPath(),[StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe test directory' }
    Remove-Item -LiteralPath $resolvedWork -Recurse -Force
    foreach ($name in @('cmake','ctest','ninja','cl.exe','ml64.exe','link.exe','rc.exe','mt.exe')) { Remove-Item -LiteralPath "Function:\global:$name" -ErrorAction SilentlyContinue }
    Remove-Variable ciEvents,ciFailedStage,ciCmakeVersion -Scope Global
}

exit 0
