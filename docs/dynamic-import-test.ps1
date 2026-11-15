#requires -Version 7.0
$ErrorActionPreference = 'Stop'
$document = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'rst/dynamic-import.rst') -Raw
foreach ($topic in @('dimport plugin', 'func add:int', 'import(arguments[0], "plugin")',
                     '.symbol', '_Faddiii', '--cpp-allow', '--just-jit', '四个',
                     '512', 'void', 'const char*', 'inline', 'const')) {
    if (-not $document.Contains($topic)) { throw "Missing dynamic import documentation: $topic" }
}
$index = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'rst/index.rst') -Raw
foreach ($topic in @('math.axi', 'lib_math$add', 'from file import math;', '同名 .ax', '不读取 .axi')) {
    if (-not $document.Contains($topic)) { throw "Missing AXI documentation: $topic" }
}
if (-not $index.Contains('   dynamic-import')) { throw 'Dynamic import tutorial is not indexed' }
Write-Host 'Dynamic import documentation checks passed'
