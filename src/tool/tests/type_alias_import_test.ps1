#requires -Version 7.0
param([Parameter(Mandatory)][string]$Compiler, [Parameter(Mandatory)][string]$Runtime)
$ErrorActionPreference = 'Stop'
$directory = Join-Path ([IO.Path]::GetTempPath()) "axiom-rmtype-$([guid]::NewGuid())"
[void][IO.Directory]::CreateDirectory($directory)
try {
    $library = Join-Path $directory 'types.ax'
    $libraryBinary = Join-Path $directory 'types.axbin'
    $source = Join-Path $directory 'main.ax'
    $binary = Join-Path $directory 'main.axbin'
    [IO.File]::WriteAllText($library, @'
export;
rmtype Count=int;
namespace domain { rmtype Index=Count; }
func next:Count(x:Count){return x+1;}
'@)
    & $Compiler $library --library -o $libraryBinary
    if ($LASTEXITCODE -ne 0) { throw 'Alias library compilation failed' }
    $symbols = [IO.File]::ReadAllText((Join-Path $directory 'types.symbol'))
    if (-not $symbols.Contains('Count|alias||int|') -or
        -not $symbols.Contains('next|function|_Fnextii|int|int')) {
        throw "Alias changed the library ABI: $symbols"
    }
    [IO.File]::WriteAllText($source,
        'import types;func main:domain::Index(){value n:Count=41;return next(n);}')
    & $Compiler $source --source-first -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Source-imported alias failed' }
    & $Runtime --vm $binary
    if ($LASTEXITCODE -ne 42) { throw 'Source alias result mismatch' }
    Remove-Item -LiteralPath $library
    & $Compiler $source --symbol-first -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Symbol-imported alias failed' }
    & $Runtime --vm $binary
    if ($LASTEXITCODE -ne 42) { throw 'Binary library alias result mismatch' }
    & $Runtime $binary
    if ($LASTEXITCODE -ne 42) { throw 'Mixed JIT alias result mismatch' }
    [IO.File]::WriteAllText($source,
        'import types;func main:int(){value n:unsigned Count=41;if n==41;{return 42;}return 0;}')
    & $Compiler $source -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Unsigned modifier on an imported alias failed' }
    & $Runtime --vm $binary
    if ($LASTEXITCODE -ne 42) { throw 'Unsigned alias result mismatch' }
    [IO.File]::WriteAllText($source,
        'import types;from file import shared;func main:Count(){return forty();}')
    [IO.File]::WriteAllText((Join-Path $directory 'shared.ax'),
        'rmtype Local=int;func forty:Local(){return 42;}')
    & $Compiler $source -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Linked-source aliases failed' }
    & $Runtime --vm $binary
    if ($LASTEXITCODE -ne 42) { throw 'Linked-source alias result mismatch' }
} finally {
    $item = Get-Item -LiteralPath $directory -Force
    if ($item.FullName -eq $directory -and -not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $item.FullName -Recurse -Force
    }
}
