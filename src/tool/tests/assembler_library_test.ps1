#requires -Version 7.0
param([string]$Compiler, [string]$Assembler, [string]$Runtime)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$directory = Join-Path ([IO.Path]::GetTempPath()) ('axiom-asm-lib-' + [guid]::NewGuid())
[void][IO.Directory]::CreateDirectory($directory)
try {
    $source = Join-Path $directory 'sample.axasm'
    $binary = Join-Path $directory 'sample.axbin'
    $text = @'
.axasm 1
.program 1 7 0 0
.constant int 42
.function "answer" "_Fansweri" 0 0 0 64 0 2 0
.function "hidden" "_Fhiddeni" 0 0 0 64 2 2 0
.function "identity" "_Fidentityii" 0 1 1 64 4 2 0
.signature "int" "int"
.code
public func answer:
entry:
    constant const=0
    RET count=1
func hidden:
entry:
    constant const=0
    RET count=1
public func identity:
entry:
    LLCL local=0
    RET count=1
'@
    # RET's portable raw operand name avoids depending on presentation aliases.
    $text = $text.Replace('RET count=1', 'RET a=1')
    [IO.File]::WriteAllText($source, $text)
    & $Assembler --lib $source -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Library assembly failed' }
    $symbols = Get-Content ([IO.Path]::ChangeExtension($binary,'.symbol'))
    if ($symbols.Count -ne 2 -or $symbols[0] -ne 'answer|function|_Fansweri|int|' -or
        $symbols[1] -ne 'identity|function|_Fidentityii|int|int') { throw 'Invalid export table' }
    $main = Join-Path $directory 'main.ax'
    [IO.File]::WriteAllText($main, 'from local import sample; func main:int(){return answer()+identity(0);}')
    $executable = Join-Path $directory 'main.axbin'
    & $Compiler $main -o $executable
    if ($LASTEXITCODE -ne 0) { throw 'Cannot import assembled library' }
    & $Runtime --vm $executable
    if ($LASTEXITCODE -ne 42) { throw 'Assembled library runtime mismatch' }
    [IO.File]::WriteAllText($main, 'from local import sample; func main:int(){return hidden();}')
    & $Compiler $main -o $executable
    if ($LASTEXITCODE -eq 0) { throw 'Private assembly function was visible to importer' }
    foreach ($bad in @(
        $text.Replace('.signature "int" "int"', ''),
        $text.Replace('.signature "int" "int"', '.signature "float" "int"'),
        $text.Replace('public func answer:', 'public func missing:'),
        $text.Replace('public func identity:', 'public func hidden:')
    )) {
        [IO.File]::WriteAllText($source,$bad)
        & $Assembler $source --lib -o (Join-Path $directory 'bad.axbin')
        if ($LASTEXITCODE -eq 0) { throw 'Invalid export accepted' }
    }
    [IO.File]::WriteAllText($source,$text)
    & $Assembler $source -o (Join-Path $directory 'bad.axbin')
    if ($LASTEXITCODE -eq 0) { throw 'public func without --lib accepted' }
    $complex = $text.Replace('"identity" "_Fidentityii" 0', '"identity" "_Fidentityylyl" 8').Replace(
        '.signature "int" "int"', '.signature "List<byte>" "List<byte>"')
    [IO.File]::WriteAllText($source,$complex)
    & $Assembler $source --lib -o $binary
    if ($LASTEXITCODE -ne 0 -or -not (Get-Content -Raw ([IO.Path]::ChangeExtension($binary,'.symbol'))).Contains(
        'identity|function|_Fidentityylyl|List<byte>|List<byte>')) { throw 'Composite signature failed' }
    foreach ($signature in @(
        @('float','f',1), @('bool','b',2), @('str','s',3), @('byte','y',4),
        @('string','string',5), @('Box','Box',5), @('int[4]','ia',6),
        @('container<int,bool>','c3_int4_boolz',11), @('fhandle<int,int>','q1_i1_iz',12)
    )) {
        $type, $code, $kind = $signature
        $typed = $text.Replace('"identity" "_Fidentityii" 0', ('"identity" "_Fidentity' + $code + $code + '" ' + $kind)).Replace(
            '.signature "int" "int"', ('.signature "' + $type + '" "' + $type + '"'))
        [IO.File]::WriteAllText($source,$typed)
        & $Assembler $source --lib -o $binary
        if ($LASTEXITCODE -ne 0) { throw "Signature failed: $type" }
    }
    [IO.File]::WriteAllText($source,$text.Replace('public func ','func '))
    & $Assembler $source --lib -o $binary
    if ($LASTEXITCODE -ne 0 -or (Get-Item ([IO.Path]::ChangeExtension($binary,'.symbol'))).Length -ne 0) {
        throw 'Non-public functions leaked into export table'
    }
    Write-Host 'Assembler library tests passed'
} finally {
    Remove-Item -LiteralPath $directory -Recurse -Force
}
