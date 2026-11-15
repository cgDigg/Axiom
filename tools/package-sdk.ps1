#requires -Version 7.0
param([Parameter(Mandatory)][string]$SourceDirectory,
      [Parameter(Mandatory)][string]$InstallDirectory,
      [switch]$AddDocs, [switch]$BuildWix, [switch]$WixUpdate)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

if (($BuildWix -or $WixUpdate) -and -not $IsWindows) {
    throw 'WiX MSI builds require Windows'
}

if ($AddDocs) {
    $documentation = Join-Path $SourceDirectory '../docs'
    $destination = Join-Path $InstallDirectory 'docs'
    [void][IO.Directory]::CreateDirectory($destination)
    foreach ($part in @('html','fts','rst','labs','version')) {
        Copy-Item -LiteralPath (Join-Path $documentation $part) -Destination $destination -Recurse -Force
    }
}

if ($BuildWix -or $WixUpdate) {
    $dist = [IO.Path]::GetFullPath((Join-Path $SourceDirectory 'dist'))
    if ([IO.Path]::GetFullPath($InstallDirectory).TrimEnd('\','/') -ne $dist) {
        throw 'WiX expects the SDK to be installed in src/dist'
    }
    $wix = Join-Path $dist 'wix'
    [void][IO.Directory]::CreateDirectory($wix)
    $wxs = Join-Path $wix 'axiom.wxs'
    $object = Join-Path $wix 'axiom.wixobj'
    $installer = Join-Path $wix 'axiom.msi'
    $config = Join-Path $SourceDirectory 'build.json'
    $original = [IO.File]::ReadAllBytes($config)
    Push-Location -LiteralPath $SourceDirectory
    try {
        $arguments = @('generate_wix_v3.py','build.json','-o','dist/wix/axiom.wxs')
        if ($WixUpdate) { $arguments += '--update' }
        & python @arguments
        if ($LASTEXITCODE -ne 0) { throw 'WiX source generation failed' }
        & candle.exe -nologo -out $object $wxs
        if ($LASTEXITCODE -ne 0) { throw 'WiX candle.exe failed' }
        & light.exe -nologo -ext WixUIExtension '-cultures:zh-cn' -out $installer $object
        if ($LASTEXITCODE -ne 0) { throw 'WiX light.exe failed' }
    } catch {
        $current = [IO.File]::ReadAllBytes($config)
        if ([Convert]::ToBase64String($current) -cne [Convert]::ToBase64String($original)) {
            [IO.File]::WriteAllBytes($config, $original)
        }
        throw
    } finally {
        Pop-Location
    }
}
