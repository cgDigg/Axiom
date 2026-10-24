$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$taskRoot = Split-Path $PSScriptRoot -Parent
$taskPackages = @(
    @{ Path = 'vscodep/vscodep-0.1.3.vsix'; Files = @('extension/package.json', 'extension/out/extension.js', 'extension/server/server.js', 'extension/server/tools.js', 'extension/syntaxes/axiom.tmLanguage.json') },
    @{ Path = 'visualstudio/Axiom.VisualStudio-0.1.3.vsix'; Files = @('Axiom.VisualStudio.dll', 'server/server.js', 'server/tools.js', 'Grammars/axiom.tmLanguage.json', 'Axiom.pkgdef', 'settings.json') }
)
foreach ($taskPackage in $taskPackages) {
    $taskZip = [IO.Compression.ZipFile]::OpenRead((Join-Path $taskRoot $taskPackage.Path))
    try {
        foreach ($taskFile in $taskPackage.Files) {
            $taskEntry = $taskZip.GetEntry($taskFile)
            if ($null -eq $taskEntry -or $taskEntry.Length -eq 0) { throw "Missing package content: $taskFile" }
        }
        if (@($taskZip.Entries | Where-Object FullName -Match 'node_modules|\.npm-cache|/test/|\.log$').Count -gt 0) {
            throw 'Package contains dependency caches or tests'
        }
        $taskServerEntry = @($taskZip.Entries | Where-Object FullName -Like '*server/server.js')[0]
        $taskReader = [IO.StreamReader]::new($taskServerEntry.Open())
        try { $taskServer = $taskReader.ReadToEnd() } finally { $taskReader.Dispose() }
        if ($taskServer -cne [IO.File]::ReadAllText((Join-Path $taskRoot 'server/server.js'))) {
            throw 'Packaged server differs from shared source'
        }
        $taskGrammarEntry = @($taskZip.Entries | Where-Object FullName -Like '*axiom.tmLanguage.json')[0]
        $taskReader = [IO.StreamReader]::new($taskGrammarEntry.Open())
        try { $taskGrammar = $taskReader.ReadToEnd() } finally { $taskReader.Dispose() }
        if ($taskGrammar -cne [IO.File]::ReadAllText((Join-Path $taskRoot 'syntaxes/axiom.tmLanguage.json'))) {
            throw 'Packaged grammar differs from shared source'
        }
    } finally { $taskZip.Dispose() }
    Write-Output "PASS $($taskPackage.Path)"
}
