#requires -Version 7.0
param([Parameter(Mandatory)][string]$Compiler, [Parameter(Mandatory)][string]$Runtime,
      [Parameter(Mandatory)][string]$Dump, [Parameter(Mandatory)][string]$Debugger,
      [Parameter(Mandatory)][string]$Aot)
$ErrorActionPreference = 'Stop'
$directory = Join-Path ([IO.Path]::GetTempPath()) "axiom-nosymbol-$([guid]::NewGuid())"
[void][IO.Directory]::CreateDirectory($directory)
try {
    $source = Join-Path $directory 'test.ax'
    $binary = Join-Path $directory 'test.axbin'
    $debug = Join-Path $directory 'test.axdb'
    $saved = Join-Path $directory 'saved.axdb'
    [IO.File]::WriteAllText($source, @'
import cpp;
@debug func secret_calculation:int(x:int){return x+1;}
@debug func main:int(){return secret_calculation(cpp::abs(-41));}
'@)
    & $Compiler $source --nosymbol --asm -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Stripped compilation failed' }
    $bytes = [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($binary))
    if ($bytes.Contains('secret_calculation') -or $bytes.Contains('_Fmain')) {
        throw 'Function name was retained in stripped bytecode'
    }
    $symbols = [IO.File]::ReadAllText($debug)
    if (-not $symbols.Contains('secret_calculation')) { throw 'Sidecar lost the original name' }
    foreach ($mode in @('--vm','')) {
        if ($mode) { & $Runtime $mode $binary } else { & $Runtime $binary }
        if ($LASTEXITCODE -ne 42) { throw 'Stripped execution changed the result' }
    }
    $listing = (& $Dump $binary) -join "`n"
    if ($LASTEXITCODE -ne 0 -or $listing.Contains('secret_calculation') -or
        -not $listing.Contains('] ??')) { throw "Unstripped dump: $listing" }
    & $Aot $binary --asm -o (Join-Path $directory $(if ($IsWindows) { 'native.asm' } else { 'native.s' }))
    if ($LASTEXITCODE -ne 0) { throw 'AOT could not read stripped builtin signatures' }
    Move-Item -LiteralPath $debug -Destination $saved
    $anonymous = ('quit' | & $Debugger --run $binary) -join "`n"
    if (-not $anonymous.Contains('paused at ??')) { throw 'Debugger leaked anonymous names' }
    $named = (@('run uc','run ur','run 100') | & $Debugger --run $binary --symbols $saved) -join "`n"
    if ($LASTEXITCODE -ne 0 -or -not $named.Contains('secret_calculation') -or
        -not $named.Contains('paused at secret_calculation') -or
        -not $named.Contains('finished result=42')) { throw "Sidecar/until commands failed: $named" }

    [IO.File]::WriteAllText($source, 'func hidden_failure:int(x:int){return 1%x;}func main:int(){return hidden_failure(0);}')
    & $Compiler $source --nosymbol -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Fault fixture compilation failed' }
    $fault = (& $Runtime --vm $binary 2>&1) -join "`n"
    if ($LASTEXITCODE -eq 0 -or $fault.Contains('hidden_failure') -or
        -not $fault.Contains('at ??')) { throw "Fault names leaked: $fault" }
    $debugFault = ('run 100' | & $Debugger --run $binary --symbols $debug) -join "`n"
    if ($LASTEXITCODE -ne 1 -or -not $debugFault.Contains('at hidden_failure [')) {
        throw "Debug symbols did not restore the fault chain: $debugFault"
    }

    [IO.File]::WriteAllText($source, '@debug func main:int(){value x:int=1;return x;}')
    & $Compiler $source -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Mutation fixture compilation failed' }
    $commands = @('push stack int 9','set stack 0 int 8','show track','pop stack',
                  'set slot 999 int 1','push stack int invalid','run constant 0',
                  'run SLCL 0','set slot 0 int 42','show slot 0','run ur',
                  'set stack 0 int 42','run 1')
    $mutated = ($commands | & $Debugger --run $binary) -join "`n"
    if ($LASTEXITCODE -ne 0 -or -not $mutated.Contains('slot index out of range') -or
        -not $mutated.Contains('track size=0') -or -not $mutated.Contains('finished result=42') -or
        -not $mutated.Contains('0000000000000000000000000000000000000000000000000000000000101010')) {
        throw "State mutation failed: $mutated"
    }
    [IO.File]::WriteAllText($source, '@debug func main:int(){value x:int=1;while x<2;{x++;}return x;}')
    & $Compiler $source -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Slot execution fixture compilation failed' }
    $slotResult = (@('run 2','set slot 0 int 42','run 100') | & $Debugger --run $binary) -join "`n"
    if ($LASTEXITCODE -ne 0 -or -not $slotResult.Contains('finished result=42')) {
        throw "Slot edit did not affect execution: $slotResult"
    }
} finally {
    $item = Get-Item -LiteralPath $directory -Force
    if ($item.FullName -eq $directory -and -not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $directory -Recurse -Force
    }
}
