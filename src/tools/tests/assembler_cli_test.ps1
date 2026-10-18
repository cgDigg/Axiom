#requires -Version 7.0
param([string]$Compiler, [string]$Assembler, [string]$Runtime,
      [string]$Aot, [string]$NativeAssembler, [string]$NativeLinker)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$directory = Join-Path ([IO.Path]::GetTempPath()) ('axiom-asm-' + [guid]::NewGuid())
[void][IO.Directory]::CreateDirectory($directory)
try {
    $tutorial = Join-Path $PSScriptRoot '../../examples/count.axasm'
    $tutorialBinary = Join-Path $directory 'count.axbin'
    & $Assembler $tutorial -o $tutorialBinary
    if ($LASTEXITCODE -ne 0) { throw 'Tutorial assembly failed' }
    & $Runtime --vm $tutorialBinary
    if ($LASTEXITCODE -ne 42) { throw 'Tutorial loop result mismatch' }
    $text = Join-Path $directory 'main.axasm'
    $binary = Join-Path $directory 'main.axbin'
    [IO.File]::WriteAllText($text, 'constant 40; SLCL 0; constant 2; SLCL 1; jump sum; sum: LADD 0 1 0; LLCL 0; RET;')
    & $Assembler $text -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Standalone assembly failed' }
    foreach ($mode in @('--vm', '--just-jit')) {
        & $Runtime $mode $binary
        if ($LASTEXITCODE -ne 42) { throw "Standalone result mismatch: $mode" }
    }
    $source = Join-Path $directory 'main.ax'
    [IO.File]::WriteAllText($source, @'
func bump:inline int(x:int){
    asm { LLCL x; constant 1; ADD; SLCL x; }
    return x;
}
func main:int(){
    value a:int=0;
    value one:int=1;
    value limit:int=41;
    value more:bool=false;
    asm {
    loop:
        LADD a one a;
        LLT a limit more;
        LIFJUMP more loop done;
    done:
    }
    return bump(a);
}
'@)
    & $Compiler $source -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Inline compilation failed' }
    $listing = Join-Path $directory 'main.axasm'
    Remove-Item -LiteralPath $listing
    & $Compiler /asm $source -o $binary
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $listing)) { throw '/asm output missing' }
    $rebuilt = Join-Path $directory 'rebuilt.axbin'
    & $Assembler $listing -o $rebuilt
    if ($LASTEXITCODE -ne 0) { throw 'Compiler assembly cannot be rebuilt' }
    if ((Get-FileHash $binary).Hash -ne (Get-FileHash $rebuilt).Hash) { throw 'Compiler assembly changed binary' }
    & $Runtime --vm $rebuilt
    if ($LASTEXITCODE -ne 42) { throw 'Compiler assembly round-trip execution failed' }
    $plain = Join-Path $directory 'plain.axbin'
    & $Compiler $source -o $plain
    if ($LASTEXITCODE -ne 0 -or (Test-Path (Join-Path $directory 'plain.axasm'))) { throw 'Assembly must be opt-in' }
    $library = Join-Path $directory 'library.ax'
    [IO.File]::WriteAllText($library, 'export; func answer:public int(){return 42;}')
    & $Compiler $library --library --asm -o (Join-Path $directory 'library.axbin')
    if ($LASTEXITCODE -ne 0) { throw 'Library --asm compilation failed' }
    & $Assembler (Join-Path $directory 'library.axasm') -o $rebuilt
    if ($LASTEXITCODE -ne 0 -or
        (Get-FileHash (Join-Path $directory 'library.axbin')).Hash -ne (Get-FileHash $rebuilt).Hash) {
        throw 'Library assembly round-trip failed'
    }
    $first = Join-Path $directory 'first.ax'
    $second = Join-Path $directory 'second.ax'
    $combined = Join-Path $directory 'combined result.axbin'
    [IO.File]::WriteAllText($first, 'func extra:int(){return 40;}')
    [IO.File]::WriteAllText($second, '@debug func main:int(){return extra()+2;}')
    & $Compiler $first $second /asm -o $combined
    if ($LASTEXITCODE -ne 0) { throw 'Multi-source /asm compilation failed' }
    $combinedListing = Join-Path $directory 'combined result.axasm'
    if (-not (Get-Content -Raw $combinedListing).Contains('.debug ')) { throw 'Debug records missing from assembly' }
    & $Assembler $combinedListing -o $rebuilt
    if ($LASTEXITCODE -ne 0 -or (Get-FileHash $combined).Hash -ne (Get-FileHash $rebuilt).Hash) {
        throw 'Multi-source assembly round-trip failed'
    }
    & $Runtime --vm $rebuilt
    if ($LASTEXITCODE -ne 42) { throw 'Multi-source rebuilt result mismatch' }
    foreach ($mode in @('--vm', '--just-jit')) {
        & $Runtime $mode $binary
        if ($LASTEXITCODE -ne 42) { throw "Inline result mismatch: $mode" }
    }
    if ($NativeAssembler -and $NativeLinker) {
        $executable = Join-Path $directory 'native.exe'
        & $Aot $binary -o $executable --assembler $NativeAssembler --linker $NativeLinker --system-tools
        if ($LASTEXITCODE -ne 0) { throw 'Native AOT compilation failed' }
        & $executable
        if ($LASTEXITCODE -ne 42) { throw 'Native AOT result mismatch' }
    }
    Write-Host 'Assembler CLI and inline execution passed'
} finally {
    Remove-Item -LiteralPath $directory -Recurse -Force
}
