param(
    [string]$Compiler = (Join-Path $PSScriptRoot '../../src/dist/bin/axiomc.exe'),
    [string]$Vm = (Join-Path $PSScriptRoot '../../src/dist/bin/axiom.exe')
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$tutorial = Get-Content -LiteralPath (Join-Path $PSScriptRoot '../rst/string.rst') -Raw
$blocks = [regex]::Matches($tutorial, '(?m)^\.\. code-block:: text\r?\n\r?\n((?:   .*\r?\n|\r?\n)+)')
$expected = @(2, 3, 0)
if ($blocks.Count -ne $expected.Count) { throw 'Unexpected string tutorial example count' }
$temporary = Join-Path ([IO.Path]::GetTempPath()) ('axiom-string-doc-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temporary | Out-Null
try {
    for ($i = 0; $i -lt $blocks.Count; ++$i) {
        $source = Join-Path $temporary "example$i.ax"
        $binary = Join-Path $temporary "example$i.axbin"
        $code = [regex]::Replace($blocks[$i].Groups[1].Value, '(?m)^   ', '')
        [IO.File]::WriteAllText($source, $code)
        & $Compiler $source -o $binary
        if ($LASTEXITCODE -ne 0) { throw "String example $i failed to compile" }
        & $Vm $binary
        if ($LASTEXITCODE -ne $expected[$i]) { throw "String example $i returned $LASTEXITCODE, expected $($expected[$i])" }
    }
    Write-Host 'String tutorial examples passed: 3'
} finally {
    Remove-Item -LiteralPath $temporary -Recurse -Force
}
