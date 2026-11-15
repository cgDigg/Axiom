[CmdletBinding()]
param(
    [ValidateSet('Register', 'Restore')][string]$Action = 'Register',
    [ValidateSet('Auto', 'zh-CN', 'en', 'Both')][string]$Language = 'Auto',
    [string]$IconPath,
    [string]$EditorPath,
    [ValidateSet('VSCode', 'VisualStudio')][string]$Editor = 'VSCode',
    [string]$DataDirectory,
    [string]$ClassesPath = 'Software\Classes',
    [switch]$NoNotify
)
$ErrorActionPreference = 'Stop'
if (-not $DataDirectory) { $DataDirectory = Join-Path $env:LOCALAPPDATA 'Axiom/FileTypes' }
if (-not [IO.Path]::IsPathRooted($DataDirectory)) { $DataDirectory = Join-Path (Get-Location).Path $DataDirectory }
if (-not $IconPath) { $IconPath = Join-Path $PSScriptRoot '../resource/SICON.ico' }
$stateFile = Join-Path $DataDirectory 'associations.json'
$registry = [Microsoft.Win32.Registry]::CurrentUser

function Restore-Values($State) {
    foreach ($item in $State.Values) {
        $key = $registry.CreateSubKey($item.Path)
        try {
            if ($item.Exists) {
                $kind = [Microsoft.Win32.RegistryValueKind][int]$item.Kind
                $value = $item.Value
                switch ($kind) {
                    'DWord' { $value = [int]$value }
                    'QWord' { $value = [long]$value }
                    'Binary' { $value = [byte[]]$value }
                    'MultiString' { $value = [string[]]$value }
                }
                $key.SetValue($item.Name, $value, $kind)
            } else { $key.DeleteValue($item.Name, $false) }
        } finally { $key.Dispose() }
    }
    foreach ($item in @($State.Keys | Sort-Object { $_.Path.Length } -Descending)) {
        if ($item.Exists) { continue }
        $key = $registry.OpenSubKey($item.Path)
        $empty = $key -and $key.ValueCount -eq 0 -and $key.SubKeyCount -eq 0
        if ($key) { $key.Dispose() }
        if ($empty) { $registry.DeleteSubKey($item.Path, $false) }
    }
}

if ($Action -eq 'Restore') {
    if (-not (Test-Path -LiteralPath $stateFile)) { Write-Output 'No Axiom file associations to restore.'; return }
    $state = Get-Content -LiteralPath $stateFile -Encoding UTF8 -Raw | ConvertFrom-Json
    if ($state.ClassesPath -ne $ClassesPath) { throw 'Registry backup belongs to a different ClassesPath.' }
    Restore-Values $state
    Remove-Item -LiteralPath $stateFile -Force
    Write-Output 'Restored previous file associations.'
} else {
    if (-not (Test-Path -LiteralPath $IconPath -PathType Leaf)) { throw "Icon not found: $IconPath" }
    if ($EditorPath -and -not (Test-Path -LiteralPath $EditorPath -PathType Leaf)) { throw "Editor not found: $EditorPath" }
    $IconPath = (Resolve-Path -LiteralPath $IconPath).Path
    if ($EditorPath) { $EditorPath = (Resolve-Path -LiteralPath $EditorPath).Path }
    if ($Language -eq 'Auto') { $Language = if ([Globalization.CultureInfo]::CurrentUICulture.Name -like 'zh*') { 'zh-CN' } else { 'en' } }
    $types = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'file-types.json') -Encoding UTF8 -Raw | ConvertFrom-Json
    New-Item -ItemType Directory -Force -Path $DataDirectory | Out-Null
    $stableIcon = Join-Path ([IO.Path]::GetFullPath($DataDirectory)) 'SICON.ico'
    if ([IO.Path]::GetFullPath($IconPath) -ne $stableIcon) { Copy-Item -LiteralPath $IconPath -Destination $stableIcon -Force }
    $changes = @()
    foreach ($type in $types) {
        $ext = "$ClassesPath\.$($type.extension)"
        $progID = "Axiom.Editor.$($type.extension)"
        $prog = "$ClassesPath\$progID"
        $label = if ($Language -eq 'Both') { "$($type.'zh-CN') / $($type.en)" } else { $type.$Language }
        $changes += @{ Path = $ext; Name = ''; Value = $progID },
            @{ Path = $ext; Name = 'FriendlyTypeName'; Value = $label },
            @{ Path = $ext; Name = 'AlwaysShowExt'; Value = '' },
            @{ Path = "$ext\DefaultIcon"; Name = ''; Value = "`"$stableIcon`",0" },
            @{ Path = "$ext\OpenWithProgids"; Name = $progID; Value = '' },
            @{ Path = $prog; Name = ''; Value = $label },
            @{ Path = $prog; Name = 'FriendlyTypeName'; Value = $label },
            @{ Path = $prog; Name = 'AlwaysShowExt'; Value = '' },
            @{ Path = "$prog\DefaultIcon"; Name = ''; Value = "`"$stableIcon`",0" },
            @{ Path = "$ClassesPath\SystemFileAssociations\.$($type.extension)"; Name = 'FriendlyTypeName'; Value = $label },
            @{ Path = "$ClassesPath\SystemFileAssociations\.$($type.extension)"; Name = 'AlwaysShowExt'; Value = '' },
            @{ Path = "$ClassesPath\SystemFileAssociations\.$($type.extension)\DefaultIcon"; Name = ''; Value = "`"$stableIcon`",0" }
        $open = $null
        if ($EditorPath) {
            $editorArgument = if ($Editor -eq 'VisualStudio') { '/Edit' } else { '--reuse-window' }
            $open = "`"$([IO.Path]::GetFullPath($EditorPath))`" $editorArgument `"%1`""
        } else {
            $old = [Microsoft.Win32.Registry]::ClassesRoot.OpenSubKey(".$($type.extension)")
            $oldID = if ($old) { $old.GetValue(''); $old.Dispose() }
            if ($oldID) {
                $old = [Microsoft.Win32.Registry]::ClassesRoot.OpenSubKey("$oldID\shell\open\command")
                if ($old) { $open = $old.GetValue(''); $old.Dispose() }
            }
        }
        if ($open) { $changes += @{ Path = "$prog\shell\open\command"; Name = ''; Value = $open } }
    }
    $state = if (Test-Path -LiteralPath $stateFile) { Get-Content -LiteralPath $stateFile -Encoding UTF8 -Raw | ConvertFrom-Json }
        else { [pscustomobject]@{ ClassesPath = $ClassesPath; Values = @(); Keys = @() } }
    if ($state.ClassesPath -ne $ClassesPath) { throw 'Registry backup belongs to a different ClassesPath.' }
    foreach ($change in $changes) {
        if (@($state.Values | Where-Object { $_.Path -eq $change.Path -and $_.Name -eq $change.Name }).Count) { continue }
        $key = $registry.OpenSubKey($change.Path)
        $exists = $key -and $key.GetValueNames() -contains $change.Name
        $state.Values += [pscustomobject]@{ Path = $change.Path; Name = $change.Name; Exists = [bool]$exists;
            Value = $(if ($exists) { $key.GetValue($change.Name, $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames) });
            Kind = $(if ($exists) { [int]$key.GetValueKind($change.Name) } else { 1 }) }
        if ($key) { $key.Dispose() }
        $parts = $change.Path.Split('\')
        for ($i = 1; $i -le $parts.Length; ++$i) {
            $keyPath = $parts[0..($i - 1)] -join '\'
            if (@($state.Keys | Where-Object Path -EQ $keyPath).Count) { continue }
            $key = $registry.OpenSubKey($keyPath)
            $state.Keys += [pscustomobject]@{ Path = $keyPath; Exists = [bool]$key }
            if ($key) { $key.Dispose() }
        }
    }
    $state | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $stateFile -Encoding UTF8
    try {
        foreach ($change in $changes) {
            $key = $registry.CreateSubKey($change.Path)
            try { $key.SetValue($change.Name, [string]$change.Value, [Microsoft.Win32.RegistryValueKind]::String) }
            finally { $key.Dispose() }
        }
    } catch { Restore-Values $state; throw }
    $registered = ($types | ForEach-Object { '.' + $_.extension }) -join ', '
    Write-Output "Registered $registered ($Language); full extensions enabled."
}
if (-not $NoNotify) {
    if (-not ('Axiom.FileTypeNotification' -as [type])) {
        Add-Type 'using System; using System.Runtime.InteropServices; namespace Axiom { public static class FileTypeNotification { [DllImport("shell32.dll")] public static extern void SHChangeNotify(uint e, uint f, IntPtr a, IntPtr b); } }'
    }
    [Axiom.FileTypeNotification]::SHChangeNotify(0x08000000, 0, [IntPtr]::Zero, [IntPtr]::Zero)
}
