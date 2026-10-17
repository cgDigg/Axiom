#requires -Version 7.0
param([string]$Compiler, [string]$Assembler, [string]$Runtime,
      [string]$Aot, [string]$NativeAssembler, [string]$NativeLinker)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$directory = Join-Path ([IO.Path]::GetTempPath()) ('axiom-asm-' + [guid]::NewGuid())
[void][IO.Directory]::CreateDirectory($directory)
try {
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
