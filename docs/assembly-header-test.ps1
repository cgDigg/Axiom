#requires -Version 7.0
$ErrorActionPreference = 'Stop'
$text = Get-Content -Raw (Join-Path $PSScriptRoot 'rst/bytecode-assembly.rst')
foreach ($required in @('.axasm 1', '.program 1 7 0 0', 'major', 'minor', 'flags',
    'entry_function', '文本格式版本', '函数表索引', '从零开始', '不是代码地址',
    '1.2 到 1.7', '移位指令需要 1.7', '--library', '发行版本', '只能声明一次')) {
    if (-not $text.Contains($required)) { throw "Missing assembly-header explanation: $required" }
}
$format = Get-Content -Raw (Join-Path $PSScriptRoot '../src/src/bytecode_text.cpp')
if ($format -notmatch '(?s)program\.major.*?program\.minor' -or
    $format -notmatch '(?s)program\.flags.*?program\.entry_function') {
    throw 'Recheck documented .program field order against the serializer'
}
Write-Host 'Assembly header documentation checks passed'
