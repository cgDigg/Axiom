[CmdletBinding()]
param(
    [string]$OutputDirectory = $PSScriptRoot
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$rstDirectory = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\rst")).Path
$renderer = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\fts.exe")).Path
$utf8 = [System.Text.UTF8Encoding]::new($false)

function Convert-InlineText {
    param([string]$Text)

    $result = [regex]::Replace($Text, ':doc:`([^`]+)`', {
        param($match)
        $name = $match.Groups[1].Value
        return "[ $name & $name.html ]"
    })
    return [regex]::Replace($result, '``([^`]+)``', {
        param($match)
        return '` ' + $match.Groups[1].Value + ' `'
    })
}

function Test-HeadingUnderline {
    param([string]$Line)

    return $Line -match '^([=+\-\^])\1+$'
}

function Add-CodeBlock {
    param(
        [System.Collections.Generic.List[string]]$Output,
        [string[]]$Lines,
        [ref]$Index
    )

    $Output.Add(':: codebox{')
    $position = $Index.Value + 1
    if ($position -lt $Lines.Count -and $Lines[$position].Length -eq 0) {
        $position++
    }
    while ($position -lt $Lines.Count) {
        $line = $Lines[$position]
        if ($line.Length -ne 0 -and -not $line.StartsWith('   ')) {
            break
        }
        if ($line.StartsWith('   ')) {
            $Output.Add($line.Substring(3))
        } else {
            $Output.Add('')
        }
        $position++
    }
    while ($Output.Count -gt 0 -and $Output[$Output.Count - 1].Length -eq 0) {
        $Output.RemoveAt($Output.Count - 1)
    }
    $Output.Add('}')
    $Output.Add('')
    $Index.Value = $position
}

function Add-SimpleList {
    param(
        [System.Collections.Generic.List[string]]$Output,
        [string[]]$Lines,
        [ref]$Index,
        [string]$Prefix,
        [string]$Command
    )

    $Output.Add(":: $Command{")
    $position = $Index.Value
    while ($position -lt $Lines.Count -and $Lines[$position].StartsWith($Prefix)) {
        $Output.Add((Convert-InlineText $Lines[$position].Substring($Prefix.Length)))
        $position++
    }
    $Output.Add('}')
    $Output.Add('')
    $Index.Value = $position
}

function Add-Toctree {
    param(
        [System.Collections.Generic.List[string]]$Output,
        [string[]]$Lines,
        [ref]$Index,
        [hashtable]$Titles
    )

    $Output.Add(':: numlist{')
    $position = $Index.Value + 1
    while ($position -lt $Lines.Count) {
        $line = $Lines[$position]
        if ($line.Length -eq 0) {
            $position++
            if ($position -ge $Lines.Count -or -not $Lines[$position].StartsWith('   ')) {
                break
            }
            continue
        }
        if (-not $line.StartsWith('   ')) {
            break
        }
        $entry = $line.Trim()
        if (-not $entry.StartsWith(':')) {
            $title = if ($Titles.ContainsKey($entry)) { $Titles[$entry] } else { $entry }
            $Output.Add("[ $title & $entry.html ]")
        }
        $position++
    }
    $Output.Add('}')
    $Output.Add('')
    $Index.Value = $position
}

function Add-ListTable {
    param(
        [System.Collections.Generic.List[string]]$Output,
        [string[]]$Lines,
        [ref]$Index
    )

    $rows = [System.Collections.Generic.List[object]]::new()
    $current = $null
    $position = $Index.Value + 1
    while ($position -lt $Lines.Count) {
        $line = $Lines[$position]
        if ($line.Length -eq 0) {
            $position++
            continue
        }
        if (-not $line.StartsWith('   ')) {
            break
        }
        $trimmed = $line.Trim()
        if ($trimmed.StartsWith(':')) {
            $position++
            continue
        }
        if ($trimmed.StartsWith('* - ')) {
            $current = [System.Collections.Generic.List[string]]::new()
            $current.Add($trimmed.Substring(4))
            $rows.Add($current)
        } elseif ($trimmed.StartsWith('- ') -and $null -ne $current) {
            $current.Add($trimmed.Substring(2))
        }
        $position++
    }
    $Output.Add(':: list{')
    foreach ($row in $rows) {
        $cells = foreach ($cell in $row) { Convert-InlineText $cell }
        $Output.Add(($cells -join ' | '))
    }
    $Output.Add('}')
    $Output.Add('')
    $Index.Value = $position
}

function Add-GridTable {
    param(
        [System.Collections.Generic.List[string]]$Output,
        [string[]]$Lines,
        [ref]$Index
    )

    $Output.Add(':: list{')
    $position = $Index.Value
    while ($position -lt $Lines.Count -and $Lines[$position].Length -ne 0) {
        $line = $Lines[$position]
        if ($line -notmatch '^(=+\s+)+=+$') {
            $cells = $line.Trim() -split '\s{2,}'
            $converted = foreach ($cell in $cells) { Convert-InlineText $cell }
            $Output.Add(($converted -join ' | '))
        }
        $position++
    }
    $Output.Add('}')
    $Output.Add('')
    $Index.Value = $position
}

function Convert-RstDocument {
    param(
        [string]$Path,
        [hashtable]$Titles
    )

    $lines = [IO.File]::ReadAllLines($Path, $utf8)
    $output = [System.Collections.Generic.List[string]]::new()
    $index = 0
    $firstHeading = $true
    while ($index -lt $lines.Count) {
        $line = $lines[$index]
        if ($index + 1 -lt $lines.Count -and (Test-HeadingUnderline $lines[$index + 1])) {
            $heading = Convert-InlineText $line.Trim()
            $sourceMarker = $lines[$index + 1][0]
            $marker = switch ($sourceMarker) {
                '=' { '-' }
                '-' { '+' }
                default { '^' }
            }
            $output.Add($heading)
            $output.Add(([string]$marker) * $heading.Length)
            $output.Add('')
            if ($firstHeading) {
                $output.Add(':: config{')
                $output.Add('backcolor: 248,250,252')
                $output.Add('}')
                $output.Add('')
                $firstHeading = $false
            }
            $index += 2
            continue
        }
        if ($line -match '^\.\. code-block::') {
            Add-CodeBlock $output $lines ([ref]$index)
            continue
        }
        if ($line -eq '.. toctree::') {
            Add-Toctree $output $lines ([ref]$index) $Titles
            continue
        }
        if ($line -eq '.. list-table::') {
            Add-ListTable $output $lines ([ref]$index)
            continue
        }
        if ($line -match '^(=+\s+)+=+$') {
            Add-GridTable $output $lines ([ref]$index)
            continue
        }
        if ($line.StartsWith('* ')) {
            Add-SimpleList $output $lines ([ref]$index) '* ' 'list'
            continue
        }
        if ($line.StartsWith('#. ')) {
            Add-SimpleList $output $lines ([ref]$index) '#. ' 'numlist'
            continue
        }
        if ($line.StartsWith('   ')) {
            $line = $line.Substring(3)
        }
        $output.Add((Convert-InlineText $line))
        $index++
    }
    while ($output.Count -gt 0 -and $output[$output.Count - 1].Length -eq 0) {
        $output.RemoveAt($output.Count - 1)
    }
    return $output
}

[IO.Directory]::CreateDirectory($OutputDirectory) | Out-Null
$titles = @{}
$sources = Get-ChildItem -LiteralPath $rstDirectory -Filter '*.rst' -File | Sort-Object Name
foreach ($source in $sources) {
    $firstLine = [IO.File]::ReadLines($source.FullName, $utf8) | Select-Object -First 1
    $titles[$source.BaseName] = Convert-InlineText $firstLine
}

foreach ($source in $sources) {
    $ftsPath = Join-Path $OutputDirectory ($source.BaseName + '.fts')
    $document = Convert-RstDocument $source.FullName $titles
    [IO.File]::WriteAllLines($ftsPath, $document, $utf8)
}

$batchPath = Join-Path $OutputDirectory 'batch.txt'
$batchEntries = foreach ($source in $sources) { $source.BaseName + '.fts' }
[IO.File]::WriteAllLines($batchPath, $batchEntries, $utf8)
& $renderer --batch $batchPath -o $OutputDirectory
if ($LASTEXITCODE -ne 0) {
    throw "FTS batch rendering failed: $batchPath"
}

Write-Host "Generated $($sources.Count) FTS documents and HTML pages in $OutputDirectory"
