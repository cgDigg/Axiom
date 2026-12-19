#requires -Version 7.0
param([ValidateSet('Configure','Test','Install','Clean','Headers')][string]$Action,
      [string]$Build = 'build-nmake/windows/Release', [ValidateSet('Debug','Release')][string]$Mode = 'Release',
      [int]$Jobs = 2, [ValidateRange(0,1)][int]$Rewrite = 0,
      [string]$RuntimeObject = '', [string]$Prefix = 'dist', [ValidateRange(0,1)][int]$Pdb = 0,
      [ValidateRange(0,1)][int]$Lto = 0, [ValidateRange(0,1)][int]$NoTest = 0)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$source = Join-Path $root 'src'
$buildPath = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($Build)) { $Build } else { Join-Path $source $Build }))
$cacheRoot = Join-Path $source 'build-nmake/windows'
if (-not $buildPath.StartsWith($cacheRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'NMake cache must be a child of src/build-nmake/windows'
}
foreach ($path in @((Split-Path $cacheRoot -Parent), $cacheRoot, $buildPath)) {
    if ((Test-Path -LiteralPath $path) -and ((Get-Item -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Build cache must not be a junction or symbolic link'
    }
}
if ($Jobs -lt 1) { throw 'Jobs must be positive' }
$bin = Join-Path $buildPath 'bin'
$manifest = @{}
foreach ($line in Get-Content (Join-Path $PSScriptRoot 'targets.mk')) {
    if ($line -match '^([A-Za-z0-9_-]+)\s*=\s*(.*)$') { $manifest[$Matches[1]] = $Matches[2] }
}
function Words([string]$Key) { @($manifest[$Key] -split '\s+' | Where-Object { $_ }) }
function Run([string]$Exe, [string[]]$Arguments = @()) {
    & $Exe @Arguments
    if ($LASTEXITCODE -eq 77) { Write-Host "SKIP: $Exe"; return }
    if ($LASTEXITCODE -ne 0) { throw "Command failed ($LASTEXITCODE): $Exe $Arguments" }
}
if ($Action -eq 'Clean') {
    if (Test-Path -LiteralPath $buildPath) { Remove-Item -LiteralPath $buildPath -Recurse -Force }
    exit 0
}
if ($Action -eq 'Headers') {
    [void][IO.Directory]::CreateDirectory((Join-Path $bin 'include'))
    foreach ($header in @('AxiomStd.hpp','object.hpp')) {
        Copy-Item -LiteralPath (Join-Path $source "Clib/include/$header") -Destination (Join-Path $bin "include/$header") -Force
    }
    exit 0
}
if ($Action -eq 'Install') {
    $destination = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($Prefix)) { $Prefix } else { Join-Path $source $Prefix }))
    $destination = $destination.TrimEnd('\','/')
    if ($destination -eq $source -or $destination -eq $root -or $destination -eq $buildPath -or
        $destination -eq [IO.Path]::GetPathRoot($destination).TrimEnd('\','/')) { throw 'Unsafe install prefix' }
    foreach ($dir in @('bin','bin/tools','lib','include','include/axiom','bin/include','bin/std')) {
        [void][IO.Directory]::CreateDirectory((Join-Path $destination $dir))
    }
    foreach ($name in @(Words 'TOOLS') + @('AxiomCore','AxiomStd','sample')) {
        $extension = if ($name -in @('AxiomCore','AxiomStd','sample')) { '.dll' } else { '.exe' }
        Copy-Item -LiteralPath (Join-Path $bin ($name + $extension)) -Destination (Join-Path $destination 'bin') -Force
        if ($Pdb -eq 1) {
            Copy-Item -LiteralPath (Join-Path $bin "$name.pdb") -Destination (Join-Path $destination 'bin') -Force
        }
    }
    foreach ($name in Words 'FAKE_TOOLS') {
        Copy-Item -LiteralPath (Join-Path $bin "tools/$name.exe") -Destination (Join-Path $destination 'bin/tools') -Force
        if ($Pdb -eq 1) {
            Copy-Item -LiteralPath (Join-Path $bin "tools/$name.pdb") -Destination (Join-Path $destination 'bin/tools') -Force
        }
    }
    Copy-Item -Path "$bin/*.lib" -Destination (Join-Path $destination 'lib') -Force
    Copy-Item -LiteralPath "$bin/AxiomStd.lib" -Destination (Join-Path $destination 'bin') -Force
    Copy-Item -Path "$source/include/*" -Destination (Join-Path $destination 'include') -Recurse -Force
    Copy-Item -Path "$source/header/*" -Destination (Join-Path $destination 'include/axiom') -Recurse -Force
    Copy-Item -Path "$source/Clib/include/*" -Destination (Join-Path $destination 'include') -Recurse -Force
    Copy-Item -Path "$source/Clib/include/*" -Destination (Join-Path $destination 'bin/include') -Recurse -Force
    Copy-Item -LiteralPath "$root/LICENSE" -Destination (Join-Path $destination 'bin/LICENSE') -Force
    Copy-Item -Path "$source/std/*.ax" -Destination (Join-Path $destination 'bin/std') -Force
    Get-ChildItem -LiteralPath "$source/std" -Filter '*.axi' -File | Copy-Item -Destination (Join-Path $destination 'bin/std') -Force
    foreach ($suffix in @('axbin','symbol','axdb')) {
        Get-ChildItem "$bin/std" -Filter "*.$suffix" | Copy-Item -Destination (Join-Path $destination 'bin/std') -Force
    }
    foreach ($legacy in @('AxiomNative.dll','AxiomNative.lib','AxiomSystem.dll','AxiomSystem.lib','include/AxiomSystem.hpp')) {
        $path = Join-Path $destination "bin/$legacy"
        if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path -Force }
    }
    Write-Host "Installed SDK to $destination"
    exit 0
}
if ($Action -eq 'Test') {
    $env:PATH = "$bin;$env:PATH"
    $previous = Get-Location
    $testDirectory = Join-Path $buildPath 'test-work'
    [void][IO.Directory]::CreateDirectory($testDirectory)
    try {
        Set-Location $testDirectory
        foreach ($name in @(Words 'TESTS') + @(Words 'CORE_TESTS')) {
            $arguments = if ($name -eq 'runtime_kernel_bench') { @('--check') } else { @() }
            Run "$bin/$name.exe" $arguments
        }
        Run "$bin/dynamic_import_tests.exe" @("$bin/dynamic_import_probe.dll")
        Run "$bin/run_list_c_test.exe"
        Run "$bin/native_system_tests.exe"
        $assembler = (Get-Command ml64.exe -ErrorAction Stop).Source
        $linker = (Get-Command link.exe -ErrorAction Stop).Source
        Run "$bin/aot_native_tests.exe" @($assembler,$linker,'--executables')
        foreach ($name in Words 'AOT_TESTS') { Run "$bin/$name.exe" @($assembler,$linker) }
        foreach ($name in @(Words 'TOOLS') + @(Words 'FAKE_TOOLS')) {
            $exe = if ($name -in (Words 'FAKE_TOOLS')) { "$bin/tools/$name.exe" } else { "$bin/$name.exe" }
            Run "$bin/windows_icon_tests.exe" @($exe,"$source/resource/SICON.ico")
        }
        & "$bin/windows_icon_tests.exe" "$bin/sample.dll" "$source/resource/SICON.ico"
        if ($LASTEXITCODE -eq 0) { throw 'Icon validator accepted a missing icon' }
        Run 'pwsh' @('-NoProfile','-File',"$source/tool/tests/assembler_library_test.ps1",'-Compiler',"$bin/axiomc.exe",'-Assembler',"$bin/axbin-as.exe",'-Runtime',"$bin/axiom.exe")
        Run 'pwsh' @('-NoProfile','-File',"$source/tool/tests/assembler_cli_test.ps1",'-Compiler',"$bin/axiomc.exe",'-Assembler',"$bin/axbin-as.exe",'-Runtime',"$bin/axiom.exe",'-Aot',"$bin/axiom-aot.exe",'-NativeAssembler',$assembler,'-NativeLinker',$linker)
        Run 'pwsh' @('-NoProfile','-File',"$source/tool/tests/aot_stages_test.ps1",'-Compiler',"$bin/axiomc.exe",'-Aot',"$bin/axiom-aot.exe",'-Assembler',"$bin/tools/axiom-as.exe",'-Linker',"$bin/tools/axiom-ld.exe",'-NativeAssembler',$assembler)
        Run 'pwsh' @('-NoProfile','-File',"$source/tool/tests/annotation_cli_test.ps1",'-Compiler',"$bin/axiomc.exe",'-Runtime',"$bin/axiom.exe",'-Debugger',"$bin/axiom-debug.exe")
        Run 'pwsh' @('-NoProfile','-File',"$source/tool/tests/nosymbol_debug_test.ps1",
            '-Compiler',"$bin/axiomc.exe",'-Runtime',"$bin/axiom.exe",
            '-Dump',"$bin/axbin-dump.exe",'-Debugger',"$bin/axiom-debug.exe",
            '-Aot',"$bin/axiom-aot.exe")
        Run 'pwsh' @('-NoProfile','-File',"$source/tool/tests/type_alias_import_test.ps1",
            '-Compiler',"$bin/axiomc.exe",'-Runtime',"$bin/axiom.exe")
        Run 'pwsh' @('-NoProfile','-File',"$source/tool/tests/portable_stdlib_test.ps1",
            '-Compiler',"$bin/axiomc.exe",'-Runtime',"$bin/axiom.exe",
            '-StdDirectory',"$bin/std",'-SourceStd',"$source/std",'-Work',"$testDirectory/portable-stdlib")
        Run 'pwsh' @('-NoProfile','-File',"$PSScriptRoot/test.ps1",'-Build',$buildPath)
    } finally { Set-Location $previous }
    Write-Host 'NMake native, AOT, CLI, icon and package regression suite passed'
    exit 0
}
if ($Action -ne 'Configure') { throw 'Action is required' }
if ($source -match '\s' -or $buildPath -match '\s') { throw 'NMake source/cache paths must not contain whitespace' }
if ($Rewrite -eq 1 -and -not (Test-Path -LiteralPath $RuntimeObject -PathType Leaf)) { throw 'Release runtime object is missing' }
. (Join-Path $PSScriptRoot '../build-cache.ps1')
Initialize-AxiomBuildCache $source $buildPath
foreach ($dir in @($bin,"$bin/tools","$bin/include","$buildPath/obj/core","$buildPath/obj/jit","$buildPath/obj/stdlib","$buildPath/obj/tests","$buildPath/runtime")) {
    [void][IO.Directory]::CreateDirectory($dir)
}
$source = $source.Replace('\','/')
$buildPath = $buildPath.Replace('\','/')
$bin = $bin.Replace('\','/')
$std = "$bin/AxiomStd.dll"
$flags = '/nologo /std:c++20 /EHsc /utf-8 /W4 /WX /permissive- /bigobj /FS /DASMJIT_STATIC /DAXIOM_AOT_ASSEMBLY_MASM=1'
$flags += if ($Mode -eq 'Release') { ' /O2 /MD /DNDEBUG' } else { ' /Od /Zi /MDd' }
if ($Lto -eq 1) { $flags += ' /GL' }
if ($Pdb -eq 1 -and $Mode -eq 'Release') { $flags += ' /Z7' }
function LinkPdb([string]$Image) {
    $ltoFlags = if ($Lto -eq 1) { ' /LTCG /INCREMENTAL:NO' } else { '' }
    if ($Pdb -eq 0) { return $ltoFlags }
    $symbols = [IO.Path]::ChangeExtension($Image, '.pdb')
    $optimization = if ($Mode -eq 'Release') { ' /OPT:REF /OPT:ICF /INCREMENTAL:NO' } else { '' }
    return ($ltoFlags + ' /DEBUG:FULL /PDB:"' + $symbols + '"' + $optimization)
}
$flags += " /I`"$source/include`" /I`"$source/libs`" /I`"$source/Clib/include`" /I`"$buildPath`""
$flags += " /Fd`"$buildPath/compile.pdb`""
$flags += ' /DAXIOM_TEST_SOURCE_DIR=\"' + $source + '\"'
$flags += ' /DAXIOM_OS_COMMAND_PROBE=\"' + "$bin/process_probe.exe" + '\"'
$flags += ' /DAXIOM_TEST_ASSEMBLER=\"' + "$bin/tools/axiom-as.exe" + '\"'
$flags += ' /DAXIOM_TEST_LINKER=\"' + "$bin/tools/axiom-ld.exe" + '\"'
if ($Rewrite -eq 1) { $flags += ' /DAXIOM_RUNTIME_REWRITE=1' }
$nativeFlags = ' /DAXIOM_NATIVE_STDLIB_PATH=\"' + $std + '\" /DAXIOM_NATIVE_STDLIB_LINK=\"' + "$bin/AxiomStd.lib" + '\"'
$core = @(Words 'CORE_SOURCES')
$entity = @(Words 'STDLIB_SOURCES')
$entityC = @(Words 'STDLIB_C_SOURCES')
$cFlags = $flags.Replace('/std:c++20', '/std:c11').Replace('/EHsc ', '').Replace('/permissive- ', '').Replace('/bigobj ', '')
$jit = @(Get-ChildItem "$source/libs/asmjit" -Recurse -Filter '*.cpp' | Where-Object { $_.Name -notmatch '(_test|_bench)\.cpp$' } | Sort-Object FullName | ForEach-Object { $_.FullName.Replace('\','/') })
if (@($jit | Group-Object { [IO.Path]::GetFileNameWithoutExtension($_) } | Where-Object Count -gt 1).Count) { throw 'AsmJit object basenames collide' }
$utf8 = [Text.UTF8Encoding]::new($false)
function Save([string]$Name, [string]$Text) {
    $path = "$buildPath/$Name"
    if (-not (Test-Path -LiteralPath $path) -or [IO.File]::ReadAllText($path) -cne $Text) { [IO.File]::WriteAllText($path,$Text,$utf8) }
}
Save 'flags.txt' "$flags $nativeFlags $RuntimeObject pdb=$Pdb lto=$Lto"
Save 'core.rsp' (($core | ForEach-Object { '"' + "$source/$_" + '"' }) -join "`n")
Save 'jit.rsp' (($jit | ForEach-Object { '"' + $_ + '"' }) -join "`n")
Save 'stdlib.rsp' (($entity | ForEach-Object { '"' + "$source/$_" + '"' }) -join "`n")
Save 'stdlib-c.rsp' (($entityC | ForEach-Object { '"' + "$source/$_" + '"' }) -join "`n")
$coreObjects = @($core | ForEach-Object { "$buildPath/obj/core/$([IO.Path]::GetFileNameWithoutExtension($_)).obj" })
if ($Rewrite -eq 1) { $coreObjects += [IO.Path]::GetFullPath($RuntimeObject).Replace('\','/') }
Save 'core-objects.rsp' (($coreObjects | ForEach-Object { '"' + $_ + '"' }) -join "`n")
Save 'jit-objects.rsp' (($jit | ForEach-Object { '"' + "$buildPath/obj/jit/$([IO.Path]::GetFileNameWithoutExtension($_)).obj" + '"' }) -join "`n")
Save 'stdlib-objects.rsp' ((($entity + $entityC) | ForEach-Object { '"' + "$buildPath/obj/stdlib/$([IO.Path]::GetFileNameWithoutExtension($_)).obj" + '"' }) -join "`n")
$headers = @(Get-ChildItem "$source/include","$source/Clib/include" -Recurse -File | ForEach-Object { '"' + $_.FullName.Replace('\','/') + '"' }) -join ' '
$headers += ' ' + ((Get-ChildItem "$source/src/cpp" -Filter '*.hpp' -Recurse -File | ForEach-Object { '"' + $_.FullName.Replace('\','/') + '"' }) -join ' ')
$headers += " `"$buildPath/flags.txt`""
$coreLib = "$bin/axiom_bytecode.lib"
$runtimeDependency = if ($Rewrite -eq 1) { ' "' + [IO.Path]::GetFullPath($RuntimeObject).Replace('\','/') + '"' } else { '' }
$jitLib = "$bin/axiom_asmjit.lib"
$coreDll = "$bin/AxiomCore.dll"
$all = @(Words 'TOOLS') + @(Words 'FAKE_TOOLS') + @(Words 'TESTS') + @(Words 'CORE_TESTS') + @(Words 'STD_TESTS') + @((Words 'EXTRA_TARGETS') | Where-Object { $_ -ne 'system_dialog_probe' }) + @('windows_icon_tests')
if ($NoTest -eq 1) { $all = @(Words 'TOOLS') + @(Words 'FAKE_TOOLS') }
$executables = @{}
foreach ($name in $all) { $executables[$name] = if ($name -in (Words 'FAKE_TOOLS')) { "$bin/tools/$name.exe" } else { "$bin/$name.exe" } }
$rules = [Collections.Generic.List[string]]::new()
$rules.Add('all: stdlib')
$testDependency = if ($NoTest -eq 1) { '' } else { " `"$bin/run_list_c_test.exe`"" }
$rules.Add('native: ' + (($executables.Values | Sort-Object | ForEach-Object { '"' + $_ + '"' }) -join ' ') + " $testDependency `"$bin/sample.dll`" `"$bin/include/AxiomStd.hpp`"")
$rules.Add("stdlib: native`n`tpwsh -NoProfile -File `"$root/tools/compile-stdlib.ps1`" -Compiler `"$bin/axiomc.exe`" -LibraryDirectory `"$bin`" -OutputDirectory `"$bin/std`"")
$rules.Add("test: stdlib`n`tpwsh -NoProfile -File `"$PSScriptRoot/windows.ps1`" -Action Test -Build `"$buildPath`" -Mode $Mode")
$rules.Add("install: `$(INSTALL_CHECK)`n`tpwsh -NoProfile -File `"$PSScriptRoot/windows.ps1`" -Action Install -Build `"$buildPath`" -Pdb $Pdb -Prefix `"`$(PREFIX)`"")
$rules.Add("clean:`n`tpwsh -NoProfile -File `"$PSScriptRoot/windows.ps1`" -Action Clean -Build `"$buildPath`"")
$rules.Add("`"$std`": " + ((($entity + $entityC) | ForEach-Object { '"' + "$source/$_" + '"' }) -join ' ') + " $headers`n`tcl $flags /MP$Jobs /DAXIOM_STDLIB_BUILD /c /Fo`"$buildPath/obj/stdlib/`" @`"$buildPath/stdlib.rsp`"`n`tcl $cFlags /MP$Jobs /DAXIOM_STDLIB_BUILD /c /Fo`"$buildPath/obj/stdlib/`" @`"$buildPath/stdlib-c.rsp`"`n`tlink /nologo /DLL$(LinkPdb $std) /OUT:`"$std`" /IMPLIB:`"$bin/AxiomStd.lib`" @`"$buildPath/stdlib-objects.rsp`" user32.lib shell32.lib kernel32.lib`n`tpwsh -NoProfile -File `"$PSScriptRoot/windows.ps1`" -Action Headers -Build `"$buildPath`"")
$rules.Add("`"$jitLib`": `"$buildPath/flags.txt`" " + (($jit | ForEach-Object { '"' + $_ + '"' }) -join ' ') + "`n`tcl $($flags.Replace('/W4 /WX','/W0')) /MP$Jobs /c /Fo`"$buildPath/obj/jit/`" @`"$buildPath/jit.rsp`"`n`tlib /nologo /OUT:`"$jitLib`" @`"$buildPath/jit-objects.rsp`"")
$rules.Add("`"$coreLib`": `"$std`"$runtimeDependency " + (($core | ForEach-Object { '"' + "$source/$_" + '"' }) -join ' ') + " $headers`n`tcl $flags $nativeFlags /MP$Jobs /c /Fo`"$buildPath/obj/core/`" @`"$buildPath/core.rsp`"`n`tlib /nologo /OUT:`"$coreLib`" @`"$buildPath/core-objects.rsp`"")
$rules.Add("`"$bin/include/AxiomStd.hpp`": `"$source/Clib/include/AxiomStd.hpp`"`n`tpwsh -NoProfile -File `"$PSScriptRoot/windows.ps1`" -Action Headers -Build `"$buildPath`"")
$rules.Add("`"$coreDll`": `"$coreLib`" `"$jitLib`" `"$source/src/cpp/runtime/runtime.cpp`"`n`tcl $flags /DAXIOM_CORE_BUILD /c `"$source/src/cpp/runtime/runtime.cpp`" /Fo`"$buildPath/obj/core/runtime.obj`"`n`tlink /nologo /DLL$(LinkPdb $coreDll) /OUT:`"$coreDll`" /IMPLIB:`"$bin/AxiomCore.lib`" `"$buildPath/obj/core/runtime.obj`" `"$coreLib`" `"$jitLib`" `"$bin/AxiomStd.lib`" kernel32.lib user32.lib shell32.lib")
$rules.Add("`"$bin/sample.dll`": `"$source/Clib/sample.cpp`" $headers`n`tcl $flags /LD `"$source/Clib/sample.cpp`" /Fo`"$buildPath/obj/core/sample.obj`" /Fe`"$bin/sample.dll`" /link$(LinkPdb "$bin/sample.dll") /IMPLIB:`"$bin/sample.lib`"")
if ($NoTest -eq 0) { $rules.Add("native: `"$bin/dynamic_import_probe.dll`"") }
$rules.Add("`"$bin/dynamic_import_probe.dll`": `"$source/src/cpp/tests/dynamic_import_probe.cpp`"`n`tcl $flags /LD `"$source/src/cpp/tests/dynamic_import_probe.cpp`" /Fo`"$buildPath/obj/tests/dynamic_import_probe.obj`" /Fe`"$bin/dynamic_import_probe.dll`" /link /IMPLIB:`"$buildPath/obj/tests/dynamic_import_probe.lib`"")
$rules.Add("`"$buildPath/icon.res`": `"$source/resource/axiom.rc`" `"$source/resource/SICON.ico`"`n`trc /nologo /I `"$source/resource`" /fo `"$buildPath/icon.res`" `"$source/resource/axiom.rc`"")
foreach ($name in $all) {
    $relative = if ($manifest.ContainsKey($name + '_SOURCE')) { $manifest[$name + '_SOURCE'] } else { "src/cpp/tests/$name.cpp" }
    $file = "$source/$relative"
    $icon = if ($name -in @(Words 'TOOLS') + @(Words 'FAKE_TOOLS')) { " `"$buildPath/icon.res`"" } else { '' }
    $testFlags = if ($name -in @(Words 'TOOLS') + @(Words 'FAKE_TOOLS')) { $flags } else { $flags.Replace(' /DNDEBUG','') }
    $rules.Add("`"$($executables[$name])`": `"$file`" `"$coreDll`"$icon $headers`n`tcl $testFlags `"$file`" /Fo`"$buildPath/obj/tests/$name.obj`" /Fe`"$($executables[$name])`" /link$(LinkPdb $executables[$name]) `"$coreLib`" `"$jitLib`" `"$bin/AxiomCore.lib`" `"$bin/AxiomStd.lib`"$icon kernel32.lib user32.lib shell32.lib")
}
$rules.Add("`"$buildPath/dump_program.h`": `"$bin/axiomc.exe`" `"$bin/axbin-dump.exe`" `"$source/tool/tests/dump_program.ax`"`n`t`"$bin/axiomc.exe`" `"$source/tool/tests/dump_program.ax`" -o `"$buildPath/dump_program.axbin`"`n`t`"$bin/axbin-dump.exe`" --list `"$buildPath/dump_program.axbin`" -o `"$buildPath/dump_program.h`"")
$rules.Add("`"$bin/run_list_c_test.exe`": `"$buildPath/dump_program.h`" `"$source/src/cpp/tests/run_list_c_test.c`" `"$coreDll`"`n`tcl /nologo /TC /W4 /WX /utf-8 /I`"$source/include`" /I`"$buildPath`" `"$source/src/cpp/tests/run_list_c_test.c`" /Fo`"$buildPath/obj/tests/run_list_c_test.obj`" /Fe`"$bin/run_list_c_test.exe`" /link `"$bin/AxiomCore.lib`"")
$rules.Add("runtime-object: `"$bin/axiomc.exe`" `"$bin/axiom-aot.exe`"`n`t`"$bin/axiomc.exe`" `"$source/src/axiom/crc32.ax`" `"$source/src/axiom/numeric.ax`" `"$source/src/axiom/text.ax`" `"$source/src/axiom/classify.ax`" --library -o `"$buildPath/runtime/primitives.axbin`"`n`t`"$bin/axiom-aot.exe`" `"$buildPath/runtime/primitives.axbin`" --library --object --system-tools --assembler ml64 -o `"$buildPath/runtime/primitives.obj`"")
Save 'rules.mak' ($rules -join "`r`n`r`n")
