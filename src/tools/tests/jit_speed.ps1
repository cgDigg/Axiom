param([Parameter(Mandatory)][string]$Bin,[string]$Assembler,[string]$Linker,[ValidateRange(1,1000)][int]$Runs=15)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$directory=Join-Path ([IO.Path]::GetTempPath()) ('axiom-jit-speed-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $directory | Out-Null
function Measure-Checked([string]$Command,[string[]]$Arguments){
    $watch=[Diagnostics.Stopwatch]::StartNew();& $Command @Arguments | Out-Null;$watch.Stop()
    if($LASTEXITCODE -ne 0){throw "Benchmark command failed: $Command (exit $LASTEXITCODE)"}
    return $watch.Elapsed.TotalMilliseconds
}
try {
    $compiler=Join-Path $Bin 'axiomc.exe';$runtime=Join-Path $Bin 'axiom.exe';$aot=Join-Path $Bin 'axiom-aot.exe'
    $binary=Join-Path $directory 'speed.axbin';$native=Join-Path $directory 'speed.exe'
    $compileMs=Measure-Checked $compiler @((Join-Path $PSScriptRoot 'jit_speed.ax'),'-o',$binary)
    $aotArgs=@($binary,'-o',$native,'--system-tools')
    if($Assembler){$aotArgs+=@('--assembler',$Assembler)}
    if($Linker){$aotArgs+=@('--linker',$Linker)}
    $aotMs=Measure-Checked $aot $aotArgs
    $rows=@()
    foreach($mode in @('VM','JIT','AdaptiveJIT','AOT')) {
        $command=if($mode -eq 'AOT'){$native}else{$runtime}
        $arguments=if($mode -eq 'VM'){@('--vm',$binary)}elseif($mode -eq 'JIT'){@('--jit-only',$binary)}elseif($mode -eq 'AdaptiveJIT'){@($binary)}else{@()}
        1..3 | ForEach-Object { [void](Measure-Checked $command $arguments) }
        $samples=@(1..$Runs | ForEach-Object {Measure-Checked $command $arguments} | Sort-Object)
        $rows+=[pscustomobject]@{Mode=$mode;MedianMs=$samples[[int][Math]::Floor($Runs/2)];MinMs=$samples[0];MaxMs=$samples[-1];Runs=$Runs}
    }
    [pscustomobject]@{CompileMs=$compileMs;AotMs=$aotMs;Runtime='process wall time; includes startup and JIT compilation';Measurements=$rows}|ConvertTo-Json -Depth 4
    $library=Join-Path $directory 'speed.dll'
    $libraryBinary=Join-Path $directory 'speed-lib.axbin'
    [void](Measure-Checked $compiler @((Join-Path $PSScriptRoot 'jit_speed.ax'),'--library','-o',$libraryBinary))
    $libraryArgs=@($libraryBinary,'--library','-o',$library,'--system-tools')
    if($Assembler){$libraryArgs+=@('--assembler',$Assembler)}
    if($Linker){$libraryArgs+=@('--linker',$Linker)}
    [void](Measure-Checked $aot $libraryArgs)
    & (Join-Path $Bin 'jit_warm_bench.exe') $binary $library
    if($LASTEXITCODE -ne 0){throw 'In-process warm benchmark failed'}
} finally {Remove-Item -LiteralPath $directory -Recurse -Force}
