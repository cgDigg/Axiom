$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$script = Join-Path $root 'server/file-types.ps1'
$fixture = Join-Path ([IO.Path]::GetTempPath()) ('axiom associations ' + [Guid]::NewGuid().ToString('N'))
$classes = 'Software\Axiom\FileTypeTests\' + [Guid]::NewGuid().ToString('N')
$registry = [Microsoft.Win32.Registry]::CurrentUser
try {
    $key = $registry.CreateSubKey("$classes\.ax")
    $key.SetValue('', 'Existing.User.FileType')
    $key.SetValue('UserValue', 'keep')
    $key.Dispose()
    foreach ($language in @('zh-CN', 'en', 'Both')) {
        & $script -Language $language -ClassesPath $classes -DataDirectory $fixture -IconPath (Join-Path $root 'vscodep/resource/SICON.ico') -EditorPath (Get-Command node).Source -NoNotify
        foreach ($type in @('ax', 'axi', 'axbin', 'axasm', 'symbol')) {
            $key = $registry.OpenSubKey("$classes\.$type")
            if ($key.GetValue('') -ne "Axiom.Editor.$type" -or $key.GetValueNames() -notcontains 'AlwaysShowExt') { throw "Missing association/extension: $type" }
            $key.Dispose()
            $key = $registry.OpenSubKey("$classes\Axiom.Editor.$type")
            $label = $key.GetValue('FriendlyTypeName')
            if ($language -eq 'en' -and $label -notmatch '^Axiom [A-Za-z ]+$') { throw 'Missing English label' }
            if ($language -eq 'zh-CN' -and $label -notmatch '[\u4e00-\u9fff]') { throw 'Missing Chinese label' }
            if ($language -eq 'Both' -and $label -notlike '* / Axiom *') { throw 'Missing bilingual label' }
            $key.Dispose()
            foreach ($fallback in @("$classes\.$type", "$classes\SystemFileAssociations\.$type")) {
                $key = $registry.OpenSubKey($fallback)
                if ($key.GetValue('FriendlyTypeName') -ne $label) { throw 'Missing per-extension fallback label' }
                $key.Dispose()
            }
            $key = $registry.OpenSubKey("$classes\Axiom.Editor.$type\DefaultIcon")
            if ($key.GetValue('') -ne "`"$fixture\SICON.ico`",0") { throw 'Wrong icon' }
            $key.Dispose()
        }
    }
    & $script -Action Restore -ClassesPath $classes -DataDirectory $fixture -NoNotify
    Push-Location $fixture
    try {
        & $script -Language en -ClassesPath $classes -DataDirectory '.' -IconPath (Join-Path $root 'vscodep/resource/SICON.ico') -NoNotify
        & $script -Action Restore -ClassesPath $classes -DataDirectory '.' -NoNotify
    } finally { Pop-Location }
    $key = $registry.OpenSubKey("$classes\.ax")
    if ($key.GetValue('') -ne 'Existing.User.FileType' -or $key.GetValue('UserValue') -ne 'keep') { throw 'Original values were not restored' }
    $key.Dispose()
    foreach ($type in @('ax', 'axi', 'axbin', 'axasm', 'symbol')) {
        $key = $registry.OpenSubKey("$classes\Axiom.Editor.$type")
        if ($key) { $key.Dispose(); throw 'Restore left an owned ProgID' }
        $key = $registry.OpenSubKey("$classes\SystemFileAssociations\.$type")
        if ($key) { $key.Dispose(); throw 'Restore left a fallback association' }
    }
    Write-Output 'PASS isolated HKCU association registration, localization, repeat registration and restoration'
} finally {
    if ($classes -notlike 'Software\Axiom\FileTypeTests\*') { throw 'Unexpected registry cleanup key' }
    $registry.DeleteSubKeyTree($classes, $false)
    $resolved = [IO.Path]::GetFullPath($fixture)
    if (-not $resolved.StartsWith([IO.Path]::GetTempPath(), [StringComparison]::OrdinalIgnoreCase)) { throw 'Unexpected cleanup directory' }
    if (Test-Path -LiteralPath $resolved) { Remove-Item -LiteralPath $resolved -Recurse -Force }
}
