function Clear-RelocatedMsbuildState([string]$Directory, [string]$Configuration) {
    $Directory = [IO.Path]::GetFullPath($Directory).TrimEnd('\','/')
    # A moved CMake tree can retain a second tlog keyed by the old project path.
    $intermediates = Join-Path $Directory "x64/$Configuration"
    if (-not (Test-Path -LiteralPath $intermediates -PathType Container)) { return }
    foreach ($target in @('axiom_runtime_object','axiom_system_library')) {
        $targetPath = Join-Path $intermediates $target
        if (-not (Test-Path -LiteralPath $targetPath -PathType Container)) { continue }
        $safe = $true
        for ($folder = Get-Item -LiteralPath $targetPath; $folder.FullName -ne $Directory; $folder = $folder.Parent) {
            if ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint) { $safe = $false; break }
        }
        if (-not $safe) { continue }
        foreach ($log in Get-ChildItem -LiteralPath $targetPath -Directory -Filter '*.tlog') {
            if ($log.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
            $marker = Join-Path $log.FullName "$target.lastbuildstate"
            if (-not (Test-Path -LiteralPath $marker -PathType Leaf)) { continue }
            $state = Get-Item -LiteralPath $marker
            if ($state.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
            $last = Get-Content -LiteralPath $marker -Tail 1
            if ($last -match '^.+\|.+\|([^|]+)\|$' -and
                [IO.Path]::IsPathFullyQualified($Matches[1]) -and $Matches[1].TrimEnd('\','/') -ne $Directory) {
                Remove-Item -LiteralPath $marker -Force
            }
        }
    }
}
