#requires -Version 7.0
$ErrorActionPreference = 'Stop'
$text = Get-Content -Raw (Join-Path $PSScriptRoot 'rst/bytecode-assembly.rst')
foreach ($required in @('.axasm 1', '.program 1 7 0 0', 'major', 'minor', 'flags',
    'entry_function', '文本格式版本', '函数表索引', '从零开始', '不是代码地址',
    '1.2 到 1.9', '移位指令需要 1.7', '--library', '发行版本', '只能声明一次')) {
    if (-not $text.Contains($required)) { throw "Missing assembly-header explanation: $required" }
}
$format = Get-Content -Raw (Join-Path $PSScriptRoot '../src/src/cpp/bytecode/bytecode_text.cpp')
if ($format -notmatch '(?s)program\.major.*?program\.minor' -or
    $format -notmatch '(?s)program\.flags.*?program\.entry_function') {
    throw 'Recheck documented .program field order against the serializer'
}
Write-Host 'Assembly header documentation checks passed'
foreach ($required in @('name', 'symbol', '_Fmaini', 'return_type', 'parameter_count',
    'local_count', 'max_stack', 'code_offset', 'code_count', '九个字段', '不是 void',
    '不是 64 字节', '[0, 2)', '标签、func、注释和元数据行都不计数')) {
    if (-not $text.Contains($required)) { throw "Missing function-record explanation: $required" }
}
$order = '(?s)fn\.name.*?fn\.symbol.*?fn\.return_type.*?fn\.parameter_count.*?fn\.local_count.*?fn\.max_stack.*?fn\.code_offset.*?fn\.code_count.*?fn\.flags'
if ($format -notmatch $order) { throw 'Recheck documented .function field order against the serializer' }
Write-Host 'Function metadata documentation checks passed'
$types = @('integer','floating','boolean','string','byte','custom','array','void_type',
    'list','generic','handle','container','fhandle','nullable')
$header = Get-Content -Raw (Join-Path $PSScriptRoot '../src/include/axiom/language.hpp')
$enum = [regex]::Match($header, '(?s)enum class TypeKind[^\{]*\{(.*?)\};').Groups[1].Value
$actual = @($enum.Split(',') | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if (($actual -join ',') -ne ($types -join ',')) { throw 'TypeKind changed: update the type-number table' }
foreach ($index in 0..13) {
    if ($text -notmatch ('\* - ' + $index + '\r?\n')) { throw "Missing type number: $index" }
}
foreach ($example in @('_Faddiii', 'stringl', 'c3_int4_boolz', 'q1_i1_i1_bz', 'q1_i2_ylz', '__axiom_nullable_1_i',
    'null 是操作符', 'str 与 string', '数组符号编码本身不保存固定长度')) {
    if (-not $text.Contains($example)) { throw "Missing type-encoding explanation: $example" }
}
Write-Host 'Type number and symbol encoding documentation checks passed'
