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
    Write-Host 'Annotation compiler/runtime/debugger CLI test passed'
} finally {Remove-Item -LiteralPath $directory -Recurse -Force}
