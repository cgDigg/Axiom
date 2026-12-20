#requires -Version 7.0
param([string]$Compiler, [string]$Runtime, [string]$Aot, [string]$Dump,
      [string]$Debugger, [string]$Assembler, [string]$NativeAssembler, [string]$Linker,
      [string]$SystemAssembler, [string]$SystemLinker)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$directory = Join-Path ([IO.Path]::GetTempPath()) "axiom-cli-output-$([guid]::NewGuid())"
[void][IO.Directory]::CreateDirectory($directory)
function Invoke-Tool([string]$Tool, [string[]]$Options, [string]$InputText = '', [string]$WorkingDirectory = '') {
    $info = [Diagnostics.ProcessStartInfo]::new($Tool)
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.RedirectStandardInput = $true
    $info.CreateNoWindow = $true
    if ($WorkingDirectory) { $info.WorkingDirectory = $WorkingDirectory }
    foreach ($option in $Options) { [void]$info.ArgumentList.Add($option) }
    $process = [Diagnostics.Process]::Start($info)
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $process.StandardInput.Write($InputText)
        $process.StandardInput.Close()
        if (-not $process.WaitForExit(30000)) {
            $process.Kill($true)
            throw "Tool timed out: $Tool"
        }
        return @{ Code = $process.ExitCode; Out = $stdout.GetAwaiter().GetResult();
                  Err = $stderr.GetAwaiter().GetResult() }
    } finally { $process.Dispose() }
}
function Require([bool]$Value, [string]$Message) {
    if (-not $Value) { throw $Message }
}
function Quiet([string]$Tool, [string[]]$Options) {
    $result = Invoke-Tool $Tool $Options
    Require ($result.Code -eq 0 -and $result.Out -eq '' -and $result.Err -eq '') "Not silent: $Tool $($result.Out) $($result.Err)"
}
try {
    $config = Get-Content (Join-Path $PSScriptRoot '../../include/axiom/config.hpp') -Raw
    $version = [regex]::Match($config, '#define VERSION "([^"]+)"').Groups[1].Value
    Require ($version -ne '') 'Missing SDK version'
    foreach ($tool in @($Compiler,$Runtime,$Aot,$Dump,$Debugger,$Assembler,$NativeAssembler,$Linker)) {
        $name = [IO.Path]::GetFileNameWithoutExtension($tool)
        foreach ($options in @(@('--version'), @('--silent','--version'))) {
            $result = Invoke-Tool $tool $options
            Require ($result.Code -eq 0 -and $result.Out.Trim() -eq "$name $version" -and $result.Err -eq '') "Incorrect version: $name"
        }
        $invalid = Invoke-Tool $tool @('--silent')
        Require ($invalid.Code -ne 0 -and $invalid.Err -ne '') "Silent hid an error: $name"
    }
    $session = @'
value counter:int=40;
func next:int(a:int){
    return a+1;
}
counter=next(counter);
ioput::printf((str)counter);
value bad:int="wrong";
counter++;
ioput::printf((str)counter);
value h:handle<int>=handle<int>(42);
h.free();
try{ioput::printf((str)*h);}catch(NullReferenceException){ioput::printf("caught");}
value callback:fhandle<int,int>=::next;
class Box{value n:public int=1;func init:void(){}}
ioput::printf((str)callback.call(42));
value box:Box=Box();
box.n=8;
ioput::printf((str)box.n);
value items:List<int>=List<int>();
items.new(9);
ioput::printf((str)items[0]);
# Braces in comments do not open a block: {
ioput::printf($"x{str::paste("{","}")}");
{counter=45;ioput::printf((str)*h);}
ioput::printf((str)counter);
while true;{
:cancel
:reset
value counter:int=7;
ioput::printf((str)counter);
:quit
'@
    $displayIndex = 0
    $session = (($session -split '\r?\n') | ForEach-Object {
        if ($_ -match '^ioput::printf') { $displayIndex++; "value display$($displayIndex):int=$_" }
        elseif ($_ -eq 'counter++;') { 'value previous:int=counter++;' }
        elseif ($_ -eq 'items.new(9);') { 'value appended:int=items.new(9);' }
        else { $_ }
    }) -join "`n"
    $repl = Invoke-Tool $Runtime @('--code','--silent') $session
    Require ($repl.Code -eq 0 -and $repl.Out -eq '4142caught4389x{}457' -and $repl.Err.Contains('error:') -and $repl.Err.Contains('NullReferenceException')) "REPL state/recovery failed: $($repl.Out) $($repl.Err)"
    foreach ($newline in @("`n", "`r`n")) {
        $inputScript = (@('value n:int=42;','while true;{',':cancel','n;',':reset',':quit','') -join $newline)
        $lineEndings = Invoke-Tool $Runtime @('--code','--silent') $inputScript
        Require ($lineEndings.Code -eq 0 -and $lineEndings.Out.Trim() -eq 'int 42 | hex 0x000000000000002a' -and $lineEndings.Err -eq '') 'REPL line-ending commands failed'
    }
    $incomplete = Invoke-Tool $Runtime @('--code','--silent') "func open:int(){`n"
    Require ($incomplete.Code -eq 1 -and $incomplete.Err.Contains('incomplete')) 'REPL accepted incomplete EOF'
    $hotSession = @"
func hot_sum:int(n:int){
    value total:int=0;
    value i:int=0;
    while i<n;{total+=i;i++;}
    return total;
}
value result:int=hot_sum(20000);
result;
value counter:int=0;
while counter<20000;{counter++;}
counter;
:quit
"@
    $hotVm = Invoke-Tool $Runtime @('--vm','--code','--silent') $hotSession
    $hotJit = Invoke-Tool $Runtime @('--code','--silent') $hotSession
    Require ($hotVm.Code -eq 0 -and $hotJit.Code -eq 0 -and $hotVm.Err -eq '' -and $hotJit.Err -eq '' -and $hotJit.Out -eq $hotVm.Out -and $hotJit.Out.Contains('int 199990000') -and $hotJit.Out.Contains('int 20000')) "REPL adaptive state failed: $($hotJit.Out) $($hotJit.Err)"
    $conflict = Invoke-Tool $Runtime @('--code','--just-jit')
    Require ($conflict.Code -ne 0) 'REPL accepted incompatible strict JIT'
    [IO.File]::WriteAllText((Join-Path $directory 'repl_dependency.ax'), 'export;func answer:public int(){return 47;}')
    $imported = Invoke-Tool $Runtime @('--code','--silent') "from local import repl_dependency;`nanswer();`n:quit`n" $directory
    Require ($imported.Code -eq 0 -and $imported.Out.Trim() -eq 'int 47 | hex 0x000000000000002f' -and $imported.Err -eq '') "REPL import failed: $($imported.Err)"
    $expressions = Invoke-Tool $Runtime @('--code','--silent') @'
value a:int=40;
a+2;
a=41;
a++;
a;
true;
"a\nb";
func quiet:void(){return;}
quiet();
value items:List<int>=List<int>();
dir(items);
items.new(7);
items;
dir();
dir(items);
dir("hello");
class Base{value inherited:public int=9;func init:void(){}}
class Inspect{extends Base;value hidden:int=9;value shown:public int=3;func init:void(){}}
value object:Inspect=Inspect();
dir(object);
:quit
'@
    $expressionOutput = $expressions.Out.Replace("`r`n","`n")
    Require ($expressions.Code -eq 0 -and $expressions.Err -eq '' -and $expressionOutput.StartsWith("int 42 | hex 0x000000000000002a`nint 41 | hex 0x0000000000000029`nint 42 | hex 0x000000000000002a`nbool true | hex 0x01`nstr `"a\nb`" | hex(3) 61 0a 62`n") -and $expressionOutput.Contains('int 7 | hex 0x0000000000000007') -and $expressionOutput.Contains('a: int') -and $expressionOutput.Contains('type: List<int>') -and $expressionOutput.Contains('value: array[0] []') -and $expressionOutput.Contains('upper()') -and $expressionOutput.Contains('shown: int') -and $expressionOutput.Contains('inherited: int') -and $expressionOutput.Contains('struct Inspect {') -and $expressionOutput.Contains('methods: init()') -and -not $expressionOutput.Contains('hidden:')) "REPL expression/dir failed: $expressionOutput $($expressions.Err)"
    $once = Invoke-Tool $Runtime @('--code','--silent') @'
func bump:int(h:List<int>){h[0]=h[0]+1;return h[0];}
value h:List<int>=List<int>();value size:int=h.new(0);
bump(h);
h[0];
dir(bump(h));
h[0];
:quit
'@
    Require ($once.Code -eq 0 -and $once.Err -eq '' -and $once.Out.Replace("`r`n","`n") -eq "int 1 | hex 0x0000000000000001`nint 1 | hex 0x0000000000000001`ntype: int`nmembers: (none)`nvalue: int 2 | hex 0x0000000000000002`nint 2 | hex 0x0000000000000002`n") "REPL evaluated an expression twice: $($once.Out) $($once.Err)"
    $warnings = Invoke-Tool $Runtime @('--code','--silent') @'
value old:int=1<<65;
pass;
func after:int(){return 0;}
pass;
value again:int=1<<65;
pass;
:reset
value fresh:int=1<<65;
pass;
:quit
'@
    Require ($warnings.Code -eq 0 -and ([regex]::Matches($warnings.Err, 'warning: shift count 65 exceeds 64-bit width of int')).Count -eq 3 -and -not $warnings.Err.Contains('error:')) "REPL repeated or lost a warning: $($warnings.Err)"
    $usingBatch = Invoke-Tool $Runtime @('--code','--silent') @'
namespace tools {func add:int(a:int,b:int){return a+b;}}
using tools;
value a,b:int=20,22;
add(a,b);
:quit
'@
    Require ($usingBatch.Code -eq 0 -and $usingBatch.Err -eq '' -and $usingBatch.Out.Trim() -eq 'int 42 | hex 0x000000000000002a') "REPL using/batch declarations failed: $($usingBatch.Out) $($usingBatch.Err)"
    Require (-not (Test-Path (Join-Path $directory '__axiom_repl__.ax'))) 'REPL wrote its virtual source to disk'
    $source = Join-Path $directory 'main.ax'
    $binary = Join-Path $directory 'main.axbin'
    [IO.File]::WriteAllText($source, 'func main:int(){dir();return 0;}')
    # The source-only SDK intentionally has no AxiomStd header or dynamic library.
    $pureRoot = Join-Path $directory 'pure-repl'
    $pureStd = Join-Path $pureRoot 'std'
    [void][IO.Directory]::CreateDirectory($pureStd)
    $pureRuntime = Join-Path $pureRoot ([IO.Path]::GetFileName($Runtime))
    Copy-Item -LiteralPath $Runtime -Destination $pureRuntime
    foreach ($module in @('math','datetime','json')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot "../../std/$module.ax") -Destination $pureStd
    }
    $pureSession = @"
from std import math;
using std::math;
isfinite(1.0);
sqrt(9.0);
exp(0.0);
from std import datetime;
from std import json;
std::datetime::timestamp()>0;
std::json::loads("42").as_int();
:quit
"@
    $pure = Invoke-Tool $pureRuntime @('--code','--silent') $pureSession $pureRoot
    Require ($pure.Code -eq 0 -and $pure.Err -eq '' -and $pure.Out.Contains('bool true') -and $pure.Out.Contains('float 3') -and $pure.Out.Contains('float 1') -and $pure.Out.Contains('int 42')) "Source-only math REPL failed: $($pure.Out) $($pure.Err)"
    $ordinaryDir = Invoke-Tool $Compiler @('--silent',$source,'-o',$binary)
    Require ($ordinaryDir.Code -ne 0 -and $ordinaryDir.Err.Contains('undefined function: dir')) 'dir leaked into ordinary source compilation'
    [IO.File]::WriteAllText($source, '@debug func main:int(){value n:int=40;return n+2;}')
    Quiet $Compiler @('--silent',$source,'/asm','-o',$binary)
    $before = (Get-FileHash $binary).Hash
    $normal = Invoke-Tool $Compiler @($source,'-o',$binary)
    Require ($normal.Code -eq 0 -and $normal.Out.Contains('generated') -and (Get-FileHash $binary).Hash -eq $before) 'Silent changed compiler output bytes or default messages'
    foreach ($mode in @('--vm','--just-jit')) {
        $run = Invoke-Tool $Runtime @('--silent',$mode,$binary)
        Require ($run.Code -eq 42 -and $run.Out -eq '' -and $run.Err -eq '') 'Silent changed runtime execution'
    }
    $library = Join-Path $directory 'library.ax'
    [IO.File]::WriteAllText($library, 'export;func answer:int(){return 42;}')
    Quiet $Compiler @($library,'--library','--silent','-o',(Join-Path $directory 'library.axbin'))
    Require (Test-Path (Join-Path $directory 'library.symbol')) 'Silent lost symbol output'
    foreach ($list in @($false,$true)) {
        $options = @($binary)
        if ($list) { $options += '--list' }
        $plain = Invoke-Tool $Dump $options
        $quiet = Invoke-Tool $Dump (@('--silent') + $options)
        Require ($quiet.Code -eq 0 -and $quiet.Out -eq $plain.Out -and $quiet.Out -ne '') 'Silent discarded dump data'
    }
    Quiet $Dump @('--silent','--list',$binary,'--file',(Join-Path $directory 'program.h'))
    Quiet $Assembler @('--silent',(Join-Path $directory 'main.axasm'),'-o',(Join-Path $directory 'roundtrip.axbin'))
    $listing = Invoke-Tool $Debugger @('--silent',$binary,'--source',$source)
    Require ($listing.Code -eq 0 -and $listing.Out.Contains('main') -and $listing.Out.Contains('RET')) 'Silent discarded debug mapping'
    $debug = Invoke-Tool $Debugger @('--silent','-v','--run',$binary) "run 999`n"
    Require ($debug.Code -eq 0 -and $debug.Out.Contains('instruction') -and $debug.Out.Contains('result RET') -and
             -not $debug.Out.Contains('debug>') -and -not $debug.Out.Contains('finished')) 'Silent debugger lost results or kept prompts'
    $assembly = Join-Path $directory $(if ($IsWindows) { 'main.asm' } else { 'main.s' })
    $object = Join-Path $directory $(if ($IsWindows) { 'main.obj' } else { 'main.o' })
    $linked = Join-Path $directory 'linked.bin'
    Quiet $Aot @('--silent','--asm',$binary,'-o',$assembly)
    Quiet $NativeAssembler @('--silent',$assembly,'-o',$object)
    Quiet $Linker @('--silent',$object,'-o',$linked,'--kind','executable')
    Quiet $Aot @('--silent',$binary,'--placeholder-tools','--assembler',$NativeAssembler,'--linker',$Linker,'-o',$linked)
    if ($SystemAssembler -and $SystemLinker) {
        $nativeOutput = Join-Path $directory $(if ($IsWindows) { 'native.exe' } else { 'native' })
        Quiet $Aot @('--silent',$binary,'--system-tools','--assembler',$SystemAssembler,'--linker',$SystemLinker,'-o',$nativeOutput)
        $native = Invoke-Tool $nativeOutput @()
        Require ($native.Code -eq 42) 'Silent changed real native AOT execution'
    }
    # Exercise canonical text, stacked grants and writable text storage together.
    foreach ($extra in @('', '--lto', '--nosymbol')) {
        $unified = Join-Path $directory 'unified.axbin'
        $options = @('--silent', (Join-Path $PSScriptRoot 'unified_text.ax'), '-o', $unified)
        if ($extra) { $options += $extra }
        Quiet $Compiler $options
        foreach ($mode in @('--vm', '')) {
            $options = @('--silent')
            if ($mode) { $options += $mode }
            $result = Invoke-Tool $Runtime ($options + @($unified))
            Require ($result.Code -eq 0 -and $result.Out -eq '' -and $result.Err -eq '') 'Unified text/handle execution failed'
        }
        if ($SystemAssembler -and $SystemLinker) {
            $nativeOutput = Join-Path $directory $(if ($IsWindows) { 'unified.exe' } else { 'unified' })
            Quiet $Aot @('--silent', $unified, '--system-tools', '--assembler', $SystemAssembler, '--linker', $SystemLinker, '-o', $nativeOutput)
            $result = Invoke-Tool $nativeOutput @()
            Require ($result.Code -eq 0) 'Unified text/handle native execution failed'
        }
    }
    $moveBinary = Join-Path $directory 'moved.axbin'
    Quiet $Compiler @('--silent',(Join-Path $PSScriptRoot 'declaration_moves.ax'),'-o',$moveBinary)
    Quiet $Runtime @('--silent','--vm',$moveBinary)
    Quiet $Runtime @('--silent',$moveBinary)
    if ($SystemAssembler -and $SystemLinker) {
        $moveNative = Join-Path $directory $(if ($IsWindows) { 'moved.exe' } else { 'moved' })
        Quiet $Aot @('--silent',$moveBinary,'--system-tools','--assembler',$SystemAssembler,'--linker',$SystemLinker,'-o',$moveNative)
        Quiet $moveNative @()
    }
    $commands = Invoke-Tool $Aot @('--silent','--cmd',$binary,'--placeholder-tools','--assembler',$NativeAssembler,'--linker',$Linker,'-o',$linked)
    Require ($commands.Code -eq 0 -and ([regex]::Matches($commands.Out,'AOT command:')).Count -eq 2 -and
             -not $commands.Out.Contains('placeholder assembled') -and -not $commands.Out.Contains('generated')) 'Silent did not preserve explicit --cmd output'
    $failure = Join-Path $directory $(if ($IsWindows) { 'failure tool.cmd' } else { 'failure tool.sh' })
    if ($IsWindows) {
        [IO.File]::WriteAllText($failure, "@echo stdout-failure`r`n@exit /b 17`r`n")
    } else {
        [IO.File]::WriteAllText($failure, "#!/bin/sh`necho stdout-failure`nexit 17`n")
        & chmod +x $failure
    }
    $failed = Invoke-Tool $Aot @('--silent','--object',$binary,'--assembler',$failure)
    Require ($failed.Code -ne 0 -and $failed.Err.Contains('stdout-failure') -and $failed.Err.Contains('failed with exit code')) 'Silent discarded external tool failure stdout'
    $program = Join-Path $directory 'arguments.ax'
    $programBinary = Join-Path $directory 'arguments.axbin'
    [IO.File]::WriteAllText($program, @'
import std;import os;
func main:int(){
    value args:List<str>=os::argv();
    if args.size()!=2;{return 1;}
    if args[0]!="--silent" or args[1]!="--version";{return 2;}
    oiput::printf("program-output"S);
    return 42;
}
'@)
    Quiet $Compiler @('--silent',$program,'-o',$programBinary)
    $run = Invoke-Tool $Runtime @('--silent','--vm',$programBinary,'--silent','--version')
    Require ($run.Code -eq 42 -and $run.Out.Contains('program-output')) 'Silent/version consumed program arguments or hid program output'
    [IO.File]::WriteAllText($source, 'func main:int(){value x:int=1<<65;return 0;}')
    $warning = Invoke-Tool $Compiler @('--silent',$source,'-o',$binary)
    Require ($warning.Code -eq 0 -and $warning.Out -eq '' -and $warning.Err.Contains('warning:')) 'Silent hid compiler warnings'
    Write-Host 'All eight SDK tools passed silent, version, data and error checks'
} finally {
    if (Test-Path -LiteralPath $directory) {
        Remove-Item -LiteralPath $directory -Recurse -Force
    }
}
