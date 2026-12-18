#requires -Version 7.0
param([Parameter(Mandatory)][string]$Root)
$ErrorActionPreference = 'Stop'
$fixture = Join-Path ([IO.Path]::GetTempPath()) "axiom-packaging-$([guid]::NewGuid())"
$source = Join-Path $fixture 'src'
$dist = Join-Path $source 'dist'
$config = Join-Path $source 'build.json'
$package = Join-Path $Root 'tools/package-sdk.ps1'
[void][IO.Directory]::CreateDirectory($source)
try {
    $helpText = & pwsh -NoProfile -File (Join-Path $Root 'src/build.ps1') --help
    if ($LASTEXITCODE -ne 0 -or -not ($helpText -match '--wix-update')) { throw 'Missing build help' }
    foreach ($part in @('html','fts','rst','labs','version')) {
        $doc = Join-Path $fixture "docs/$part/example.txt"
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $doc))
        Set-Content -LiteralPath $doc -Value $part
    }
    & $package -SourceDirectory $source -InstallDirectory $dist -AddDocs
    foreach ($part in @('html','fts','rst','labs','version')) {
        if ((Get-Content -LiteralPath (Join-Path $dist "docs/$part/example.txt")) -ne $part) {
            throw "Missing packaged documentation: $part"
        }
    }
    if (-not $IsWindows) {
        & pwsh -NoProfile -File (Join-Path $Root 'src/build.ps1') --build-wix -Check 2>$null
        if ($LASTEXITCODE -eq 0) { throw 'WiX accepted a non-Windows build' }
        exit 0
    }

    $python = Get-Command python -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($python) {
        & $python.Source -B (Join-Path $PSScriptRoot 'wix_docs_test.py')
        if ($LASTEXITCODE -ne 0) { throw 'WiX documentation payload regression failed' }
    }
    Set-Content -LiteralPath $config -Value 'original'
    $calls = [Collections.Generic.List[string]]::new()
    $failLink = $false
    function python {
        if ((Get-Location).Path -ne $source) { throw 'WiX generator used the wrong directory' }
        $calls.Add("python $args")
        if ($args -contains '--update') { Set-Content -LiteralPath $config -Value 'updated' }
        $global:LASTEXITCODE = 0
    }
    function candle.exe { $calls.Add("candle $args"); $global:LASTEXITCODE = 0 }
    function light.exe { $calls.Add("light $args"); $global:LASTEXITCODE = [int]$failLink }
    & $package -SourceDirectory $source -InstallDirectory $dist -BuildWix
    $wix = Join-Path $dist 'wix'
    if (($calls -join '|') -ne ("python generate_wix_v3.py build.json -o dist/wix/axiom.wxs|" +
        "candle -nologo -out $(Join-Path $wix 'axiom.wixobj') $(Join-Path $wix 'axiom.wxs')|" +
        "light -nologo -ext WixUIExtension -cultures:zh-cn -out $(Join-Path $wix 'axiom.msi') $(Join-Path $wix 'axiom.wixobj')")) {
        throw "Unexpected WiX pipeline: $calls"
    }
    $calls.Clear()
    $failLink = $true
    try {
        & $package -SourceDirectory $source -InstallDirectory $dist -WixUpdate
        throw 'Expected WiX linking to fail'
    } catch {
        if ($_.Exception.Message -notmatch 'WiX light\.exe \(exit code 1\)' -or $_.Exception.Message -notmatch 'Command:') { throw }
    }
    if ($calls[0] -notlike '* --update' -or (Get-Content -LiteralPath $config) -ne 'original') {
        throw 'Failed WiX update was not rolled back'
    }
    $failLink = $false
    & $package -SourceDirectory $source -InstallDirectory $dist -WixUpdate
    if ((Get-Content -LiteralPath $config) -ne 'updated') { throw 'Successful WiX update was lost' }
} finally {
    $item = Get-Item -LiteralPath $fixture -Force
    if ($item.FullName -eq $fixture -and -not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $fixture -Recurse -Force
    }
}
