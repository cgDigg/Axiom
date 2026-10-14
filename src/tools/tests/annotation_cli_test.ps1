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
    foreach($mode in @('--vm','--jit-only')){& $Runtime $mode $binary;if($LASTEXITCODE -ne 42){throw "Runtime mode failed: $mode"}}
    [IO.File]::AppendAllText($source,"// changed`n")
    & $Debugger $binary --source $source 2>$null | Out-Null
    if($LASTEXITCODE -eq 0){throw 'Debugger accepted changed source'}
    Write-Host 'Annotation compiler/runtime/debugger CLI test passed'
} finally {Remove-Item -LiteralPath $directory -Recurse -Force}
