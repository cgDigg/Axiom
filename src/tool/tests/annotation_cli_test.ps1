param([Parameter(Mandatory)][string]$Compiler,[Parameter(Mandatory)][string]$Runtime,[Parameter(Mandatory)][string]$Debugger)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$directory=Join-Path ([IO.Path]::GetTempPath()) ('axiom-debug-cli-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $directory | Out-Null
try {
    $source=Join-Path $directory 'main.ax';$binary=Join-Path $directory 'main.axbin'
    [IO.File]::WriteAllText($source,"@debug`n@hot`nfunc main:int(){`n value x:int=40;`n @unlike`n if x<0;{return 0;}else{return x+2;}`n}`n")
    & $Compiler $source -o $binary
    if($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $directory 'main.axdb'))){throw 'Compiler did not generate .axdb'}
    $listing=@(& $Debugger $binary --source $source)
    if($LASTEXITCODE -ne 0 -or -not ($listing -join "`n").Contains('@unlike') -or -not ($listing -join "`n").Contains('BR')){throw 'Debugger did not display annotations and instructions'}
    $lineListing=@(& $Debugger $binary --source $source --line 6)
    if($LASTEXITCODE -ne 0 -or -not ($lineListing -join "`n").Contains('@unlike')){throw 'Debugger line filtering failed'}
    & $Runtime $binary
    if($LASTEXITCODE -ne 42){throw 'Runtime result mismatch'}
    foreach($mode in @('--vm','--jit-only','--just-jit')){
        & $Runtime $mode $binary;if($LASTEXITCODE -ne 42){throw "Runtime prefix mode failed: $mode"}
        & $Runtime $binary $mode;if($LASTEXITCODE -ne 42){throw "Runtime suffix mode failed: $mode"}
    }
    foreach($options in @(@('--vm','--jit-only'),@('--just-jitt'),@('--vm','--just-jit'))){
        & $Runtime @options $binary 2>$null | Out-Null
        if($LASTEXITCODE -eq 42){throw 'Runtime silently accepted conflicting or unknown flags'}
    }
    & $Runtime $binary -- --vm --just-jit
    if($LASTEXITCODE -ne 42){throw 'Literal program arguments were not preserved'}
    $argumentSource=Join-Path $directory 'arguments.ax'
    $argumentBinary=Join-Path $directory 'arguments.axbin'
    [IO.File]::WriteAllText($argumentSource,@'
import os;
func main:int(){
    value args:List<str>=os::argv();
    if args.size()!=6;{return 1;}
    if args[0]!="--vm"s or args[1]!="--just-jit"s or args[2]!="--jit-only"s;{return 2;}
    if args[3]!="--unknown"s or args[4]!="--"s or args[5]!="hello"s;{return 3;}
    return 42;
}
'@)
    & $Compiler $argumentSource -o $argumentBinary
    if($LASTEXITCODE -ne 0){throw 'Argument fixture compilation failed'}
    & $Runtime $argumentBinary --vm --just-jit --jit-only --unknown -- hello
    if($LASTEXITCODE -ne 42){throw 'Default mode did not preserve suffix arguments'}
    foreach($prefix in @('--vm','--')){
        & $Runtime $prefix $argumentBinary --vm --just-jit --jit-only --unknown -- hello
        if($LASTEXITCODE -ne 42){throw 'Suffix arguments were consumed or changed the runtime mode'}
    }
    [IO.File]::AppendAllText($source,"// changed`n")
    & $Debugger $binary --source $source 2>$null | Out-Null
    if($LASTEXITCODE -eq 0){throw 'Debugger accepted changed source'}
    $stepSource=Join-Path $directory 'step.ax'
    $stepBinary=Join-Path $directory 'step.axbin'
    [IO.File]::WriteAllText($stepSource,@'
@debug
func fail:void() {
    throw Error("step failure");
}
@debug
func divide:float(z:int) {
    return 42/z;
}
@debug
func main:int() {
    value marker:int=42;
    try { fail(); } catch(Error) { marker+=1; }
    try { divide(0); } catch(Error) { marker-=1; }
    return marker;
}
'@)
    & $Compiler $stepSource -o $stepBinary
    if($LASTEXITCODE -ne 0){throw 'Interactive debugger fixture compilation failed'}
    $commands=@('show slot 0','show const','run 0','run 1','show track','run 1','show slot 0','run 1000')
    $steps=($commands | & $Debugger -v --run $stepBinary) -join "`n"
    if($LASTEXITCODE -ne 0){throw "Debugger did not honor catch: $steps"}
    foreach($required in @('slot[0] = <empty>','const[','expected a positive instruction count','track[0] = ','error before catch: step failure','at fail [','at divide [','at main [','step.ax:3:','finished result=42')){
        if(-not $steps.Contains($required)){throw "Debugger output missing '$required': $steps"}
    }
    if(([regex]::Matches($steps,'error before catch:')).Count -ne 2){throw "Incorrect fault count: $steps"}
    if(([regex]::Matches($steps,'paused at main .*pc=\d+')).Count -ne 3){throw "Instruction budget did not stop at three positions: $steps"}
    $manualCommands=@('run LLCL 0','run LLCL 999999','run jump 0','run pop','run 2',
                      'run LLCL 0','run ADD','show track','run LADD 0 0 0','run SLCL 0','run 1000')
    $manual=($manualCommands | & $Debugger -v --run $stepBinary) -join "`n"
    if($LASTEXITCODE -ne 0){throw "Manual debugger instructions changed program flow: $manual"}
    foreach($required in @('instruction manual LLCL 0','result LLCL: error: use of uninitialized local variable',
                          'unsupported opcode or invalid operands','result pop: error: stack underflow',
                          'result LLCL: next=','result ADD: error: stack underflow',
                          'track[0] = ','instruction manual LADD 0 0 0','result LADD: next=',
                          'result SLCL: next=','result RET: return=','finished result=42')){
        if(-not $manual.Contains($required)){throw "Manual debugger output missing '$required': $manual"}
    }
    if($manual -notmatch 'instruction \d+ constant[^\n]*\nresult constant:'){
        throw "Counted stepping did not print instruction and result: $manual"
    }
    $quit='quit' | & $Debugger --run $stepBinary
    if($LASTEXITCODE -ne 0 -or ($quit -join "`n").Contains('finished')){throw 'Debugger ignored quit'}
    [IO.File]::WriteAllText($stepSource,'func fail:void(){throw Error("uncaught");}func main:int(){fail();return 0;}')
    & $Compiler $stepSource -o $stepBinary
    if($LASTEXITCODE -ne 0){throw 'Uncaught fault fixture compilation failed'}
    $uncaught=('run 100' | & $Debugger --run $stepBinary) -join "`n"
    if($LASTEXITCODE -ne 1 -or ([regex]::Matches($uncaught,'error before catch:')).Count -ne 1 -or
       -not $uncaught.Contains('at fail [') -or -not $uncaught.Contains('at main [')){
        throw "Uncaught fault did not report one complete call chain: $uncaught"
    }
    $librarySource=Join-Path $directory 'boxlib.ax'
    $libraryBinary=Join-Path $directory 'boxlib.axbin'
    [IO.File]::WriteAllText($librarySource,'export; class Box{func init:void(){} @withobj func read:int(){return 42;}}')
    & $Compiler $librarySource --library -o $libraryBinary
    if($LASTEXITCODE -ne 0){throw 'Receiver library compilation failed'}
    $symbols=[IO.File]::ReadAllText((Join-Path $directory 'boxlib.symbol'))
    if(-not $symbols.Contains('Box.read|method_withobj|')){throw '@withobj was lost in the exported symbols'}
    Remove-Item -LiteralPath $librarySource
    [IO.File]::WriteAllText($stepSource,'import boxlib;func main:int(){value box:Box=Box();return box.read();}')
    & $Compiler $stepSource -o $stepBinary
    if($LASTEXITCODE -ne 0){throw '@withobj library rejected a receiver'}
    & $Runtime --vm $stepBinary
    if($LASTEXITCODE -ne 42){throw '@withobj library result mismatch'}
    [IO.File]::WriteAllText($stepSource,'import boxlib;func main:int(){return Box::read();}')
    $bad=@(& $Compiler $stepSource -o $stepBinary 2>&1)
    if($LASTEXITCODE -eq 0 -or -not ($bad -join "`n").Contains('@withobj method requires an object')){
        throw "Imported @withobj receiver constraint was lost: $bad"
    }
    # Values show text and hex separately; objects show as structs followed by their methods.
    [IO.File]::WriteAllText($stepSource,'class Box{value tag:public int;func init:public void(int v){self.tag=v;return;}func get:public int(){return self.tag;}}func main:int(){value box:Box=Box(42);return box.get();}')
    & $Compiler $stepSource -o $stepBinary
    if($LASTEXITCODE -ne 0){throw 'Struct display fixture compilation failed'}
    $structCommands=@(1..14 | ForEach-Object { 'show slot';'value box';'value Box';'run 1' })
    $structText=($structCommands | & $Debugger --run $stepBinary) -join "`n"
    if(-not $structText.Contains('struct Box {') -or -not $structText.Contains('methods: ') -or
       -not $structText.Contains('init(int) -> void') -or -not $structText.Contains('get() -> int') -or
       -not $structText.Contains('tag: int') -or -not $structText.Contains('type Box | origin ') -or
       -not $structText.Contains('int 42 | hex 0x000000000000002a')){
        throw "Object was not shown as a struct with member functions: $structText"
    }
    if($structText -match 'instruction \d+ |result [A-Za-z_]+:'){throw "Instruction output appeared without -v: $structText"}
    $verboseText=($structCommands | & $Debugger -v --run $stepBinary) -join "`n"
    if($verboseText -notmatch 'instruction \d+ ' -or -not $verboseText.Contains('result ')){throw 'The -v option did not restore instruction output'}
    $valueText=(@('push stack str "hi"','push stack int 9','show track','set stack 1 bool true','show track','quit') | & $Debugger --run $stepBinary) -join "`n"
    foreach($required in @('str "hi" | hex(2) 68 69','int 9 | hex 0x0000000000000009','bool true | hex 0x01')){
        if(-not $valueText.Contains($required)){throw "Value display missing '$required': $valueText"}
    }
    & $Compiler --lto --nosymbol $stepSource -o $stepBinary
    if($LASTEXITCODE -ne 0){throw 'LTO stripped-value fixture compilation failed'}
    $linkedValue=(@('value Box','value box','quit') | & $Debugger --run $stepBinary) -join "`n"
    if(-not $linkedValue.Contains('get() -> int') -or -not $linkedValue.Contains('(slot 0)')){
        throw "LTO or symbol stripping lost AXDB type or local metadata: $linkedValue"
    }
    $manualError=(@('run LLCL 0','quit') | & $Debugger --run $stepBinary) -join "`n"
    if (-not $manualError.Contains('manual instruction error:')) { throw 'Quiet mode hid a manual instruction error' }
    Write-Host 'Annotation compiler/runtime/debugger CLI test passed'
    $module=Join-Path $directory 'priority_fixture'
    [IO.File]::WriteAllText("$module.ax",'export; func fromsymbol:int(){return 42;}')
    & $Compiler "$module.ax" --library -o "$module.axbin"
    if($LASTEXITCODE -ne 0){throw 'Import-priority library compilation failed'}
    [IO.File]::WriteAllText("$module.ax",'export; func fromsource:int(){return 42;}')
    [IO.File]::WriteAllText("$module.axi",'func fromheader:int();')
    [IO.File]::WriteAllText("$module.h",'extern "C" int64_t fromc(void);')
    [IO.File]::WriteAllBytes("$module.dll",[byte[]]@())
    $cases=@(
        @{Option=@(); Call='fromsymbol()'},
        @{Option=@('--symbol-first'); Call='fromsymbol()'},
        @{Option=@('--source-first'); Call='fromsource()'},
        @{Option=@('--header-first'); Call='fromheader()'},
        @{Option=@('--cheader-first'); Call='priority_fixture::fromc()'}
    )
    foreach($case in $cases) {
        $options=$case.Option
        [IO.File]::WriteAllText($stepSource,"import priority_fixture;func main:int(){return $($case.Call);}")
        & $Compiler @options $stepSource -o $stepBinary
        if($LASTEXITCODE -ne 0){throw "Wrong import selected for $options"}
    }
    [IO.File]::WriteAllText($stepSource,'export; import priority_fixture; func wrapped:public int(){return fromsource();}')
    & $Compiler $stepSource --library --source-first -o $stepBinary
    if($LASTEXITCODE -ne 0){throw 'Library mode ignored import priority'}
    Remove-Item -LiteralPath "$module.h","$module.dll"
    [IO.File]::WriteAllText($stepSource,'import priority_fixture;func main:int(){return fromsymbol();}')
    & $Compiler $stepSource --cheader-first -o $stepBinary
    if($LASTEXITCODE -ne 0){throw 'Missing preferred import did not fall back'}
    [IO.File]::WriteAllText($stepSource,'from file import priority_fixture;func main:int(){return fromsource();}')
    & $Compiler $stepSource --header-first -o $stepBinary
    if($LASTEXITCODE -ne 0){throw 'Explicit source link was overridden'}
    $conflict=(& $Compiler $stepSource --header-first --symbol-first -o $stepBinary 2>&1) -join "`n"
    if($LASTEXITCODE -eq 0 -or -not $conflict.Contains('mutually exclusive')){throw 'Conflicting import priorities were accepted'}
} finally {Remove-Item -LiteralPath $directory -Recurse -Force}
