#requires -Version 7.0
param([string]$Compiler, [string]$Aot, [string]$Assembler, [string]$Linker,
      [string]$NativeAssembler)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$directory = Join-Path ([IO.Path]::GetTempPath()) ('axiom-aot-stages-' + [guid]::NewGuid())
[void][IO.Directory]::CreateDirectory($directory)
try {
    $source = Join-Path $directory 'main.ax'
    $binary = Join-Path $directory 'main.axbin'
    [IO.File]::WriteAllText($source, 'func main:int(){return 42;}')
    & $Compiler $source -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'Fixture compilation failed' }
    $before = (Get-FileHash $binary).Hash
    $missing = Join-Path $directory 'missing-tool'
    $assemblyLog = @(& $Aot --cmd --asm $binary --assembler $missing --linker $missing)
    if ($LASTEXITCODE -ne 0 -or ($assemblyLog -match '^AOT command:')) {
        throw 'Assembly-only must not invoke external tools'
    }
    $assembly = @(Get-ChildItem $directory -File | Where-Object Extension -In @('.asm','.s'))[0]
    if (-not (Get-Content -Raw $assembly.FullName).Contains('axiom_fn_')) { throw 'Missing native assembly' }
    $extension = if ($IsWindows) { '.obj' } else { '.o' }
    $defaultObject = Join-Path $directory ('main' + $extension)
    if (Test-Path $defaultObject) { throw '--asm produced an object' }
    $numeric = Join-Path $directory 'numeric.ax'
    [IO.File]::WriteAllText($numeric, 'func add:int(a:int,b:int){return a+b;} func main:int(){return add(20,22);}')
    $numericBinary = Join-Path $directory 'numeric.axbin'
    & $Compiler $numeric -o $numericBinary
    if ($LASTEXITCODE -ne 0) { throw 'Numeric fixture failed' }
    $safe = Join-Path $directory ('safe' + $assembly.Extension)
    $fast = Join-Path $directory ('fast' + $assembly.Extension)
    & $Aot $numericBinary --asm -o $safe
    if ($LASTEXITCODE -ne 0 -or (Get-Content -Raw $safe) -notmatch '\bjo axiom_native_trap') { throw 'Default guards missing' }
    & $Aot -O $numericBinary --asm -o $fast
    if ($LASTEXITCODE -ne 0 -or (Get-Content -Raw $fast) -match '\bjo axiom_native_trap' -or
        -not (Get-Content -Raw $fast).Contains('unchecked integer arithmetic')) { throw '-O did not remove arithmetic guards' }
    $objectLog = @(& $Aot --cmd --object $binary --assembler $Assembler --linker $missing --placeholder-tools)
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $defaultObject)) { throw 'Default object output failed' }
    $commands = @($objectLog -match '^AOT command:')
    $quotedObject = if ($IsWindows) { '"' + $defaultObject + '"' } else { "'" + $defaultObject + "'" }
    if ($commands.Count -ne 1 -or -not $commands[0].Contains($quotedObject)) {
        throw 'Object-only must display one assembler command with a quoted output path'
    }
    $customAssembly = Join-Path $directory ('custom' + $assembly.Extension)
    & $Aot $binary --asm -o $customAssembly --assembler $missing --linker $missing
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $customAssembly)) { throw 'Custom assembly output failed' }
    foreach ($flag in @('--object', '-obj')) {
        $output = Join-Path $directory ($flag.TrimStart('-') + $extension)
        & $Aot $binary $flag -o $output --assembler $Assembler --linker $missing --placeholder-tools
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $output)) { throw "$flag failed without a linker" }
        if (Test-Path ([IO.Path]::ChangeExtension($output,$assembly.Extension))) { throw 'Temporary assembly leaked' }
    }
    $optimizedObject = Join-Path $directory ('optimized' + $extension)
    & $Aot -O $numericBinary --object -o $optimizedObject --assembler $Assembler --placeholder-tools --linker $missing
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $optimizedObject)) { throw 'Optimized object pipeline failed' }
    $kept = Join-Path $directory ('kept' + $assembly.Extension)
    & $Aot $binary --object $defaultObject --assembly $kept --assembler $Assembler --linker $missing --placeholder-tools
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $kept)) { throw 'Explicit intermediate assembly was not retained' }
    $linked = Join-Path $directory 'linked-output'
    $fullObject = Join-Path $directory ('full' + $extension)
    $quietLog = @(& $Aot $binary -o $linked --object-output $fullObject --assembler $Assembler --linker $Linker --placeholder-tools)
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $linked)) { throw 'Default full pipeline regressed' }
    if ($quietLog -match '^AOT command:') { throw 'Command display must be opt-in' }
    $linkedWithSpaces = Join-Path $directory 'linked output'
    $linkedLog = @(& $Aot $binary --cmd -o $linkedWithSpaces --object-output $fullObject --assembler $Assembler --linker $Linker --placeholder-tools)
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $linkedWithSpaces)) { throw 'Tracing changed the linked output' }
    $commands = @($linkedLog -match '^AOT command:')
    $quotedLinked = if ($IsWindows) { '"' + $linkedWithSpaces + '"' } else { "'" + $linkedWithSpaces + "'" }
    if ($commands.Count -ne 2 -or -not $commands[0].Contains($Assembler) -or
        -not $commands[1].Contains($Linker) -or -not $commands[1].Contains($quotedLinked)) {
        throw 'Expected assembler and linker commands in execution order'
    }
    $asmDir = Join-Path $directory 'assembly files'
    $objDir = Join-Path $directory 'object files'
    $exeDir = Join-Path $directory 'linked files'
    $asmName = 'relocated' + $assembly.Extension
    $objName = 'relocated' + $extension
    $exeName = 'relocated executable'
    & $Aot $binary --asm-outdir $asmDir --obj-outdir $objDir --exe-outdir $exeDir `
        --assembly (Join-Path $directory $asmName) --object-output $objName -o $exeName `
        --assembler $Assembler --linker $Linker --placeholder-tools
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $asmDir $asmName)) -or
        -not (Test-Path (Join-Path $objDir $objName)) -or
        -not (Test-Path (Join-Path $exeDir $exeName)) -or (Test-Path (Join-Path $directory $asmName))) {
        throw 'Full pipeline failed to relocate outputs while preserving filenames'
    }
    & $Aot $binary --asm --asm-outdir $asmDir --assembler $missing --linker $missing
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $asmDir $assembly.Name))) {
        throw 'Assembly stage did not use the requested directory'
    }
    $keptDir = Join-Path $directory 'retained assembly'
    & $Aot $binary -obj --obj-outdir $objDir --asm-outdir $keptDir `
        --assembler $Assembler --linker $missing --placeholder-tools
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $objDir ('main' + $extension))) -or
        -not (Test-Path (Join-Path $keptDir $assembly.Name))) {
        throw 'Object stage did not relocate the object and retain the assembly'
    }
    & $Aot $binary --asm --obj-outdir $objDir
    if ($LASTEXITCODE -eq 0) { throw 'Assembly-only accepted an object output directory' }
    & $Aot $binary --object --exe-outdir $exeDir
    if ($LASTEXITCODE -eq 0) { throw 'Object-only accepted a linked output directory' }
    & $Aot $binary --asm-outdir --asm
    if ($LASTEXITCODE -eq 0) { throw 'A stage option was consumed as a directory' }
    & $Aot $binary --asm --object
    if ($LASTEXITCODE -eq 0) { throw 'Conflicting stages were accepted' }
    & $Aot $binary --asm -o $binary
    if ($LASTEXITCODE -eq 0 -or (Get-FileHash $binary).Hash -ne $before) { throw 'Input overwrite protection failed' }
    $failed = Join-Path $directory ('failed' + $extension)
    & $Aot $binary -obj -o $failed --assembler $missing --linker $Linker
    if ($LASTEXITCODE -eq 0 -or (Test-Path $failed)) { throw 'Assembler failure was not propagated' }
    if ($NativeAssembler -and (Test-Path -LiteralPath $NativeAssembler)) {
        $native = Join-Path $directory ('native' + $extension)
        & $Aot $binary -obj -o $native --assembler $NativeAssembler --linker $missing --system-tools
        if ($LASTEXITCODE -ne 0 -or (Get-Item $native).Length -eq 0) { throw 'Native object-only failed' }
    }
    $library = Join-Path $directory 'library.ax'
    [IO.File]::WriteAllText($library, 'export; func answer:public int(){return 42;}')
    $libraryBinary = Join-Path $directory 'library.axbin'
    & $Compiler $library --library -o $libraryBinary
    if ($LASTEXITCODE -ne 0) { throw 'Library fixture failed' }
    & $Aot $libraryBinary --asm --library --assembler $missing --linker $missing
    if ($LASTEXITCODE -ne 0) { throw 'Library assembly-only failed' }
    & $Aot $libraryBinary --object --library --assembler $Assembler --linker $missing --placeholder-tools
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path ([IO.Path]::ChangeExtension($libraryBinary,$extension)))) {
        throw 'Library object-only failed'
    }
    Write-Host 'AOT output-stage tests passed'
} finally {
    Remove-Item -LiteralPath $directory -Recurse -Force
}
