#requires -Version 7.0
param([string]$Compiler,[string]$Runtime,[string]$Dump,[string]$Aot,[string]$Debugger,
      [string]$Assembler,[string]$Linker,[string]$StdDirectory)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$directory = Join-Path ([IO.Path]::GetTempPath()) "axiom-lto-cli-$([guid]::NewGuid())"
[void][IO.Directory]::CreateDirectory($directory)
function Run([string]$Tool,[string[]]$Options,[int]$Expected = 0) {
    $text = @(& $Tool @Options)
    if ($LASTEXITCODE -ne $Expected) { throw "Unexpected exit $LASTEXITCODE for $Tool $Options" }
    return ($text -join "`n")
}
try {
    $provider = Join-Path $directory 'provider.ax'
    $library = Join-Path $directory 'provider.axbin'
    [IO.File]::WriteAllText($provider,@'
export;
@debug func used:public int(x:int){return x+2;}
func unused_public:public int(){return 12345;}
func hidden:private int(){return 67890;}
'@)
    [void](Run $Compiler @('--silent',$provider,'--library','-o',$library))
    $source = Join-Path $directory 'main.ax'
    $binary = Join-Path $directory 'main.axbin'
    [IO.File]::WriteAllText($source,'import provider;@debug func main:int(){return lib_provider$used(40);}')
    [void](Run $Compiler @('--silent','--lto',$source,'/asm','-o',$binary))
    if (-not (Test-Path (Join-Path $directory 'main.axasm'))) { throw 'LTO lost /asm output' }
    $listing = Run $Dump @($binary)
    if ($listing.Contains('unused_public') -or $listing.Contains('hidden') -or $listing.Contains('dependency provider.axbin')) {
        throw 'LTO retained unused ordinary interfaces or binary dependency'
    }
    Remove-Item -LiteralPath $library
    foreach ($mode in @('--vm','')) {
        $options = @($binary)
        if ($mode) { $options = @($mode) + $options }
        [void](Run $Runtime $options 42)
    }
    $mapping = Run $Debugger @($binary,'--source',$source)
    if (-not $mapping.Contains('CALL') -and -not $mapping.Contains('call')) { throw 'LTO lost main debug mappings' }
    [void](Run $Compiler @('--silent',$provider,'--library','-o',$library))
    $anonymous = Join-Path $directory 'anonymous.axbin'
    [void](Run $Compiler @('--silent','--lto','--nosymbol',$source,'-o',$anonymous))
    [void](Run $Runtime @('--vm',$anonymous) 42)
    $anonymousListing = Run $Dump @($anonymous)
    if (-not $anonymousListing.Contains('??') -or $anonymousListing.Contains('unused_public')) { throw 'LTO/nosymbol combination failed' }
    $public = Join-Path $directory 'public.axbin'
    [void](Run $Compiler @('--silent','--lto','--library',$provider,'-o',$public))
    $publicListing = Run $Dump @($public)
    if (-not $publicListing.Contains('unused_public') -or $publicListing.Contains('hidden')) { throw 'Library LTO removed public or retained dead private function' }
    if ((Get-Content (Join-Path $directory 'public.symbol') -Raw) -ne
        (Get-Content (Join-Path $directory 'provider.symbol') -Raw)) { throw 'LTO changed public symbol table' }
    # Native execution uses the statically merged AXBIN, with its provider removed.
    if ($Assembler -and $Linker) {
        $exe = Join-Path $directory $(if ($IsWindows) {'native.exe'} else {'native'})
        Remove-Item -LiteralPath $library
        [void](Run $Aot @('--silent',$binary,'--system-tools','--assembler',$Assembler,'--linker',$Linker,'-o',$exe))
        [void](Run $exe @() 42)
    }
    $helper = Join-Path $directory 'helper.ax'
    [IO.File]::WriteAllText($helper,'func combine:int(x:int){return x+2;}func unneeded:int(){return 0;}')
    [IO.File]::WriteAllText($source,"from file import helper;`nfunc main:int(){return combine(40);}")
    $combined = Join-Path $directory 'combined.axbin'
    [void](Run $Compiler @('--silent','--lto',$source,$helper,'-o',$combined))
    [void](Run $Runtime @('--vm',$combined) 42)
    if ((Run $Dump @($combined)).Contains('unneeded')) { throw 'Multi-source LTO retained an unused function' }
    # Strict JIT supports scalar functions, not calls with arguments.
    [IO.File]::WriteAllText($source,'func main:int(){value n:int=0;while n<42;{n++;}return n;}func dead:int(){return 7;}')
    $scalar = Join-Path $directory 'scalar.axbin'
    [void](Run $Compiler @('--silent','--lto',$source,'-o',$scalar))
    [void](Run $Runtime @('--just-jit',$scalar) 42)
    [IO.File]::WriteAllText($source,'import AxiomStd;func main:int(){if AxiomStd::path_exists(".");{return 42;}return 1;}')
    $nativeBinary = Join-Path $directory 'native-library.axbin'
    [void](Run $Compiler @('--silent','--lto',$source,'-I',$StdDirectory,'-o',$nativeBinary))
    if ((Run $Dump @($nativeBinary)) -match 'dependency [A-Za-z]:') { throw 'LTO embedded a machine-specific native DLL path' }
    [void](Run $Runtime @('--vm',$nativeBinary) 42)
    $external = (@(1..40 | ForEach-Object { 'run 1' }) | & $Debugger --run $nativeBinary) -join "`n"
    if (-not $external.Contains('external call path_exists via') -or -not $external.Contains('external return: bool true')) { throw "Debugger did not show the external call: $external" }
    if ($Assembler -and $Linker) {
        $exe = Join-Path $directory $(if ($IsWindows) {'pathlib.exe'} else {'pathlib'})
        [void](Run $Aot @('--silent',$nativeBinary,'--system-tools','--assembler',$Assembler,'--linker',$Linker,'-o',$exe))
        [void](Run $exe @() 42)
    }
    # Explicit AXBIN inputs: link automatically and drop same-signature external stubs.
    $linkDir = Join-Path $directory 'linked'
    [void][IO.Directory]::CreateDirectory($linkDir)
    $linkProvider = Join-Path $linkDir 'provider.ax'
    $linkLibrary = Join-Path $linkDir 'provider.axbin'
    Copy-Item -LiteralPath $provider -Destination $linkProvider
    [void](Run $Compiler @('--silent',$linkProvider,'--library','-o',$linkLibrary))
    $linkMain = Join-Path $linkDir 'link_main.ax'
    [IO.File]::WriteAllText($linkMain,'import provider;func main:int(){return lib_provider$used(40);}')
    $plain = Join-Path $directory 'link_plain.axbin'
    [void](Run $Compiler @('--silent',$linkMain,$linkLibrary,'-o',$plain))
    $plainListing = Run $Dump @($plain)
    if ($plainListing.Contains('dependency provider.axbin')) { throw 'AXBIN link kept the external stub dependency' }
    if (-not $plainListing.Contains('unused_public')) { throw 'AXBIN link without --lto must keep linked functions' }
    $linkedCopy = Join-Path $directory 'moved.axbin'
    Move-Item -LiteralPath $linkLibrary -Destination $linkedCopy
    [void](Run $Runtime @('--vm',$plain) 42)
    Move-Item -LiteralPath $linkedCopy -Destination $linkLibrary
    $pruned = Join-Path $directory 'link_pruned.axbin'
    [void](Run $Compiler @('--silent','--lto',$linkMain,$linkLibrary,'-o',$pruned))
    $prunedListing = Run $Dump @($pruned)
    if ($prunedListing.Contains('unused_public') -or $prunedListing.Contains('hidden')) { throw 'AXBIN link with --lto did not prune again' }
    [void](Run $Runtime @('--vm',$pruned) 42)
    $anonymousLink = Join-Path $directory 'link_anonymous.axbin'
    [void](Run $Compiler @('--silent','--nosymbol',$linkMain,$linkLibrary,'-o',$anonymousLink))
    if (-not (Run $Dump @($anonymousLink)).Contains('??')) { throw 'AXBIN link with --nosymbol kept names' }
    [void](Run $Runtime @('--vm',$anonymousLink) 42)
    # An AXBIN without symbols is rejected unless --nosymbol is also requested.
    $stripped = Join-Path $directory 'stripped.axbin'
    [IO.File]::WriteAllText($source,'func main:int(){return 7;}')
    [void](Run $Compiler @('--silent','--nosymbol',$source,'-o',$stripped))
    [void](Run $Compiler @('--silent',$linkMain,$stripped,'-o',(Join-Path $directory 'bad.axbin')) 1)
    [void](Run $Compiler @('--silent','--nosymbol',$linkMain,$linkLibrary,$stripped,'-o',(Join-Path $directory 'ok.axbin')))
    [void](Run $Compiler @('--silent','--library',$linkProvider,$linkLibrary,'-o',(Join-Path $directory 'lib2.axbin')) 1)
    # Pure AXBIN linking: main program binary plus provider binary, no source input.
    $pureMain = Join-Path $linkDir 'pure_main.axbin'
    [void](Run $Compiler @('--silent',$linkMain,'-o',$pureMain))
    $pure = Join-Path $directory 'pure.axbin'
    [void](Run $Compiler @('--silent',$pureMain,$linkLibrary,'-o',$pure))
    if ((Run $Dump @($pure)).Contains('dependency provider.axbin')) { throw 'Pure AXBIN link kept the stub dependency' }
    Move-Item -LiteralPath $linkLibrary -Destination $linkedCopy
    [void](Run $Runtime @('--vm',$pure) 42)
    Move-Item -LiteralPath $linkedCopy -Destination $linkLibrary
    $purePruned = Join-Path $directory 'pure_pruned.axbin'
    [void](Run $Compiler @('--silent','--lto',$pureMain,$linkLibrary,'-o',$purePruned))
    if ((Run $Dump @($purePruned)).Contains('unused_public')) { throw 'Pure AXBIN --lto did not prune' }
    [void](Run $Runtime @('--vm',$purePruned) 42)
    [void](Run $Compiler @('--silent',$pureMain,$linkLibrary,'-o',$pureMain) 1)
    Write-Host 'LTO CLI, public ABI, debug, VM/JIT and native AOT checks passed'
} finally {
    if (Test-Path -LiteralPath $directory) { Remove-Item -LiteralPath $directory -Recurse -Force }
}
