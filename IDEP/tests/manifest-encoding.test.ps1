$ErrorActionPreference = 'Stop'
$taskRoot = Split-Path $PSScriptRoot -Parent
$taskExpected = Get-Content -LiteralPath (Join-Path $taskRoot 'server/file-types.json') -Encoding UTF8 -Raw | ConvertFrom-Json

# Execute the actual manifest-reading statements, including on Windows PowerShell 5.1.
# Parsing a separate UTF-8 test string would miss regressions in the build entry point.
foreach ($taskScript in @('build.ps1', 'tests/packages.test.ps1')) {
    $taskTokens = $null
    $taskErrors = $null
    $taskAst = [Management.Automation.Language.Parser]::ParseFile((Join-Path $taskRoot $taskScript), [ref]$taskTokens, [ref]$taskErrors)
    if ($taskErrors.Count) { throw ($taskErrors | Out-String) }
    $taskReads = @($taskAst.FindAll({
        param($node)
        $node -is [Management.Automation.Language.AssignmentStatementAst] -and
        $node.Right.Extent.Text -match 'Get-Content' -and
        $node.Right.Extent.Text -match 'package.json|source.extension.vsixmanifest'
    }, $true))
    if ($taskReads.Count -ne 2) { throw "Expected both manifest reads in $taskScript" }
    Push-Location (Join-Path $taskRoot 'vscodep')
    try {
        foreach ($taskRead in $taskReads) {
            # Invoke only the RHS so both scripts' variable names and XML casts work.
            # Invoke-Expression has no script-file root; point that reference at the checkout.
            $taskValue = Invoke-Expression ($taskRead.Right.Extent.Text.Replace('$PSScriptRoot', '$taskRoot'))
            if ($taskRead.Right.Extent.Text -match 'package.json') {
                foreach ($taskType in $taskExpected) {
                    $taskLanguage = @($taskValue.contributes.languages | Where-Object id -EQ $taskType.languageId)
                    if ($taskLanguage.Count -ne 1 -or $taskLanguage[0].aliases -cnotcontains $taskType.'zh-CN') {
                        throw "UTF-8 language label lost: $taskScript / $($taskType.extension)"
                    }
                }
            } else {
                $taskXml = [xml]$taskValue
                if (-not $taskXml.PackageManifest.Metadata.Identity.Version) { throw "Missing VSIX version: $taskScript" }
            }
        }
    } finally { Pop-Location }
}
Write-Output 'PASS UTF-8 manifest reads preserve all localized aliases and VSIX versions'
