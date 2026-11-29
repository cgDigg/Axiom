#requires -Version 7.0
param([Parameter(Mandatory)][string]$Build)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
& (Join-Path $PSScriptRoot 'check.ps1')
$source = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../src'))
$bin = Join-Path $Build 'bin'
$work = Join-Path $Build 'test-work/make integrations'
[void][IO.Directory]::CreateDirectory($work)
function Run([string]$Command, [string[]]$Arguments, [int]$Expected = 0) {
    & $Command @Arguments
    if ($LASTEXITCODE -ne $Expected) { throw "Expected $Expected, got $LASTEXITCODE`: $Command" }
}
$inputFile = Join-Path $work 'main.ax'
Run "$bin/axbin-dump.exe" @("$Build/dump_program.axbin",'--list','--file',"$work/dump file.h")
if ((Get-Content "$work/dump file.h" -Raw) -cne (Get-Content "$Build/dump_program.h" -Raw)) {
    throw 'dump --file differs from -o output'
}
$dynamic = Join-Path $work 'dynamic.axbin'
Run "$bin/axiomc.exe" @("$source/tool/tests/axi_native.ax",'-o',"$work/axi.axbin")
Run "$bin/axiom.exe" @('--vm',"$work/axi.axbin","$bin/dynamic_import_probe.dll") 42
Run "$bin/axiom.exe" @("$work/axi.axbin","$bin/dynamic_import_probe.dll") 42
Run "$bin/axiom-aot.exe" @("$work/axi.axbin",'--system-tools','--assembler',(Get-Command ml64.exe).Source,'--linker',(Get-Command link.exe).Source,'-o',"$work/axi.exe")
Copy-Item -LiteralPath "$bin/AxiomStd.dll" -Destination $work -Force
Run "$work/axi.exe" @("$bin/dynamic_import_probe.dll") 42
Run "$bin/axiomc.exe" @("$source/tool/tests/dynamic_native.ax",'-o',$dynamic)
foreach ($mode in @('--vm','')) {
    $arguments = @()
    if ($mode) { $arguments += $mode }
    Run "$bin/axiom.exe" ($arguments + @($dynamic,"$bin/dynamic_import_probe.dll")) 42
}
Run "$bin/axiom-aot.exe" @($dynamic,'--system-tools','--assembler',(Get-Command ml64.exe).Source,'--linker',(Get-Command link.exe).Source,'-o',"$work/dynamic.exe")
Copy-Item -LiteralPath "$bin/AxiomStd.dll" -Destination $work -Force
Run "$work/dynamic.exe" @("$bin/dynamic_import_probe.dll") 42
Run "$work/dynamic.exe" @("$work/missing.dll") 1
Run "$bin/axiom-aot.exe" @($dynamic,'--cpp-allow','-O','-o',"$work/dynamic.cpp")
Run 'cl.exe' @('/nologo','/std:c++20','/EHsc','/MD','/O2','/W4','/WX','/c',"$work/dynamic.cpp","/Fo$work/dynamic_cpp.obj")
Run 'ml64.exe' @('/nologo','/c',"/Fo$work/dynamic_asm.obj","$work/dynamic.asm")
Run 'cl.exe' @('/nologo','/MD',"$work/dynamic_cpp.obj","$work/dynamic_asm.obj","$bin/AxiomStd.lib","/Fe$work/dynamic_cpp.exe")
Run "$work/dynamic_cpp.exe" @("$bin/dynamic_import_probe.dll") 42
$binary = Join-Path $work 'main.axbin'
$cpp = Join-Path $work 'main.cpp'
[IO.File]::WriteAllText($inputFile,'import os;func main:int(){value a:int=42;asm{push a;constant 7;SLCL a;pop a;}os::sleep(0);return a;}')
Run "$bin/axiomc.exe" @($inputFile,'-o',$binary)
Run "$bin/axiom-aot.exe" @($binary,'--cpp-allow','-O','-o',$cpp)
Run 'cl.exe' @('/nologo','/std:c++20','/EHsc','/MD','/O2','/W4','/WX','/c',$cpp,"/Fo$work/main_cpp.obj")
Run 'ml64.exe' @('/nologo','/c',"/Fo$work/main_asm.obj","$work/main.asm")
Run 'cl.exe' @('/nologo','/MD',"$work/main_cpp.obj","$work/main_asm.obj","$bin/AxiomStd.lib","/Fe$work/main.exe")
Copy-Item -LiteralPath "$bin/AxiomStd.dll" -Destination $work -Force
Run "$work/main.exe" @() 42
foreach ($mode in @('--asm','--object')) {
    & "$bin/axiom-aot.exe" $binary --cpp-allow $mode 2>$null
    if ($LASTEXITCODE -eq 0) { throw 'Conflicting AOT stages accepted' }
}
[IO.File]::WriteAllText("$work/bundle.ax",'export;func answer:int(){return 42;}')
Run "$bin/axiomc.exe" @("$work/bundle.ax",'--library','-o',"$work/bundle.axbin")
Run "$bin/axiom-aot.exe" @("$work/bundle.axbin",'--library','--cpp-allow','-o',"$work/bundle.cpp")
Run 'cl.exe' @('/nologo','/std:c++20','/EHsc','/MD','/W4','/WX','/c',"$work/bundle.cpp","/Fo$work/bundle_cpp.obj")
Run 'ml64.exe' @('/nologo','/c',"/Fo$work/bundle_asm.obj","$work/bundle.asm")
Run 'cl.exe' @('/nologo','/MD','/LD',"$work/bundle_cpp.obj","$work/bundle_asm.obj","/Fe$work/bundle.dll")
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class AxiomMakeLibraryCheck {
    [DllImport("kernel32", CharSet=CharSet.Unicode)] public static extern IntPtr LoadLibraryW(string path);
    [DllImport("kernel32", CharSet=CharSet.Ansi)] public static extern IntPtr GetProcAddress(IntPtr module, string name);
    [DllImport("kernel32")] public static extern bool FreeLibrary(IntPtr module);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] public delegate long Answer();
}
'@
$library = [AxiomMakeLibraryCheck]::LoadLibraryW("$work/bundle.dll")
if ($library -eq [IntPtr]::Zero) { throw 'Generated C++ library load failed' }
try {
    $address = [AxiomMakeLibraryCheck]::GetProcAddress($library,'axiom_export_0')
    if ($address -eq [IntPtr]::Zero) { throw 'Generated C++ export missing' }
    $answer = [Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer($address,[AxiomMakeLibraryCheck+Answer])
    if ($answer.Invoke() -ne 42) { throw 'Generated C++ library returned the wrong value' }
} finally { [void][AxiomMakeLibraryCheck]::FreeLibrary($library) }
Run "$bin/axiomc.exe" @("$source/tool/tests/dynamic_scalar.ax",'-o',"$work/scalar.axbin")
Run "$bin/axiom.exe" @('--vm',"$work/scalar.axbin","$work/bundle.dll") 42
Run "$bin/axiom-aot.exe" @("$work/scalar.axbin",'--system-tools','--assembler',(Get-Command ml64.exe).Source,'--linker',(Get-Command link.exe).Source,'-o',"$work/scalar.exe")
Run "$work/scalar.exe" @("$work/bundle.dll") 42
$stdlibOutput = Join-Path $work 'stdlib output'
& (Join-Path $PSScriptRoot '../compile-stdlib.ps1') -Compiler "$bin/axiomc.exe" -LibraryDirectory $bin -OutputDirectory $stdlibOutput
$hash = (Get-FileHash -LiteralPath "$stdlibOutput/pathlib.axbin").Hash
foreach ($manifestText in @("pathlib`npathlib",'../pathlib','missing_module','# empty')) {
    [IO.File]::WriteAllText("$work/invalid.txt",$manifestText)
    $rejected = $false
    try {
        & (Join-Path $PSScriptRoot '../compile-stdlib.ps1') -Compiler "$bin/axiomc.exe" -LibraryDirectory $bin -OutputDirectory $stdlibOutput -Manifest "$work/invalid.txt"
    } catch { $rejected = $true }
    if (-not $rejected) { throw 'Invalid module manifest accepted' }
    if ((Get-FileHash -LiteralPath "$stdlibOutput/pathlib.axbin").Hash -ne $hash) { throw 'Failed compile changed the published library' }
}
$package = Join-Path $work 'package with spaces'
& (Join-Path $PSScriptRoot 'windows.ps1') -Action Install -Build $Build -Prefix $package
foreach ($file in @('include/Axiom_Core.h','include/axiom/runtime.h','bin/LICENSE','bin/include/AxiomStd.hpp','bin/std/pathlib.axbin','bin/std/pathlib.symbol')) {
    if (-not (Test-Path -LiteralPath (Join-Path $package $file) -PathType Leaf)) { throw "Installed file missing: $file" }
}
Run "$package/bin/axiomc.exe" @("$source/tool/tests/dump_program.ax",'-o',"$work/package-test.axbin")
Run "$package/bin/axiom.exe" @('--vm',"$work/package-test.axbin",'one','two') 42
Write-Host 'CMake-free C++ AOT, standard-library and installation regressions passed'
& (Join-Path $source 'tool/tests/compiler_std_path_test.ps1') -Compiler "$bin/axiomc.exe" -SourceDirectory $source
& (Join-Path $source 'tool/tests/cli_output_test.ps1') -Compiler "$bin/axiomc.exe" -Runtime "$bin/axiom.exe" `
    -Aot "$bin/axiom-aot.exe" -Dump "$bin/axbin-dump.exe" -Debugger "$bin/axiom-debug.exe" `
    -Assembler "$bin/axbin-as.exe" -NativeAssembler "$bin/tools/axiom-as.exe" -Linker "$bin/tools/axiom-ld.exe"
& (Join-Path $source 'tool/tests/lto_cli_test.ps1') -Compiler "$bin/axiomc.exe" -Runtime "$bin/axiom.exe" `
    -Aot "$bin/axiom-aot.exe" -Dump "$bin/axbin-dump.exe" -Debugger "$bin/axiom-debug.exe" `
    -Assembler (Get-Command ml64.exe).Source -Linker (Get-Command link.exe).Source -StdDirectory "$bin/std"
exit 0
