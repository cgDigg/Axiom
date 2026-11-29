[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Compiler,
    [Parameter(Mandatory = $true)][string]$Vm,
    [Parameter(Mandatory = $true)][string]$SourceDirectory
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$utf8 = [Text.UTF8Encoding]::new($false)
$rstPath = Join-Path $SourceDirectory 'docs/rst/inline-and-const.rst'
$markdownName = 'inline' + [char]0x548c + 'const.md'
$markdownPath = Join-Path (Join-Path $SourceDirectory 'md') $markdownName
$rst = [IO.File]::ReadAllText($rstPath, $utf8).Replace("`r`n", "`n")
$markdown = [IO.File]::ReadAllText($markdownPath, $utf8).Replace("`r`n", "`n")
$rstMatches = [regex]::Matches($rst,
    '(?m)^\.\. code-block:: text[ \t]*\n\n((?:[ \t]*\n| {3}[^\n]*\n)+)')
$markdownMatches = [regex]::Matches($markdown, '(?ms)^```text[ \t]*\n(.*?)^```[ \t]*$')
if ($rstMatches.Count -ne 7 -or $markdownMatches.Count -ne $rstMatches.Count) {
    throw "Expected 7 complete examples in both tutorials, found $($rstMatches.Count) and $($markdownMatches.Count)"
}
$compilerPath = (Resolve-Path -LiteralPath $Compiler).Path
$vmPath = (Resolve-Path -LiteralPath $Vm).Path
$temporaryRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$temporaryDirectory = Join-Path $temporaryRoot ('axiom-inline-doc-' + [guid]::NewGuid().ToString('N'))
try {
    [IO.Directory]::CreateDirectory($temporaryDirectory) | Out-Null
    for ($index = 0; $index -lt $rstMatches.Count; $index++) {
        $example = [regex]::Replace($rstMatches[$index].Groups[1].Value, '(?m)^ {3}', '').Trim()
        $markdownExample = $markdownMatches[$index].Groups[1].Value.Trim()
        if ($example -cne $markdownExample) {
            throw "RST and Markdown code differs in example $($index + 1)"
        }
        $source = Join-Path $temporaryDirectory ("example_$index.ax")
        $binary = Join-Path $temporaryDirectory ("example_$index.axbin")
        [IO.File]::WriteAllText($source, $example, $utf8)
        & $compilerPath $source -o $binary
        if ($LASTEXITCODE -ne 0) {
            throw "Tutorial example $($index + 1) did not compile"
        }
        & $vmPath $binary
        if ($LASTEXITCODE -ne 42) {
            throw "Tutorial example $($index + 1) returned $LASTEXITCODE instead of 42"
        }
    }
    Write-Host 'Inline/const documentation test passed: 6 matching, compiled and executed examples'
} finally {
    if (Test-Path -LiteralPath $temporaryDirectory) {
        $resolved = [IO.Path]::GetFullPath($temporaryDirectory)
        $parent = [IO.Directory]::GetParent($resolved).FullName
        if ($parent.TrimEnd('\', '/') -ne $temporaryRoot.TrimEnd('\', '/') -or
            -not [IO.Path]::GetFileName($resolved).StartsWith('axiom-inline-doc-')) {
            throw "Unsafe temporary cleanup path: $resolved"
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
