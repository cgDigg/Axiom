#requires -Version 7.0
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$license = [IO.File]::ReadAllText((Join-Path $root 'LICENSE'))
$lgpl = $license.IndexOf('GNU LESSER GENERAL PUBLIC LICENSE', [StringComparison]::Ordinal)
$gpl = $license.IndexOf('GNU GENERAL PUBLIC LICENSE', $lgpl + 1, [StringComparison]::Ordinal)
if ($lgpl -lt 0 -or $gpl -le $lgpl -or
    -not $license.Contains('Version 3, 29 June 2007', [StringComparison]::Ordinal) -or
    -not $license.Contains('END OF TERMS AND CONDITIONS', [StringComparison]::Ordinal) -or
    -not $license.Contains('How to Apply These Terms to Your New Programs', [StringComparison]::Ordinal)) {
    throw 'LICENSE must contain LGPLv3 followed by the complete incorporated GPLv3 text'
}

foreach ($relativeConfig in @('src/build.json', 'src/src.json')) {
    $config = Get-Content -Raw -LiteralPath (Join-Path $root $relativeConfig) | ConvertFrom-Json
    if ($relativeConfig -eq 'src/src.json' -and $config.setting.lisense.lisense -ceq 'license.rtf') {
        $installerRtf = [IO.File]::ReadAllBytes((Join-Path $root 'src/license.rtf'))
        $documentRtf = [IO.File]::ReadAllBytes((Join-Path $root 'docs/license.rtf'))
        if ([Convert]::ToBase64String($installerRtf) -cne [Convert]::ToBase64String($documentRtf)) {
            throw 'Source installer RTF must match the documented license reading copy'
        }
    } elseif ($config.setting.lisense.lisense -cne '$../LICENSE') {
        throw "$relativeConfig must display the repository LICENSE"
    }
}

$checks = @(
    @{ Path = 'README.md'; Required = '[LICENSE](LICENSE)'; Name = 'README license link' },
    @{ Path = 'src/CMakeLists.txt'; Required = '../LICENSE'; Name = 'CMake install rule' },
    @{ Path = 'tools/make/windows.ps1'; Required = 'bin/LICENSE'; Name = 'Windows Make install rule' },
    @{ Path = 'tools/make/install.sh'; Required = 'bin/LICENSE'; Name = 'Unix Make install rule' }
)
foreach ($check in $checks) {
    $text = [IO.File]::ReadAllText((Join-Path $root $check.Path))
    if (-not $text.Contains($check.Required, [StringComparison]::Ordinal)) {
        throw "$($check.Name) is missing: $($check.Required)"
    }
}

$rst = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'rst/license.rst'))
$rtf = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'license.rtf'))
if (-not $rtf.StartsWith('{\rtf1\ansi\ansicpg1252\uc1') -or -not $rtf.TrimEnd().EndsWith('}')) {
    throw 'Invalid RTF header or closing group'
}
$decoded = [regex]::Replace($rtf, '\\u(-?\d+)\?', {
    param($match)
    return [string][char](([int]$match.Groups[1].Value + 65536) % 65536)
})
$decoded = $decoded.Replace('\{', '{').Replace('\}', '}').Replace('\\', '\')
foreach ($line in ($rst -split '\r?\n')) {
    if ([string]::IsNullOrWhiteSpace($line) -or $line -match '^[=-]+$') { continue }
    $plain = $line.Replace('``', '')
    $plain = [regex]::Replace($plain, '`([^`]+) <([^>]+)>`_', '$1 ($2)')
    if (-not $decoded.Contains($plain)) { throw "RTF is missing source text: $plain" }
}

Write-Host 'License text, packaging, documentation, and RTF checks passed'
