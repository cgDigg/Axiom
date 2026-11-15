param(
    [ValidateSet('All', 'VSCode', 'VisualStudio')][string]$Target = 'All',
    [string]$PackageDirectory
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$taskRoot = Split-Path $PSScriptRoot -Parent
$taskVSCode = Get-Content -LiteralPath (Join-Path $taskRoot 'vscodep/package.json') -Encoding UTF8 -Raw | ConvertFrom-Json
[xml]$taskVS = Get-Content -LiteralPath (Join-Path $taskRoot 'visualstudio/source.extension.vsixmanifest') -Encoding UTF8 -Raw
$taskPackages = @()
if ($Target -in @('All', 'VSCode')) {
    $taskPackages += @{ Name = "$($taskVSCode.name)-$($taskVSCode.version).vsix"; Folder = 'vscodep'; Files = @('extension/package.json', 'extension/package.nls.json', 'extension/package.nls.zh-cn.json', 'extension/out/extension.js', 'extension/server/server.js', 'extension/server/tools.js', 'extension/server/file-types.ps1', 'extension/server/file-types.json', 'extension/resource/SICON.png', 'extension/resource/SICON.ico', 'extension/resource/axiom-icon-theme.json', 'extension/syntaxes/axiom.tmLanguage.json') }
}
if ($Target -in @('All', 'VisualStudio')) {
    $taskPackages += @{ Name = "Axiom.VisualStudio-$($taskVS.PackageManifest.Metadata.Identity.Version).vsix"; Folder = 'visualstudio'; Files = @('Axiom.VisualStudio.dll', 'server/server.js', 'server/tools.js', 'server/file-types.ps1', 'server/file-types.json', 'resource/SICON.png', 'resource/SICON.ico', 'resource/Axiom.imagemanifest', 'Grammars/axiom.tmLanguage.json', 'Axiom.pkgdef', 'settings.json') }
}
foreach ($taskPackage in $taskPackages) {
    $taskPath = if ($PackageDirectory) { Join-Path $PackageDirectory $taskPackage.Name } else { Join-Path (Join-Path $taskRoot $taskPackage.Folder) $taskPackage.Name }
    $taskZip = [IO.Compression.ZipFile]::OpenRead($taskPath)
    try {
        foreach ($taskFile in $taskPackage.Files) {
            $taskEntry = $taskZip.GetEntry($taskFile)
            if ($null -eq $taskEntry -or $taskEntry.Length -eq 0) { throw "Missing package content: $taskFile" }
        }
        $taskPrefix = if ($taskPackage.Folder -eq 'vscodep') { 'extension/syntaxes' } else { 'Grammars' }
        foreach ($taskGrammarName in @('axiom-interface', 'axiom-assembly', 'axiom-symbol')) {
            $taskEntry = $taskZip.GetEntry("$taskPrefix/$taskGrammarName.tmLanguage.json")
            if (-not $taskEntry) { throw "Missing grammar: $taskGrammarName" }
            $taskReader = [IO.StreamReader]::new($taskEntry.Open())
            try { $taskGrammarText = $taskReader.ReadToEnd() } finally { $taskReader.Dispose() }
            if ($taskGrammarText -cne [IO.File]::ReadAllText((Join-Path $taskRoot "syntaxes/$taskGrammarName.tmLanguage.json"))) {
                throw "Outdated grammar: $taskGrammarName"
            }
        }
        if ($taskPackage.Folder -eq 'vscodep' -and -not $taskZip.GetEntry('extension/snippets/axiom.json')) { throw 'Missing Axiom snippets' }
        if ($taskPackage.Folder -eq 'vscodep' -and -not $taskZip.GetEntry('extension/snippets/axiom-interface.json')) { throw 'Missing AXI snippets' }
        if (@($taskZip.Entries | Where-Object FullName -Match 'node_modules|\.npm-cache|/test/|\.log$').Count -gt 0) {
            throw 'Package contains dependency caches or tests'
        }
        $taskServerEntry = @($taskZip.Entries | Where-Object FullName -Like '*server/server.js')[0]
        $taskReader = [IO.StreamReader]::new($taskServerEntry.Open())
        try { $taskServer = $taskReader.ReadToEnd() } finally { $taskReader.Dispose() }
        if ($taskServer -cne [IO.File]::ReadAllText((Join-Path $taskRoot 'server/server.js'))) {
            throw 'Packaged server differs from shared source'
        }
        foreach ($taskShared in @('completion.js', 'tools.js', 'file-types.ps1', 'file-types.json')) {
            $taskEntry = @($taskZip.Entries | Where-Object FullName -Like "*server/$taskShared")[0]
            if (-not $taskEntry) { throw "Missing shared file: $taskShared" }
            $taskReader = [IO.StreamReader]::new($taskEntry.Open())
            try { $taskText = $taskReader.ReadToEnd() } finally { $taskReader.Dispose() }
            if ($taskText -cne [IO.File]::ReadAllText((Join-Path $taskRoot "server/$taskShared"))) { throw "Outdated shared file: $taskShared" }
        }
        $taskGrammarEntry = @($taskZip.Entries | Where-Object FullName -Like '*axiom.tmLanguage.json')[0]
        $taskReader = [IO.StreamReader]::new($taskGrammarEntry.Open())
        try { $taskGrammar = $taskReader.ReadToEnd() } finally { $taskReader.Dispose() }
        if ($taskGrammar -cne [IO.File]::ReadAllText((Join-Path $taskRoot 'syntaxes/axiom.tmLanguage.json'))) {
            throw 'Packaged grammar differs from shared source'
        }
        foreach ($taskImage in @('SICON.png', 'SICON.ico')) {
            $taskImageEntry = @($taskZip.Entries | Where-Object FullName -Like "*resource/$taskImage")[0]
            $taskImageStream = [IO.MemoryStream]::new()
            $taskInputStream = $taskImageEntry.Open()
            try { $taskInputStream.CopyTo($taskImageStream) } finally { $taskInputStream.Dispose() }
            try { $taskImageBytes = $taskImageStream.ToArray() } finally { $taskImageStream.Dispose() }
            $taskExpected = [IO.File]::ReadAllBytes((Join-Path $taskRoot "$($taskPackage.Folder)/resource/$taskImage"))
            if ([Convert]::ToBase64String($taskImageBytes) -cne [Convert]::ToBase64String($taskExpected)) { throw 'Packaged icon differs from resource' }
        }
    } finally { $taskZip.Dispose() }
    Write-Output "PASS $taskPath"
}
