#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$cmake = Get-Content -LiteralPath (Join-Path $root 'src/CMakeLists.txt') -Raw
if ($cmake -notmatch 'project\(axiom_native VERSION ([0-9.]+)') {
    throw 'Cannot locate SDK version'
}
$version = $Matches[1]
$document = Join-Path $PSScriptRoot "$version.md"
$content = Get-Content -LiteralPath $document -Raw
foreach ($required in @("# Axiom $version 更新说明", 'JIT / AOT', 'os::argv()', '--just-jit', '安全')) {
    if (-not $content.Contains($required)) { throw "Missing release note topic: $required" }
}
foreach ($link in [regex]::Matches($content, '\]\(([^)]+)\)')) {
    $target = Join-Path $PSScriptRoot $link.Groups[1].Value
    if (-not (Test-Path -LiteralPath $target -PathType Leaf)) {
        throw "Broken release note link: $target"
    }
}
Write-Host "Version $version Markdown release notes passed"
